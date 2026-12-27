# Eventcount model: results

`Eventcount.tla` checks the Dispenser's waking as `design/dispenser.md`
specifies it ("Waking: an eventcount, wake exactly one, chain wake") and
v0.2.30's review left it for v0.2.31: an epoch E with C++20
`atomic::wait` and `notify_one`, wake-one, chain wake, and exit at
`destroy()`, with no hand-rolled sleeper count.

Checked 2026-12-27 with OpenJDK 25 and `tla2tools.jar` 1.8 (TLC
2026.12.24): every configuration as expected. TLC writes a trace per
counterexample (`*_TTrace_*`); they are ignored, not kept.

## What is modelled

- **Workers** (`Read`, `Scan`, `Chain`, `Finish`, `Check`): a worker reads
  E, scans for ready work and takes one item if any (then, with chain wake,
  wakes one more worker if work is still ready, and runs the item); with
  none it waits while E is what it read. `atomic::wait` checks the value
  before blocking and after each wake and returns only once E has changed,
  so a woken worker either starts its round over or blocks again.
  Spurious wakes are allowed (`Spurious`, no fairness).
- **Sources** (`Advertise`, `Bump`, `Notify`): ready work appears, E is
  bumped, then one blocked worker (if any) is woken. One advertisement may
  bring up to `MaxBatch` items with one notify (advertising is
  level-triggered), which is what chain wake is for.
- **`destroy()`** (`Destroy`): once every item is made, the exit flag is
  set, E bumped and every sleeper woken; a scanning worker exits.
- Ready work is a count across all sources; which source a worker takes
  from doesn't matter to waking.

## Properties

- `NoLostWakeup` (invariant): never is work ready, or an exit pending, with
  every worker asleep or exited, one asleep, and no wake on its way.
- `NoIdleWhileWork` (invariant): never does work wait while a worker
  sleeps and every awake worker is busy running an item (none will scan or
  wake another). This is wake-one with chain wake doing its job.
- `Drained` (liveness): ready work is taken, unless the process exits.
- `AllExit` (liveness): after `destroy()`, every worker exits.

## Configurations

| Configuration | Workers, items, batch | Checks | Expected | Result | States (distinct) | Time |
|---|---|---|---|---|---|---|
| `Eventcount` | 3, 4, 3 | all four | hold | no error | 558,093 | 65 s |
| `Eventcount_LargeSafety` | 4, 6, 4 | both invariants | hold | no error | 96,468,073 | 13.5 min |
| `Eventcount_V_NoEpochCheck` | 3, 4, 3 | `NoLostWakeup` | violated | violated | 17,127 | 1 s |
| `Eventcount_V_ScanBeforeRead` | 3, 4, 3 | `NoLostWakeup` | violated | violated | 13,039 | 1 s |
| `Eventcount_V_BumpFirst` | 3, 4, 3 | `NoLostWakeup` | violated | violated | 31,634 | 2 s |
| `Eventcount_V_NoChainWake` | 3, 4, 3 | both invariants | `NoIdleWhileWork` violated | violated | 73,145 | 2 s |
| `Eventcount_NoChainWakeSafe` | 3, 4, 3 | `NoLostWakeup`, liveness | hold | no error | 563,070 | 59 s |

## What the variants show

- **`NoEpochCheck`** (a plain wait, not comparing E): a source's work and
  notify can land between a worker's scan and its wait; with no one yet
  asleep the notify wakes nobody, and the worker then sleeps on work.
- **`ScanBeforeRead`** (scan, then read E): a change between the scan and
  the read is taken as already seen, so the worker sleeps on work it
  missed. Reading E before the scan is what makes the wait safe.
- **`BumpFirst`** (bump and notify before the work appears): a worker can
  read the new E, scan before the work appears, and sleep; nothing wakes
  it after. A source must advertise, then bump.
- **`NoChainWake`**: one notify for several items wakes one worker, which
  takes one and runs it while the others sleep with work waiting. Nothing
  is lost (`Eventcount_NoChainWakeSafe` holds): the busy worker comes back
  and takes the rest, more slowly. Chain wake is throughput, not
  correctness.

## For v0.2.31's code

Read E before scanning; compare it in the wait (`atomic::wait(seen)`);
advertise, then bump, then `notify_one`; a worker that takes work and
still sees work ready calls `notify_one` once more; `destroy()` sets its
flag, bumps E and calls `notify_all`.

## Running

```sh
TLA2TOOLS=/path/to/tla2tools.jar model/run_eventcount.sh            # every configuration
TLA2TOOLS=/path/to/tla2tools.jar model/run_eventcount.sh Eventcount # one
```

Liveness is checked at the base size only. At 4 workers and 6 items the
state graph is about 96 million distinct states: the invariants take
13.5 minutes, and liveness over it was stopped past 5.8 million states
still growing. The bugs this protocol can have (a missed epoch change, a
notify before the work appears, one wake for many items) show at the base
size, where each variant fails within seconds, and nothing in the model is
bounded in a way that a larger size would reach. `Eventcount_LargeSafety`
writes gigabytes of state: point `OUT` at a disk, not a small tmpfs
(`OUT=$HOME/tmp/eventcount-tlc`), and give it `TLC_HEAP=4g`.
