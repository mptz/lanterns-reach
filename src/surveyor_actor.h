#pragma once
// The Surveyor's turn as an actor (versions.md v0.2.32 b, c;
// engine/dispenser): a Dispenser source on the urgent lane, so its turns run
// on the urgent worker and never wait behind the pool's requests. Mail
// arrives from the frame thread (SurveyorDraw::Mail); a turn is asked for
// when mail is pending and none is running, and takes everything pending
// (merged, Mail::merge); its output queues until taken. One turn at a time,
// by construction. Inline (no urgent worker: tests), the caller runs the
// turn itself when it waits.
//
// Free-running (step c), the frame thread never waits: once a frame it takes
// what has finished and posts the next mail. In lockstep it posts and waits
// (the turn handed over), so runs repeat. Startup waits either way.

#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>
#include <vector>

#include "dispenser_source.h"
#include "surveyor_draw.h"

class SurveyorActor : private DispenserSource {
public:
    // Registered under System on the urgent lane while the Dispenser runs.
    explicit SurveyorActor(SurveyorDraw& view);
    ~SurveyorActor() override;  // deregistered: a turn in flight finishes first
    SurveyorActor(const SurveyorActor&) = delete;
    SurveyorActor& operator=(const SurveyorActor&) = delete;

    // Mail arrives: merged into what is pending, and a turn asked for unless
    // one is running (or a hold is on).
    void post(SurveyorDraw::Mail mail);
    // The outputs of turns that have finished, in order; never waits.
    std::vector<SurveyorDraw::Output> take();
    // Waits until what was posted has been taken by a turn and that turn has
    // finished (lockstep: the turn handed over), then takes every output. None
    // if System has halted the actor (paused, or shut down) with mail still
    // pending: it stays pending, merged with the next. The calling thread is
    // offline meanwhile.
    std::vector<SurveyorDraw::Output> wait();
    // The Surveyor and its draw read on the frame thread between turns (the
    // dev views, the end-of-run checks): while a hold is on no turn starts,
    // and it begins once the running turn (if any) has finished.
    class Hold {
    public:
        explicit Hold(SurveyorActor& actor);
        ~Hold();
        Hold(const Hold&) = delete;
        Hold& operator=(const Hold&) = delete;

    private:
        SurveyorActor& a_;
    };

private:
    std::optional<Batch> pullBatch(const Budget& budget) override;
    void returnRemainder(Batch remainder) override;
    void runBatch(Batch& batch) override;
    void askIfDue();  // under mutex_: advertise when mail is pending and a turn may start

    SurveyorDraw& view_;
    bool registered_ = false;
    std::mutex mutex_;
    std::condition_variable done_;
    std::optional<SurveyorDraw::Mail> pending_;  // under mutex_
    std::optional<SurveyorDraw::Mail> taken_;    // the running turn's (its worker's alone)
    bool running_ = false;                       // under mutex_
    int holds_ = 0;                              // under mutex_
    std::deque<SurveyorDraw::Output> outputs_;   // under mutex_
};
