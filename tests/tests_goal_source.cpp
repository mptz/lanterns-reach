// Tests: GoalSource (goal_source.h, engine/goal-source; versions.md v0.2.21
// a) and the slab with generations (slab.h). Registered through
// beacon_tests.cpp.

#include <atomic>
#include <chrono>
#include <map>
#include <random>
#include <thread>

#include "actor_owned.h"
#include "dispenser_frame.h"
#include "dispenser_lifecycle.h"
#include "dispenser_system.h"
#include "goal_source.h"
#include "mail_actor.h"
#include "slab.h"
#include "test_support.h"

namespace {

// A goal actor that records the order turns ran in.
struct Step final : GoalActor {
    Step(std::string n, std::vector<std::string>* log) : name(std::move(n)), log(log) {}
    std::string describe() const override { return name; }
    void runTurn(GoalTurn& t) override {
        log->push_back(name);
        if (fail) abandonTurn(t);
    }
    std::string name;
    std::vector<std::string>* log;
    bool fail = false;
};

struct Pool {
    Slab<Step> slab;
    std::map<const GoalActor*, SlabHandle> handles;
    std::vector<std::string> log;
    Step& make(const std::string& n) {
        const SlabHandle h = slab.emplace(n, &log);
        Step& s = slab.get(h);
        handles[&s] = h;
        return s;
    }
    std::function<void(GoalActor&)> freer() {
        return [this](GoalActor& g) {
            const SlabHandle h = handles.at(&g);
            handles.erase(&g);
            slab.free(h);
        };
    }
};

double noCost(const GoalActor&) { return 0.0; }

void drain(GoalSource& src) {
    while (GoalActor* g = src.pull(noCost)) src.run(*g);
}

// A chain runs coarse to fine by its dependencies alone, and each data is
// readable (Completed) only after its turn.
void testChainOrder() {
    Pool p;
    GoalSource src;
    ClientTurn t;
    Step& a = p.make("root");
    Step& b = p.make("set");
    Step& c = p.make("leaf");
    src.registerGoal(t, a, {}, 0);
    GoalActor* da[] = {&a};
    src.registerGoal(t, b, da, 0);
    GoalActor* db[] = {&b};
    src.registerGoal(t, c, db, 0);
    CHECK(a.state() == GoalState::Pending && src.runnable() == 1);
    drain(src);
    CHECK((p.log == std::vector<std::string>{"root", "set", "leaf"}));
    CHECK(a.state() == GoalState::Completed && b.state() == GoalState::Completed && c.state() == GoalState::Completed);
    // A dependency already Completed counts as met.
    Step& d = p.make("late");
    src.registerGoal(t, d, da, 0);
    CHECK(d.state() == GoalState::Pending && src.runnable() == 1);
    drain(src);
    GoalCleanup cl(src, p.freer());
    GoalActor* all[] = {&a, &b, &c, &d};
    src.withdraw(t, all);
    for (GoalActor* g : all) cl.add(*g);
    cl.run();
    CHECK(p.slab.live() == 0 && src.registered() == 0);
}

// Withdrawing abandons every Pending dependent, recursively; a dependent
// registered on a withdrawn goal actor is abandoned at once; a Completed
// goal actor withdrawn stays Completed.
void testCascade() {
    Pool p;
    GoalSource src;
    ClientTurn t;
    Step& a = p.make("a");
    Step& b = p.make("b");
    Step& c = p.make("c");
    Step& x = p.make("x");  // independent
    src.registerGoal(t, a, {}, 0);
    GoalActor* da[] = {&a};
    src.registerGoal(t, b, da, 0);
    GoalActor* db[] = {&b};
    src.registerGoal(t, c, db, 0);
    src.registerGoal(t, x, {}, 0);
    src.withdraw(t, a);
    CHECK(a.state() == GoalState::Abandoned && b.state() == GoalState::Abandoned && c.state() == GoalState::Abandoned);
    CHECK(!b.withdrawn() && src.runnable() == 1);
    Step& late = p.make("late");
    src.registerGoal(t, late, da, 0);
    CHECK(late.state() == GoalState::Abandoned);
    drain(src);
    CHECK((p.log == std::vector<std::string>{"x"}));
    // Completed, then withdrawn: still Completed, and its Pending dependents go.
    Step& y = p.make("y");
    GoalActor* dx[] = {&x};
    src.registerGoal(t, y, dx, 0);
    src.withdraw(t, x);
    CHECK(x.state() == GoalState::Completed && x.withdrawn() && y.state() == GoalState::Abandoned);
    // Every registered goal actor is withdrawn once before its cleanup.
    GoalCleanup cl(src, p.freer());
    GoalActor* rest[] = {&b, &c, &late, &y};
    src.withdraw(t, rest);
    for (GoalActor* g : {static_cast<GoalActor*>(&a), static_cast<GoalActor*>(&b), static_cast<GoalActor*>(&c),
                         static_cast<GoalActor*>(&late), static_cast<GoalActor*>(&x), static_cast<GoalActor*>(&y)})
        cl.add(*g);
    cl.run();
    CHECK(p.slab.live() == 0 && src.registered() == 0);
}

// Correct whichever way a race goes (versions.md v0.2.22 b): the client
// reads a goal actor Pending, decides to withdraw it, and before the
// withdrawal it is still Pending, claimed, or claimed and completed. Each
// way, the withdrawal is legal, its Pending dependent is abandoned, nothing
// it published is lost or half-made (a Running one ends Abandoned and
// publishes nothing; a Completed one stays Completed, its data readable
// until freed), and every goal actor is freed through the cleanup.
void testWithdrawRaces() {
    for (int outcome = 0; outcome < 3; ++outcome) {
        Pool p;
        GoalSource src;
        ClientTurn t;
        Step& g = p.make("g");
        Step& dep = p.make("dependent");
        src.registerGoal(t, g, {}, 0);
        GoalActor* d[] = {&g};
        src.registerGoal(t, dep, d, 0);
        CHECK(g.state() == GoalState::Pending);  // the client's read
        GoalActor* claimed = outcome >= 1 ? src.pull(noCost) : nullptr;  // a worker, between the read and the withdrawal
        CHECK(outcome == 0 || claimed == &g);
        if (outcome == 2) src.run(g);
        src.withdraw(t, g);
        CHECK(g.withdrawn() && dep.state() == GoalState::Abandoned);
        if (outcome == 1) {
            CHECK(g.state() == GoalState::Running);
            src.run(g);  // the turn ends withdrawn: Abandoned, nothing published
            CHECK(g.state() == GoalState::Abandoned);
        }
        CHECK(g.state() == (outcome == 2 ? GoalState::Completed : GoalState::Abandoned));
        CHECK((p.log == (outcome == 0 ? std::vector<std::string>{} : std::vector<std::string>{"g"})));
        CHECK(src.runnable() == 0);
        GoalCleanup cl(src, p.freer());
        src.withdraw(t, dep);
        cl.add(g);
        cl.add(dep);
        cl.run();
        CHECK(p.slab.live() == 0 && src.registered() == 0);
    }
}

// Through the Dispenser (v0.2.23 b): a GoalSource registered under System
// is pulled by its advertised priority and its own ranking, its batches'
// turns run, the budget's filter honoured; nothing runnable, nothing runs;
// the in-flight counts and the source's registration balanced at the end.
void testThroughDispenser(bool lockstep) {
    Pool p;
    GoalSource src;
    const dispenser::Run run(lockstep);  // v0.2.23 c: the same through the worker and its baton
    src.registerWith(dispenser::kSystem);
    ClientTurn t;
    Step& a = p.make("a");
    Step& b = p.make("b");
    Step& c = p.make("c");
    Step& late = p.make("late");
    src.registerGoal(t, a, {}, 1);
    GoalActor* da[] = {&a};
    src.registerGoal(t, b, da, 1);
    src.registerGoal(t, c, {}, 3);     // higher: first
    src.registerGoal(t, late, {}, 1);  // filtered out below
    const Budget notLate{[&](const GoalActor& g) { return &g != &late; }};
    while (dispenser::runOne(notLate)) {
    }
    CHECK((p.log == std::vector<std::string>{"c", "a", "b"}));
    CHECK(late.state() == GoalState::Pending && dispenser::batchesRun() == 3);
    CHECK(dispenser::runOne(Budget{}).has_value() && p.log.back() == "late");
    CHECK(!dispenser::runOne(Budget{}).has_value());
    GoalCleanup cl(src, p.freer());
    GoalActor* all[] = {&a, &b, &c, &late};
    src.withdraw(t, all);
    for (GoalActor* g : all) cl.add(*g);
    cl.run();
    // Retired: counted Completed until freed (v0.2.25 a).
    CHECK(src.retiredOut() == 0 || (src.count(GoalState::Completed) == 4 && src.totals().freed == 0));
    for (int i = 0; i < 4 && src.retiredOut() > 0; ++i) {  // retired: freed after a grace period (v0.2.24)
        dispenser::reclaim();
        (void)src.freeReturned(t);  // handed back to us, freed in our turn (v0.2.31)
    }
    src.deregister();
    CHECK(p.slab.live() == 0 && src.registered() == 0);
    CHECK(src.count(GoalState::Completed) == 0 && src.totals().freed == 4 && src.totals().completed == 4 && src.totals().run == 4);
}

// System's halts (v0.2.23 e; model/Halts.tla): a pause stops the source
// being pulled though it has work, a resume restores it, a shutdown retires
// it for good; a halt taken while a batch is in flight completes only once
// that batch has, and a resume sent meanwhile waits for it. Inline and
// through the lockstep worker (the halt during a turn inline only: a turn
// can't hand itself the baton).
struct Halting final : GoalActor {
    std::string describe() const override { return "halting"; }
    void runTurn(GoalTurn&) override {
        dispenser::intend(dispenser::Intention::Pause);
        dispenser::service();  // System's turn while this batch is in flight: the halt waits
        midTurnState = dispenser::state();
        dispenser::intend(dispenser::Intention::Resume);  // behind the halt still completing: waits
        dispenser::service();
    }
    dispenser::SystemState midTurnState = dispenser::SystemState::Running;
};

void testHalts(bool lockstep) {
    using S = dispenser::SystemState;
    using I = dispenser::Intention;
    Pool p;
    GoalSource src;
    const dispenser::Run run(lockstep);
    src.registerWith(dispenser::kSystem);
    ClientTurn t;
    Step& a = p.make("a");
    Step& b = p.make("b");
    src.registerGoal(t, a, {}, 0);
    src.registerGoal(t, b, {}, 0);
    CHECK(dispenser::runOne(Budget{}).has_value());
    dispenser::intend(I::Pause);
    CHECK(dispenser::state() == S::Running);  // handled in System's next turn
    dispenser::service();
    CHECK(dispenser::state() == S::Paused && !dispenser::runOne(Budget{}).has_value() && src.runnable() == 1);
    dispenser::intend(I::Pause);  // paused already: nothing
    dispenser::service();
    dispenser::intend(I::Resume);
    dispenser::service();
    CHECK(dispenser::state() == S::Running && dispenser::runOne(Budget{}).has_value());
    if (!lockstep) {
        Halting h;
        src.registerGoal(t, h, {}, 0);
        CHECK(dispenser::runOne(Budget{}).has_value());
        CHECK(h.midTurnState == S::Running);  // the halt waited for the batch in flight
        dispenser::service();                          // its continuation (now quiet), then the resume
        CHECK(dispenser::state() == S::Running);
        GoalActor* one[] = {&h};
        src.withdraw(t, one);
        GoalCleanup ch(src, [](GoalActor&) {}, /*now=*/true);  // on this stack: freed with it
        ch.add(h);
        ch.run();
    }
    Step& c = p.make("c");
    src.registerGoal(t, c, {}, 0);
    dispenser::intend(I::Shutdown);
    dispenser::intend(I::Resume);  // after a shutdown: nothing
    dispenser::service();
    CHECK(dispenser::state() == S::ShutDown && !dispenser::runOne(Budget{}).has_value() && c.state() == GoalState::Pending);
    GoalCleanup cl(src, p.freer());
    GoalActor* all[] = {&a, &b, &c};
    src.withdraw(t, all);
    for (GoalActor* g : all) cl.add(*g);
    cl.run();
    for (int i = 0; i < 4 && src.retiredOut() > 0; ++i) {  // retired: freed after a grace period (v0.2.24)
        dispenser::reclaim();
        (void)src.freeReturned(t);  // handed back to us, freed in our turn (v0.2.31)
    }
    src.deregister();
    CHECK(p.slab.live() == 0 && src.registered() == 0);
}

// The passkeys and ActorOwned as types (v0.2.23 f): a turn's passkey is
// made only by its scheduler, so ActorOwned state is reachable only with it.
template <class K>
concept MadeOutside = requires { K{}; };
static_assert(!MadeOutside<GoalTurn> && !MadeOutside<ParentTurn>, "a turn's passkey made outside its scheduler");
static_assert(MadeOutside<ClientTurn>, "a client's turn is its own");
template <class O, class K>
concept Reachable = requires(O& o, K& k) { o.get(k); };
static_assert(Reachable<ActorOwned<int, GoalTurn>, GoalTurn> && !Reachable<ActorOwned<int, GoalTurn>, ClientTurn>,
              "ActorOwned reachable only with its turn's passkey");

// A dependency ranks with its Pending dependents (no inversion); among
// equals the client's cost decides; a turn that abandons itself ends
// Abandoned with its dependents.
void testPriorityAndFailure() {
    Pool p;
    GoalSource src;
    ClientTurn t;
    Step& low = p.make("low");
    Step& lowDep = p.make("needed-by-high");
    Step& high = p.make("high");
    src.registerGoal(t, low, {}, 1);
    src.registerGoal(t, lowDep, {}, 0);
    GoalActor* d[] = {&lowDep};
    src.registerGoal(t, high, d, 5);
    GoalActor* first = src.pull(noCost);
    CHECK(first == &lowDep);
    src.run(*first);
    drain(src);
    CHECK((p.log == std::vector<std::string>{"needed-by-high", "high", "low"}));
    Step& near = p.make("near");
    Step& far = p.make("far");
    src.registerGoal(t, far, {}, 0);
    src.registerGoal(t, near, {}, 0);
    // An eligibility filter skips the best (v0.2.22 a), and finds nothing
    // when it accepts none.
    CHECK(src.pull(noCost, [](const GoalActor&) { return false; }) == nullptr);
    GoalActor* f = src.pull([&](const GoalActor& a) { return &a == &near ? 1.0 : 9.0; },
                            [&](const GoalActor& a) { return &a != &near; });
    CHECK(f == &far);
    src.run(*f);
    GoalActor* g = src.pull([&](const GoalActor& a) { return &a == &near ? 1.0 : 9.0; });
    CHECK(g == &near);
    src.run(*g);
    Step& bad = p.make("bad");
    Step& after = p.make("after");
    bad.fail = true;
    src.registerGoal(t, bad, {}, 9);
    GoalActor* db[] = {&bad};
    src.registerGoal(t, after, db, 0);
    drain(src);
    CHECK(bad.state() == GoalState::Abandoned && after.state() == GoalState::Abandoned);
    GoalCleanup cl(src, p.freer());
    std::vector<GoalActor*> all{&low, &lowDep, &high, &near, &far, &bad, &after};
    src.withdraw(t, all);
    for (GoalActor* a : all) cl.add(*a);
}

// The checks fire: registering twice or before a dependency, withdrawing
// twice or unregistered, a cleanup of one not withdrawn or running, a stale
// slab handle.
void testGoalChecks() {
    const FatalHandler saved = fatalHandler();
    fatalHandler() = throwingFatalHandler;
    auto fires = [](auto f) {
        try {
            f();
        } catch (const FatalError&) {
            return true;
        }
        return false;
    };
    Pool p;
    GoalSource src;
    ClientTurn t;
    Step& a = p.make("a");
    Step& b = p.make("b");
    GoalActor* db[] = {&b};
    CHECK(fires([&] { src.registerGoal(t, a, db, 0); }));  // b isn't registered
    CHECK(fires([&] { src.withdraw(t, b); }));
    src.registerGoal(t, b, {}, 0);
    CHECK(fires([&] { src.registerGoal(t, b, {}, 0); }));
    {
        GoalCleanup cl(src, p.freer());
        CHECK(fires([&] { cl.add(b); }));  // not withdrawn
    }
    GoalActor* g = src.pull(noCost);
    CHECK(g == &b);
    src.withdraw(t, b);
    CHECK(fires([&] { src.withdraw(t, b); }));
    {
        GoalCleanup cl(src, p.freer());
        CHECK(fires([&] { cl.add(b); }));  // running, before reclamation
    }
    src.run(b);
    CHECK(b.state() == GoalState::Abandoned);  // withdrawn while running: publishes nothing
    GoalCleanup cl(src, p.freer());
    cl.add(b);
    cl.add(a);  // never registered: no withdrawal needed
    const SlabHandle h = p.handles.at(&a);
    cl.run();
    CHECK(fires([&] { (void)p.slab.get(h); }));
    CHECK(!p.slab.alive(h) && p.slab.live() == 0);
    const SlabHandle reused = p.slab.emplace("again", &p.log);
    CHECK(reused.index == h.index && reused.generation != h.generation && !p.slab.alive(h));
    fatalHandler() = saved;
}

// Whatever order runnable goal actors run in, each runs after its
// dependencies, and every one completes (v0.2.21's claim, on GoalSource
// alone).
void testRandomOrder() {
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        Pool p;
        GoalSource src;
        ClientTurn t;
        std::mt19937_64 rng(seed);
        std::vector<Step*> gs;
        std::map<std::string, std::vector<std::string>> deps;
        for (int i = 0; i < 40; ++i) {
            Step& s = p.make("g" + std::to_string(i));
            std::vector<GoalActor*> d;
            for (int k = 0; k < 2 && !gs.empty(); ++k)
                if (rng() % 2) {
                    Step* dep = gs[rng() % gs.size()];
                    if (std::find(d.begin(), d.end(), dep) == d.end()) {
                        d.push_back(dep);
                        deps[s.name].push_back(dep->name);
                    }
                }
            src.registerGoal(t, s, d, static_cast<GoalPriority>(rng() % 3));
            gs.push_back(&s);
        }
        while (GoalActor* g = src.pullRandom(rng)) src.run(*g);
        std::map<std::string, std::size_t> at;
        for (std::size_t i = 0; i < p.log.size(); ++i) at[p.log[i]] = i;
        bool ordered = p.log.size() == gs.size();
        for (const auto& [n, ds] : deps)
            for (const auto& d : ds) ordered = ordered && at.at(d) < at.at(n);
        CHECK(ordered);
        GoalCleanup cl(src, p.freer());
        std::vector<GoalActor*> all(gs.begin(), gs.end());
        src.withdraw(t, all);
        for (GoalActor* g : all) cl.add(*g);
    }
}

// The counts (v0.2.25 a) through every transition: by state, registered
// and not yet freed, summing to registered(); the totals since the start.
void testCounts() {
    Pool p;
    GoalSource src;
    ClientTurn t;
    auto byState = [&](std::size_t pending, std::size_t running, std::size_t completed, std::size_t abandoned) {
        const bool sums = src.count(GoalState::Pending) + src.count(GoalState::Running) + src.count(GoalState::Completed) +
                              src.count(GoalState::Abandoned) ==
                          src.registered();
        return sums && src.count(GoalState::Pending) == pending && src.count(GoalState::Running) == running &&
               src.count(GoalState::Completed) == completed && src.count(GoalState::Abandoned) == abandoned;
    };
    Step& a = p.make("a");
    Step& b = p.make("b");  // depends on a
    Step& c = p.make("c");  // depends on b: the cascade
    Step& run = p.make("run");
    Step& fail = p.make("fail");
    Step& gone = p.make("withdrawn-running");
    fail.fail = true;
    src.registerGoal(t, a, {}, 0);
    GoalActor* da[] = {&a};
    src.registerGoal(t, b, da, 0);
    GoalActor* db[] = {&b};
    src.registerGoal(t, c, db, 0);
    src.registerGoal(t, run, {}, 0);
    src.registerGoal(t, fail, {}, 0);
    src.registerGoal(t, gone, {}, 0);
    CHECK(byState(6, 0, 0, 0) && src.runnable() == 4 && src.totals().registered == 6);
    // Pulled: Running.
    GoalActor* g = src.pull([&](const GoalActor& x) { return &x == &run ? 0.0 : 1.0; });
    CHECK(g == &run && byState(5, 1, 0, 0) && src.runnable() == 3);
    src.run(*g);
    CHECK(byState(5, 0, 1, 0) && src.totals().run == 1 && src.totals().completed == 1);
    // A failed turn: abandoned after running.
    g = src.pull([&](const GoalActor& x) { return &x == &fail ? 0.0 : 1.0; });
    src.run(*g);
    CHECK(byState(4, 0, 1, 1) && src.totals().abandonedRun == 1);
    // Withdrawn while running: abandoned after running.
    g = src.pull([&](const GoalActor& x) { return &x == &gone ? 0.0 : 1.0; });
    src.withdraw(t, *g);
    src.run(*g);
    CHECK(byState(3, 0, 1, 2) && src.totals().abandonedRun == 2 && src.totals().run == 3);
    // Withdrawn while Pending, with the cascade: abandoned before running.
    src.withdraw(t, a);
    CHECK(byState(0, 0, 1, 5) && src.totals().abandonedUnrun == 3 && src.runnable() == 0);
    // Registered on a withdrawn goal actor: dead at once, abandoned before running.
    Step& dead = p.make("dead");
    src.registerGoal(t, dead, da, 0);
    CHECK(byState(0, 0, 1, 6) && src.totals().abandonedUnrun == 4 && src.totals().registered == 7);
    // Freed at once (no Dispenser): out of the counts by state.
    GoalCleanup cl(src, p.freer());
    std::vector<GoalActor*> rest{&b, &c, &run, &fail, &dead};
    src.withdraw(t, rest);
    rest.push_back(&a);
    rest.push_back(&gone);
    for (GoalActor* x : rest) cl.add(*x);
    cl.run();
    CHECK(byState(0, 0, 0, 0) && src.registered() == 0 && src.totals().freed == 7 && p.slab.live() == 0);
}

// v0.2.31 f: free-running workers under a client that keeps registering,
// withdrawing (Pending, Running and Completed goal actors alike) and
// retiring while they pull. Every goal actor runs at most once, never
// before its dependency completed, and none withdrawn while Pending runs;
// a Completed one's data is readable by the client; a running one retired
// is freed only after its turn (its grace period); the counts balance and
// everything is freed by the client, in its turn, by the end.
struct Counted final : GoalActor {
    std::string describe() const override { return "counted"; }
    void runTurn(GoalTurn&) override {
        if (runs.fetch_add(1, std::memory_order_relaxed) > 0) twice->fetch_add(1);
        if (dep && dep->state() != GoalState::Completed) early->fetch_add(1);
        for (int i = 0; i < spin; ++i) sink.fetch_add(1, std::memory_order_relaxed);
        if (sleepUs) std::this_thread::sleep_for(std::chrono::microseconds(sleepUs));
        while (gate && !gate->load(std::memory_order_acquire)) std::this_thread::sleep_for(std::chrono::microseconds(100));
        data = 1;  // its data, written in its turn
    }
    const GoalActor* dep = nullptr;
    std::atomic<int> runs{0};
    std::atomic<bool> unrunAtWithdraw{false};
    std::atomic<int>*twice = nullptr, *early = nullptr;
    const std::atomic<bool>* gate = nullptr;  // its turn waits until this opens
    int spin = 0, sleepUs = 0, data = 0;
    std::atomic<int> sink{0};
};

void testFreeRunningStress() {
    const dispenser::Run run(dispenser::Mode::Free, 3);
    Slab<Counted> slab;
    std::map<const GoalActor*, SlabHandle> handles;
    GoalSource src;
    src.registerWith(dispenser::kSystem);
    std::atomic<int> twice{0}, early{0};
    int ranWithdrawnPending = 0, unreadable = 0, freedCount = 0;
    std::mt19937_64 rng(2026122702u);
    std::vector<Counted*> out;  // registered, not yet retired
    auto freer = [&](GoalActor& g) {
        Counted& c = static_cast<Counted&>(g);
        if (c.unrunAtWithdraw && c.runs.load() > 0) ++ranWithdrawnPending;
        ++freedCount;
        const SlabHandle h = handles.at(&g);
        handles.erase(&g);
        slab.free(h);
    };
    ClientTurn t;
    constexpr int kRounds = 400;
    int registered = 0;
    for (int round = 0; round < kRounds + 1; ++round) {
        // New chains (1 to 4 links, each depending on the one before).
        if (round < kRounds)
            for (int c = 0; c < 3; ++c) {
                Counted* prev = nullptr;
                const int links = 1 + static_cast<int>(rng() % 4);
                const GoalPriority prio = static_cast<GoalPriority>(rng() % 3);
                for (int l = 0; l < links; ++l) {
                    const SlabHandle h = slab.emplace();
                    Counted& g = slab.get(h);
                    handles[&g] = h;
                    g.dep = prev;
                    g.twice = &twice, g.early = &early;
                    g.spin = static_cast<int>(rng() % 2000);
                    GoalActor* d[] = {prev};
                    src.registerGoal(t, g, std::span<GoalActor* const>(d, prev ? 1 : 0), prio);
                    out.push_back(&g);
                    prev = &g;
                    ++registered;
                }
            }
        // Some withdrawn at random, whatever their state (the last round: all).
        for (Counted* g : out)
            if (!g->withdrawn() && (round == kRounds || rng() % 8 == 0)) {
                const bool pending = g->state() == GoalState::Pending;
                src.withdraw(t, *g);
                if (pending && g->runs.load() == 0 && g->state() == GoalState::Abandoned) g->unrunAtWithdraw = true;
            }
        // Retired: withdrawn (or terminal, then withdrawn), and nothing not
        // yet terminal depends on it; a Running one too.
        GoalCleanup cleanup(src, freer);
        for (std::size_t i = 0; i < out.size();) {
            Counted* g = out[i];
            const GoalState st = g->state();
            if (st == GoalState::Completed && g->data != 1) ++unreadable;
            const bool terminal = st == GoalState::Completed || st == GoalState::Abandoned;
            if ((terminal || g->withdrawn()) && !src.hasDependents(*g)) {
                if (!g->withdrawn()) src.withdraw(t, *g);
                cleanup.add(*g);
                out[i] = out.back();
                out.pop_back();
                continue;
            }
            ++i;
        }
        cleanup.run();
        (void)src.freeReturned(t);
        dispenser::frameQuiescent();
        if (rng() % 4 == 0) std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
    for (int i = 0; i < 2000 && (src.retiredOut() > 0 || !out.empty()); ++i) {
        GoalCleanup cleanup(src, freer);
        for (std::size_t k = 0; k < out.size();) {
            if (!src.hasDependents(*out[k])) {
                cleanup.add(*out[k]);
                out[k] = out.back();
                out.pop_back();
                continue;
            }
            ++k;
        }
        cleanup.run();
        dispenser::reclaim();
        (void)src.freeReturned(t);
        std::this_thread::sleep_for(std::chrono::microseconds(500));
    }
    src.deregister();
    const GoalSource::Totals tot = src.totals();
    CHECK(twice == 0 && early == 0 && ranWithdrawnPending == 0 && unreadable == 0);
    CHECK(out.empty() && src.retiredOut() == 0 && slab.live() == 0 && freedCount == registered && src.registered() == 0);
    CHECK(tot.registered == static_cast<std::uint64_t>(registered) && tot.freed == tot.registered &&
          tot.completed + tot.abandonedRun + tot.abandonedUnrun == tot.registered && tot.run == tot.completed + tot.abandonedRun);
    std::printf("  free-running stress: 3 workers, %d goal actors (%llu run: %llu completed, %llu abandoned running; %llu abandoned unrun), "
                "%llu batches; twice %d, before their dependency %d\n",
                registered, static_cast<unsigned long long>(tot.run), static_cast<unsigned long long>(tot.completed),
                static_cast<unsigned long long>(tot.abandonedRun), static_cast<unsigned long long>(tot.abandonedUnrun),
                static_cast<unsigned long long>(dispenser::batchesRun()), twice.load(), early.load());
}

// v0.2.31 f: System's halts with free-running workers: a pause asked while
// every worker is inside a turn (held at a gate) completes once their
// batches have ended, and then no batch runs though work is runnable; a
// resume restores the pulls and the work drains.
void testFreeRunningHalts() {
    using S = dispenser::SystemState;
    const dispenser::Run run(dispenser::Mode::Free, 3);
    Slab<Counted> slab;
    std::map<const GoalActor*, SlabHandle> handles;
    GoalSource src;
    src.registerWith(dispenser::kSystem);
    std::atomic<int> twice{0}, early{0};
    std::atomic<bool> gate{false};
    ClientTurn t;
    std::vector<GoalActor*> all;
    for (int i = 0; i < 600; ++i) {
        const SlabHandle h = slab.emplace();
        Counted& g = slab.get(h);
        handles[&g] = h;
        g.twice = &twice, g.early = &early;
        g.gate = &gate;
        src.registerGoal(t, g, {}, 0);
        all.push_back(&g);
    }
    auto await = [](S want) {
        for (int i = 0; i < 4000 && dispenser::state() != want; ++i) {
            dispenser::service();
            std::this_thread::sleep_for(std::chrono::microseconds(500));
        }
        return dispenser::state() == want;
    };
    for (int i = 0; i < 4000 && src.count(GoalState::Running) < 3; ++i) std::this_thread::sleep_for(std::chrono::microseconds(200));
    const bool held = src.count(GoalState::Running) == 3;
    dispenser::intend(dispenser::Intention::Pause);
    dispenser::service();  // asked of a worker: none is free until the gate opens
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    const bool waited = dispenser::state() == S::Running && dispenser::batchesRun() == 0;
    gate.store(true, std::memory_order_release);
    const bool paused = await(S::Paused);
    const std::uint64_t atPause = dispenser::batchesRun();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    const bool still = dispenser::batchesRun() == atPause && src.runnable() > 0;
    dispenser::intend(dispenser::Intention::Resume);
    const bool resumed = await(S::Running);
    for (int i = 0; i < 4000 && src.count(GoalState::Completed) < all.size(); ++i) std::this_thread::sleep_for(std::chrono::microseconds(500));
    const bool drained = src.count(GoalState::Completed) == all.size();
    {
        GoalCleanup cleanup(src, [&](GoalActor& g) {
            const SlabHandle h = handles.at(&g);
            handles.erase(&g);
            slab.free(h);
        });
        src.withdraw(t, all);
        for (GoalActor* g : all) cleanup.add(*g);
    }
    for (int i = 0; i < 100 && src.retiredOut() > 0; ++i) {
        dispenser::reclaim();
        (void)src.freeReturned(t);
        std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
    src.deregister();
    CHECK(held && waited && paused && still && resumed && drained && twice == 0 && slab.live() == 0);
    std::printf("  free-running halts: paused after %llu of %zu batches, none ran while paused; resumed and drained\n",
                static_cast<unsigned long long>(atPause), all.size());
}

// v0.2.32 f: a mail actor on the urgent lane (mail_actor.h, the Surveyor's
// actor's machinery) while the pool is busy. Free-running: thousands of
// mails posted, now and then a take and a hold; no mail is lost (the merged
// counts sum to what was posted, the last output carries the last mail), no
// two turns overlap, outputs come in mail order, and no turn starts during
// a hold. Lockstep: each wait hands over exactly the turn on that mail.
// Inline: the wait runs it here.
struct TestMail {
    int posts = 1;
    long last = 0;
    void merge(TestMail&& later) {
        posts += later.posts;
        last = later.last;
    }
};
struct TestTurned {
    int posts = 0;
    long last = 0;
};

void testMailActor() {
    std::atomic<int> inTurn{0}, overlaps{0};
    std::atomic<std::int64_t> sleptUs{0};  // what the turns slept: the urgent worker's busy time is at least this
    auto turn = [&](TestMail m) {
        if (inTurn.fetch_add(1) != 0) overlaps.fetch_add(1);
        sleptUs.fetch_add(m.last % 7 * 40);
        std::this_thread::sleep_for(std::chrono::microseconds(m.last % 7 * 40));
        inTurn.fetch_sub(1);
        return TestTurned{m.posts, m.last};
    };
    using Actor = MailActor<TestMail, TestTurned>;
    // Free-running, the pool kept busy beside it.
    {
        const dispenser::Run run(dispenser::Mode::Free, 3);
        Slab<Counted> slab;
        std::map<const GoalActor*, SlabHandle> handles;
        GoalSource src;
        src.registerWith(dispenser::kSystem);
        std::atomic<int> twice{0}, early{0};
        ClientTurn t;
        std::vector<GoalActor*> load;
        for (int i = 0; i < 300; ++i) {
            const SlabHandle h = slab.emplace();
            Counted& g = slab.get(h);
            handles[&g] = h;
            g.twice = &twice, g.early = &early;
            g.sleepUs = 2000;  // the pool's long turns
            src.registerGoal(t, g, {}, 0);
            load.push_back(&g);
        }
        constexpr long kPosts = 3000;
        int sum = 0, outOfOrder = 0, duringHold = 0, outputs = 0;
        // (v0.2.35) The workers' busy time over the run: the urgent worker's at
        // least what its turns slept and at most the time that passed; the
        // pool's two-millisecond turns counted.
        const dispenser::Busy busyFrom = dispenser::busy();
        long last = -1;
        {
            Actor actor(turn);
            auto collect = [&](std::vector<Actor::Done> done) {
                for (const Actor::Done& d : done) {
                    sum += d.output.posts;
                    outOfOrder += d.output.last > last ? 0 : 1;
                    last = d.output.last;
                    ++outputs;
                }
            };
            for (long i = 0; i < kPosts; ++i) {
                actor.post(TestMail{1, i});
                if (i % 7 == 0) collect(actor.take());
                if (i % 97 == 0) {
                    const Actor::Hold hold(actor);
                    for (int k = 0; k < 5; ++k) {
                        duringHold += inTurn.load() != 0 ? 1 : 0;
                        std::this_thread::sleep_for(std::chrono::microseconds(100));
                    }
                }
                if (i % 13 == 0) std::this_thread::sleep_for(std::chrono::microseconds(150));
            }
            collect(actor.wait());
        }
        const dispenser::Busy busyTo = dispenser::busy();
        const double urgentBusy = busyTo.urgentSeconds - busyFrom.urgentSeconds, span = busyTo.at - busyFrom.at;
        double poolBusy = 0;
        for (std::size_t w = 0; w < busyTo.poolSeconds.size(); ++w) poolBusy += busyTo.poolSeconds[w] - busyFrom.poolSeconds[w];
        CHECK(busyTo.poolSeconds.size() == 3 && urgentBusy >= static_cast<double>(sleptUs.load()) * 1e-6 && urgentBusy <= span &&
              poolBusy > 0.0 && poolBusy <= 3.0 * span);
        {
            GoalCleanup cleanup(src, [&](GoalActor& g) {
                const SlabHandle h = handles.at(&g);
                handles.erase(&g);
                slab.free(h);
            });
            src.withdraw(t, load);
            for (int i = 0; i < 4000 && src.count(GoalState::Running) > 0; ++i) std::this_thread::sleep_for(std::chrono::microseconds(500));
            for (GoalActor* g : load) cleanup.add(*g);
        }
        for (int i = 0; i < 100 && src.retiredOut() > 0; ++i) {
            dispenser::reclaim();
            (void)src.freeReturned(t);
            std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
        src.deregister();
        CHECK(sum == kPosts && last == kPosts - 1 && outOfOrder == 0 && overlaps == 0 && duringHold == 0 && slab.live() == 0);
        std::printf("  mail actor (free-running, the pool busy): %ld mails in %d turns, %d lost, %d overlapping, %d out of order, %d during a hold\n",
                    kPosts, outputs, static_cast<int>(kPosts) - sum, overlaps.load(), outOfOrder, duringHold);
    }
    // Lockstep: one turn a wait, on that wait's mail.
    {
        const dispenser::Run run(/*lockstep=*/true);
        Actor actor(turn);
        int exact = 0;
        for (long i = 0; i < 200; ++i) {
            actor.post(TestMail{1, i});
            const std::vector<Actor::Done> done = actor.wait();
            exact += done.size() == 1 && done[0].output.posts == 1 && done[0].output.last == i ? 1 : 0;
        }
        CHECK(exact == 200 && overlaps == 0);
        std::printf("  mail actor (lockstep): %d of 200 waits handed over exactly their mail's turn\n", exact);
    }
    // Inline (no Dispenser): the wait runs the turn here.
    {
        Actor actor(turn);
        actor.post(TestMail{1, 1});
        actor.post(TestMail{1, 2});
        const std::vector<Actor::Done> done = actor.wait();
        CHECK(done.size() == 1 && done[0].output.posts == 2 && done[0].output.last == 2);
    }
}

}  // namespace

void runGoalSourceTests() {
    testChainOrder();
    testCascade();
    testWithdrawRaces();
    testThroughDispenser(false);
    testThroughDispenser(true);
    testHalts(false);
    testHalts(true);
    testPriorityAndFailure();
    testGoalChecks();
    testRandomOrder();
    testCounts();
    testFreeRunningStress();
    testFreeRunningHalts();
    testMailActor();
}
