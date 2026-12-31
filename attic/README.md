# attic — history and retired content

Material kept for reference after it stopped being current: the v0.1
release specifications and build notes, v0.2 arc 1's specifications and
roadmap entries (`versions-v0.2-arc1.md`), its release notes, summaries
and the detailed notes for v0.2.0 to v0.2.7 (`releases-v0.2-arc1.md`),
arc 2's specifications and roadmap entries (`versions-v0.2-arc2.md`) and
its release notes for v0.2.10 to v0.2.19 (`releases-v0.2-arc2.md`),
arc 3's specifications and roadmap entries (`versions-v0.2-arc3.md`) and
its release notes for v0.2.20 to v0.2.26 (`releases-v0.2-arc3.md`),
arc 4's specifications and roadmap entries (`versions-v0.2-arc4.md`) and
its release notes for v0.2.31 to v0.2.36 (`releases-v0.2-arc4.md`),
v0.2.12's specification as it evolved and
its build log (`v0.2.12-history.md`), the v0.1 code review, retired
concurrency ideas worth revisiting (`concurrency-history.md`), the
step/reconcile plan with the approaches weighed for cross-chunk execution
(`sim-execution-alternatives.md`), the Brick research prototypes
(`prototypes/`: standalone, used for v0.2.2; its GoalSource is obsolete),
the 2026-11-16 design-doc consistency audit (`audit-2026-11-16.md`, its
line numbers against commit `c15ff0d`), and the tree catalogue's region
reviewers' notes, since applied (`trees-review-notes.md`), and the
octree overhaul's sub-cube study (`prototypes/subcube-study/`), and the
terrain-signals survey of what feeds the terrain, with its decisions and
measurements (`terrain-signals.md`; octree steps 6d and 6e), octants as nodes,
the octree's one containment model, stage by stage with its measurements
(`octree-unified-nodes.md`), the octree overhaul's cut-down design and plan
as it closed (`octree-overhaul.md`), and what `design/terrain-states.md` was
before its cut-down (`terrain-states-history.md`), and v0.2.18's two
proposals: the 64³ test scene and its captures (`test-scene.md`) and
lightweight statistics in place of histograms (`stats.md`), and the proposal for one
worldwide noise field, decided and built in v0.2.16 d (`global-noise-field.md`),
and v0.2.20's plan of arcs 3 and 4 against arc 2's terrain code
(`goals-for-worldgen.md`), and the Surveyor overhaul, stage by stage with
its measurements and decisions (`surveyor-overhaul.md`; its design is in
`design/surveyor.md`, "Terrain: the trees, the turn and the draw"), and
v0.2.42's surface fields and crust, the strategy, the options weighed
(the face rule, the bitmask sweep, the bounded field, the diffusion
kernel, the nearest surface point) and each stage's measurements
(`surface-fields.md`; its design is in `design/crust.md`).

**Not authoritative.** Current design decisions live in `DESIGN.md` and
`design/`; the roadmap in `versions.md`; current behaviour in the code and
`releases.md`. Agents don't read this directory unless a task points
here. Git keeps the full history of everything regardless; the attic keeps
retired material greppable and out of the main files.
