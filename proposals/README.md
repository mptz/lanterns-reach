# proposals — designs being worked out

A proposal is a working document for a design too large or too open to settle
in place: a deep dive on the approaches to something (often a planning
agent's, for the owner's review), or a change worked through in stages, with
the options, the decisions as they are made, and what each stage measured.
It also keeps the roadmap short: `versions.md` names the step and points
here.

**Lifecycle.**
- A proposal starts when a step needs more than a few paragraphs of design, or
  a deep dive before anything is built. It says its status at the top (for
  review, being built, decided) and which step it belongs to.
- Decisions are recorded in it as they are made, with what led to them.
- When it is settled, its design goes where it belongs (`design/`, or
  `DESIGN.md`), its open questions to the proposal or roadmap entry that will
  take them up, and the document itself to `attic/`, kept for the record. A
  pointer is left where it was referenced.
- This directory may hold none: the README keeps it in place.

**Not authoritative** once a decision has moved to `design/` or `versions.md`:
those win. Current behaviour is in the code and `releases.md`.

Today:
- `surface-fields.md`: soil layering by slope and elevation (stone on
  cliffs and peaks, the 2D matching the 3D), normals and a depth-along-
  the-normal field computed in worldgen over the 2D surface, and less 3D
  sampling from it (drafted 2026-12-29 for v0.2.42; being built; the
  crust's 3D information reopened 2026-12-30, its options side by side).
- `adl-n-flicker.md`: terrain flickering on Intel ADL-N (Gen12, ANV) while
  standing still; what is ruled out, a barrier gap found and fixed, and the hunt
  (opened 2026-12-21; being investigated).
- `world-compatibility.md`: checking a world at idle: one tree in depth
  (bounds across levels, content against the surface, too costly to run
  as we go; seams once nodes keep data) and two runs' trees compared (compatible: the same world
  at different detail; conflicting: equal detail, different data)
  (drafted 2026-12-21; placed as v0.2.23's first step).
