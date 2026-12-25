#include "worker_marker.h"

namespace worker {
namespace {
thread_local int tTurns = 0;    // Turn or TestTurn scopes open on this thread
thread_local int tHeights = 0;  // HeightEstimate scopes
}  // namespace

bool inTurn() { return tTurns > 0; }
bool mayEstimateHeight() { return tTurns > 0 || tHeights > 0; }

Turn::Turn() { ++tTurns; }
Turn::~Turn() { --tTurns; }
HeightEstimate::HeightEstimate() { ++tHeights; }
HeightEstimate::~HeightEstimate() { --tHeights; }
TestTurn::TestTurn() { ++tTurns; }
TestTurn::~TestTurn() { --tTurns; }

}  // namespace worker
