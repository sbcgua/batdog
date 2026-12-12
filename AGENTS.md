# Repository guidance

- Do not add machine-specific absolute local paths or personal usernames to Git-tracked documentation. Use repository-relative paths or generic placeholders instead. Loopback endpoints such as `127.0.0.1:2222` are fine.

## Documentation maintenance

- Update the relevant guide in `docs/` alongside changes to behavior, commands, or workflows. Keep `README.md` focused on what Batdog does and how to get started. Link to details instead of repeating them.
- Record release milestones in `CHANGELOG.md` and future priorities in `ROADMAP.md`. Keep historical plans, verification logs, and archived handoffs separate from current instructions.
- Distinguish builds and simulated tests from hardware checks, user reports, and confirmed deployments. Keep private battery identifiers and raw captures out of Git.
- Before finishing, check changed examples against the UI or CLI and verify relative links and heading anchors.
