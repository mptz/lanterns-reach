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

void SurveyorActor::askIfDue() {
    if (registered_ && pending_ && !running_ && holds_ == 0) advertise(true, 0, /*urgent=*/true);
}

void SurveyorActor::post(SurveyorDraw::Mail mail) {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (pending_) pending_->merge(std::move(mail));
    else pending_ = std::move(mail);
    askIfDue();
}

std::vector<SurveyorDraw::Output> SurveyorActor::take() {
    const std::lock_guard<std::mutex> lock(mutex_);
    std::vector<SurveyorDraw::Output> out(std::make_move_iterator(outputs_.begin()), std::make_move_iterator(outputs_.end()));
    outputs_.clear();
    return out;
}

std::vector<SurveyorDraw::Output> SurveyorActor::wait() {
    if (!registered_ || !dispenser::urgentWorker()) {
        // Inline: the turn here.
        std::optional<SurveyorDraw::Mail> mail;
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            mail = std::exchange(pending_, std::nullopt);
        }
        std::vector<SurveyorDraw::Output> out = take();
        if (mail) out.push_back(view_.turn(std::move(*mail)));
        return out;
    }
    dispenser::offline();  // the wait holds nothing shared
    if (dispenser::lockstep()) {
        // The turn handed over and waited for (nothing pulled: halted, the
        // mail stays pending).
        dispenser::handUrgent();
    } else {
        std::unique_lock<std::mutex> lock(mutex_);
        while (running_ || pending_) {
            // Halted with the mail still pending: no turn will take it now.
            if (!running_ && dispenser::state() != dispenser::SystemState::Running) break;
            done_.wait_for(lock, std::chrono::milliseconds(1));
        }
    }
    dispenser::online();
    return take();
}

SurveyorActor::Hold::Hold(SurveyorActor& actor) : a_(actor) {
    std::unique_lock<std::mutex> lock(a_.mutex_);
    ++a_.holds_;
    if (!a_.running_) return;
    dispenser::offline();
    a_.done_.wait(lock, [&] { return !a_.running_; });
    dispenser::online();
}

SurveyorActor::Hold::~Hold() {
    const std::lock_guard<std::mutex> lock(a_.mutex_);
    --a_.holds_;
    a_.askIfDue();
}

std::optional<Batch> SurveyorActor::pullBatch(const Budget&) {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (running_ || !pending_ || holds_ > 0) return std::nullopt;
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
        outputs_.push_back(std::move(out));
        running_ = false;
        askIfDue();  // mail that arrived meanwhile: the next turn at once
    }
    done_.notify_all();
}
