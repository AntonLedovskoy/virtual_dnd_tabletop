# Agent instructions

## Read first

- [README](README.md) covers usage. Keep flags, keys and chat commands current.
- [Architecture](ARCHITECTURE.md) maps modules, formats and runtime flows.
- [Decisions](DECISIONS.md) records constraints and deliberate simplifications.
- [Roadmap](ROADMAP.md) tracks milestones and dependencies.
- [Tasks](TASKS.md) tracks open work and acceptance checks.
- Archive completed stages in the [wiki](.opencode/wiki/index.md).
- Follow D&D 2024. Consult the [cheat sheet](docs/rules/cheatsheet-ru.md).
- Resolve conflicts using [SRD 5.2.1](docs/rules/SRD_CC_v5.2.1.pdf).
- Record intentional 2014 exceptions in DECISIONS.md.

## Edit

- Use Russian for comments, docs, UI and commit messages.
- Use English for identifiers and technical terms.
- Keep AGENTS.md English-only, terse and instruction-only.
- Follow .clang-format and .clang-tidy. Use `auto Fn() -> T`.
- Use CamelCase for types/functions and kCamelCase for constants.
- Use lower_case for variables and a trailing underscore for private members.
- Include headers relative to src/. Keep dnd_core free of SDL and sockets.
- Keep SDL in app/render and the entry point. Keep drawing in render.
- Validate commands and visibility in GameServer.
- Reuse shared layout, input and rendering helpers.
- Use TextRenderer. Never render TTF surfaces per frame.
- Put UI strings in src/app/strings.h. Edit UTF-8 via core/utf8.h.
- Update the relevant docs when behavior or decisions change.

## Verify

- On Windows run `.\build.bat -t -j 8` from the project root.
- Never invoke tools/build.sh directly from PowerShell.
- Fix new warnings and all clang-tidy findings.
- Run `ctest --test-dir .build/debug --output-on-failure`.
- Add TestX with Expect and call it from main in the relevant test suite.
- Pump host and clients in each network test wait loop.
- Verify UI changes live with host and client.
- Capture client-area screenshots of each changed visual behavior.

## Compatibility and releases

- Update codecs and round-trip tests for serialized changes.
- Bump affected snapshot, campaign, overlay and protocol versions.
- Extend SnapshotFormat and version mappings. Test previous releases.
- Preserve the Hello version prefix and backward-readable rejection.
- Coordinate protocol bumps with a same-day release.
- Keep packaged assets and manifest entries in sync.
- Only publish annotated vX.Y.Z releases from a clean master.
- Never publish --allow-dev builds.

## Before finishing each task

- Review and verify your changes.
- Update the relevant project documentation.
- Record important technical decisions in DECISIONS.md.
- Update task status in TASKS.md.
- Leave enough context in the project docs to resume in a new chat.
- Include any remaining work, blockers and next steps.
