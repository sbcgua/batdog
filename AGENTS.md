# Repository guidance

- Keep machine-specific absolute paths and personal usernames out of tracked documentation. Use repository-relative paths or generic placeholders. Loopback endpoints such as `127.0.0.1:2222` are fine.

## Documentation maintenance

- Update the relevant guide in `docs/` when behavior, commands or workflows change. Keep `README.md` focused on everyday use and getting started. Include versions in current guides only when compatibility or tooling requires them.
- Explain design decisions in `docs/ARCHITECTURE.md`, release changes in `CHANGELOG.md` and open priorities in `ROADMAP.md`. Keep superseded plans and handoffs in `docs/archive/`.
- Record significant validation results, incidents and resource baselines in `docs/VERIFICATION.md`. Skip routine build logs. Distinguish local builds, simulations, hosted CI, user reports and confirmed hardware deployments. Keep private battery identifiers and raw captures out of Git.
- Before finishing, check changed examples against the UI or CLI and verify relative links and heading anchors.
