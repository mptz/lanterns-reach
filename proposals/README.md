# proposals — designs being worked out

A proposal is a working document for a change too large or too open to plan
inside `versions.md`: the options, the decisions as they are made, the stages
and what each measured. It keeps the roadmap short: `versions.md` names the
step and points here.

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
- `octree-overhaul.md`: the octree's design as built, its decisions, open
  questions and plan (v0.2.16 e, f and g); to be installed in `design/`. Its
  history is `attic/octree-overhaul-history.md`, and octants as nodes
  `attic/octree-unified-nodes.md`.
- `global-noise-field.md`: the key regions' shape for one worldwide noise field
  (v0.2.16 d).
