# Plants catalogue, step 2: region review (common brief)

Run from the repo root. You review one region's candidate list, as fungi's step 2 did
(design/fungi/review/*.md are the model; skim one). Read first:
- design/plants.md: the spec, binding.
- design/plants/review-notes.md: the designer's rulings. Everything under "Decided" and
  "Rulings after step 1" is settled; don't reopen it.
- design/plants/candidate-brief.md: the candidate format and budgets.
- your list, design/plants/regions/<region>.yaml, and its notes-<region>.md;
- every other notes-*.md, for lore and claims about your entries (grep for your ids).

## What to check, entry by entry
- **Criteria and tier:** each entry meets its `inclusion` tags; tier 1 is iconic or strong on
  several criteria, tier 3 meets two criteria or is half of a lookalike pair.
- **Grouping by look:** near relatives that look and are used alike share an entry; lookalikes
  that differ in danger are separate; big families stay near their scaled budgets.
- **Group:** follows visible form (the rulings list the settled cases).
- **Boundary:** no plant the tree catalogue holds (grep design/trees/regions/*.yaml by name and
  scientific name); no collision with fungi.
- **Duplicates across lists:** grep every list by scientific name and by `stands_for` members.
- **Placement:** culture and lore first; the rulings settle the hard cases.
- **Claims:** the `why` should be concrete and true. Spot-check the ones that look doubtful or
  too neat on Wikipedia (any language), one page at a time; cut or soften what doesn't hold.
- **Lookalikes:** the pairs that matter to a forager are present and two-way; a dangerous
  confusion missing from the list is worth adding.
- **Gaps:** plants of real cultural weight missing from your region (national and state
  flowers, staple crops, sacred plants, notorious poisons, landscape-makers). The catalogue is at
  912 against a target of about 1,000, so you may add up to 8 entries; cut weak ones to make room
  if you need more.

## What you may change
Edit your own list only: fix fields, retier, regroup, merge or split within the list, cut, add.
Anything that touches another list (a duplicate, a move, a back-link, a merge across lists)
goes in section B for central resolution; don't edit other files. Keep `why` short. After
editing, replace your file's header with `tools/plants_check.py --header <file>`, and run
`tools/plants_check.py` to 0 errors (other reviewers are editing their lists at the same time;
if the checker trips on a half-written file, rerun).

## Output
Write design/plants/review/<region>.md:
- a line with the count at the start and the end, and the tiers;
- **A. Changes made**, grouped (retiers, merges, cuts, additions, corrections), each with its
  reason and source where you checked one;
- **B. Notes for other lists:** duplicates, moves, back-links, cross-list merges, with ids;
- **C. Lore for step 3:** facts found during review that belong in the full records, with their
  sources.

Touch only your list and your review file. Don't commit. Web traffic: Wikipedia only, one page
at a time, only where a claim is doubtful. Report back briefly: counts, the main changes, the
section B items, and anything for the designer.
