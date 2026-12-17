# Local agent discovery

- `src/agent_discovery.c` maps supported providers to CLI command names and protocol adapters. Register a driver in `providers` to add another CLI. Discovery checks absolute PATH entries and standard installation directories, then visits each installed provider once with its resolved path.
- POSIX checks executable regular files and follows symlinks. Windows uses Unicode paths and recognizes executable and batch shims. Discovery checks from the desktop process at startup and does not run either CLI or query account state.
- `src/agent_panel.c` builds the detected-agent cards with Causality. It renders an empty state when nothing is found and opens detected CLIs through the shared interface to show metadata and usage.
- The macOS Release build passed. A rendered frame showed Codex and Claude Code. POSIX fixtures covered empty results, duplicate and relative PATH entries, paths with spaces, symlinks, directories, and non-executable files. Windows and native Linux execution remain unverified.
- `zist_locate_agent(provider, &location)` resolves one provider's executable and driver for the runner. The caller frees `location.executable`.
- Cursor CLI is found as `cursor-agent`, then as `agent`, which counts only when it resolves to a path containing "cursor" because other tools use that name. `zist_fallback_provider` returns the first other installed provider in enum order; usage-limit fallback, the run bar button, and new flows use it.
