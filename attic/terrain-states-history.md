# terrain-states: history

Cut from `design/terrain-states.md` when it was cut down to design intent
(v0.2.16 j, 2026-12-17): its old status note, how the code at v0.2.16 step a
differed from the model ("Today, and what changes"), the old naming notes,
what reveal's removal took away, and the sources' measured output at the end
of octree step 6e. Kept for the record; not authoritative.

**Status:** a working draft for v0.2.16, built: v0.2.16 b, the octree
overhaul (`proposals/octree-overhaul.md`: sub-cubes, the always-fine mark,
the seen signal, probes; marked "(octree)") and octants as nodes
(`attic/octree-unified-nodes.md`: octant nodes, the swap per octant, the
split rule, roots drawn whole, the rungs from one radius; marked "(unified
nodes)"). "Today, and what changes" compares the proposal with the code at
step a, and is history now. Design docs record intent, not implementation
(owner, 2026-12-09): before v0.2.16 closes (its step j), this file is cut
down to the design, and the implementation detail moves into the code's own
comments.

Built (steps 1 to 3); the plan's record is in
`attic/octree-overhaul-history.md` (step 6e), and what feeds the terrain is in
"What feeds the terrain" below.

Whether a node has been *seen* decides what is on the GPU, whatever its
content. Reveal was a second full request for a certain solid chunk, to
sample its noise again for a Brick; it is gone.

- **Gone:** `Terrain::reveal`, `makeRevealed`, `TerrainNode::revealed`,
  `PlannedAnswer::Solid` and `CellPass::Solid`, the reveal branches of
  `signal` and `sweep`, the reveal transition, and the old invariant 12
  (`testReveal`). A walk by `firstAlong` ends Blocked at a certain solid
  chunk (it hides what is behind it); `firstVisibleAlong` ends at any made
  node by its occupancy grid.
- **Changed:** `plannedAt` answers Drawn for a certain solid chunk. The
  node is `uniform()` and `certain()` as before, and drawn (the view's
  `cover3` treats it as covering its area at once, as before).

Four questions, answered by different things. What should exist (the plan),
what is missing that someone is looking at (presence), how detailed what is
drawn should be (detail) and what may be released (retention). Pixels answer
presence and detail, geometry and state the other two, and one sample often
answers both.

**What each source makes** (chunks, 20 s standing and a walk of 550 units, at
the end of octree step 6e): eager 27 to 36, Sample2D 5 to 46, Sample3D 13 to 51,
the sweep 60 to 85, swaps 0 to 5, probes 0 to 4 (66 in the underground
scenario, where the frontier probes replaced the gap picks' 56). The sample
requests cost 36 to 77 µs a frame at p50, the sweep's rays 25 to 36 µs, and
a cube request 31 to 48 ms.

**Removed:** face picks and the neighbour masks, the visibility bits'
readback, reveal (a second full request for a solid chunk) and the gap picks
(a sky pixel walked to the first unmade cell: idle once the world was staged,
and blind looking up from a cave).

## Naming

(Octree, owner 2026-12-12) The flag `seen` became `revealed` ("seen" is
the sampled-pixel signal); `revealed` has since gone with reveal (step 6e).

Two of today's names change (owner, 2026-12-09):
- "coarse leaf" and `atLeafRung()` become a **draw node** and
  `atDrawSize()`;
- `drawable()` ("at its draw size and not uniform") goes, since a uniform
  node can be drawn (a water box, a certain solid chunk). Where the meaning is
  "a draw node that may still need making", that is written out, or given
  a name for it once the states are settled.

## Today, and what changes

How the code at step a differs from the above:
- **"Made" bundled two things** (renamed in b2, behaviour unchanged):
  `made` became `classified` and `leafData` became `meshed`, `Certainty`
  became `Content`, `atLeafRung` became `atDrawSize`, `drawable()` was
  written out as `atDrawSize() && !uniform()`, `want` became `request`, and
  `unmake` became `discard`. A discard still throws away both the
  classification and the meshes, so a node that only needs meshing again
  (merged back to its draw size, case 8) is regenerated in full, until
  b4.
- **No back channel.** Nothing tells the Surveyor or `Terrain` what is
  installed or drawn: `Terrain::release` takes a "held" callback from the
  view, which always answers "not held". Holding needs those reports, and
  so does the per-node drawn flag.
- **The gaps** (fixed in b4). A split evicted a 3D draw node's meshes
  before its children were drawn (the upgrade gap); a downgrade released
  the finer nodes before the coarse one was made (the downgrade gap). Now
  the 3D holds as the 2D does: a split node keeps its meshes and is drawn,
  its descendants hidden, until its children cover its area, then its
  meshes go; a downgrade's replacement (a node at its rung's size whose
  children retire) is meshed while they are still drawn, and release frees
  them only once they aren't. Since a held node draws its area, no signal
  finds a gap there, so the build itself makes what completes a swap (the
  draw nodes under a held node, and a replacement): `Why::Swap`.
- **An upgrade made every child** (b4, fixed in b6). The draw nodes
  under a held node were all wanted, seen or not, and `makeToward` puts
  every wanted sibling into one Cartographer request: on the walk, stalls
  of 150 to 250 ms in Release (up to 370 in Debug). b6 makes the
  candidates only, one per request.
- **The view writes the tree.** `release`, called by the view each update,
  merges and unmakes retiring subtrees; `reveal` (gone since step 6e) set
  `seen` and unmade a node. Both were to become requests to their owners.
- **Outside meant four things** (fixed in b7). `leafAt` answered Outside
  for a point outside every root, a node with detail None, an unsplit
  node above its draw size with no uniform ancestor, and a child missing
  on the way down; and it took the deepest node holding the point, so
  inside a drawn downgrade's replacement it answered Outside (from a
  retiring child). It is replaced by `plannedAt` and `drawnAt` (above),
  and the gap walk by `firstAlong`; a child missing on the way down is a
  fatal check (it can't happen: a node's children tile it).
- **The draw pass walked both trees every frame** (`TerrainView::drawFlags`),
  building a set and a map as it went. Since b3 the state is kept: only
  the items in flight are checked for installs, the state is worked out
  again only after an event that changes it, only changes go to the
  renderer, and each node's installed and drawn go back to the tree
  (`Terrain::reportDraw`). The working-out is still a walk of both trees
  when it happens; making it local to what changed can follow if it
  shows.
- **The content is called a certainty** (`Certainty`), though a node's
  Air may be wrong below its level; only proven is certain.
