# Commits

- **Commit after every significant increment of work** (owner, 2026-12-20):
  a step that builds and passes its checks, a spec, a doc pass. Local
  commits are cheap to roll back, and this is a solo project (several
  hosts, no concurrent development), so don't hold work uncommitted
  waiting to be asked.
- **Pushing, tags and anything hard to reverse** (pushes, force pushes,
  deleting tags or branches) still need the owner's say-so.
- Keep host-specific files out of commits (`.git/info/exclude`), such as
  `.kiro/steering/gpu-runs.md` and local build links.
