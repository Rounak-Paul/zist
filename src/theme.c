#include "theme.h"

#include <stdio.h>

/*
 * Retro desktop palette: peach chrome around cream work surfaces, lavender title strips, dark ink outlines, and
 * hard offset shadows. --zist-accent, --zist-warn, and --zist-danger are dark enough to read as text on cream;
 * their -soft variants are the matching pastel fills.
 */
const char zist_theme_css[] =
    ":root {"
        " --zist-bg: #fffaf0; --zist-surface: #f8d5b8; --zist-raised: #fff1de; --zist-line: #bf9d86;"
        " --zist-hover: #fde3cb; --zist-selected: #cfe1f7; --zist-edge: #5a4b57;"
        " --zist-text: #2b2433; --zist-dim: #4a3f4c; --zist-muted: #6e6170; --zist-faint: #9b8d94;"
        " --zist-accent: #2f7356; --zist-accent-soft: #d5ecd9; --zist-accent-hover: #bfe1c7;"
        " --zist-warn: #8a5d00; --zist-warn-soft: #fbe8b8; --zist-warn-edge: #d9a93f;"
        " --zist-danger: #b03a48; --zist-danger-soft: #f8d6d9;"
        " --zist-claude: #a24f22; --zist-claude-soft: #f9dcc8; --zist-codex: #2d5f91; --zist-codex-soft: #d6e5f5;"
        " --zist-ink: #2b2433; --zist-desk: #f3b98f; --zist-field: #ffffff;"
        " --zist-title: #d9ccf5; --zist-title-hover: #ebe3fb; --zist-select-ink: #1f4a7a;"
        " --zist-bevel-hi: #ffffff; --zist-bevel-lo: #c9a58b; --zist-pressed: #f1d9c2;"
        " --zist-butter: #f9e7a6; --zist-rose: #f6cdd6; --zist-sky: #cfe1f7; --zist-mint: #d5ecd9;"
        " --ca-bg-void: #fffaf0; --ca-bg-base: #fffaf0; --ca-bg-elevated: #fff1de; --ca-bg-surface: #fde3cb;"
        " --ca-bg-overlay: #cfe1f7; --ca-separator: #bf9d86; --ca-text-bright: #2b2433; --ca-text-medium: #4a3f4c;"
        " --ca-text-muted: #6e6170; --ca-text-dim: #9b8d94; --ca-accent: #2f7356; --ca-on-accent: #fffaf0;"
        " --ca-success: #2f7356; --ca-warning: #8a5d00; --ca-danger: #b03a48; --ca-on-danger: #ffffff; }"
    ".ca-titlebar { height: 30px; background: var(--zist-title); border-width: 0px; border-bottom-width: 2px;"
        " border-bottom-color: var(--zist-ink); }"
    ".ca-titlebar-menu-item { color: var(--zist-text); font-size: 12px; }"
    ".ca-titlebar-menu-item:hover { background: var(--zist-title-hover); color: var(--zist-text); }"
    ".ca-titlebar-drag { min-width: 0px; flex-shrink: 1; flex-basis: 0px; padding: 0px 16px; }"
    ".ca-titlebar-title { min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-text);"
        " font-size: 12px; font-weight: bold; letter-spacing: 1px; }"
    ".ca-titlebar-controls { gap: 6px; padding-right: 2px; }"
    ".ca-titlebar-control { width: 26px; height: 20px; border-width: 1px; border-color: var(--zist-ink); border-radius: 2px;"
        " background: var(--zist-raised); color: var(--zist-text);"
        " shadow-color: var(--zist-ink); shadow-offset-x: 1px; shadow-offset-y: 1px; shadow-blur: 0px; }"
    ".ca-titlebar-control:hover { background: var(--zist-bg); color: var(--zist-text); }"
    ".ca-titlebar-control:active { background: var(--zist-pressed); shadow-color: transparent; }"
    ".ca-titlebar-close:hover { background: var(--zist-rose); color: var(--zist-danger); }"
    /* Menus, context menus, select popups, and tooltips are overlays: only background, color, and radius apply. */
    ".ca-menubar-popup { background: var(--zist-bg); color: var(--zist-text); border-radius: 0px; }"
    ".ca-overlay-hover { background: var(--zist-selected); color: var(--zist-select-ink); }"
    ".ca-overlay-selected { background: var(--zist-title-hover); color: var(--zist-text); }"
    ".ca-tooltip { background: var(--zist-butter); color: var(--zist-text); border-width: 1px; border-color: var(--zist-ink);"
        " border-radius: 0px; font-size: 11px; }"
    /* Folder picker. */
    ".ca-fb { background: var(--zist-surface); }"
    ".ca-fb-list { background: var(--zist-field); border-color: var(--zist-ink); border-radius: 0px; }"
    ".ca-fb-row.selected { background: var(--zist-selected); }"
    ".ca-fb-button, .ca-fb-icon { border-width: 1px; border-color: var(--zist-ink); border-radius: 2px; background: var(--zist-raised);"
        " color: var(--zist-text); shadow-color: var(--zist-ink); shadow-offset-x: 2px; shadow-offset-y: 2px; shadow-blur: 0px; }"
    ".ca-fb-button:hover, .ca-fb-icon:hover { background: var(--zist-bg); }"
    ".ca-fb-button.ca-fb-primary { background: var(--zist-accent-soft); color: var(--zist-text); }"
    ".zist-root { overflow: hidden; background: var(--zist-desk); }"
    /* Raised button: ink outline, light face, hard 2px drop shadow. Pressing removes the shadow so it sinks. */
    ".zist-button { height: 24px; padding: 0px 8px; gap: 6px; flex-shrink: 0; align-items: center; border-width: 1px;"
        " border-color: var(--zist-ink); border-radius: 2px; background: var(--zist-raised); color: var(--zist-text); font-size: 12px;"
        " shadow-color: var(--zist-ink); shadow-offset-x: 2px; shadow-offset-y: 2px; shadow-blur: 0px;"
        " transition: background-color 120ms ease, color 120ms ease; }"
    ".zist-button:hover { background: var(--zist-bg); color: var(--zist-text); }"
    ".zist-button:focus { outline-width: 2px; outline-color: var(--zist-select-ink); outline-offset: 1px; }"
    ".zist-button.primary { background: var(--zist-accent-soft); color: var(--zist-text); }"
    ".zist-button.primary:hover { background: var(--zist-accent-hover); color: var(--zist-text); }"
    ".zist-button.danger { background: var(--zist-raised); color: var(--zist-danger); }"
    ".zist-button.danger:hover { background: var(--zist-danger-soft); color: var(--zist-danger); }"
    ".zist-button.icon { width: 24px; padding: 0px; justify-content: center; font-size: 13px; }"
    /* Flat: a borderless tool glyph for dense strips (tab close, inline row actions). */
    ".zist-button.flat { border-color: transparent; background: transparent; color: var(--zist-dim); shadow-color: transparent; }"
    ".zist-button.flat:hover { border-color: var(--zist-ink); background: var(--zist-bg); color: var(--zist-text); }"
    "button.zist-button:enabled:active:not(.disabled) { background: var(--zist-pressed); shadow-color: transparent; transition: none; }"
    /* Disabled last so it wins over every variant and hover. */
    ".zist-button:disabled, .zist-button.disabled, .zist-button.primary:disabled, .zist-button.primary.disabled,"
        " .zist-button.danger:disabled, .zist-button.danger.disabled {"
        " background: var(--zist-pressed); border-color: var(--zist-bevel-lo); color: var(--zist-faint); shadow-color: transparent; }"
    ".zist-button.flat:disabled, .zist-button.flat.disabled { background: transparent; border-color: transparent; }"
    /* Inset field: white well with a dark top-left bevel. */
    ".zist-input { width: 100%; padding: 5px 8px; border-width: 1px; border-radius: 0px; border-color: var(--zist-bevel-lo);"
        " border-top-color: var(--zist-ink); border-left-color: var(--zist-ink); background: var(--zist-field);"
        " color: var(--zist-text); font-size: 12px; }"
    ".zist-input:focus { border-color: var(--zist-select-ink); background: var(--zist-field);"
        " outline-width: 2px; outline-color: var(--zist-sky); outline-offset: 0px; }"
    ".zist-scroll { scrollbar-width: 10px; scrollbar-radius: 0px; scrollbar-track-color: var(--zist-raised);"
        " scrollbar-thumb-color: var(--zist-surface); scrollbar-thumb-active-color: var(--zist-title);"
        " scrollbar-thumb-border-width: 1px; scrollbar-thumb-border-top-color: var(--zist-ink);"
        " scrollbar-thumb-border-right-color: var(--zist-ink); scrollbar-thumb-border-bottom-color: var(--zist-ink);"
        " scrollbar-thumb-border-left-color: var(--zist-ink); }";

void zist_button_set_enabled(Ca_Button *button, const char *style, bool enabled)
{
    if (!button) return;
    char classes[128];
    snprintf(classes, sizeof(classes), enabled ? "%s" : "%s disabled", style);
    ca_set_disabled(button, !enabled);
    ca_set_style(button, classes);
}
