#pragma once
// An actor driven by mail on the Dispenser's urgent lane (versions.md
// v0.2.32 b, c; engine/dispenser): a source whose turns run on the urgent
// worker, so they never wait behind the pool's long ones. Mail arrives from
// one thread (the frame thread); a turn is asked for when mail is pending
// and none is running, and takes everything pending (merged:
// `Mail::merge(Mail&&)`); each turn's output queues until taken, with how
// long its mail waited for the turn to start. One turn at a time, by
// construction. Inline (no urgent worker: tests), the caller runs the turn
// itself when it waits.
//
// Free-running, the poster never waits: it takes what has finished and
// posts. In lockstep it posts and waits (the turn handed over), so runs
// repeat. A hold keeps turns from starting while the poster reads the
// actor's state between turns.
//
// The Surveyor's actor is one (surveyor_actor.h); the threaded tests drive
// it with mail of their own.

#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

#include "dispenser_frame.h"
#include "dispenser_lifecycle.h"
#include "dispenser_source.h"
#include "dispenser_system.h"
#include "fatal.h"

template <class Mail, class Output>
class MailActor : private DispenserSource {
public:
    using Turn = std::function<Output(Mail)>;
    // A finished turn's output, and how long its mail (the first of what it
    // merged) waited from posted to the turn's start.
    struct Done {
        Output output;
        double startWaitMs = 0;
    };

    // Registered under System on the urgent lane while the Dispenser runs.
    explicit MailActor(Turn turn) : turn_(std::move(turn)) {
        if (dispenser::running()) {
            dispenser::registerSource(*this, dispenser::kSystem, dispenser::Lane::Urgent);
            registered_ = true;
        }
    }
    ~MailActor() override {
        if (registered_) dispenser::deregisterSource(*this);  // a turn in flight finishes first
    }
    MailActor(const MailActor&) = delete;
    MailActor& operator=(const MailActor&) = delete;

    // Mail arrives: merged into what is pending, and a turn asked for unless
    // one is running (or a hold is on).
    void post(Mail mail) {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (pending_) {
            pending_->merge(std::move(mail));
        } else {
            pending_ = std::move(mail);
            pendingSince_ = Clock::now();
        }
        askIfDue();
    }
    // The turns that have finished, in order; never waits.
    std::vector<Done> take() {
        const std::lock_guard<std::mutex> lock(mutex_);
        std::vector<Done> out(std::make_move_iterator(done_.begin()), std::make_move_iterator(done_.end()));
        done_.clear();
        return out;
    }
    // Waits until what was posted has been taken by a turn and that turn has
    // finished (lockstep: the turn handed over), then takes every output.
    // None if System has halted the actor (paused, or shut down) with mail
    // still pending: it stays pending, merged with the next. The calling
    // thread is offline meanwhile.
    std::vector<Done> wait() {
        if (!registered_ || !dispenser::urgentWorker()) {
            // Inline: the turn here.
            std::optional<Mail> mail;
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                mail = std::exchange(pending_, std::nullopt);
            }
            std::vector<Done> out = take();
            if (mail) out.push_back(Done{turn_(std::move(*mail)), 0.0});
            return out;
        }
        dispenser::offline();  // the wait holds nothing shared
        if (dispenser::lockstep()) {
            dispenser::handUrgent();  // the turn handed over (nothing pulled: halted, the mail stays)
        } else {
            std::unique_lock<std::mutex> lock(mutex_);
            while (running_ || pending_) {
                // Halted with the mail still pending: no turn will take it now.
                if (!running_ && dispenser::state() != dispenser::SystemState::Running) break;
                finished_.wait_for(lock, std::chrono::milliseconds(1));
            }
        }
        dispenser::online();
        return take();
    }
    // While a hold is on no turn starts; it begins once the running turn (if
    // any) has finished.
    class Hold {
    public:
        explicit Hold(MailActor& actor) : a_(actor) {
            std::unique_lock<std::mutex> lock(a_.mutex_);
            ++a_.holds_;
            if (!a_.running_) return;
            dispenser::offline();
            a_.finished_.wait(lock, [&] { return !a_.running_; });
            dispenser::online();
        }
        ~Hold() {
            const std::lock_guard<std::mutex> lock(a_.mutex_);
            --a_.holds_;
            a_.askIfDue();
        }
        Hold(const Hold&) = delete;
        Hold& operator=(const Hold&) = delete;

    private:
        MailActor& a_;
    };

private:
    using Clock = std::chrono::steady_clock;
    void askIfDue() {  // under mutex_
        if (registered_ && pending_ && !running_ && holds_ == 0) advertise(true, 0, /*urgent=*/true);
    }
    std::optional<Batch> pullBatch(const Budget&) override {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (running_ || !pending_ || holds_ > 0) return std::nullopt;
        running_ = true;
        taken_ = std::exchange(pending_, std::nullopt);
        takenWaitMs_ = std::chrono::duration<double, std::milli>(Clock::now() - pendingSince_).count();
        advertise(false, 0, /*urgent=*/true);
        return Batch{};
    }
    void returnRemainder(Batch) override { fatal("a mail actor: a remainder returned from a batch of one"); }
    void runBatch(Batch&) override {
        Output out = turn_(std::move(*taken_));
        taken_.reset();
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            done_.push_back(Done{std::move(out), takenWaitMs_});
            running_ = false;
            askIfDue();  // mail that arrived meanwhile: the next turn at once
        }
        finished_.notify_all();
    }

    Turn turn_;
    bool registered_ = false;
    std::mutex mutex_;
    std::condition_variable finished_;
    std::optional<Mail> pending_;          // under mutex_
    Clock::time_point pendingSince_{};     // under mutex_: when the pending mail's first part arrived
    std::optional<Mail> taken_;            // the running turn's (its worker's alone)
    double takenWaitMs_ = 0;               // likewise
    bool running_ = false;                 // under mutex_
    int holds_ = 0;                        // under mutex_
    std::deque<Done> done_;                // under mutex_
};
