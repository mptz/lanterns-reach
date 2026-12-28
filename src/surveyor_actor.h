#pragma once
// The Surveyor's turn as an actor (versions.md v0.2.32 b;
// engine/dispenser): a Dispenser source on the urgent lane, so its turns run
// on the urgent worker and never wait behind the pool's requests. Mail
// arrives from the frame thread (SurveyorDraw::Mail); a turn is asked for
// when mail is pending and none is running, and takes everything pending
// (merged, Mail::merge); its output waits to be taken. One turn at a time,
// by construction. Inline (no urgent worker: tests), the caller runs the
// turn itself when it waits.
//
// Step b: the frame thread posts and then waits for the turn's output in the
// same frame, so nothing of the Surveyor overlaps the frame thread yet.

#include <condition_variable>
#include <mutex>
#include <optional>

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
    // one is running.
    void post(SurveyorDraw::Mail mail);
    // The output of the turn that takes what was posted, waited for (the
    // calling thread offline meanwhile). None if System has halted the
    // actor (paused, or shut down) with the mail still pending: it stays
    // pending, merged with the next.
    std::optional<SurveyorDraw::Output> wait();

private:
    std::optional<Batch> pullBatch(const Budget& budget) override;
    void returnRemainder(Batch remainder) override;
    void runBatch(Batch& batch) override;

    SurveyorDraw& view_;
    bool registered_ = false;
    std::mutex mutex_;
    std::condition_variable done_;
    std::optional<SurveyorDraw::Mail> pending_;  // under mutex_
    std::optional<SurveyorDraw::Mail> taken_;    // the running turn's (its worker's alone)
    bool running_ = false;                       // under mutex_
    std::optional<SurveyorDraw::Output> output_;  // under mutex_
};
