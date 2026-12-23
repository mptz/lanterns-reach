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
- `surveyor-overhaul.md`: the trees private to the Surveyor, one front door
  for signals, planning and outputs, and the terrain's invariants held on
  every change (decided 2026-12-21; being built, ahead of v0.2.22 b).
- `adl-n-flicker.md`: terrain flickering on Intel ADL-N (Gen12, ANV) while
  standing still; what is ruled out, two barrier gaps found, and the hunt
  (opened 2026-12-21; being investigated).
