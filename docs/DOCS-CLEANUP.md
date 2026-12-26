# Next session · Documentation cleanup

Read [AGENTS.md](../AGENTS.md), [README](../README.md), [ROADMAP](../ROADMAP.md),
[AUDIT-v2](../AUDIT-v2.md) and the latest [verification notes](NOTES.md).
Inspect Git status and both diffs. Preserve existing work, including TODO.

- Review the current guides against the UI and CLI. Keep setup and everyday use easy to find.
- Keep active priorities in the roadmap. Remove already implemented. Separate dated evidence and archived handoffs from instructions.
- Once Phase 3 is closed, archive both audits under `docs/archive/`, preserving useful decisions, updating links and distinguishing historical source references from current behavior.
- Check the future-port notes against Phase 4. Keep the README limited to supported hardware.
- Verify relative links, heading anchors and examples. Keep local builds, hosted CI and actual T8 deployments distinct. Remove this task file when the cleanup is complete.
- Non historical docs (README, API, ARCHITECTURE, PROTOCOL, OTA, SETUP ...) should not mention dates and firmware version (unless really important for a particular case) - these are "actual" state docs.
- review PLAN.md. This is the original implementation plan, it is suposedly already complete - move to archive, yet extract if anything is useful and not mentioned in the other docs. Also rename it appropriately.
- I don't like NOTES.md name. The file was supposed to be durable architecture notes but ended up being dev log. Suggest me how to rename it (maybe HISTORY.md?). And if it is useful at all after active dev stage.

Documentation only. No device actions, staging or commits without explicit approval.
