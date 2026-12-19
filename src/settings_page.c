#include "settings_page.h"
#include "agent_panel.h"
#include "markdown.h"

#include <ca_components.h>
#include <ca_icons.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char zist_settings_page_css[] =
    ".zist-set { width: 100%; flex-grow: 1; flex-basis: 0px; min-width: 0px; min-height: 0px; overflow: hidden; background: var(--zist-bg); }"
    ".zist-set-nav { width: 132px; height: 100%; flex-shrink: 0; padding: 0px 0px 6px; gap: 4px; overflow-y: auto; background: var(--zist-surface); border-width: 0px; border-right-width: 2px; border-right-color: var(--zist-ink); }"
    ".zist-set-nav-title { width: 100%; padding: 8px 12px; background: var(--zist-title); border-width: 0px; border-bottom-width: 2px; border-bottom-color: var(--zist-ink); color: var(--zist-text); font-size: 10px; font-weight: bold; letter-spacing: 1px; }"
    ".zist-set-nav-item { width: 100%; height: 30px; padding: 0px 12px; gap: 10px; align-items: center; justify-content: start; border-width: 0px; border-left-width: 3px; border-left-color: transparent; border-bottom-width: 1px; border-bottom-color: var(--zist-ink); border-radius: 0px; background: var(--zist-raised); color: var(--zist-dim); font-size: 13px; }"
    ".zist-set-nav-item:hover { background: var(--zist-hover); color: var(--zist-text); }"
    ".zist-set-nav-item.active { background: var(--zist-selected); border-left-color: var(--zist-select-ink); color: var(--zist-select-ink); }"
    ".zist-set-scroll { height: 100%; flex-grow: 1; flex-basis: 0px; min-width: 0px; min-height: 0px; padding: 22px 16px 36px; align-items: center; overflow-y: auto; overflow-x: hidden; }"
    ".zist-set-column { width: 100%; max-width: 720px; gap: 18px; flex-shrink: 0; }"
    ".zist-set-heading { color: var(--zist-text); font-size: 20px; font-weight: bold; }"
    ".zist-set-lead { color: var(--zist-muted); font-size: 12px; }"
    ".zist-set-title { padding-top: 6px; color: var(--zist-muted); font-size: 10px; font-weight: bold; letter-spacing: 1px; }"
    ".zist-set-group { width: 100%; border-radius: 0px; border-width: 1px; border-color: var(--zist-ink); background: var(--zist-raised); shadow-color: var(--zist-ink); shadow-offset-x: 2px; shadow-offset-y: 2px; shadow-blur: 0px; }"
    ".zist-set-row { width: 100%; height: 54px; padding: 0px 10px; gap: 8px; align-items: center; border-width: 0px; border-top-width: 1px; border-top-color: var(--zist-line); }"
    ".zist-set-row.first { border-top-width: 0px; }"
    ".zist-set-text { flex-grow: 1; flex-basis: 0px; min-width: 0px; flex-shrink: 1; gap: 2px; }"
    ".zist-set-label { min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-text); font-size: 13px; }"
    ".zist-set-hint { width: 100%; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-muted); font-size: 11px; }"
    ".zist-set-control { flex-shrink: 0; gap: 6px; align-items: center; }"
    ".zist-set-value { width: 50px; flex-shrink: 0; color: var(--zist-dim); font-size: 12px; text-align: right; }"
    ".zist-set-switch { width: 34px; height: 18px; flex-shrink: 0; }"
    ".zist-set-select { width: 140px; height: 26px; padding: 0px 8px; flex-shrink: 0; border-width: 1px; border-color: var(--zist-ink);"
        " border-radius: 2px; background: var(--zist-field); color: var(--zist-text); font-size: 12px;"
        " shadow-color: var(--zist-ink); shadow-offset-x: 2px; shadow-offset-y: 2px; shadow-blur: 0px; }"
    ".zist-set-select:hover { background: var(--zist-bg); }"
    ".zist-set-select:focus { outline-width: 2px; outline-color: var(--zist-sky); outline-offset: 0px; }"
    ".zist-set-reasoning { width: 100%; padding: 10px; gap: 4px; }"
    ".zist-set-reasoning .zist-set-hint { white-space: normal; }"
    ".zist-set-seg { width: 100%; padding: 2px; gap: 2px; align-items: center; flex-wrap: wrap;"
        " border-width: 1px; border-color: var(--zist-bevel-lo); border-top-color: var(--zist-ink);"
        " border-left-color: var(--zist-ink); background: var(--zist-field); }"
    ".zist-set-seg-btn { height: 20px; flex-shrink: 0; padding: 0px 5px; border-width: 1px; border-color: transparent; border-radius: 2px; background: transparent; color: var(--zist-muted); font-size: 11px; }"
    ".zist-set-seg-btn:hover { background: var(--zist-raised); color: var(--zist-text); }"
    ".zist-set-seg-btn.active { border-color: var(--zist-select-ink); background: var(--zist-selected); color: var(--zist-select-ink); }"
    ".zist-set-warn { width: 100%; padding: 8px 12px; gap: 8px; align-items: start; border-width: 1px; border-color: var(--zist-ink); border-left-width: 3px; border-left-color: var(--zist-warn); background: var(--zist-warn-soft); }"
    ".zist-set-warn-icon { flex-shrink: 0; color: var(--zist-warn); font-size: 13px; }"
    ".zist-set-warn-text { flex-grow: 1; flex-basis: 0px; min-width: 0px; flex-shrink: 1; color: var(--zist-dim); font-size: 12px; }"
    ".zist-set-preview { width: 100%; border-width: 1px; border-color: var(--zist-ink); background: var(--zist-bg); shadow-color: var(--zist-ink); shadow-offset-x: 2px; shadow-offset-y: 2px; shadow-blur: 0px; }"
    ".zist-preview-box { width: 100%; }"
    ".zist-set-actions { width: 100%; gap: 6px; align-items: center; }"
    ".zist-set-agents { width: 100%; gap: 12px; }"
    ".zist-set-nav-item.active:hover, .zist-set-seg-btn.active:hover { background: var(--zist-title-hover); }"
    ".zist-set-nav-item.active:active, .zist-set-seg-btn.active:active,"
        " .zist-set-nav-item:active, .zist-set-seg-btn:active { background: var(--zist-pressed); }"
    ".zist-set-nav-item:focus, .zist-set-seg-btn:focus { outline-width: 2px; outline-color: var(--zist-select-ink); outline-offset: -2px; }"
    ".zist-set-preview-title { width: 100%; padding: 6px 12px; background: var(--zist-title); border-width: 0px; border-bottom-width: 2px; border-bottom-color: var(--zist-ink);"
        " color: var(--zist-text); font-size: 10px; font-weight: bold; letter-spacing: 1px; }"
    ".zist-set-preview-body { width: 100%; padding: 14px 16px; align-items: center; }";

typedef enum { SECTION_APPEARANCE, SECTION_CHAT, SECTION_AGENTS, SECTION_PERMISSIONS, SECTION_COUNT } Section;
typedef enum { UNIT_PIXELS, UNIT_MULTIPLE } Unit;

static const char *const section_names[SECTION_COUNT] = {"Appearance", "Chat", "Agents", "Permissions"};
static const char *const section_icons[SECTION_COUNT] = {
    CA_ICON_NF_COD_SYMBOL_COLOR, CA_ICON_NF_COD_COMMENT_DISCUSSION, CA_ICON_NF_COD_SPARKLE, CA_ICON_NF_COD_SHIELD,
};
static const char *const thinking_names[ZIST_THINKING_COUNT] = {"Hidden", "Auto-collapse", "Always open"};

typedef struct {
    Zist_SettingsPage *page;
    int *value;
    Zist_SettingRange range;
    Unit unit;
    Ca_Label *label;
} SliderRow;

typedef struct {
    Zist_SettingsPage *page;
    bool *flag;
} ToggleRow;

typedef struct {
    Zist_SettingsPage *page;
    int value;
} Choice;

enum { SLIDER_COUNT = 8, TOGGLE_COUNT = 4 };

struct Zist_SettingsPage {
    Zist_Settings *settings;
    Zist_SettingsCallbacks callbacks;
    Section section;
    Ca_Div *root, *content;
    Ca_Button *nav[SECTION_COUNT];
    Choice sections[SECTION_COUNT], thinking[ZIST_THINKING_COUNT];
    SliderRow sliders[SLIDER_COUNT];
    ToggleRow toggles[TOGGLE_COUNT];
    size_t slider_count, toggle_count;
    Zist_AgentPanel *agents;
    Zist_Markdown preview;
};

/** Format a setting for its value label. */
static void format_value(Unit unit, int value, char *out, size_t size)
{
    if (unit == UNIT_MULTIPLE) snprintf(out, size, "%.2f×", (double)value / 100.0);
    else snprintf(out, size, "%d px", value);
}

/** Tell the owner the settings changed. */
static void notify(Zist_SettingsPage *page)
{
    if (page->callbacks.changed) page->callbacks.changed(page->callbacks.context);
}

/** Apply a slider's position to its setting, snapped to the step, and show the result. */
static void slider_changed(Ca_Slider *slider, void *context)
{
    SliderRow *row = context;
    float position = ca_slider_get(slider);
    int steps = (int)lroundf((position - (float)row->range.min) / (float)row->range.step);
    int value = row->range.min + steps * row->range.step;
    if (value < row->range.min) value = row->range.min;
    if (value > row->range.max) value = row->range.max;
    if (value == *row->value) return;
    *row->value = value;
    char text[32];
    format_value(row->unit, value, text, sizeof(text));
    ca_set_text(row->label, text);
    notify(row->page);
}

/** Flip a setting from its switch. */
static void toggle_changed(Ca_Toggle *toggle, void *context)
{
    ToggleRow *row = context;
    bool on = ca_toggle_get(toggle);
    if (*row->flag == on) return;
    *row->flag = on;
    notify(row->page);
    ca_div_invalidate(row->page->content);
}

/** Switch the visual style. */
static void style_selected(Ca_Select *select, void *context)
{
    Zist_SettingsPage *page = context;
    int index = ca_select_get(select);
    if (index < 0 || index >= ZIST_STYLE_COUNT || (int)page->settings->style == index) return;
    page->settings->style = (Zist_Style)index;
    notify(page);
}

/** Switch between the light and dark theme of the style. */
static void theme_selected(Ca_Select *select, void *context)
{
    Zist_SettingsPage *page = context;
    int index = ca_select_get(select);
    if (index < 0 || index >= ZIST_THEME_COUNT || (int)page->settings->theme == index) return;
    page->settings->theme = (Zist_Theme)index;
    notify(page);
}

/** Zoom the whole interface. */
static void ui_scale_selected(Ca_Select *select, void *context)
{
    Zist_SettingsPage *page = context;
    int index = ca_select_get(select);
    if (index < 0 || index >= ZIST_UI_SCALE_COUNT || page->settings->ui_scale == zist_ui_scales[index]) return;
    page->settings->ui_scale = zist_ui_scales[index];
    notify(page);
}

/** Choose how large an agent's conversation may grow before its CLI compacts it. */
static void context_size_selected(Ca_Select *select, void *context)
{
    Zist_SettingsPage *page = context;
    int index = ca_select_get(select);
    if (index < 0 || index >= ZIST_CONTEXT_SIZE_COUNT || page->settings->context_size == zist_context_sizes[index]) return;
    page->settings->context_size = zist_context_sizes[index];
    notify(page);
}

/** Choose how reasoning is shown. */
static void thinking_clicked(Ca_Button *button, void *context)
{
    (void)button;
    const Choice *choice = context;
    if ((int)choice->page->settings->thinking == choice->value) return;
    choice->page->settings->thinking = (Zist_ThinkingMode)choice->value;
    notify(choice->page);
    ca_div_invalidate(choice->page->content);
}

/** Show the clicked section. */
static void section_clicked(Ca_Button *button, void *context)
{
    (void)button;
    const Choice *choice = context;
    Zist_SettingsPage *page = choice->page;
    if ((int)page->section == choice->value) return;
    page->section = (Section)choice->value;
    for (int i = 0; i < SECTION_COUNT; ++i) {
        ca_set_style(page->nav[i], i == choice->value ? "zist-set-nav-item active" : "zist-set-nav-item");
    }
    if (page->section == SECTION_AGENTS) zist_agent_panel_start(page->agents);
    ca_div_invalidate(page->content);
}

/** Restore the appearance settings to their defaults. */
static void reset_appearance_clicked(Ca_Button *button, void *context)
{
    (void)button;
    Zist_SettingsPage *page = context;
    Zist_Settings defaults;
    zist_settings_defaults(&defaults);
    Zist_Settings *settings = page->settings;
    settings->style = defaults.style;
    settings->theme = defaults.theme;
    settings->ui_scale = defaults.ui_scale;
    settings->chat_width = defaults.chat_width;
    settings->chat_font = defaults.chat_font;
    settings->chat_line = defaults.chat_line;
    settings->chat_spacing = defaults.chat_spacing;
    settings->paragraph_spacing = defaults.paragraph_spacing;
    settings->doc_width = defaults.doc_width;
    settings->doc_font = defaults.doc_font;
    settings->doc_line = defaults.doc_line;
    notify(page);
    ca_div_invalidate(page->content);
}

/** Start a group of rows. */
static void begin_group(const char *title)
{
    if (title) ca_text(&(Ca_TextDesc){.text = title, .style = "zist-set-title"});
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-set-group"});
}

/** Start a row with its label and hint, leaving the control column open. */
static void begin_row(const char *label, const char *hint, bool first)
{
    ca_div_begin(&(Ca_DivDesc){.style = first ? "zist-set-row first" : "zist-set-row"});
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-set-text"});
    ca_text(&(Ca_TextDesc){.text = label, .style = "zist-set-label"});
    if (hint) ca_text(&(Ca_TextDesc){.text = hint, .style = "zist-set-hint"});
    ca_div_end();
    ca_div_begin(&(Ca_DivDesc){.style = "zist-set-control"});
}

/** End a row started by begin_row. */
static void end_row(void)
{
    ca_div_end();
    ca_div_end();
}

/** Draw a row with a slider and the current value. */
static void draw_slider(Zist_SettingsPage *page, const char *label, const char *hint, int *value,
                        Zist_SettingRange range, Unit unit, bool first)
{
    if (page->slider_count == SLIDER_COUNT) return;
    SliderRow *row = &page->sliders[page->slider_count++];
    *row = (SliderRow){.page = page, .value = value, .range = range, .unit = unit};
    begin_row(label, hint, first);
    ca_slider(&(Ca_SliderDesc){.min = (float)range.min, .max = (float)range.max, .value = (float)*value, .width = 96,
                               .on_change = slider_changed, .change_data = row});
    char text[32];
    format_value(unit, *value, text, sizeof(text));
    row->label = ca_text(&(Ca_TextDesc){.text = text, .style = "zist-set-value"});
    end_row();
}

/**
 * Draw a row with a dropdown.
 * @param names     Option labels, indexed by value.
 * @param count     Number of options.
 * @param selected  Current value.
 * @param on_change Called with the page when another option is chosen.
 */
static void draw_select(Zist_SettingsPage *page, const char *label, const char *hint, const char *const *names, int count,
                        int selected, Ca_SelectFn on_change, bool first)
{
    begin_row(label, hint, first);
    ca_reconcile_key(label);
    ca_select(&(Ca_SelectDesc){.options = names, .option_count = count, .selected = selected, .style = "zist-set-select",
                               .on_change = on_change, .change_data = page});
    end_row();
}

/** Draw a row with an on/off switch. */
static void draw_toggle(Zist_SettingsPage *page, const char *label, const char *hint, bool *flag, bool first)
{
    if (page->toggle_count == TOGGLE_COUNT) return;
    ToggleRow *row = &page->toggles[page->toggle_count++];
    *row = (ToggleRow){.page = page, .flag = flag};
    begin_row(label, hint, first);
    ca_toggle(&(Ca_ToggleDesc){.on = *flag, .style = "zist-set-switch", .on_change = toggle_changed, .change_data = row});
    end_row();
}

/** Draw the heading and lead of a section. */
static void draw_heading(const char *title, const char *lead)
{
    ca_text(&(Ca_TextDesc){.text = title, .style = "zist-set-heading"});
    ca_text(&(Ca_TextDesc){.text = lead, .wrap = true, .style = "zist-set-lead"});
}

static const char preview_markdown[] =
    "## Streaming the importer\n\n"
    "Each agent's reply is **Markdown**: paragraphs wrap at the width you choose, with `inline code`, and the "
    "line height sets how open the text feels.\n\n"
    "- Lists use the paragraph spacing\n"
    "- Headings scale with the text size\n\n"
    "```c\nwhile (chunk_next(&reader)) consume(reader.data);\n```\n";

/** Draw a sample reply that follows the chat settings. */
static void draw_preview(Zist_SettingsPage *page)
{
    zist_markdown_clear(&page->preview);
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-set-preview zist-preview"});
    ca_text(&(Ca_TextDesc){.text = "PREVIEW", .style = "zist-set-preview-title"});
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-set-preview-body"});
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-preview-box"});
    zist_markdown_draw(&page->preview, preview_markdown);
    ca_div_end();
    ca_div_end();
    ca_div_end();
}

/** Draw the Appearance section. */
static void draw_appearance(Zist_SettingsPage *page)
{
    Zist_Settings *s = page->settings;
    draw_heading("Appearance", "How Zist looks, and how text is laid out in the chat and in Markdown documents. "
                 "Changes apply as you move a control.");
    begin_group("INTERFACE");
    draw_select(page, "Style", "Chrome and controls.", zist_style_names, ZIST_STYLE_COUNT,
                (int)s->style, style_selected, true);
    draw_select(page, "Theme", "Light or dark colours.", zist_theme_names, ZIST_THEME_COUNT,
                (int)s->theme, theme_selected, false);
    draw_select(page, "Interface size", "Text, icons, and controls.", zist_ui_scale_names, ZIST_UI_SCALE_COUNT,
                zist_ui_scale_index(s->ui_scale), ui_scale_selected, false);
    ca_div_end();
    begin_group("CHAT");
    draw_slider(page, "Content width", "Widest the transcript grows.", &s->chat_width,
                zist_chat_width_range, UNIT_PIXELS, true);
    draw_slider(page, "Text size", "Replies, headings, and code follow it.", &s->chat_font, zist_chat_font_range, UNIT_PIXELS, false);
    draw_slider(page, "Line spacing", "Space between lines of a paragraph.", &s->chat_line, zist_chat_line_range, UNIT_MULTIPLE, false);
    draw_slider(page, "Paragraph spacing", "Between paragraphs, lists, and code.", &s->paragraph_spacing,
                zist_paragraph_spacing_range, UNIT_PIXELS, false);
    draw_slider(page, "Message spacing", "Between messages and reply parts.", &s->chat_spacing,
                zist_chat_spacing_range, UNIT_PIXELS, false);
    ca_div_end();
    draw_preview(page);
    begin_group("DOCUMENTS");
    draw_slider(page, "Content width", "Widest a Markdown document's text grows.", &s->doc_width,
                zist_doc_width_range, UNIT_PIXELS, true);
    draw_slider(page, "Text size", NULL, &s->doc_font, zist_doc_font_range, UNIT_PIXELS, false);
    draw_slider(page, "Line spacing", NULL, &s->doc_line, zist_doc_line_range, UNIT_MULTIPLE, false);
    ca_div_end();
    ca_div_begin(&(Ca_DivDesc){.style = "zist-set-actions"});
    ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_DISCARD "  Reset appearance", .style = "zist-button",
                               .on_click = reset_appearance_clicked, .click_data = page});
    ca_btn_end();
    ca_div_end();
}

/** Draw the Chat section. */
static void draw_chat(Zist_SettingsPage *page)
{
    Zist_Settings *s = page->settings;
    draw_heading("Chat", "What the transcript shows while an agent works.");
    begin_group("AGENT ACTIVITY");
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-set-reasoning"});
    ca_text(&(Ca_TextDesc){.text = "Reasoning", .style = "zist-set-label"});
    ca_text(&(Ca_TextDesc){.text = "How an agent's thinking appears.", .wrap = true, .style = "zist-set-hint"});
    ca_div_begin(&(Ca_DivDesc){.style = "zist-set-seg"});
    for (int i = 0; i < ZIST_THINKING_COUNT; ++i) {
        page->thinking[i] = (Choice){.page = page, .value = i};
        ca_btn_begin(&(Ca_BtnDesc){.text = thinking_names[i],
            .style = (int)s->thinking == i ? "zist-set-seg-btn active" : "zist-set-seg-btn",
            .on_click = thinking_clicked, .click_data = &page->thinking[i]});
        ca_btn_end();
    }
    ca_div_end();
    ca_div_end();
    draw_toggle(page, "Expand tool calls", "Show every command, file, and output without a click.", &s->tools_expanded, false);
    draw_toggle(page, "Token usage", "Show each agent's input and output tokens in its header.", &s->show_usage, false);
    ca_div_end();
    ca_text(&(Ca_TextDesc){.wrap = true, .style = "zist-set-lead",
        .text = "Auto-collapse streams an agent's thinking as it happens, then folds it into a one-line summary once the "
                "agent moves on to its reply or a tool. Click any summary to open it again."});
}

/** Draw the Agents section: every supported CLI with its account, models, and plan limits. */
static void build_agents(Ca_Div *div, void *context)
{
    (void)div;
    Zist_SettingsPage *page = context;
    zist_agent_panel_draw(page->agents, zist_theme_palette(page->settings->style, page->settings->theme));
}

/** Draw the Agents section. */
static void draw_agents(Zist_SettingsPage *page)
{
    draw_heading("Agents", "The CLIs Zist can drive with your own subscriptions: who is signed in, which models they offer, "
                 "how much of each plan limit is used, and when it resets.");
    begin_group("CONTEXT");
    draw_select(page, "Compact conversations at", "Agents summarize their conversation before it grows past this size. "
                "Every request resends the conversation, so a smaller size uses fewer tokens.", zist_context_size_names,
                ZIST_CONTEXT_SIZE_COUNT, zist_context_size_index(page->settings->context_size), context_size_selected, true);
    ca_div_end();
    ca_text(&(Ca_TextDesc){.wrap = true, .style = "zist-set-lead",
        .text = "Claude Code and Codex apply it when an agent next takes a prompt. Cursor keeps its own limit."});
    Ca_Div *view = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-set-agents"});
    ca_div_end();
    zist_agent_panel_set_view(page->agents, view);
    if (view) ca_div_set_builder(view, build_agents, page);
}

/** Draw the Permissions section. */
static void draw_permissions(Zist_SettingsPage *page)
{
    draw_heading("Permissions", "Agents with Ask or Edit access pause for approval before they change files or run commands.");
    begin_group("APPROVALS");
    draw_toggle(page, "Auto-approve every request",
                "Skip Allow and Deny for every agent with Ask or Edit access.",
                &page->settings->auto_approve, true);
    ca_div_end();
    ca_text(&(Ca_TextDesc){.wrap = true, .style = "zist-set-lead",
        .text = "Agents set to Read access never ask, so this does not let them change anything."});
    if (page->settings->auto_approve) {
        ca_div_begin(&(Ca_DivDesc){.style = "zist-set-warn"});
        ca_text(&(Ca_TextDesc){.text = CA_ICON_NF_COD_WARNING, .style = "zist-set-warn-icon"});
        ca_text(&(Ca_TextDesc){.wrap = true, .style = "zist-set-warn-text",
            .text = "Agents can now edit files and run commands in the project without asking. Review each agent's access "
                    "in the graph, or turn this off to approve requests one by one."});
        ca_div_end();
    }
    ca_text(&(Ca_TextDesc){.wrap = true, .style = "zist-set-lead",
        .text = "To auto-approve only some agents, leave this off and switch on Auto-approve requests for those agents "
                "in the Graph inspector."});
}

/** Draw the selected section. */
static void build_content(Ca_Div *div, void *context)
{
    (void)div;
    Zist_SettingsPage *page = context;
    page->slider_count = page->toggle_count = 0;
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-set-column"});
    switch (page->section) {
    case SECTION_APPEARANCE: draw_appearance(page); break;
    case SECTION_CHAT: draw_chat(page); break;
    case SECTION_AGENTS: draw_agents(page); break;
    case SECTION_PERMISSIONS: draw_permissions(page); break;
    default: break;
    }
    ca_div_end();
}

Zist_SettingsPage *zist_settings_page_mount(Zist_Settings *settings, const Zist_SettingsCallbacks *callbacks)
{
    Zist_SettingsPage *page = calloc(1, sizeof(*page));
    if (!page) return NULL;
    page->settings = settings;
    page->callbacks = *callbacks;
    page->agents = zist_agent_panel_create();
    page->root = ca_div_begin(&(Ca_DivDesc){.style = "zist-set"});
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-set-nav"});
    ca_text(&(Ca_TextDesc){.text = "SETTINGS", .style = "zist-set-nav-title"});
    for (int i = 0; i < SECTION_COUNT; ++i) {
        page->sections[i] = (Choice){.page = page, .value = i};
        page->nav[i] = ca_btn_begin(&(Ca_BtnDesc){.style = i == page->section ? "zist-set-nav-item active" : "zist-set-nav-item",
                                                  .on_click = section_clicked, .click_data = &page->sections[i]});
        ca_text(&(Ca_TextDesc){.text = section_icons[i], .style = "zist-rail-icon"});
        ca_text(&(Ca_TextDesc){.text = section_names[i]});
        ca_btn_end();
    }
    ca_div_end();
    page->content = ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-set-scroll zist-scroll"});
    ca_div_end();
    ca_div_end();
    if (!page->agents || !page->root || !page->content || !ca_div_set_builder(page->content, build_content, page)) {
        zist_settings_page_destroy(page);
        return NULL;
    }
    return page;
}

Ca_Div *zist_settings_page_div(const Zist_SettingsPage *page)
{
    return page->root;
}

void zist_settings_page_shown(Zist_SettingsPage *page)
{
    if (page->section == SECTION_AGENTS) zist_agent_panel_start(page->agents);
}

bool zist_settings_page_pending(const Zist_SettingsPage *page)
{
    return zist_agent_panel_pending(page->agents);
}

void zist_settings_page_refresh(Zist_SettingsPage *page)
{
    ca_div_invalidate(page->content);
}

void zist_settings_page_close(Zist_SettingsPage *page)
{
    if (!page) return;
    zist_agent_panel_close(page->agents);
    zist_markdown_clear(&page->preview);
}

void zist_settings_page_destroy(Zist_SettingsPage *page)
{
    if (!page) return;
    zist_agent_panel_destroy(page->agents);
    zist_markdown_clear(&page->preview);
    free(page);
}
