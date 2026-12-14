#include "dialog.h"

#include <stdlib.h>
#include <string.h>

const char zist_dialog_css[] =
    /* A cream message card framed in ink, sitting on the peach window body above a row of raised buttons. */
    ".zist-dialog { width: 100%; height: 100%; padding: 14px 16px 14px 16px; gap: 12px; overflow: hidden;"
        " background: var(--zist-surface); }"
    ".zist-dialog-body { width: 100%; flex-grow: 1; flex-basis: 0px; min-height: 0px; padding: 12px; gap: 10px;"
        " border-width: 2px; border-color: var(--zist-ink); background: var(--zist-bg); }"
    ".zist-dialog-heading { width: 100%; color: var(--zist-text); font-size: 14px; font-weight: bold; }"
    ".zist-dialog-message { width: 100%; color: var(--zist-dim); font-size: 12px; }"
    ".zist-dialog-detail { width: 100%; color: var(--zist-muted); font-size: 11px; }"
    ".zist-dialog-error { width: 100%; padding: 4px 8px; border-width: 1px; border-color: var(--zist-danger);"
        " background: var(--zist-danger-soft); color: var(--zist-danger); font-size: 11px; }"
    ".zist-dialog-buttons { width: 100%; flex-shrink: 0; padding: 0px 2px 2px 0px; gap: 10px; justify-content: end; align-items: center; }"
    ".zist-button.solid { height: 28px; min-width: 76px; padding: 0px 14px; justify-content: center; }"
    ".zist-button.solid.primary { border-width: 2px; background: var(--zist-accent-soft); color: var(--zist-text); font-weight: bold; }"
    ".zist-button.solid.primary:hover { background: var(--zist-accent-hover); }"
    ".zist-button.solid.danger { border-width: 2px; background: var(--zist-danger-soft); color: var(--zist-danger); font-weight: bold; }"
    ".zist-button.solid.danger:hover { background: var(--zist-rose); }";

enum {
    DIALOG_WIDTH = 440,
    DIALOG_TITLE_BAR = 34,
    /* About 380 px of text width inside the framed card; this undercounts so text is never clipped. */
    DIALOG_CHARS_PER_LINE = 46,
    /* The message card's border and padding, above and below its text. */
    DIALOG_FRAME = 2 * (2 + 12),
    DIALOG_INPUT_LIMIT = 128,
};

/** One dialog's copied request and its live state. */
typedef struct {
    char *title, *heading, *message, *detail, *confirm, *cancel, *text, *placeholder, *error;
    bool danger, prompt, delivered;
    size_t max_length;
    Zist_DialogResultFn on_result;
    void *context;
} Entry;

struct Zist_Dialogs {
    Ca_Instance *instance;
    Ca_Window *window;
    Ca_Div *root;
    Ca_TextInput *input;
    Entry *current;
    Ca_DynArray queue;
    bool closing;
};

static char *own(const char *text)
{
    if (!text) return NULL;
    size_t size = strlen(text) + 1;
    char *copy = malloc(size);
    if (copy) memcpy(copy, text, size);
    return copy;
}

static void free_entry(Entry *entry)
{
    if (!entry) return;
    free(entry->title);
    free(entry->heading);
    free(entry->message);
    free(entry->detail);
    free(entry->confirm);
    free(entry->cancel);
    free(entry->text);
    free(entry->placeholder);
    free(entry->error);
    free(entry);
}

/** Copy a request; returns NULL on allocation failure. */
static Entry *make_entry(const Zist_DialogDesc *desc)
{
    Entry *entry = calloc(1, sizeof(*entry));
    if (!entry) return NULL;
    entry->title = own(desc->title ? desc->title : "Zist");
    entry->heading = own(desc->heading);
    entry->message = own(desc->message ? desc->message : "");
    entry->detail = own(desc->detail);
    entry->confirm = own(desc->confirm ? desc->confirm : "OK");
    entry->cancel = own(desc->cancel);
    entry->text = own(desc->prompt ? (desc->text ? desc->text : "") : NULL);
    entry->placeholder = own(desc->placeholder);
    entry->danger = desc->danger;
    entry->prompt = desc->prompt;
    entry->max_length = desc->max_length ? desc->max_length : DIALOG_INPUT_LIMIT;
    entry->on_result = desc->on_result;
    entry->context = desc->context;
    bool failed = !entry->title || !entry->message || !entry->confirm || (desc->heading && !entry->heading) ||
                  (desc->detail && !entry->detail) || (desc->cancel && !entry->cancel) ||
                  (desc->prompt && !entry->text) || (desc->placeholder && !entry->placeholder);
    if (failed) {
        free_entry(entry);
        return NULL;
    }
    return entry;
}

/** Estimate the wrapped line count of text, counting explicit line breaks. */
static int line_count(const char *text)
{
    int lines = 0;
    size_t run = 0;
    for (const char *p = text; ; ++p) {
        if (*p == '\n' || !*p) {
            lines += 1 + (int)(run ? (run - 1) / DIALOG_CHARS_PER_LINE : 0);
            run = 0;
            if (!*p) break;
        } else if (((unsigned char)*p & 0xC0) != 0x80) {
            ++run;
        }
    }
    return lines;
}

/** Size the window to the request so no content is clipped. */
static int dialog_height(const Entry *entry)
{
    /* Window padding, the button row with its shadow allowance, and the gap above it. */
    int height = DIALOG_TITLE_BAR + 14 + 14 + 28 + 2 + 12 + DIALOG_FRAME;
    if (entry->heading) height += 20 + 10;
    if (*entry->message) height += line_count(entry->message) * 18 + 10;
    if (entry->detail) height += line_count(entry->detail) * 16 + 10;
    /* The field, and a one-line validation error in its padded box. */
    if (entry->prompt) height += 28 + 10 + 16 + 10;
    return height < 160 ? 160 : height;
}

static void finish(Zist_Dialogs *dialogs, bool confirmed);

static void confirm_clicked(Ca_Button *button, void *context)
{
    (void)button;
    finish(context, true);
}

static void cancel_clicked(Ca_Button *button, void *context)
{
    (void)button;
    finish(context, false);
}

static void input_changed(Ca_TextInput *input, void *context)
{
    Zist_Dialogs *dialogs = context;
    if (!dialogs->current) return;
    char *text = own(ca_input_text(input));
    if (!text) return;
    free(dialogs->current->text);
    dialogs->current->text = text;
    if (dialogs->current->error) {
        free(dialogs->current->error);
        dialogs->current->error = NULL;
        ca_div_invalidate(dialogs->root);
    }
}

static void input_submitted(Ca_TextInput *input, void *context)
{
    (void)input;
    finish(context, true);
}

/** Draw the current dialog's content. */
static void build(Ca_Div *root, void *context)
{
    (void)root;
    Zist_Dialogs *dialogs = context;
    const Entry *entry = dialogs->current;
    dialogs->input = NULL;
    if (!entry) return;
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-dialog"});
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-dialog-body"});
    if (entry->heading) ca_text(&(Ca_TextDesc){.text = entry->heading, .wrap = true, .style = "zist-dialog-heading"});
    if (*entry->message) ca_text(&(Ca_TextDesc){.text = entry->message, .wrap = true, .style = "zist-dialog-message"});
    if (entry->detail) ca_text(&(Ca_TextDesc){.text = entry->detail, .wrap = true, .style = "zist-dialog-detail"});
    if (entry->prompt) {
        dialogs->input = ca_input(&(Ca_InputDesc){
            .text = entry->text, .placeholder = entry->placeholder, .height = 28, .max_length = entry->max_length,
            .style = "zist-input", .on_change = input_changed, .change_data = dialogs,
            .on_submit = input_submitted, .submit_data = dialogs, .select_on_focus = true,
        });
        if (dialogs->input) ca_input_focus(dialogs->input);
    }
    if (entry->error) ca_text(&(Ca_TextDesc){.text = entry->error, .wrap = true, .style = "zist-dialog-error"});
    ca_div_end();
    ca_div_begin(&(Ca_DivDesc){.style = "zist-dialog-buttons"});
    if (entry->cancel) {
        ca_btn_begin(&(Ca_BtnDesc){.text = entry->cancel, .style = "zist-button solid",
                                   .on_click = cancel_clicked, .click_data = dialogs});
        ca_btn_end();
    }
    ca_btn_begin(&(Ca_BtnDesc){.text = entry->confirm,
        .style = entry->danger ? "zist-button solid danger" : "zist-button solid primary",
        .on_click = confirm_clicked, .click_data = dialogs});
    ca_btn_end();
    ca_div_end();
    ca_div_end();
}

/** Forget the window the framework is about to free; deliver Cancel if the user closed it undecided. */
static void window_closed(Ca_Window *window, void *context)
{
    (void)window;
    Zist_Dialogs *dialogs = context;
    Entry *entry = dialogs->current;
    dialogs->window = NULL;
    dialogs->root = NULL;
    dialogs->input = NULL;
    dialogs->current = NULL;
    if (entry && !entry->delivered && !dialogs->closing && entry->on_result) {
        entry->delivered = true;
        entry->on_result(false, NULL, entry->context);
    }
    free_entry(entry);
    if (!dialogs->closing) ca_instance_request_frame_after(dialogs->instance, 0);
}

/** Report the outcome and close the window. A prompt that the handler rejects stays open with its error. */
static void finish(Zist_Dialogs *dialogs, bool confirmed)
{
    Entry *entry = dialogs->current;
    if (!entry || entry->delivered || !dialogs->window) return;
    if (confirmed && entry->prompt && entry->on_result) {
        const char *error = entry->on_result(true, entry->text, entry->context);
        if (error) {
            free(entry->error);
            entry->error = own(error);
            ca_div_invalidate(dialogs->root);
            return;
        }
        entry->delivered = true;
    } else {
        entry->delivered = true;
        if (entry->on_result) entry->on_result(confirmed, NULL, entry->context);
    }
    ca_window_close(dialogs->window);
}

/** Open the window for the next waiting dialog. */
static bool open_next(Zist_Dialogs *dialogs)
{
    while (dialogs->queue.count) {
        Entry *entry = ((Entry **)dialogs->queue.data)[0];
        ca_dyn_array_erase(&dialogs->queue, 0, 1);
        dialogs->current = entry;
        dialogs->window = ca_window_create(dialogs->instance, &(Ca_WindowDesc){
            .title = entry->title, .width = DIALOG_WIDTH, .height = dialog_height(entry),
            .on_close = window_closed, .on_close_data = dialogs,
        });
        dialogs->root = dialogs->window ? ca_window_content_div(dialogs->window) : NULL;
        if (dialogs->root && ca_div_set_builder(dialogs->root, build, dialogs)) return true;
        if (dialogs->window) ca_window_destroy(dialogs->window);
        dialogs->window = NULL;
        dialogs->root = NULL;
        dialogs->current = NULL;
        if (entry->on_result) entry->on_result(false, NULL, entry->context);
        free_entry(entry);
    }
    return false;
}

Zist_Dialogs *zist_dialogs_create(Ca_Instance *instance)
{
    Zist_Dialogs *dialogs = calloc(1, sizeof(*dialogs));
    if (!dialogs) return NULL;
    dialogs->instance = instance;
    ca_dyn_array_init(&dialogs->queue, sizeof(Entry *));
    return dialogs;
}

bool zist_dialog_show(Zist_Dialogs *dialogs, const Zist_DialogDesc *desc)
{
    if (!dialogs || !desc || dialogs->closing) return false;
    Entry *entry = make_entry(desc);
    if (!entry) return false;
    if (!ca_dyn_array_push(&dialogs->queue, &entry)) {
        free_entry(entry);
        return false;
    }
    if (!dialogs->current) open_next(dialogs);
    return true;
}

void zist_dialogs_tick(Zist_Dialogs *dialogs)
{
    if (dialogs && !dialogs->current && dialogs->queue.count && !dialogs->closing) open_next(dialogs);
}

bool zist_dialogs_active(const Zist_Dialogs *dialogs)
{
    return dialogs && (dialogs->current || dialogs->queue.count);
}

bool zist_dialogs_key(Zist_Dialogs *dialogs, const Ca_Event *event)
{
    if (!dialogs || !dialogs->window || event->window != dialogs->window) return false;
    if (event->key.action != CA_PRESS) return true;
    const Entry *entry = dialogs->current;
    if (event->key.key == CA_KEY_ESCAPE) finish(dialogs, false);
    else if (entry && !entry->prompt && (event->key.key == CA_KEY_ENTER || event->key.key == CA_KEY_KP_ENTER)) {
        finish(dialogs, true);
    }
    return true;
}

void zist_dialogs_close(Zist_Dialogs *dialogs)
{
    if (!dialogs) return;
    dialogs->closing = true;
    for (size_t i = 0; i < dialogs->queue.count; ++i) free_entry(((Entry **)dialogs->queue.data)[i]);
    ca_dyn_array_clear(&dialogs->queue);
    if (dialogs->window) ca_window_destroy(dialogs->window);
}

void zist_dialogs_destroy(Zist_Dialogs *dialogs)
{
    if (!dialogs) return;
    for (size_t i = 0; i < dialogs->queue.count; ++i) free_entry(((Entry **)dialogs->queue.data)[i]);
    ca_dyn_array_destroy(&dialogs->queue);
    free_entry(dialogs->current);
    free(dialogs);
}
