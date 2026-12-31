# Reference digests and captures

- **Lockstep digests and the terrain baselines are the agent's own
  check values**, not a decision for the owner. When a change is meant to
  move the world, update them without asking: say what moved, why it moved
  (which change, and that the trees' digest stayed put if it did), and
  that two runs repeat.
- **Ask only when a move is unexpected**: a digest moves that the change
  shouldn't have touched, or the new values don't repeat. That is a
  surprise to raise, with what was found.
- **Stored captures (`baseline/captures-N`) are reviewed by the owner** at
  an arc's close, or when a release changes what the test scene shows
  (by agreement), as `BUILD.md` and `versions.md` ("Closing a release")
  describe; a point release doesn't run the lavapipe headless check: give the before-and-after
  files to open and what to look for, and ask whether they look right.
  That is the one reference question to put to the owner, framed as a look
  at images, not as "accepting references".
