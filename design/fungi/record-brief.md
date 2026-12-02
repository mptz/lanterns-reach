# Fungi catalogue, step 3: full records (common brief)

Run from the repo root. design/fungi/catalog/europe-mediterranean-1.yaml is the pilot batch the
designer approved: match its records' depth and style. Read first:
- design/fungi.md: the whole spec. The **Record schema** is binding: the same fields in the same
  order, block-style YAML, SI units except cap/height in cm, and `null` for anything unknown,
  never a guess. Game-fit notes are proposals and are never research claims.
- design/trees/catalog/europe-mediterranean-1.yaml (skim 2–3 records): the tree equivalent. Match
  its tone: concise, concrete, sourced.
- design/fungi/review-notes.md: open items. Any that concern your ids are things to check or
  resolve while writing.

## Your batch
You get a list of candidate ids. Each candidate is in design/fungi/regions/<region>.yaml (fields
id … why). For each id, also gather:
- **Lore for step 3:** section C of every file in design/fungi/review/*.md that mentions the id
  (grep for it), plus the drafters' notes in design/fungi/regions/notes-*.md. These are leads to
  verify, not facts. Use what you can source.
- **Merged entries:** design/fungi/regions/merges.md, for anything merged into your ids (their
  names, ranges and lore belong in the record).

## Writing a record
- **Carry over** `id`, `names`, `scientific`, `rank`, `stands_for`, `distinct_from`, `tier`, `status`,
  `inclusion` and `kind` from the candidate. Correct them only with a source, and list every
  correction in your report. Drop `split_from`, `region` and `why`; the `why` content goes into
  the record's fields (lore, form, edibility, …).
- **lookalikes** become `{id, danger, tell}`: `danger` (none | mild | serious | deadly) is the
  harm of the confusion, i.e. of eating the worse of the two, so it is the same on both sides of
  a pair (chanterelle and deadly webcap: deadly in both records); `tell` is the visible, smell or
  habitat difference a forager would use. Keep every candidate lookalike. If the other side's
  record already exists in design/fungi/catalog/, use its danger and keep the tells consistent.
- **habitat.hosts** are tree ids from design/trees/regions/*.yaml wherever a host is a tree
  (grep the tree lists; e.g. `english-oak`, `european-beech`, `scots-pine`). When the source
  gives only a genus ("oaks"), list the catalogue's tree ids for that genus within the fungus's
  range and keep the source's wording in `substrate`. A non-tree host (grasses, insects, a crop)
  goes in as a short plain string. **climate** bands: temperature
  cold | cool-temperate | warm-temperate | subtropical | tropical, moisture arid | semi-arid |
  seasonally-dry | subhumid | humid | wet; ordered, listing every band the range spans.
  **strata** as in the spec. **period** for fossils: {name, age_ma: [low, high]},
  e.g. {name: Devonian, age_ma: [359, 419]}; optional on a living genus tagged `prehistoric`.
- **season.fruiting** months 1–12 (hemisphere in `note`), or `[]` when unknown or not
  applicable, with the reason in `note`; `persistent: true` for brackets, lichens and moulds
  visible all year.
- **form** fields describe what a player sees. `cap_cm` is the main body's size (cap, ball,
  bracket or truffle): [low, high], or one number meaning "up to"; for moulds, pathogens and yeasts use `habit`,
  `colour` and `notable` for what shows (a coating, a canker, a fizz) and `null` for cap fields.
- **edibility.rating:** choice | edible | edible-with-care | inedible | poisonous | deadly |
  psychoactive | unknown. `edible-with-care` means safe only with the right preparation or
  dose, or known to upset some people. For poisonous, deadly and psychoactive, `effects` gives symptoms, onset
  and outcome; `toxins` names the compounds. Pathogens and lichens get the honest rating too
  (usually inedible or unknown).
- **products** and **lore:** lists of short, concrete, sourced items. Products feed crafting, so
  record every product.
- **game_fit:** 1–3 proposals with reasons drawn from the record (fields such as `liminality`,
  `weirdness`, `savagery`, `alignment`; dimensions terra | aether | enigma; crafting or
  progression hooks). Keep it brief. Each hook is ONE list item, a complete phrase; if it
  contains commas, write it as a quoted string so it isn't split.
- **sources:** bare URLs, at least one per record, covering the claims made. Wikipedia (any
  language) is good enough, and is the expected main source. Use a toxicity reference or paper
  only if one is readily at hand; don't go hunting for authoritative sources, to keep web
  traffic and tokens down. Fetch pages one at a time, not in bursts.
- **Honesty:** leave out what you can't support, and set a field to `null` rather than inventing
  it. If a candidate's key claim turns out false, say so in your report.

## Check and output
Write design/fungi/catalog/<batch>.yaml (a YAML list, records in candidate-list order, no header
comment). Then run `tools/fungi_check.py design/fungi/catalog/<batch>.yaml` from the repo root
and fix every error. Warnings are acceptable if each one makes sense: a host that is not a tree
(a grass, an insect), or a lookalike whose record isn't written yet.

Touch no other files. Don't commit. Report back briefly: records written, the corrections made
to candidate fields, claims you dropped or couldn't source, checker result, and anything for the
designer (spec gaps, surprises).
