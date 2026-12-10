# Workflow editor

- `src/main.c` uses Causality's custom title bar with window controls and edge resizing. `src/theme.c` styles the 34px bar. See `ui-theme.md`. Causality reserves the space above the workspace and routes the Close control through Zist's unsaved-changes check. Maximize, Restore, and the dirty-file close guard passed native macOS checks.
- `src/workflow.c` owns the user-created nodes and links. Nodes have stable keys and positions. Each input accepts one source, outputs can fan out, and deleting a node removes its incident links. Drag a connected input to rewire it, or drop it on empty canvas to disconnect.
- `src/editor.c` mounts the rail, a native splitter (260px Inspector | workspace), and pinned Chat and Graph pages ahead of the file tabs. Chat is the default page. Cmd/Ctrl+1 and 2 switch pages, and Cmd/Ctrl+B toggles the Inspector. The editor owns the `Zist_Runner` and `Zist_Chat` and ticks both. It loads the workflow on open and when the project changes, and autosaves it (see `orchestration.md`).
- Graph page:
  - Toolbar: Chat (disabled once one exists), Agent, and Concat on the left; Fit and Delete on the right.
  - Selecting one node shows a properties row below the toolbar. All nodes get a Name field. Agents also get a Claude/Codex segment, a Model input (empty means the CLI default), and a Read/Ask/Edit segment. Document nodes get their path and Open.
  - The canvas is sized between the measured header and footer only while Graph is the active page; doing it while hidden let the canvas paint over Chat. The tick re-checks the size, which is applied only when it changes.
  - Node borders and wires reflect step state: running pulses, done is green, failed is red. Agent badges show CLAUDE or CODEX; document badges show DOC or SKILL.
  - New nodes go to the first free visible grid slot, or to the right of the rightmost node.
- Causality supplies node drag, pin drag, multi-selection, pan, zoom, and fit. The app mirrors drag positions into the model and saves them.
- macOS harness (`ui-shot.c` pattern: include editor.c/navigation.c/chat.c, fixture project, mock run events) verified the Chat transcript, Graph properties row, page shortcuts, and workflow save/reload. Earlier native-widget checks covered divider hit testing, resize layout, Inspector width restoration after collapse, node creation and drag, pin wiring and rewiring, pan, zoom, fit, preview, and deleting a linked node. Windows and Linux UI runs are pending.
- Title bar: `install_menus` puts Project (Open folder, Show files, Refresh), Flow (Switch ⌘K, New, Rename, Duplicate, Move to trash, Library, New instruction, New skill), and View (Chat ⌘1, Graph ⌘2, Toggle sidebar ⌘B, Fit graph) menus in Causality's title bar; `update_title` sets `project · flow`. Causality's `ca_modal` blocks clicks on its own content, so Zist uses no modals; title bar and context menus draw over web views.
- Flow storage and switching: see `flows.md`.
