#include "theme.h"

#include <stdio.h>

const char zist_theme_css[] =
    ":root {"
        " --zist-bg: #0c1012; --zist-surface: #101517; --zist-raised: #161d20; --zist-line: #1c2528;"
        " --zist-hover: #182124; --zist-selected: #1c272a; --zist-edge: #263236;"
        " --zist-text: #dce6e2; --zist-dim: #a9b7b3; --zist-muted: #7f8e8a; --zist-faint: #56635f;"
        " --zist-accent: #8fd8b5; --zist-accent-soft: #1c3a2f; --zist-accent-hover: #244a3c;"
        " --zist-warn: #e6c27d; --zist-warn-soft: #2a2519; --zist-warn-edge: #3d3422;"
        " --zist-danger: #e0858e; --zist-danger-soft: #2c1c1f;"
        " --zist-claude: #e3a77f; --zist-claude-soft: #3a2a20; --zist-codex: #8fbfe0; --zist-codex-soft: #1c2c37;"
        " --ca-bg-void: #0c1012; --ca-bg-base: #0c1012; --ca-bg-elevated: #161d20; --ca-bg-surface: #182124;"
        " --ca-bg-overlay: #1c272a; --ca-separator: #1c2528; --ca-text-bright: #dce6e2; --ca-text-medium: #a9b7b3;"
        " --ca-text-muted: #7f8e8a; --ca-text-dim: #56635f; --ca-accent: #8fd8b5; --ca-on-accent: #0c1012;"
        " --ca-success: #8fd8b5; --ca-warning: #e6c27d; --ca-danger: #e0858e; --ca-on-danger: #0c1012; }"
    ".ca-titlebar { height: 30px; background: var(--zist-surface); border-width: 0px; border-bottom-width: 1px; border-bottom-color: var(--zist-line); }"
    ".ca-titlebar-drag { min-width: 0px; flex-shrink: 1; flex-basis: 0px; padding: 0px 16px; }"
    ".ca-titlebar-title { min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-muted); font-size: 11px; }"
    ".ca-titlebar-control { color: var(--zist-muted); }"
    ".ca-titlebar-control:hover { background: var(--zist-hover); color: var(--zist-text); }"
    ".ca-titlebar-control:active { background: var(--zist-selected); }"
    ".ca-titlebar-close:hover { background: #8a3b45; color: #fff2f3; }"
    ".ca-tooltip { background: var(--zist-raised); color: var(--zist-text); border-width: 1px; border-color: var(--zist-line); border-radius: 3px; font-size: 11px; }"
    ".zist-root { overflow: hidden; background: var(--zist-surface); }"
    ".zist-button { height: 24px; padding: 0px 8px; gap: 6px; flex-shrink: 0; align-items: center; border-width: 0px; border-radius: 3px; background: transparent; color: var(--zist-dim); font-size: 12px; transition: background-color 120ms ease, color 120ms ease; }"
    ".zist-button:hover { background: var(--zist-hover); color: var(--zist-text); }"
    ".zist-button:active { background: var(--zist-selected); }"
    ".zist-button:disabled, .zist-button.disabled { background: transparent; color: var(--zist-faint); }"
    ".zist-button.primary { background: var(--zist-accent-soft); color: var(--zist-accent); }"
    ".zist-button.primary:hover { background: var(--zist-accent-hover); color: #c9f2dd; }"
    ".zist-button.primary:disabled, .zist-button.primary.disabled { background: transparent; color: var(--zist-faint); }"
    ".zist-button.danger { color: var(--zist-danger); }"
    ".zist-button.danger:hover { background: #3a2226; color: #f3b3ba; }"
    ".zist-button.icon { width: 24px; padding: 0px; justify-content: center; font-size: 13px; }"
    ".zist-input { width: 100%; padding: 5px 8px; border-width: 1px; border-color: var(--zist-line); border-radius: 3px; background: var(--zist-bg); color: var(--zist-text); font-size: 12px; }"
    ".zist-input:focus { border-color: #2c4a3e; background: var(--zist-bg); }"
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
