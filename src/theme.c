#include "theme.h"

#include <ca_icons.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *const zist_style_names[ZIST_STYLE_COUNT] = {"Retro"};
const char *const zist_theme_names[ZIST_THEME_COUNT] = {"Light", "Dark"};
const char *const zist_style_ids[ZIST_STYLE_COUNT] = {"retro"};
const char *const zist_theme_ids[ZIST_THEME_COUNT] = {"light", "dark"};

/** One palette variable with its value in each theme. */
typedef struct {
    const char *name;
    const char *value[ZIST_THEME_COUNT];
} ThemeVariable;

/*
 * Retro desktop palette. Light: peach chrome around cream work surfaces, lavender title strips, dark ink outlines,
 * and hard offset shadows. Dark: terracotta chrome around plum surfaces, violet title strips, near-black outlines
 * and shadows. --zist-accent, --zist-warn, and --zist-danger read as text on the work surface; their -soft variants
 * are the matching fills. --zist-ink is for outlines and shadows only; text uses --zist-text.
 */
static const ThemeVariable retro_variables[] = {
    {"--zist-bg", {"#fffaf0", "#1f1b24"}},
    {"--zist-surface", {"#f8d5b8", "#46332f"}},
    {"--zist-raised", {"#fff1de", "#2a2430"}},
    {"--zist-line", {"#bf9d86", "#4f4352"}},
    {"--zist-hover", {"#fde3cb", "#362d3c"}},
    {"--zist-selected", {"#cfe1f7", "#253a56"}},
    {"--zist-edge", {"#5a4b57", "#a596aa"}},
    {"--zist-text", {"#2b2433", "#f3eadf"}},
    {"--zist-dim", {"#4a3f4c", "#d5c8d0"}},
    {"--zist-muted", {"#6e6170", "#a8999f"}},
    {"--zist-faint", {"#9b8d94", "#75686f"}},
    {"--zist-accent", {"#2f7356", "#7fcfa6"}},
    {"--zist-accent-soft", {"#d5ecd9", "#22402f"}},
    {"--zist-accent-hover", {"#bfe1c7", "#2c5139"}},
    {"--zist-warn", {"#8a5d00", "#e6b35a"}},
    {"--zist-warn-soft", {"#fbe8b8", "#43361a"}},
    {"--zist-warn-edge", {"#d9a93f", "#a87d22"}},
    {"--zist-danger", {"#b03a48", "#f08a96"}},
    {"--zist-danger-soft", {"#f8d6d9", "#4a2329"}},
    {"--zist-claude", {"#a24f22", "#f0a172"}},
    {"--zist-claude-soft", {"#f9dcc8", "#4a2d1e"}},
    {"--zist-codex", {"#2d5f91", "#8cb8e8"}},
    {"--zist-codex-soft", {"#d6e5f5", "#1f3450"}},
    {"--zist-cursor", {"#6b3f96", "#c9a6ee"}},
    {"--zist-cursor-soft", {"#e8dcf5", "#3a2850"}},
    {"--zist-ink", {"#2b2433", "#0e0b11"}},
    {"--zist-desk", {"#f3b98f", "#36272a"}},
    {"--zist-field", {"#ffffff", "#17141b"}},
    {"--zist-title", {"#d9ccf5", "#3a305c"}},
    {"--zist-title-hover", {"#ebe3fb", "#493d70"}},
    {"--zist-select-ink", {"#1f4a7a", "#9cc4f2"}},
    {"--zist-bevel-hi", {"#ffffff", "#3a3240"}},
    {"--zist-bevel-lo", {"#c9a58b", "#4a3f4c"}},
    {"--zist-pressed", {"#f1d9c2", "#1a161e"}},
    {"--zist-butter", {"#f9e7a6", "#4a4020"}},
    {"--zist-rose", {"#f6cdd6", "#4d2a33"}},
    {"--zist-sky", {"#cfe1f7", "#253a56"}},
    {"--zist-mint", {"#d5ecd9", "#22402f"}},
    {"--zist-grid", {"#f4e7d7", "#28222d"}},
    {"--zist-grid-major", {"#e8d2bd", "#332b39"}},
    {"--zist-select-glow", {"#5b8fd1", "#4a7cc0"}},
    {"--zist-select-box", {"rgba(207, 225, 247, 0.35)", "rgba(91, 143, 209, 0.22)"}},
    {"--zist-folder", {"#b97a12", "#e0a640"}},
    {"--zist-syntax-keyword", {"#673a8c", "#c9a0ef"}},
    {"--zist-syntax-type", {"#1c6370", "#7fc8d4"}},
    {"--zist-syntax-name", {"#8c394e", "#f09ab0"}},
    {"--ca-bg-void", {"#fffaf0", "#1f1b24"}},
    {"--ca-bg-base", {"#fffaf0", "#1f1b24"}},
    {"--ca-bg-elevated", {"#fff1de", "#2a2430"}},
    {"--ca-bg-surface", {"#fde3cb", "#362d3c"}},
    {"--ca-bg-overlay", {"#cfe1f7", "#253a56"}},
    {"--ca-separator", {"#bf9d86", "#4f4352"}},
    {"--ca-text-bright", {"#2b2433", "#f3eadf"}},
    {"--ca-text-medium", {"#4a3f4c", "#d5c8d0"}},
    {"--ca-text-muted", {"#6e6170", "#a8999f"}},
    {"--ca-text-dim", {"#9b8d94", "#75686f"}},
    {"--ca-accent", {"#2f7356", "#7fcfa6"}},
    {"--ca-on-accent", {"#fffaf0", "#1f1b24"}},
    {"--ca-success", {"#2f7356", "#7fcfa6"}},
    {"--ca-warning", {"#8a5d00", "#e6b35a"}},
    {"--ca-danger", {"#b03a48", "#f08a96"}},
    {"--ca-on-danger", {"#ffffff", "#1f1b24"}},
};

static const Zist_Palette retro_palettes[ZIST_THEME_COUNT] = {
    [ZIST_THEME_LIGHT] = {
        .tint_base = 0xFFFFFFFF, .tint_amount = 1.0f,
        .running = {0x1E7F4CFF, 0x51B275FF}, .waiting = {0x2860B2FF, 0x5B93D8FF},
        .blocked = 0xC98A12FF, .done = 0x2F7356FF, .failed = 0xC0344AFF, .bypassed = 0xB3A6ADFF,
        .wire = {0x3D5660FF, 0x2D895BFF}, .feedback = {0x9E660FFF, 0xC6891EFF},
        .meter_ok = 0x2F7356FF, .meter_warn = 0x8A5D00FF, .meter_full = 0xB03A48FF,
    },
    [ZIST_THEME_DARK] = {
        .tint_base = 0x2A2430FF, .tint_amount = 0.34f,
        .running = {0x2F8F5AFF, 0x7FE0AAFF}, .waiting = {0x3F6FB0FF, 0x8FBCF0FF},
        .blocked = 0xE0A640FF, .done = 0x6CC79AFF, .failed = 0xF0707FFF, .bypassed = 0x6E6370FF,
        .wire = {0x8A9AA3FF, 0x6FD59AFF}, .feedback = {0xC98A2AFF, 0xF0B85AFF},
        .meter_ok = 0x6CC79AFF, .meter_warn = 0xE0A640FF, .meter_full = 0xF0707FFF,
    },
};

static const char retro_rules[] =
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

/** A style's variables, rules, and code-painted colours. */
typedef struct {
    const ThemeVariable *variables;
    size_t variable_count;
    const char *rules;
    const Zist_Palette *palettes;
} StyleDefinition;

static const StyleDefinition styles[ZIST_STYLE_COUNT] = {
    [ZIST_STYLE_RETRO] = {retro_variables, sizeof(retro_variables) / sizeof(retro_variables[0]), retro_rules, retro_palettes},
};

/** Return the definition of a style, falling back to the first for an out-of-range value. */
static const StyleDefinition *style_definition(Zist_Style style)
{
    return &styles[(unsigned)style < ZIST_STYLE_COUNT ? style : ZIST_STYLE_RETRO];
}

/** Return a theme, falling back to light for an out-of-range value. */
static Zist_Theme valid_theme(Zist_Theme theme)
{
    return (unsigned)theme < ZIST_THEME_COUNT ? theme : ZIST_THEME_LIGHT;
}

/**
 * Join every variable of a style as `prefix name middle value suffix`, between a head and a tail.
 * @return An owned string, or NULL on allocation failure.
 */
static char *join_variables(const StyleDefinition *definition, Zist_Theme theme, const char *head, const char *prefix,
                            const char *middle, const char *suffix, const char *tail)
{
    size_t fixed = strlen(prefix) + strlen(middle) + strlen(suffix);
    size_t size = strlen(head) + strlen(tail) + 1;
    for (size_t i = 0; i < definition->variable_count; ++i) {
        size += fixed + strlen(definition->variables[i].name) + strlen(definition->variables[i].value[theme]);
    }
    char *text = malloc(size);
    if (!text) return NULL;
    char *end = text + snprintf(text, size, "%s", head);
    for (size_t i = 0; i < definition->variable_count; ++i) {
        const ThemeVariable *variable = &definition->variables[i];
        end += snprintf(end, size - (size_t)(end - text), "%s%s%s%s%s", prefix, variable->name, middle,
                        variable->value[theme], suffix);
    }
    snprintf(end, size - (size_t)(end - text), "%s", tail);
    return text;
}

char *zist_theme_css(Zist_Style style, Zist_Theme theme)
{
    const StyleDefinition *definition = style_definition(style);
    char *variables = join_variables(definition, valid_theme(theme), ":root {", " ", ": ", ";", " }");
    if (!variables) return NULL;
    size_t length = strlen(variables), rules = strlen(definition->rules);
    char *css = realloc(variables, length + rules + 1);
    if (!css) {
        free(variables);
        return NULL;
    }
    memcpy(css + length, definition->rules, rules + 1);
    return css;
}

char *zist_theme_web_script(Zist_Style style, Zist_Theme theme)
{
    theme = valid_theme(theme);
    return join_variables(style_definition(style), theme, "{const s=document.documentElement.style;",
                          "s.setProperty('", "','", "');",
                          theme == ZIST_THEME_DARK ? "s.colorScheme='dark';}" : "s.colorScheme='light';}");
}

const Zist_Palette *zist_theme_palette(Zist_Style style, Zist_Theme theme)
{
    return &style_definition(style)->palettes[valid_theme(theme)];
}

uint32_t zist_theme_mix(uint32_t from, uint32_t to, float amount)
{
    if (!(amount > 0.0f)) return from;
    if (amount >= 1.0f) return to;
    uint32_t mixed = 0;
    for (int shift = 0; shift < 32; shift += 8) {
        float a = (float)((from >> shift) & 0xFFu), b = (float)((to >> shift) & 0xFFu);
        mixed |= (uint32_t)(a + (b - a) * amount + 0.5f) << shift;
    }
    return mixed;
}

uint32_t zist_theme_tint(const Zist_Palette *palette, uint32_t accent)
{
    return zist_theme_mix(palette->tint_base, accent, palette->tint_amount);
}

void zist_button_set_enabled(Ca_Button *button, const char *style, bool enabled)
{
    if (!button) return;
    char classes[128];
    snprintf(classes, sizeof(classes), enabled ? "%s" : "%s disabled", style);
    ca_set_disabled(button, !enabled);
    ca_set_style(button, classes);
}

const char *zist_provider_icon(Zist_AgentProvider provider)
{
    static const char *const icons[ZIST_PROVIDER_COUNT] = {
        [ZIST_PROVIDER_CLAUDE] = CA_ICON_NF_COD_SPARKLE,
        [ZIST_PROVIDER_CODEX] = CA_ICON_NF_COD_TERMINAL,
        [ZIST_PROVIDER_CURSOR] = CA_ICON_NF_MD_CURSOR_DEFAULT,
    };
    return icons[(unsigned)provider < ZIST_PROVIDER_COUNT ? provider : ZIST_PROVIDER_CLAUDE];
}
