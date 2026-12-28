#include "surveyor_actor.h"

#include <chrono>
#include <utility>

#include "dispenser_frame.h"
#include "dispenser_lifecycle.h"
#include "dispenser_system.h"
#include "fatal.h"

SurveyorActor::SurveyorActor(SurveyorDraw& view) : view_(view) {
    if (dispenser::running()) {
        dispenser::registerSource(*this, dispenser::kSystem, dispenser::Lane::Urgent);
        registered_ = true;
    }
}

SurveyorActor::~SurveyorActor() {
    if (registered_) dispenser::deregisterSource(*this);
}

void SurveyorActor::post(SurveyorDraw::Mail mail) {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (pending_) pending_->merge(std::move(mail));
    else pending_ = std::move(mail);
    if (!running_ && registered_) advertise(true, 0, /*urgent=*/true);
}

std::optional<SurveyorDraw::Output> SurveyorActor::wait() {
    if (!registered_ || !dispenser::urgentWorker()) {
        // Inline: the turn here.
        std::optional<SurveyorDraw::Mail> mail;
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            mail = std::exchange(pending_, std::nullopt);
        }
        if (!mail) return std::nullopt;
        return view_.turn(std::move(*mail));
    }
    dispenser::offline();  // the wait holds nothing shared
    if (dispenser::lockstep()) {
        // The turn handed over and waited for: its output, or none if
        // nothing was pulled (halted; the mail stays pending).
        dispenser::handUrgent();
        dispenser::online();
        const std::lock_guard<std::mutex> lock(mutex_);
        return std::exchange(output_, std::nullopt);
    }
    std::optional<SurveyorDraw::Output> out;
    {
        std::unique_lock<std::mutex> lock(mutex_);
        while (!output_) {
            // Halted with the mail still pending: no turn will take it now.
            if (!running_ && pending_ && dispenser::state() != dispenser::SystemState::Running) break;
            done_.wait_for(lock, std::chrono::milliseconds(1));
        }
        out = std::exchange(output_, std::nullopt);
    }
    dispenser::online();
    return out;
}

std::optional<Batch> SurveyorActor::pullBatch(const Budget&) {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (running_ || !pending_) return std::nullopt;
    running_ = true;
    taken_ = std::exchange(pending_, std::nullopt);
    advertise(false, 0, /*urgent=*/true);
    return Batch{};
}

void SurveyorActor::returnRemainder(Batch) { fatal("the Surveyor's actor: a remainder returned from a batch of one"); }

void SurveyorActor::runBatch(Batch&) {
    SurveyorDraw::Output out = view_.turn(std::move(*taken_));
    taken_.reset();
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        FATAL_UNLESS(!output_, "the Surveyor's actor: a turn's output not taken before the next turn ended (v0.2.32 b waits for each)");
        output_ = std::move(out);
        running_ = false;
        if (pending_) advertise(true, 0, /*urgent=*/true);
    }
    done_.notify_all();
}
