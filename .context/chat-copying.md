# Copying from the chat

- Selection is Causality's (`vendors/causality/.context/text-selection.md`). `.zist-chat-log` is `user-select: text`; the empty state, flow marks, provider/state/usage, tool captions, and attachments are `none`. `.zist-md-link` opts in so link text is selected with its paragraph.
- `src/copy_button.c/h`: `zist_copy_button` draws the icon button; its handler calls `zist_copy_text`, which fills the clipboard and flashes the button with the `zist-copied` animation (no timer or state).
- Buttons: user message, agent reply (its text segments as the original Markdown), tool input and output (untruncated), and Markdown code blocks (`Zist_MarkdownCode` kept in the view like links; drawn only when `Zist_Markdown.window` is set, so also in the file preview).
- Right-clicking the transcript offers Copy and Select all.
- `follow_transcript` does not scroll while text is selected; `zist_chat_clear` drops the selection.
- Harness: feed `transcript_event`, then use `ca_window_input_button` + `ca_widget_input_pass` directly, because a tick clears injected clicks. Look labels up inside the log only; the graph inspector holds hidden copies. Replace `ca_clipboard_set_text` to leave the real clipboard alone.
