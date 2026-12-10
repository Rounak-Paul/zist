# Flows

- A flow is a folder `~/.zist/flows/<Name>/` holding `<Name>.zf` (workflow JSON), `instructions/*.md`, and `skills/*.md`. Flows are shared across projects; project folders no longer have a `.zist/` (removed on purpose, no migration).
- `src/flow.c` (`Zist_FlowStore`) owns the catalog: scan (folders whose `<n>/<n>.zf` exists, sorted, summary via `zist_workflow_describe`), active flow in `~/.zist/state.json` (`{"version":1,"activeFlow":...}`), creates `Default` when empty and re-ensures an active flow after removal.
- Operations: add (default Chat → agent, Claude if installed else Codex), rename (folder + .zf, case-only renames via inode compare, rollback on failure), duplicate (`<name> copy`, `copy N`, built in a `.copy-XXXXXX` temp dir then moved in), remove (moved to `~/.zist/trash/<Name> <YYYY-MM-DD HH.MM.SS>`), write (atomic; emits CHANGED only when the summary changes).
- Names: `zist_project_valid_name`, max `ZIST_FLOW_NAME_LIMIT` (64).
- Events (observer): WILL_CHANGE (editor saves first), CHANGED, RENAMED (name, previous), ACTIVATED. Observers must not mutate the store inside callbacks.
- Editor (`src/editor.c`) owns the store (HOME-based, `zist_flows_create(NULL)`); destroy order is navigation before store. The window title reads `project · flow`; the chat composer's flow chip and ⌘K open the Flows tab. `add_open_file` makes project-scoped nodes for project files and flow-scoped Document/Skill nodes for files in the flow folder.
