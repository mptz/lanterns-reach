# Lightweight statistics in place of histograms (proposal)

Status: **decided** (owner, 2026-12-19); τ and the refresh to be
judged by eye (section 6). Step: v0.2.18 b (`versions.md`). The owner
asked for it on 2026-12-19, before the terrain tab (c) adds metrics.
Once decided, the design goes to `design/engine.md` (`engine/telemetry`,
whose histogram bullets it replaces), and this file to `attic/`.

## 1. The requirement

When the registry was specified (v0.2.7), the owner asked for a
lightweight mechanism giving basic statistics without storing samples to
compute percentiles: threshold counters, Welford's, EWMA, t-digest and
the like (owner, restated 2026-12-19). What was built is HdrHistogram's
scheme: log-linear buckets, every power of two split into 16 or 32. Its
memory is fixed per metric, but large, and every metric pays it whether
anyone reads its percentiles or not. That doesn't meet the requirement.

## 2. What it costs today

Measured at the end of `scenarios/terrain/baseline/ocean-horizon.json`
(Release, 1,200 frames, the engine's log line and its dump):

- **99 metrics, 32 of them histograms, 10,292 buckets** in all.
- **1,217 KiB** for the registry, nearly all of it histograms: about
  120 bytes per bucket. Each histogram keeps 6 windows of 8-byte counts
  (this frame, the current second, the last second, a 5-second block,
  the minute, the run), a ring of 12 blocks of 4-byte counts for the
  minute, and per attached thread its 8-byte atomic counts and the
  merger's 8-byte copy. A microsecond timing (to 2²⁴ µs at 16
  sub-buckets) is 337 buckets, about **40 KB**.
- **44.3 µs a frame** merging (`telemetry.merge_us`), on the frame thread.
- **The dump:** 42 KB, mostly bucket counts.

The 32 histograms: frame time (`engine.frame_us`); 14 GPU pass times
(`render.gpu.*_us`); the mesh path (`mesh.rebuild_us`,
`mesh.upload.latency_frames`, `latency_fit_frames`, `bytes`, `waiting`,
`mesh.staging.in_use_blocks`, `render.wait_us`, `render.install_us`);
the terrain (`terrain.sample_requests_us`, `sweep_us`, `plan_us`,
`request_to_made_us`, `frontier_scan_us`, `render.seen.new`); the
Cartographer (`worldgen.request.column_us`, `cube_us`);
`telemetry.merge_us`. Registered but not in that run: the soak's 4
(`soak.stage_us`, `pool.contiguity_worst_permille`,
`pool.occupancy_permille`, `pool.buffers_sampled`) and the 10 fragment
counts (`render.fragments.*`, per 1000 pixels).

## 3. What reads them

| Reader | What it uses |
|---|---|
| F1's tables (`metricTable`) | this frame's value; p50, p90, p99 of the last second |
| F1's header | fps from the last second's mean frame time; the "1% low", from its p99 |
| `--gpu-report` | the run's mean per GPU pass and per fragment group |
| The soak's report and criteria (`soak.cpp`, `telemetry_dump.py --soak`) | frame time p50, p99, max; upload latency mean and max; `latency_fit_frames` max ≤ 1 (the criterion); bytes mean and max; wait and install max; contiguity min, occupancy and buffers max |
| `telemetry_dump.py --verify` (`headless_check.sh`) | percentiles recomputed from the dumped buckets, compared with the engine's |
| The log line at exit | `telemetry.merge_us`'s run mean |
| `releases.md` measurements, by hand | frame time p50, p99 and max; request to made p50 and p99; plan time ranges |

Nothing reads the **minute window**: the registry keeps it (the last
60 seconds, summed from a ring of 12 five-second blocks; owner,
2026-11-29), but F1 shows this frame and the last second, and every
report reads the run.

Beyond F1's p50/p90/p99 columns, the code reads only **count, mean,
min and max**. The only percentiles anything checks are the soak's frame
time, logged but not part of the pass criterion, and `--verify`, which
checks the histograms against themselves. Percentiles are used in
`releases.md` measurements, mainly frame time and request to made.

## 4. The building blocks

| Statistic | Holds | Cost | Merges | Exact |
|---|---|---|---|---|
| **Summary:** count, sum, min, max | 4 words | an add, two compares | by adding, min and max | yes |
| **Variance** (σ) | Σx², or Welford's M₂ | one more word | Σx² adds; M₂ by Chan's formula | with integer inputs and a 128-bit Σx², yes |
| **Threshold counters:** how many values exceed each of a few fixed limits | a word per limit | a compare per limit | by adding | yes |
| **EWMA** (exponentially weighted mean; and of x², for a σ) | 2 words | a multiply-add | no (a single writer's) | an estimate by design |
| **P²** (one quantile from 5 markers) | about 80 bytes per quantile | a few compares | no | approximate |
| **t-digest** (all quantiles, from centroids) | at compression 100, up to about 200 centroids, 3 KB, fixed capacity | a buffered insert, a sort when full | approximately; order-dependent | approximate, best at the tails |
| **Coarse log buckets** (powers of two only) | 25 words for 1 µs to 17 s | a count-leading-zeros | by adding | to within a factor of 2 |

Some notes on these:

- **Variance:** the inputs are already integers (microseconds, counts).
  So Σx² in 128 bits is exact and merges by adding, and is simpler than
  Welford's update. Welford's form matters for floating-point inputs,
  which the registry doesn't take. Per thread, a 64-bit Σx² holds a
  frame's values (2⁶⁴ / (2²⁴)² is 65,536 values at the range's top). The
  merger folds it into 128 bits every frame.
- **Sliding windows of percentiles are inherently costly:** a sketch per
  window, and a ring of them for the minute, is where today's memory
  goes. Summaries and threshold counts window for almost nothing (a few
  words a block).
- **The "1% low" at 60 fps** is the worst frame of about 60 in a second,
  which is the last second's **max**, exactly and for free.
- **Budget questions** ("how often over 16.7 ms?", "any upload later
  than 1 frame?") are threshold counts, exact, and say more directly what
  p99 approximates.

## 5. Decided (owner, 2026-12-19)

- **One statistics metric, in place of histograms:** per window, count,
  sum, min, max and Σx², so mean and σ. Integer inputs, as now. About
  56 bytes a window.
- **Windows:** this frame, the last second (filled during the current
  one), and the run. The minute window, its 5-second blocks and their
  ring go: nothing reads them (section 3). So about **250 bytes a
  metric** with its EWMA, plus about 40 bytes per attached thread. For
  today's 32, about 12 KB in place of 1,217 KiB, and adding a few more
  costs nothing worth weighing.
- **Threshold counters, opt-in per metric:** up to 4 limits given at
  registration, each counting the values over it in every window. At
  first: frame time over 16.7 and 33.3 ms, and upload latency
  (`mesh.upload.latency_fit_frames`) over 1 frame, the soak's criterion.
- **No percentiles** (owner: try going without). Nothing computes or
  dumps them. If one is missed, it comes back for that metric alone,
  on the run window.
- **F1's "now" is an EWMA, shown at 6 Hz** (section 6). The merger
  updates it every frame from that frame's summary, so it costs the
  threads nothing; F1 shows it refreshed 6 times a second (owner,
  2026-12-19: a value redrawn every frame isn't readable). It is for
  reading live, not dumped.
- **F1's columns:** now (the EWMA), mean, σ and max of the last second,
  and the threshold counts where a metric has them. The header's fps
  stays (from the mean). The "1% low" becomes the worst frame of the last
  second (from the max), and frames over 16.7 ms in it.
- **The dump:** each metric's run summary and threshold counts.
  `--verify` becomes a check of consistency (min ≤ mean ≤ max, σ ≥ 0,
  threshold counts ≤ count), the dump against the engine's own report.
- **The soak:** its pass criterion (`latency_fit_frames` max ≤ 1, no
  allocations) is a max and a count, unchanged. Its report gives frame
  time mean, σ, max and the counts over 16.7 and 33.3 ms in place of
  p50 and p99.
- **`releases.md`:** measurements from here on are in these terms.
  Earlier releases' p50 and p99 stay as recorded and aren't compared
  with the new figures.

### What changes in the code
`src/telemetry.h` and `.cpp` (the histogram kind, windows and merge
replaced); every `reg.histogram(...)` registration (the range and
sub-bucket arguments go, limits are added where wanted); `metricTable`
and the F1 header; `soak.cpp`'s report; `--gpu-report` (means only, no
change in what it shows); `tools/telemetry_dump.py`;
`tests/tests_telemetry.cpp` (the percentile tests become summary, σ and
threshold tests, plus merge exactness across threads);
`design/engine.md`'s `engine/telemetry`, whose histogram bullets and
"Rejected as the default" list go with it.

## 6. The EWMA's decay

**By time, not by frames,** so it behaves the same at 30 and 144 fps.
Each frame the merger folds in that frame's mean with weight
α = 1 − e^(−Δt/τ), Δt the time since the last update and τ the time
constant. Seeded with the first value.

**Frames with no values** (a request timing with no request that frame):
the EWMA is left alone, and the next value's Δt counts from the last one.
After a long gap α is near 1, so "now" jumps to the new value. That
reads right for something that happens now and then: "now" is the latest
behaviour, not a value decayed toward zero.

**τ, the choice.** A step change reaches 63% of its new value after τ,
and 95% after 3τ. For noise independent from frame to frame, the EWMA's
spread is that of a mean of about 2τ × fps frames.

| τ | at 60 fps, like a mean of | 95% of a step after | for F1 |
|---|---|---|---|
| 0.1 s | 12 frames | 0.3 s | still visibly jumpy |
| 0.25 s | 30 frames | 0.75 s | steady to read, follows a change within a second |
| 0.5 s | 60 frames | 1.5 s | about the last second's mean, which F1 already shows |
| 1 s | 120 frames | 3 s | slower than the mean beside it |

**Proposed:** τ = 0.25 s for every metric.

**The display's refresh** (owner, 2026-12-19): the EWMA updates every
frame, but F1's "now" text changes only 6 times a second, to start;
the last-second columns keep stepping once a second. With τ a little
longer than the refresh interval (0.17 s), each value shown has settled
from the one before rather than caught a single frame.

**Both on F3's tuning screen at first:** τ (0.05 to 2 s) and the
refresh (1 to 30 Hz), judged by eye on the HD 620 with F1 open. Then
both are fixed as constants and the sliders go. One τ for all, unless a
metric reads badly with it.

**Gauges and counters keep what F1 shows today:** a gauge's last value
(its states, such as nodes held, are better read exact) and a counter's
total.
