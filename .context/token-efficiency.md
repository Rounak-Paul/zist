# Token efficiency (2026-12-19)

- Measured on session `s6b2037d9` (5 messages, Implementation flow): 67.9M input tokens, about 97% cache reads. Zist's counts match the CLIs' own logs (Codex about 4% high). Causes:
  - Every message ran the whole graph, even questions. "merge to main now" cost 6.6M and "is the bug fixed?" cost 4.9M.
  - Resumed sessions grew without bound. Per-request context went from 20K to over 250K, and Claude's 1M default window never compacted.
  - About 10M (15%) went on revision rounds after an approval the gate missed; fixed in `809d4b2` and `b12f4e3`.
  - No model was set on any node, so the CLI defaults ran (Opus 5.5; gpt-6.2-sol at medium effort).
- Responses:
  - Compaction: see the context limit in `cli-agent-interface.md`, `settings.md` and `orchestration.md`.
  - Routing: the Merge node (`sessions-memory.md`), plus a routed Implementation flow (`flows.md`). The engine already bypasses branches a Decision does not take; flows must route at their entry for messages to skip stages.
- Not done: no fresh session per message, since compaction bounds context while keeping continuity. No automatic stop for a loop that makes no progress; the gate fixes removed the observed cause.
- Tests: `test_merge_route` (BUILD/GIT/ANSWER through two Decisions, Merge vs Concat) and `test_claude_compaction` in `tests/test_runner_context.c`.
