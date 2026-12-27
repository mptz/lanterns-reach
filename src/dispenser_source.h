#pragma once
// A source of work for the Dispenser (engine/dispenser; versions.md v0.2.23
// b): what it hands out when pulled, what it advertises, and its
// registration under a parent node. For source implementations only
// (tools/check_dispenser_headers.py: GoalSource today); a source inherits
// privately, so nothing else can register it or pull it.

#include <atomic>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>

class GoalActor;

// One global scale: higher runs first (GoalSource's GoalPriority).
using DispenserPriority = int;

class Dispenser;

// A batch handed out by a source's pull: one goal actor today.
struct Batch {
    GoalActor* goal = nullptr;
};

// What a pull may take: the client's filter for a kind of work (the 3D's
// share of the build's budget, v0.2.22 a).
struct Budget {
    std::function<bool(const GoalActor&)> eligible;
};

// A node of the actor hierarchy (System's, a source's).
using DispenserNode = std::uint32_t;

class DispenserSource {
public:
    DispenserSource() = default;
    DispenserSource(const DispenserSource&) = delete;
    DispenserSource& operator=(const DispenserSource&) = delete;
    virtual ~DispenserSource() = default;

protected:
    // Level-triggered: whether the source has work, and its best's priority
    // (one global scale; urgent first). Makes no decisions.
    void advertise(bool hasWork, DispenserPriority best, bool urgent = false);

private:
    friend class Dispenser;
    // Only the Dispenser calls these. A pull returns at once: a batch, or
    // none (no work, or none the budget allows). The batch's turn runs
    // outside the source's lock (none yet), by the caller of runBatch.
    virtual std::optional<Batch> pullBatch(const Budget& budget) = 0;
    virtual void returnRemainder(Batch remainder) = 0;
    virtual void runBatch(Batch& batch) = 0;
    std::atomic<Dispenser*> dispenser_{nullptr};  // read by advertise, on any thread
    DispenserNode node_ = 0;
    std::atomic<bool> hasWork_{false}, urgent_{false};
    std::atomic<DispenserPriority> best_{std::numeric_limits<DispenserPriority>::min()};
};

namespace dispenser {
inline constexpr DispenserNode kSystem = 0;  // System, the root
// A source registered under its parent's node; deregistered before it is
// destroyed: never pulled again from then, and with free-running workers
// it waits for its batches in flight to finish (v0.2.31); inline and in
// lockstep none can be.
DispenserNode registerSource(DispenserSource& source, DispenserNode parent);
void deregisterSource(DispenserSource& source);
}  // namespace dispenser
