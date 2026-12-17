#include "cursor_usage.h"

#include "agent_internal.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <uv.h>

/** What the reader waits for the screen to show next. */
typedef enum {
    WAIT_INPUT,   /* The prompt accepts keys. */
    WAIT_MENU,    /* The command menu has the usage command selected. */
    WAIT_REPORT   /* The usage report, or the reason there is none. */
} Stage;

struct Zist_CursorUsageReader {
    Zist_CliProcess *process;
    Stage stage;
    char *screen;   /* Everything drawn since the last key press. */
    size_t length;
    char *chats;    /* Where the CLI stores the empty chat that every start creates. */
    void (*done)(const Zist_CursorUsage *, void *);
    void *context;
};

enum { COLUMNS = 120, ROWS = 50, SCREEN_LIMIT = 1024 * 1024 };

static const char input_ready[] = "\x1b[?2004h";  /* Bracketed paste is turned on together with key input. */
static const char command[] = "/usage";
static const char command_summary[] = "Show plan and on-demand usage";
static const char report_end[] = "Esc to close";

static const char *const failures[] = {
    "Usage details are not available", "Enterprise spend details are not available", "Failed to load usage data",
    "Not logged in",
};

/** Copy drawn text without its control sequences, or NULL on allocation failure. */
static char *plain_text(const char *screen)
{
    char *text = malloc(strlen(screen) + 1), *end = text;
    if (!text) return NULL;
    while (*screen) {
        if (*screen != '\x1b') {
            if (*screen != '\r') *end++ = *screen;
            ++screen;
            continue;
        }
        ++screen;
        if (*screen == '[') {
            ++screen;
            while (*screen && (*screen < '@' || *screen > '~')) ++screen;
            if (*screen) ++screen;
        } else if (*screen == ']') {
            while (*screen && *screen != '\a' && !(screen[0] == '\x1b' && screen[1] == '\\')) ++screen;
            if (*screen) screen += *screen == '\a' ? 1 : 2;
        } else if (*screen) {
            ++screen;
        }
    }
    *end = '\0';
    return text;
}

/** Split off the next line, without its surrounding spaces, or return NULL at the end of the text. */
static char *next_line(char **text)
{
    char *line = *text;
    if (!line) return NULL;
    char *end = strchr(line, '\n');
    *text = end ? end + 1 : NULL;
    if (!end) end = line + strlen(line);
    while (end > line && end[-1] == ' ') --end;
    *end = '\0';
    return line + strspn(line, " ");
}

/** Return the value after a row's label, or NULL if the line is another row. */
static char *row_value(char *line, const char *label)
{
    size_t length = strlen(label);
    return !strncmp(line, label, length) && line[length] == ' ' ? line + length + strspn(line + length, " ") : NULL;
}

/** Store a row's percentage if the line is that row. */
static void read_percentage(char *line, const char *label, double *used)
{
    const char *value = row_value(line, label);
    char *end;
    if (!value || *value < '0' || *value > '9') return;
    double percentage = strtod(value, &end);
    if (!strncmp(end, "% used", 6)) *used = percentage;
}

bool zist_cursor_usage_parse(const char *screen, Zist_CursorUsage *usage)
{
    *usage = (Zist_CursorUsage){.included = NAN, .automatic = NAN, .api = NAN};
    char *text = plain_text(screen), *rest = text, *line;
    bool spending = false;  /* The line after the on-demand row that says how it is limited is still due. */
    while ((line = next_line(&rest))) {
        char *resets = strstr(line, "Resets ");
        if (resets) snprintf(usage->resets, sizeof(usage->resets), "%s", resets + strlen("Resets "));
        read_percentage(line, "Included", &usage->included);
        read_percentage(line, "Auto", &usage->automatic);
        read_percentage(line, "API", &usage->api);
        char *spent = row_value(line, "On-Demand");
        if (spent) {
            size_t length = 0;
            while (spent[length] >= ' ' && spent[length] <= '~') ++length;  /* The meter is drawn with other characters. */
            while (length && spent[length - 1] == ' ') --length;
            snprintf(usage->on_demand, sizeof(usage->on_demand), "%.*s", (int)length, spent);
            spending = length > 0;
        } else if (spending && *line) {
            size_t length = strlen(usage->on_demand);
            snprintf(usage->on_demand + length, sizeof(usage->on_demand) - length, " · %s", line);
            spending = false;
        }
    }
    free(text);
    return !isnan(usage->included) || !isnan(usage->automatic) || !isnan(usage->api);
}

/** Report whether the command menu is open with the usage command selected, so that Enter runs it. */
static bool command_selected(char *text)
{
    static const char marker[] = "\xe2\x86\x92";
    char *line;
    while ((line = next_line(&text))) {
        if (strncmp(line, marker, strlen(marker))) continue;
        line += strlen(marker);
        const char *summary = row_value(line + strspn(line, " "), command);
        if (summary && !strcmp(summary, command_summary)) return true;
    }
    return false;
}

/** Delete a folder of the reader's own with everything in it. Links are removed, not followed. */
static void remove_tree(const char *path)
{
    uv_fs_t scan, call;
    uv_dirent_t entry;
    if (uv_fs_scandir(NULL, &scan, path, 0, NULL) >= 0) {
        while (uv_fs_scandir_next(&scan, &entry) != UV_EOF) {
            char *child = NULL;
            size_t length = 0;
            zist_agent_append(&child, &length, path);
            zist_agent_append(&child, &length, "/");
            zist_agent_append(&child, &length, entry.name);
            if (!child) continue;
            if (entry.type == UV_DIRENT_DIR) {
                remove_tree(child);
            } else {
                uv_fs_unlink(NULL, &call, child, NULL);
                uv_fs_req_cleanup(&call);
            }
            free(child);
        }
        uv_fs_rmdir(NULL, &call, path, NULL);
        uv_fs_req_cleanup(&call);
    }
    uv_fs_req_cleanup(&scan);
}

void zist_cursor_usage_cancel(Zist_CursorUsageReader *reader)
{
    if (!reader) return;
    zist_cli_stop(reader->process, true);
    if (reader->chats) remove_tree(reader->chats);
    free(reader->chats);
    free(reader->screen);
    free(reader);
}

/** Release the reader, then hand over its result. */
static void finish(Zist_CursorUsageReader *reader, const Zist_CursorUsage *usage)
{
    void (*done)(const Zist_CursorUsage *, void *) = reader->done;
    void *context = reader->context;
    zist_cursor_usage_cancel(reader);
    done(usage, context);
}

/** Press keys and wait for what they bring up, forgetting what was drawn before. */
static bool press(Zist_CursorUsageReader *reader, const char *keys, Stage next)
{
    free(reader->screen);
    reader->screen = NULL;
    reader->length = 0;
    reader->stage = next;
    return zist_cli_type(reader->process, keys);
}

/** Follow the screen: open the command menu, run the command, and read its report. */
static void drawn(const char *output, void *context)
{
    Zist_CursorUsageReader *reader = context;
    zist_agent_append(&reader->screen, &reader->length, output);
    char *text = reader->screen && reader->length < SCREEN_LIMIT ? plain_text(reader->screen) : NULL;
    bool going = text != NULL;
    Zist_CursorUsage usage;
    if (going && reader->stage == WAIT_INPUT) {
        if (strstr(reader->screen, input_ready)) going = press(reader, command, WAIT_MENU);
    } else if (going && reader->stage == WAIT_MENU) {
        if (command_selected(text)) going = press(reader, "\r", WAIT_REPORT);
    } else if (going) {
        if (strstr(text, report_end)) {
            bool shown = zist_cursor_usage_parse(reader->screen, &usage);
            free(text);
            finish(reader, shown ? &usage : NULL);
            return;
        }
        for (size_t i = 0; going && i < sizeof(failures) / sizeof(failures[0]); ++i) going = !strstr(text, failures[i]);
    }
    free(text);
    if (!going) finish(reader, NULL);
}

/** Give up when the CLI exits or runs into the startup timeout before the report. */
static void ended(int status, void *context)
{
    (void)status;
    finish(context, NULL);
}

Zist_CursorUsageReader *zist_cursor_usage_read(const char *executable, const char *config, const char *data,
                                              void (*done)(const Zist_CursorUsage *, void *), void *context)
{
    Zist_CursorUsageReader *reader = calloc(1, sizeof(*reader));
    if (!reader) return NULL;
    reader->done = done;
    reader->context = context;
    size_t length = 0;
    zist_agent_append(&reader->chats, &length, config);
    zist_agent_append(&reader->chats, &length, "/chats");
    const Zist_CliVariable variables[] = {
        {"CURSOR_CONFIG_DIR", config}, {"CURSOR_DATA_DIR", data}, {"TERM", "xterm-256color"}, {NULL, NULL},
    };
    char *file = zist_agent_copy(executable);
    char *args[] = {file, "--trust", "--disable-auto-update", NULL};
    if (file && reader->chats) {
        reader->process = zist_cli_start_terminal(file, args, config, variables, COLUMNS, ROWS, drawn, ended, reader);
    }
    free(file);
    if (reader->process) return reader;
    zist_cursor_usage_cancel(reader);
    return NULL;
}
