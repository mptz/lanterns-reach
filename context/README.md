# context/ — condensed context for AI readers

Derived summaries of the repository, for agents and collaborators who need
orientation without reading the whole design. **Not authoritative:** on any
conflict, the source docs (`DESIGN.md`, `TENETS.md`, `GLOSSARY.md`,
`design/*.md`, `versions.md`, `releases.md`) win. Decisions are cited by
their `group/slug`; grep for the slug to find the full entry.

## Files

| File | Budget | For |
|---|---|---|
| `game-brief.md` | ~3k tokens | what the game is: fiction, pillars, the loop, ethics; engine essentials only |
| `game-overview.md` | ~25k tokens | every game-design area condensed, with slugs and status |
| `engine-brief.md` | ~3k tokens | what Beacon is: architecture, tenets, status; game context only where it drives requirements |
| `engine-overview.md` | ~25k tokens | every engine area condensed, invariants, the build and test workflow, a source map |

Each file stands alone: read the one that fits the task, not a chain. The
briefs suit pasting into a subagent's prompt; the overviews suit orientation
before design or engine work. Budgets are ceilings, measured at about 4
bytes a token.

## Freshness

Each file's header names the commit it was written from. The files are
refreshed by hand, typically when a release closes; `git log <commit>..
-- DESIGN.md design/ versions.md` shows what has changed since.
