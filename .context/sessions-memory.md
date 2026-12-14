# Sessions, memory, context forwarding, pause/resume

- Context forwarding (`src/runner_prompt.c`, `runner_compose_prompt`): each agent node has a `Session` with one `SessionLane` per provider (`resume` CLI ID, `seen` messages told, `context_hash`, `memory_hash`). A prompt is built from, in order:
  - `<instructions>`/`<skills>`, only when their hash changed;
  - `<project_memory>` (facts plus the `<remember>` protocol), when `use_memory` is on and its hash changed;
  - `<conversation_history>` for messages from `lane.seen` up to the current one, when `share_history` is on. It shows the user message and each agent's final reply, plus decisions. It skips the node's own replies when the lane continues, and keeps the newest messages within 48 KiB;
  - `<resumed>`, when the previous attempt was interrupted;
  - the Prompt input.
  A fresh lane (no `resume`) gets everything again. `step->pending` is committed to the lane when the CLI accepts the turn.
- Memory (`src/memory.c`, `Zist_Memory`): per project, stored at `~/.zist/memory/<fnv64(root)>.json`. Limits are 200 entries and 1000 bytes each. Duplicates are found ignoring case. Agents add facts with `<remember>…</remember>`. The runner scans replies (`zist_memory_scan`), stores the facts, and emits `ZIST_RUN_MEMORY`. The editor opens the memory per project (`open_project`) and gives it to the runner and the Sessions page.
- Sessions (`src/sessions.c`, `Zist_Sessions`): two files per conversation under `~/.zist/sessions/`.
  - `<id>.json` is the summary (`{version:2,id,title,project,flow,created,updated,messages,status}`, at most 64 KiB). Only summaries are read when listing.
  - `<id>.conversation.json` is the conversation (at most 64 MiB). It is written first, then the summary. Both are deleted together.
  - The conversation is written by `zist_runner_save` and read by `zist_runner_load` in `src/runner_store.c`. It holds turns with their items, the agents' lanes, and a paused run with full step state. RUNNING steps are saved as BLOCKED+interrupted.
  - Save budget: the newest messages keep texts up to 64 KiB until 2 MiB is used; older ones keep 4 KiB excerpts marked `[…]`. Step values are never cut.
  - The store observes the runner. STARTED creates a session. CHECKPOINT saves 300 ms later; PAUSED and FINISHED save now. CLEARING flushes and detaches.
  - Loading emits CLEARING/CLEARED and then replays events with `replay=true`, so the chat rebuilds its transcript.
  - The editor calls `set_scope(root, flow)` after `zist_runner_set_flow`/`set_project`, `rename_flow` on RENAMED, `tick`, and `flush` on close. Destroy order: flush, then runner, then sessions.
- Run phases: IDLE / ACTIVE / HALTED. `zist_runner_stop` pauses: agents are interrupted and steps become BLOCKED "Stopped.". `zist_runner_resume(workflow)` refreshes the unfinished agent configs from the workflow by node key, so a provider switch applies. It retries BLOCKED/FAILED/upstream-failed steps and re-emits DECISION_REQUESTs. `zist_runner_discard` ends a paused run. `start` discards a paused run first.
- Usage limits: the Codex `codexErrorInfo` "usageLimitExceeded", a quota LIMIT_REACHED event, or a failure text matching `runner_usage_limited`. With the agent's `fallback` on and the other CLI installed, the step switches provider once, with a notice, and the new lane gets the full history. Otherwise it is BLOCKED and the run pauses. A successful reply of at most 600 bytes that is empty or reads as a limit notice, arriving after a quota "rejected" event, is treated as a limit too. A stale resume ID is retried once on a fresh session.
- Decision node: input Value; outputs Pass and Fail. Modes: contains, starts_with (any line, ignoring leading `*#>-` and backticks and blanks, because a reply includes narration before its verdict), equals, and ask. Matching ignores case by default. Ask makes the step WAITING and the chat shows a Pass/Fail card with a note. `zist_runner_decide` also works while paused, and the answer takes effect on resume. Downstream of the branch not taken is BYPASSED.
- Loop node: inputs Start and Feedback; output Text; `max_iterations` 1–20, default 3. A Feedback link may close a cycle (`zist_workflow_is_feedback`). When new feedback arrives and no body step is running or waiting, the body (everything downstream, not following feedback edges) is reset to PENDING. On pass ≥2 the Loop outputs `Revision round N of M. Feedback…` followed by the original Start input, so an agent on a fresh lane still has the task. History records only the feedback. When the passes run out, the run emits a notice and sets `loop_exhausted`.
- UI:
  - Chat (`chat.c`): run bar above the composer, with Resume or Retry, "Continue X on <other provider>" via the `switch_provider` callback, and Discard. It also shows PASS N badges, Paused items, decision cards, loop and memory lines, and a history button.
  - Sessions page (`session_page.c`, transient tab, ⌘3, View ▸ Sessions and memory): open, rename, and delete sessions; add, edit, forget, and clear facts.
  - Inspector: Decision mode, pattern, and case; Loop passes; agent switches for Earlier messages, Project memory, and Continue on the other provider.
- Tests: `tests/test_workflow_memory.c` covers cycles, round-trips, the preset loop, and memory persistence and scanning. `tests/test_runner_context.c` covers history forwarding, memory injection, save/load round-trips, and decision and usage rules. Neither starts a CLI.
- Not live-verified: real CLI usage-limit messages, and the fallback switch against live Claude/Codex accounts.
