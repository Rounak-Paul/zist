#include "theme.h"

#include <stdio.h>

const char zist_theme_css[] =
    ":root {"
        " --zist-bg: #0f1416; --zist-surface: #141a1c; --zist-raised: #1a2225;"
        " --zist-hover: #1f292c; --zist-selected: #243134; --zist-edge: #263236;"
        " --zist-text: #dce6e2; --zist-dim: #a9b7b3; --zist-muted: #7f8e8a; --zist-faint: #56635f;"
        " --zist-accent: #8fd8b5; --zist-accent-soft: #1c3a2f; --zist-accent-hover: #244a3c;"
        " --zist-warn: #e6c27d; --zist-warn-soft: #2a2519; --zist-danger: #e0858e;"
        " --ca-bg-void: #0f1416; --ca-bg-base: #0f1416; --ca-bg-elevated: #1a2225; --ca-bg-surface: #1f292c;"
        " --ca-bg-overlay: #243134; --ca-separator: #263236; --ca-text-bright: #dce6e2; --ca-text-medium: #a9b7b3;"
        " --ca-text-muted: #7f8e8a; --ca-text-dim: #56635f; --ca-accent: #8fd8b5; --ca-on-accent: #0f1416;"
        " --ca-success: #8fd8b5; --ca-warning: #e6c27d; --ca-danger: #e0858e; --ca-on-danger: #0f1416; }"
    ".ca-titlebar { height: 34px; background: var(--zist-surface); border-width: 0px; }"
    ".ca-titlebar-title { color: var(--zist-muted); font-size: 12px; }"
    ".ca-titlebar-control { color: var(--zist-muted); }"
    ".ca-titlebar-control:hover { background: var(--zist-hover); color: var(--zist-text); }"
    ".ca-titlebar-control:active { background: var(--zist-selected); }"
    ".ca-titlebar-close:hover { background: #8a3b45; color: #fff2f3; }"
    ".ca-tooltip { background: var(--zist-raised); color: var(--zist-text); border-width: 0px;"
        " border-radius: 5px; font-size: 11px; }"
    ".zist-root { overflow: hidden; background: var(--zist-surface); }"
    ".zist-button { height: 26px; padding: 0px 10px; gap: 6px; flex-shrink: 0; align-items: center;"
        " border-width: 0px; border-radius: 5px; background: transparent; color: var(--zist-dim);"
        " font-size: 12px; transition: background-color 120ms ease, color 120ms ease; }"
    ".zist-button:hover { background: var(--zist-hover); color: var(--zist-text); }"
    ".zist-button:active { background: var(--zist-selected); }"
    ".zist-button:disabled, .zist-button.disabled { background: transparent; color: var(--zist-faint); }"
    ".zist-button.primary { background: var(--zist-accent-soft); color: var(--zist-accent); }"
    ".zist-button.primary:hover { background: var(--zist-accent-hover); color: #c9f2dd; }"
    ".zist-button.primary:disabled, .zist-button.primary.disabled { background: transparent; color: var(--zist-faint); }"
    ".zist-button.danger { color: var(--zist-danger); }"
    ".zist-button.danger:hover { background: #3a2226; color: #f3b3ba; }"
    ".zist-button.icon { width: 26px; padding: 0px; justify-content: center; font-size: 14px; }"
    ".zist-input { width: 100%; padding: 7px 9px; border-width: 1px; border-color: var(--zist-raised);"
        " border-radius: 6px; background: var(--zist-raised); color: var(--zist-text); font-size: 12px; }"
    ".zist-input:focus { border-color: var(--zist-edge); background: var(--zist-bg); }"
    ".zist-scroll { scrollbar-width: 6px; scrollbar-radius: 3px; scrollbar-track-color: transparent;"
        " scrollbar-thumb-color: #263034; scrollbar-thumb-active-color: #34423f; }";

void zist_button_set_enabled(Ca_Button *button, const char *style, bool enabled)
{
    if (!button) return;
    char classes[128];
    snprintf(classes, sizeof(classes), enabled ? "%s" : "%s disabled", style);
    ca_set_disabled(button, !enabled);
    ca_set_style(button, classes);
}
