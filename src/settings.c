#include "settings.h"
#include "project.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <uv.h>
#include <yyjson.h>

const Zist_SettingRange zist_chat_width_range = {520, 1200, 20}, zist_chat_font_range = {12, 20, 1},
    zist_chat_line_range = {120, 220, 5}, zist_chat_spacing_range = {8, 48, 4},
    zist_paragraph_spacing_range = {4, 28, 2}, zist_doc_width_range = {520, 1400, 20},
    zist_doc_font_range = {12, 22, 1}, zist_doc_line_range = {120, 220, 5};

static const char settings_file[] = ".zist/settings.json";

void zist_settings_defaults(Zist_Settings *settings)
{
    *settings = (Zist_Settings){
        .chat_width = 760, .chat_font = 14, .chat_line = 150, .chat_spacing = 24, .paragraph_spacing = 12,
        .doc_width = 780, .doc_font = 15, .doc_line = 155,
        .thinking = ZIST_THINKING_COLLAPSED, .show_usage = true,
    };
}

/** Pull one value into a range, snapping it to the range's step. */
static int fit(int value, Zist_SettingRange range)
{
    if (value < range.min) value = range.min;
    if (value > range.max) value = range.max;
    return range.min + (value - range.min + range.step / 2) / range.step * range.step;
}

void zist_settings_clamp(Zist_Settings *settings)
{
    settings->chat_width = fit(settings->chat_width, zist_chat_width_range);
    settings->chat_font = fit(settings->chat_font, zist_chat_font_range);
    settings->chat_line = fit(settings->chat_line, zist_chat_line_range);
    settings->chat_spacing = fit(settings->chat_spacing, zist_chat_spacing_range);
    settings->paragraph_spacing = fit(settings->paragraph_spacing, zist_paragraph_spacing_range);
    settings->doc_width = fit(settings->doc_width, zist_doc_width_range);
    settings->doc_font = fit(settings->doc_font, zist_doc_font_range);
    settings->doc_line = fit(settings->doc_line, zist_doc_line_range);
    if ((unsigned)settings->thinking >= ZIST_THINKING_COUNT) settings->thinking = ZIST_THINKING_COLLAPSED;
}

/** Open ~/ as a project so its data files can be read and written. */
static bool open_home(Zist_Project *home)
{
    char buffer[1024];
    size_t size = sizeof(buffer);
    if (uv_os_homedir(buffer, &size) < 0) return false;
    memset(home, 0, sizeof(*home));
    uv_fs_t request;
    if (uv_fs_realpath(NULL, &request, buffer, NULL) < 0) return false;
    size_t length = strlen(request.ptr) + 1;
    home->root = malloc(length);
    if (home->root) memcpy(home->root, request.ptr, length);
    uv_fs_req_cleanup(&request);
    return home->root != NULL;
}

/** Read an integer member, keeping the current value when it is missing or not a number. */
static void read_int(yyjson_val *root, const char *key, int *value)
{
    yyjson_val *item = yyjson_obj_get(root, key);
    if (yyjson_is_int(item)) *value = (int)yyjson_get_int(item);
}

/** Read a boolean member, keeping the current value when it is missing or not a boolean. */
static void read_bool(yyjson_val *root, const char *key, bool *value)
{
    yyjson_val *item = yyjson_obj_get(root, key);
    if (yyjson_is_bool(item)) *value = yyjson_get_bool(item);
}

void zist_settings_load(Zist_Settings *settings)
{
    zist_settings_defaults(settings);
    Zist_Project home;
    if (!open_home(&home)) return;
    char *json = zist_project_read_data(&home, settings_file);
    yyjson_doc *doc = json ? yyjson_read(json, strlen(json), 0) : NULL;
    yyjson_val *root = yyjson_doc_get_root(doc);
    if (yyjson_is_obj(root)) {
        read_int(root, "chatWidth", &settings->chat_width);
        read_int(root, "chatFont", &settings->chat_font);
        read_int(root, "chatLine", &settings->chat_line);
        read_int(root, "chatSpacing", &settings->chat_spacing);
        read_int(root, "paragraphSpacing", &settings->paragraph_spacing);
        read_int(root, "docWidth", &settings->doc_width);
        read_int(root, "docFont", &settings->doc_font);
        read_int(root, "docLine", &settings->doc_line);
        int thinking = settings->thinking;
        read_int(root, "thinking", &thinking);
        settings->thinking = (Zist_ThinkingMode)thinking;
        read_bool(root, "toolsExpanded", &settings->tools_expanded);
        read_bool(root, "showUsage", &settings->show_usage);
        read_bool(root, "autoApprove", &settings->auto_approve);
    }
    yyjson_doc_free(doc);
    free(json);
    free(home.root);
    zist_settings_clamp(settings);
}

bool zist_settings_save(const Zist_Settings *settings)
{
    Zist_Project home;
    if (!open_home(&home)) return false;
    yyjson_mut_doc *doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *root = doc ? yyjson_mut_obj(doc) : NULL;
    char *json = NULL;
    if (root) {
        yyjson_mut_doc_set_root(doc, root);
        if (yyjson_mut_obj_add_uint(doc, root, "version", 1) &&
            yyjson_mut_obj_add_int(doc, root, "chatWidth", settings->chat_width) &&
            yyjson_mut_obj_add_int(doc, root, "chatFont", settings->chat_font) &&
            yyjson_mut_obj_add_int(doc, root, "chatLine", settings->chat_line) &&
            yyjson_mut_obj_add_int(doc, root, "chatSpacing", settings->chat_spacing) &&
            yyjson_mut_obj_add_int(doc, root, "paragraphSpacing", settings->paragraph_spacing) &&
            yyjson_mut_obj_add_int(doc, root, "docWidth", settings->doc_width) &&
            yyjson_mut_obj_add_int(doc, root, "docFont", settings->doc_font) &&
            yyjson_mut_obj_add_int(doc, root, "docLine", settings->doc_line) &&
            yyjson_mut_obj_add_int(doc, root, "thinking", settings->thinking) &&
            yyjson_mut_obj_add_bool(doc, root, "toolsExpanded", settings->tools_expanded) &&
            yyjson_mut_obj_add_bool(doc, root, "showUsage", settings->show_usage) &&
            yyjson_mut_obj_add_bool(doc, root, "autoApprove", settings->auto_approve)) {
            json = yyjson_mut_write(doc, YYJSON_WRITE_PRETTY_TWO_SPACES, NULL);
        }
    }
    yyjson_mut_doc_free(doc);
    bool saved = json && zist_project_ensure_directory(&home, ".zist") && zist_project_write_data(&home, settings_file, json);
    free(json);
    free(home.root);
    return saved;
}

/** Round a size scaled by a percent to whole pixels. */
static int scaled(int size, int percent)
{
    return (size * percent + 50) / 100;
}

char *zist_settings_css(const Zist_Settings *settings)
{
    int font = settings->chat_font, line = settings->chat_line;
    int heading[4] = {font * 14 / 10 + 2, font * 12 / 10 + 1, font * 11 / 10, font};
    size_t capacity = 4096;
    char *css = malloc(capacity);
    if (!css) return NULL;
    /* Chat text sits in .zist-chat; the settings page previews it in .zist-preview with the same rules. */
    int length = snprintf(css, capacity,
        ".zist-chat-column, .zist-chat-empty, .zist-chat-box, .zist-preview-box, .zist-set-column { max-width: %dpx; }"
        ".zist-chat-column { gap: %dpx; }"
        ".zist-chat-turn { gap: %dpx; }"
        ".zist-chat-block, .zist-chat-body, .zist-preview-box { gap: %dpx; }"
        ".zist-chat .zist-md-stack, .zist-preview .zist-md-stack { gap: %dpx; }"
        ".zist-chat .zist-md-list, .zist-preview .zist-md-list { gap: %dpx; }"
        ".zist-chat .zist-md-text, .zist-preview .zist-md-text, .zist-chat .zist-md-link, .zist-preview .zist-md-link"
            " { font-size: %dpx; line-height: %dpx; }"
        ".zist-chat .zist-md-text.title1, .zist-preview .zist-md-text.title1 { font-size: %dpx; line-height: %dpx; }"
        ".zist-chat .zist-md-text.title2, .zist-preview .zist-md-text.title2 { font-size: %dpx; line-height: %dpx; }"
        ".zist-chat .zist-md-text.title3, .zist-preview .zist-md-text.title3 { font-size: %dpx; line-height: %dpx; }"
        ".zist-chat .zist-md-text.title4, .zist-preview .zist-md-text.title4 { font-size: %dpx; line-height: %dpx; }"
        ".zist-chat .zist-md-code-text, .zist-preview .zist-md-code-text { font-size: %dpx; line-height: %dpx; }"
        ".zist-chat-user-text { font-size: %dpx; line-height: %dpx; }"
        ".zist-chat-think-text { font-size: %dpx; line-height: %dpx; }",
        settings->chat_width, settings->chat_spacing, settings->chat_spacing, settings->chat_spacing / 3,
        settings->paragraph_spacing, settings->paragraph_spacing / 2 + 1,
        font, scaled(font, line),
        heading[0], scaled(heading[0], line), heading[1], scaled(heading[1], line),
        heading[2], scaled(heading[2], line), heading[3], scaled(heading[3], line),
        font - 2, scaled(font - 2, line), font, scaled(font, line), font - 1, scaled(font - 1, line));
    if (length < 0 || (size_t)length >= capacity) {
        free(css);
        return NULL;
    }
    return css;
}
