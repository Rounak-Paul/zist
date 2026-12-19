#pragma once

#include "theme.h"

#include <stdbool.h>
#include <stddef.h>

/** How a reasoning block appears in the chat. */
typedef enum { ZIST_THINKING_HIDDEN, ZIST_THINKING_COLLAPSED, ZIST_THINKING_EXPANDED, ZIST_THINKING_COUNT } Zist_ThinkingMode;

/** Application preferences, stored in ~/.zist/settings.json. Sizes are logical pixels; line heights are percents. */
typedef struct {
    Zist_Style style;        /* Shape of the chrome and controls. */
    Zist_Theme theme;        /* Light or dark colours of the style. */
    int ui_scale;            /* Zoom of the whole interface as a percent; one of zist_ui_scales. */
    int chat_width;          /* Widest the chat transcript and composer grow. */
    int chat_font;           /* Chat text size; headings and code follow it. */
    int chat_line;           /* Chat line height as a percent of the text size. */
    int chat_spacing;        /* Gap between a message's blocks and between messages. */
    int paragraph_spacing;   /* Gap between a reply's paragraphs, lists, and code blocks. */
    int doc_width;           /* Widest a Markdown document's text grows in the editor. */
    int doc_font;            /* Document text size. */
    int doc_line;            /* Document line height as a percent of the text size. */
    Zist_ThinkingMode thinking;
    bool tools_expanded;     /* Show every tool call's input and output without a click. */
    bool show_usage;         /* Show each agent's token count in its chat header. */
    bool auto_approve;       /* Allow every agent's edit and command requests without asking. */
    int context_size;        /* Thousands of tokens an agent's conversation may reach before its CLI compacts it; 0
                                leaves each CLI's own limit. One of zist_context_sizes. */
} Zist_Settings;

/** Limits and steps of the numeric settings, for the settings page. */
typedef struct {
    int min, max, step;
} Zist_SettingRange;

extern const Zist_SettingRange zist_chat_width_range, zist_chat_font_range, zist_chat_line_range,
    zist_chat_spacing_range, zist_paragraph_spacing_range, zist_doc_width_range, zist_doc_font_range,
    zist_doc_line_range;

enum { ZIST_UI_SCALE_COUNT = 6 };

/** Interface zoom choices as percents, ascending, and their labels. */
extern const int zist_ui_scales[ZIST_UI_SCALE_COUNT];
extern const char *const zist_ui_scale_names[ZIST_UI_SCALE_COUNT];

/** Return the index in zist_ui_scales of the choice nearest a percent. */
int zist_ui_scale_index(int percent);

enum { ZIST_CONTEXT_SIZE_COUNT = 5 };

/** Context size choices in thousands of tokens, ascending, with 0 first for the CLI's own limit, and their labels. */
extern const int zist_context_sizes[ZIST_CONTEXT_SIZE_COUNT];
extern const char *const zist_context_size_names[ZIST_CONTEXT_SIZE_COUNT];

/** Return the index in zist_context_sizes for a size: 0 for none, otherwise the nearest limit. */
int zist_context_size_index(int thousands);

/** Fill in the factory settings. */
void zist_settings_defaults(Zist_Settings *settings);

/** Pull every value into its range. */
void zist_settings_clamp(Zist_Settings *settings);

/** Load ~/.zist/settings.json over the defaults. A missing or unreadable file leaves the defaults. */
void zist_settings_load(Zist_Settings *settings);

/** Write ~/.zist/settings.json. Returns false when it could not be saved. */
bool zist_settings_save(const Zist_Settings *settings);

/**
 * Build the stylesheet rules that apply the appearance settings. Append them after the other sheets so they win.
 * @return An owned string, or NULL on allocation failure.
 */
char *zist_settings_css(const Zist_Settings *settings);
