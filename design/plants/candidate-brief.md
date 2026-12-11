# Plants catalogue, step 1: candidate lists (common brief)

Run from the repo root. You draft the candidate list for one region of the plant catalogue.
Read first:
- design/plants.md: the whole spec. Selection criteria, grouping, the big-family rule and
  budgets, groups, the tree-catalogue boundary, tiers and regions are binding.
- design/fungi/regions/cosmopolitan.yaml (skim the first 5 entries) and
  design/fungi/regions/notes-cosmopolitan.md: the equivalent step for fungi. Match their tone
  and depth: a candidate is a short stub, not a record.
- design/plants/review-notes.md: the designer's rulings (under Decided). Don't reopen them.
- design/plants/regions/*.yaml and notes-*.md already written (cosmopolitan is drafted first):
  don't duplicate their entries; add your region's lore in your notes for them instead.

## Budget
About 1,000 entries across all regions, so each list has a target. Aim near it; going over
means merging by look, not adding.

| region | target | | region | target |
|---|---|---|---|---|
| cosmopolitan | ~100 | | middle-east-central-asia | ~80 |
| europe-mediterranean | ~110 | | south-southeast-asia | ~110 |
| north-america | ~100 | | east-asia | ~90 |
| central-south-america | ~120 | | oceania | ~90 |
| sub-saharan-africa | ~100 | | prehistoric | ~12 |

Within a list keep roughly to the spec's group shares (about 30% shrub, 12% graminoid, 52%
forb, 4% fern, 1% moss) and the per-family budgets, scaled to the region's share. Cosmopolitan came
in short on shrubs (17%) and over on ferns (8) and mosses (3), so regional lists carry a little more
than 30% shrubs, and the ferns and mosses left are about 32 and 5 across all the regions.

## The boundary
Before adding any woody plant, bamboo, palm, banana, cactus, tree fern or large shrub, grep
design/trees/regions/*.yaml for it (by name and by scientific name). If the tree catalogue holds
it, leave it out; mention it in your notes only if it matters here. Ids must not collide with
tree or fungus ids (the checker enforces this).

## Candidate format
A YAML list in design/plants/regions/<region>.yaml, entries sorted by id, block style, these
keys in this order:

```yaml
- id: stinging-nettle             # kebab-case, stable
  names:                          # common names first, then regional and other-language names
  - stinging nettle
  - common nettle
  scientific: Urtica dioica
  rank: species                   # species | genus | group
  stands_for: []                  # members a group entry absorbs, with a word on each if useful
  distinct_from: []               # 'other-id: why they are separate entries'
  lookalikes: []                  # plant ids only; each must link back
  split_from: null                # an id, if split from another candidate during drafting
  tier: 1                         # 1 | 2 | 3; tier 3 needs two criteria or a lookalike pair
  status: extant                  # extant | extinct-in-wild | extinct
  inclusion:                      # well-known | folklore | cultural | striking | flowers | edible |
  - well-known                    # poisonous | psychoactive | medicinal | product | ecological |
  - edible                        # lookalike | prehistoric
  - product
  group: forb                     # shrub | graminoid | forb | fern | moss
  region: cosmopolitan
  why: One or two concrete sentences: what a player sees and why it earns its place (the
    stings, nettle soup, nettle cloth). Facts only; game ideas go nowhere in step 1.
```

Then put the header the checker prints at the top of the file:
`tools/plants_check.py --header design/plants/regions/<region>.yaml`.

## Notes file
Write design/plants/regions/notes-<region>.md, as fungi's notes-cosmopolitan.md:
- the count and tiers;
- **lookalike ids expected from other regions** (a pair whose other half belongs elsewhere:
  name the id you expect and the region);
- **left for the regions:** borderline plants you judged belong to a regional list, by region;
- **lore for other regions' entries**, with its source;
- **merges by look** you made in big families, and anything you cut to meet the budget;
- questions for the designer (spec gaps, judgement calls not taken).

## Research
Draft from what you know, then check the claims you are unsure of. Wikipedia (any language) is
good enough and the expected source. Fetch pages one at a time, not in bursts, and only where a
claim is doubtful; don't go hunting for authoritative sources. Leave out what you can't support.

## Check and output
Run `tools/plants_check.py` and fix every error. Warnings that a lookalike or distinct_from id
isn't a candidate yet are expected while other regions are undrafted; list those ids in the
notes. Touch no other files. Don't commit. Report back briefly: count and tiers, group shares,
how the big families came out against budget, and anything for the designer.
