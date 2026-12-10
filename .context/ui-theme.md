# UI theme

- `src/theme.c` owns the palette as `:root` variables (`--zist-*`) and maps Causality's built-in `--ca-*` variables to it, so the title bar, tooltips, node pins, and the folder picker follow the same palette. It also styles the shared controls: `.zist-button` (ghost by default, `.primary`, `.danger`, `.icon`), `.zist-input`, and `.zist-scroll`.
- `src/editor.c` parses a single stylesheet built from the theme, editor, navigation, file workspace, and Markdown CSS. Modules export their CSS strings and use `var(--zist-*)` for colors. `var()` works only as a complete value, so use `border-width` and `border-color` instead of the `border` shorthand.
- The layout separates areas by tone instead of borders. The title bar, rail, sidebar, and tab strip use `--zist-surface`. The active tab, graph, and file content use `--zist-bg`, so the active tab blends into its page. The splitter gutter matches the sidebar, and its handle appears only on hover.
- Causality restyles `:disabled` only when a node is rebuilt. Use `zist_button_set_enabled` for runtime changes. It switches both the disabled state and a `disabled` class. Buttons created as disabled must include that class in their initial style.
- Node shadows are disabled because Causality draws them as unblurred rectangles.
- `src/markdown_web/editor.css` uses the same palette as literal values. After editing it, run `node build.mjs` in `src/markdown_web` to regenerate `editor.html`.
- Shortcuts: `⌘B`/`Ctrl+B` toggles the sidebar from anywhere except focused web content. With the pointer over the graph, `F` fits the view and Delete or Backspace removes the selection. The footer hint changes with the graph state.
- Visual verification uses `ca_window_capture` in a harness that includes `editor.c` and `navigation.c`. The shell cannot use `screencapture` because macOS has not granted it screen recording permission.
