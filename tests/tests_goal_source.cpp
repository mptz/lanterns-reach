// Tests: GoalSource (goal_source.h, engine/goal-source; versions.md v0.2.21
// a) and the slab with generations (slab.h). Registered through
// beacon_tests.cpp.

#include <map>

#include "actor_owned.h"
#include "dispenser_frame.h"
#include "dispenser_lifecycle.h"
#include "dispenser_system.h"
#include "goal_source.h"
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
}
