# Halts model: results

`Halts.tla` checks one level of halts as `design/dispenser.md` specifies
them ("The root actor, halts and shutdown"), for v0.2.23 a2: System halting
one leaf source (the terrain's GoalSource) for pause or shutdown, its
continuation the wait, N workers.

Checked 2026-12-25 with OpenJDK 25 and `tla2tools.jar` 1.8 (TLC
2026.12.24, rev cc8aa01; the owner's choice of the latest, over the
versions the other models used): every configuration as expected. Raw
output in `model/halts-out/`.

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
| `Halts_Large` (3 workers, 6 intentions) | no error |
| `Halts_V1_IgnoreHalt` | `NoDispatchUnderHalt` violated |
| `Halts_V2_EarlyContinuation` | `ContinuationWhenQuiet` violated |
| `Halts_V3_OnlyAtCompletion` | `HaltCompletes` violated (a halt with nothing in flight waits forever) |
| `Halts_V4_EarlyResume` | `PausedIsQuiet` violated (the pause's continuation reports paused on a running source) |
| `Halts_Probe*` (six) | each violated: the state is reachable |

## Results

| Config | Verdict | Distinct states | Depth |
|---|---|---|---|
| `Halts` | no error | 452 | 13 |
| `Halts_One` | no error | 252 | 12 |
| `Halts_Five` | no error | 636 | 15 |
| `Halts_Large` | no error | 1,540 | 18 |
| `Halts_V1_IgnoreHalt` | `NoDispatchUnderHalt` violated, as expected | 43 | 4 |
| `Halts_V2_EarlyContinuation` | `ContinuationWhenQuiet` violated, as expected | 40 | 4 |
| `Halts_V3_OnlyAtCompletion` | `HaltCompletes` violated, as expected | 492 | 15 |
| `Halts_V4_EarlyResume` | `PausedIsQuiet` violated, as expected | 162 | 6 |

**Probes** (`Halts_Probes.cfg.in`, each expected violated, so the state is
reached): a halt with a batch in flight, a pause completed, a resume
waiting for the pause, a pause resumed, a shutdown from a pause, every
worker exited. All violated, as expected.

**What it settles for the code (v0.2.23 e):**
- The continuation must be made runnable at the halt itself when nothing
  is in flight, not only at a completion (V3: otherwise a halt of an idle
  source never completes).
- A resume (and a shutdown) arriving while a pause is still completing
  waits for its continuation (V4: otherwise the late continuation reports
  paused on a running source).
- The halt flag is read by the Dispenser at every pull, not by the source
  (V1).
