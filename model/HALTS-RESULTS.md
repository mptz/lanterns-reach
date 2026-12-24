# Halts model: results

`Halts.tla` checks one level of halts as `design/dispenser.md` specifies
them ("The root actor, halts and shutdown"), for v0.2.23 a2: System halting
one leaf source (the terrain's GoalSource) for pause or shutdown, its
continuation the wait, N workers.

**Not yet run** (2026-12-21): written on a host with no Java or
`tla2tools.jar`; neither SANY nor TLC has seen it. Run with
`TLA2TOOLS=/path/to/tla2tools.jar model/run_halts.sh`.

## What is modelled

- The source's halt flag, owned by the Dispenser: a halted source is never
  pulled (`Dispatch`). Its in-flight count, up at a dispatch, down at a
  completion (`Finish`).
- `halt(source, continuation)` as one request in a System turn (`HaltFor`):
  the continuation runnable at once if nothing is in flight, else at the
  completion that empties the count. It runs as a System turn, exactly
  once (`RunContinuation`): for a pause, System publishes "paused"; for a
  shutdown, the source is deregistered and System publishes "shut down".
- Intentions from outside (`Send`: pause, resume, shutdown, at most
  `MaxIntentions`), handled in System's turns (`Handle`). **A resume
  waits** until the pause's continuation has run (the token is the
  continuation's), and so does a shutdown during a pause still completing;
  a shutdown while paused is already quiet, so its continuation is
  runnable at once. A repeated or pointless intention does nothing.
- `destroy()` once System is shut down; workers then exit (`Exit`).

## Properties

| Label | Kind | Statement |
|---|---|---|
| `TypeOK`, `CountIsRunning` | invariant | the count is the workers running |
| `NoDispatchUnderHalt` | action | nothing dispatched from a halted source |
| `ContinuationWhenQuiet` | invariant | a continuation runnable or run only on a quiet source |
| `QuietStable` | action | quiet stays quiet while the token is held |
| `ContinuationOnce` | invariant | at most one run per halt |
| `PausedIsQuiet`, `ShutDownIsEmpty` | invariant | published state matches the source |
| `HaltCompletes` | liveness | every halt's continuation runs |
| `ShutdownEnds` | liveness | a shutdown ends with every worker exited |
| `ResumeRestores`, `Pulls` | liveness | a resume ends the pause; a running source is pulled |

## Configurations and expected verdicts

| Config | Expected |
|---|---|
| `Halts` (2 workers, 4 intentions) | no error |
| `Halts_One` (1 worker: v0.2.23's lockstep) | no error |
| `Halts_Five` (5 intentions) | no error |
| `Halts_V1_IgnoreHalt` | `NoDispatchUnderHalt` violated |
| `Halts_V2_EarlyContinuation` | `ContinuationWhenQuiet` violated |
| `Halts_V3_OnlyAtCompletion` | `HaltCompletes` violated (a halt with nothing in flight waits forever) |
| `Halts_V4_EarlyResume` | `PausedIsQuiet` violated (the pause's continuation reports paused on a running source) |

## Results

(none yet)
