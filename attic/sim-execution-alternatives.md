# The step/reconcile plan and the alternatives weighed for cross-chunk execution

Not plan of record. The first cross-chunk execution plan (2026-10-30) and
the approaches weighed for it, replaced on 2026-11-05 by
`sim/concurrency-model` (`design/concurrency.md`). Its three entries were
stubs in `design/sim-execution.md` until that file was split; nothing
current refers to their slugs. Kept for future mining: several rows of the
table (symmetric face fluxes, hierarchical colouring, faces-only forwarding
for distributed servers) may suit a subsystem or a later design. Status
columns are as recorded when the material was current.

## sim/execution-plan (superseded) — Two-phase step/reconcile exchange over per-pair outboxes

Every chunk stepped in parallel against neighbours' published halos,
writing cross-chunk effects into 26 per-neighbour outboxes (A/B slots by
step parity), then reconciled its incoming outboxes, scheduled by per-pair
dependency counts. Outboxes existed for single-writer memory and
determinism, and the phases for a global step barrier; the actor model has
neither need (single-consumer queues, no determinism in the soft layer, no
global phases).

## sim/execution-invariants (superseded) — Invariants of the two-phase plan

What survives, now stated elsewhere: a chunk is changed only by its own
turns (`sim/concurrency-model`); bounded reach, every effect within the 26
neighbours (`sim/speed-of-information`); conservation and exactly one
location per entity (`data/entity-ledger`, `sim/exact-core`). Neighbour
lag, per-step conservation in reconcile, A/B parity and "order
independence given the schedule" belonged to the removed plan.

## sim/cross-owner-commit (superseded) — Reserve-then-commit for multi-chunk actions

Claim, vote and commit rounds through outboxes, with reservations,
deadlines and pinning. Replaced by movers owned by the Vicinity, conserved
messages between chunks and their Vicinity, and assemblies committing in
the Vicinity's own turn (`sim/vicinity`). Its diegetic point survives in
use case U18 and `sim/motion-segments`: a committable action has a visible
wind-up (a piston's pressure phase) that hides its latency.

## Colouring and scheduling order (from `sim/queued-updates`, now `sim/order-independence`)

Under the step/reconcile plan, scheduling structure (colour order,
executor-grid position, thread count) was argued to have no visible effect,
because reads came from the last committed state and write conflicts were
merged or hash-arbitrated. Considered and rejected then: randomizing colour
order and grid offset per tick, which still leaks executor-grid seams and
makes results depend on scheduling.

## sim/execution-alternatives — Approaches weighed

| Approach | Pros | Cons | Status |
|---|---|---|---|
| **Two-phase buffered exchange, 26 directed-pair outboxes** | Every chunk parallel in every phase; owner-only mutation fits `core/opaque-chunk-queries`; no locks; idle costs nothing; chunks free to choose internal strategy | Cross-chunk effects need a protocol (deltas, bounces); one step of latency for face-crossing losers; effects with discovered write sets are awkward | Superseded 2026-11-05 (`sim/concurrency-model`) |
| **Three-phase (with outcome round)** | Sender learns its outcome the same step; no items in transit | One more phase per step | Superseded with it |
| **Pure gather with symmetric face fluxes** (each side computes the flux across a shared face from the same halo data, `f(a,b) = −f(b,a)` in integers, and applies only its own half) | No write buffers at all for radius-1 quantities; conservation by construction | Only works where the flux depends on the boundary layer alone; flux computed twice; discrete moves still need outboxes; deeper reads would break `core/opaque-chunk-queries`'s size rule | Usable inside a subsystem if convenient |
| **8-colour 2×2×2-chunk executors** (hierarchy level 1) | Plain sequential code may mutate neighbours live; write sets can be discovered while running; no latency | 8 phases per step, 1/8 of executors per phase, per-phase load imbalance; requires a mutating external chunk API (breaks I1) and quiescent chunks | Fallback, e.g. inside `sim/regions` |
| **27-colour single chunks** | Simple unit (one chunk) | 27 phases, 1/27 parallelism per phase | Rejected (strictly worse than 2×2×2 executors) |
| **Hierarchical colouring** (executors of side 2, 4, 8…; spill S/2) | Handles spill beyond one chunk; small effects never escalate for straddling a grid line | Parallelism falls 8× per level; cliff to global | Candidate mechanism for `sim/regions` |
| **Face-only "plus" colouring** (7 colours, `(x+2y+3z) mod 7`) | Fewest colours for single chunks | Only valid if writes never cross edges/corners: forces 6-connectivity on every rule | Rejected as general; only if a subsystem is 6-connected anyway |
| **Faces-only buffers with x→y→z forwarding** | Only 6 messages per chunk | 3 sequential sweeps per reconcile; pays only when messages are expensive (networks) | Rejected for shared memory; revisit for distributed servers |
| **Per-chunk locks in a global order** | Familiar; deadlock-free by ordering | Contention at seams; order and timing leak into results; locks in the hot path | Rejected |
| **Optimistic (speculate, validate, retry)** | Cheap when conflicts are rare | Retry cost is unbounded and timing-dependent; complex to make deterministic | Rejected as default; the Vicinity store may use it (STM) for cross-chunk transactions |
| **Atomic shared accumulators** | Trivial for quantities | Contention on hot targets; doesn't handle discrete conflicts | Rejected |
| **Dynamic regions (Folia-style)** | Coarse, proven for "mostly local, a few hotspots" | Merge/split policy, load balance | **Adopted in spirit 2026-11-05:** Vicinities as merge-and-split transaction domains (`sim/concurrency-model`) |
| **Single-threaded sim** | Simplest | Exactly what we're avoiding (parallel gen, serial sim) | Rejected |
| **Thread per subsystem** | Simple ownership | Doesn't scale with cores; subsystems couple anyway | Rejected (`sim/cpu-parallelism`) |
