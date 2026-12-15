#include "document_editor.h"
#include "project.h"

#include <ca_webview.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <yyjson.h>

#include "editor_page.h"

struct Zist_DocumentEditor {
    Ca_WebView *view;
    Ca_Window *window;
    Zist_DocumentEventFn on_event;
    void *context;
    bool ready;
};

static void copy_code(Zist_DocumentEditor *editor, uint32_t id, uint32_t request, const char *text);

/** Limit the embedded editor to the application document it loaded. */
static bool allow_navigation(Ca_WebView *view, const char *url, void *context)
{
    (void)view;
    (void)context;
    return !url || !*url || !strcmp(url, "about:blank") || !strcmp(url, "file:///");
}

/** Decode the fixed set of snapshot actions understood by the editor. */
static Zist_DocumentEvent snapshot_action(const char *action)
{
    if (action && !strcmp(action, "save")) return ZIST_DOC_SAVE;
    if (action && !strcmp(action, "close-tab")) return ZIST_DOC_CLOSE_TAB;
    if (action && !strcmp(action, "close-window")) return ZIST_DOC_CLOSE_WINDOW;
    return ZIST_DOC_CHANGE;
}

/** Decode bridge messages and report only validated document events to the workspace. */
static void web_event(Ca_WebView *view, const Ca_WebViewEvent *event, void *context)
{
    Zist_DocumentEditor *editor = context;
    if (editor->view != view) return;
    if (event->type == CA_WEBVIEW_EVENT_LOAD_FAILED || event->type == CA_WEBVIEW_EVENT_PROCESS_TERMINATED) {
        editor->ready = false;
        editor->on_event(ZIST_DOC_FAILED, 0, NULL, false, editor->context);
        return;
    }
    if (event->type != CA_WEBVIEW_EVENT_MESSAGE || !event->detail) return;
    size_t length = strlen(event->detail);
    if (length > ZIST_FILE_VIEW_LIMIT * 6 + 256) return;
    yyjson_doc *message = yyjson_read(event->detail, length, 0);
    yyjson_val *root = yyjson_doc_get_root(message);
    const char *type = yyjson_get_str(yyjson_obj_get(root, "type"));
    uint64_t id = yyjson_get_uint(yyjson_obj_get(root, "id"));
    if (type && !strcmp(type, "ready")) {
        editor->ready = true;
        editor->on_event(ZIST_DOC_READY, 0, NULL, false, editor->context);
    } else if (type && id && id <= UINT32_MAX && editor->ready) {
        bool link = !strcmp(type, "link");
        bool image = !strcmp(type, "image");
        bool snapshot = !strcmp(type, "snapshot");
        bool copy = !strcmp(type, "copy-code");
        yyjson_val *value = yyjson_obj_get(root, link || image ? "target" : "text");
        const char *text = yyjson_get_str(value);
        size_t size = yyjson_get_len(value);
        if (copy && text && size <= ZIST_FILE_VIEW_LIMIT && size == strlen(text)) {
            uint64_t request = yyjson_get_uint(yyjson_obj_get(root, "request"));
            if (request && request <= UINT32_MAX) copy_code(editor, (uint32_t)id, (uint32_t)request, text);
        } else if (text && size <= ZIST_DOCUMENT_LIMIT && size == strlen(text) &&
            (link || image || snapshot || !strcmp(type, "change"))) {
            Zist_DocumentEvent kind = link ? ZIST_DOC_LINK : image ? ZIST_DOC_IMAGE : snapshot ?
                snapshot_action(yyjson_get_str(yyjson_obj_get(root, "action"))) : ZIST_DOC_CHANGE;
            editor->on_event(kind, (uint32_t)id, text, yyjson_get_bool(yyjson_obj_get(root, "wiki")), editor->context);
        }
    }
    yyjson_doc_free(message);
}

/** Send a prepared message and release its JSON storage. */
static bool send_message(Zist_DocumentEditor *editor, yyjson_mut_doc *json, bool valid)
{
    char *payload = valid ? yyjson_mut_write(json, 0, NULL) : NULL;
    bool sent = payload && ca_webview_post_message(editor->view, payload);
    free(payload);
    yyjson_mut_doc_free(json);
    return sent;
}

/** Create a bridge message with its common type and document ID. */
static yyjson_mut_doc *new_message(const Zist_DocumentEditor *editor, const char *type, uint32_t id,
                                  yyjson_mut_val **root)
{
    if (!editor->ready) return NULL;
    yyjson_mut_doc *json = yyjson_mut_doc_new(NULL);
    if (!json) return NULL;
    *root = yyjson_mut_obj(json);
    if (!*root || !yyjson_mut_obj_add_str(json, *root, "type", type) ||
        !yyjson_mut_obj_add_uint(json, *root, "id", id)) {
        yyjson_mut_doc_free(json);
        return NULL;
    }
    yyjson_mut_doc_set_root(json, *root);
    return json;
}

/** Write the code to the native clipboard and acknowledge the originating button. */
static void copy_code(Zist_DocumentEditor *editor, uint32_t id, uint32_t request, const char *text)
{
    ca_clipboard_set_text(editor->window, text);
    yyjson_mut_val *root;
    yyjson_mut_doc *json = new_message(editor, "copied", id, &root);
    if (json) send_message(editor, json, yyjson_mut_obj_add_uint(json, root, "request", request));
}

Zist_DocumentEditor *zist_document_editor_create(Ca_Window *window, Zist_DocumentEventFn on_event, void *context)
{
    Zist_DocumentEditor *editor = calloc(1, sizeof(*editor));
    if (!editor) return NULL;
    editor->window = window;
    editor->on_event = on_event;
    editor->context = context;
    return editor;
}

bool zist_document_editor_mount(Zist_DocumentEditor *editor)
{
    editor->view = ca_webview(&(Ca_WebViewDesc){.html = (const char *)zist_document_html,
        .on_navigate = allow_navigation, .on_event = web_event, .user_data = editor});
    return editor->view != NULL;
}

bool zist_document_editor_ready(const Zist_DocumentEditor *editor)
{
    return editor->ready;
}

void zist_document_editor_set_style(Zist_DocumentEditor *editor, int width, int font, int line_percent)
{
    if (!editor->view || !editor->ready) return;
    char script[320];
    snprintf(script, sizeof(script),
             "{const s=document.documentElement.style;s.setProperty('--zist-doc-width','%dpx');"
             "s.setProperty('--zist-doc-size','%dpx');s.setProperty('--zist-doc-line','%.2f');}",
             width, font, (double)line_percent / 100.0);
    ca_webview_eval(editor->view, script, NULL, NULL);
}

void zist_document_editor_set_theme(Zist_DocumentEditor *editor, Zist_Style style, Zist_Theme theme)
{
    if (!editor->view || !editor->ready) return;
    char *script = zist_theme_web_script(style, theme);
    if (!script) return;
    ca_webview_eval(editor->view, script, NULL, NULL);
    free(script);
}

bool zist_document_editor_open(Zist_DocumentEditor *editor, uint32_t id, const char *filename,
                               const char *text, bool markdown, bool read_only)
{
    yyjson_mut_val *root;
    yyjson_mut_doc *json = new_message(editor, "open", id, &root);
    if (!json) return false;
    bool valid = yyjson_mut_obj_add_str(json, root, "filename", filename) &&
        yyjson_mut_obj_add_str(json, root, "text", text) &&
        yyjson_mut_obj_add_uint(json, root, "limit", ZIST_DOCUMENT_LIMIT) &&
        yyjson_mut_obj_add_bool(json, root, "markdown", markdown) &&
        yyjson_mut_obj_add_bool(json, root, "readOnly", read_only);
    return send_message(editor, json, valid);
}

void zist_document_editor_image(Zist_DocumentEditor *editor, uint32_t id, const char *target,
                                bool wiki, const char *uri)
{
    yyjson_mut_val *root;
    yyjson_mut_doc *json = new_message(editor, "image", id, &root);
    if (!json) return;
    bool valid = yyjson_mut_obj_add_str(json, root, "target", target) &&
        yyjson_mut_obj_add_bool(json, root, "wiki", wiki) && yyjson_mut_obj_add_str(json, root, "uri", uri ? uri : "");
    send_message(editor, json, valid);
}

bool zist_document_editor_snapshot(Zist_DocumentEditor *editor, uint32_t id, Zist_DocumentEvent action)
{
    const char *name = action == ZIST_DOC_SAVE ? "save" : action == ZIST_DOC_CLOSE_TAB ?
                       "close-tab" : action == ZIST_DOC_CLOSE_WINDOW ? "close-window" : NULL;
    if (!name) return false;
    yyjson_mut_val *root;
    yyjson_mut_doc *json = new_message(editor, "snapshot", id, &root);
    return json && send_message(editor, json, yyjson_mut_obj_add_str(json, root, "action", name));
}

void zist_document_editor_drop(Zist_DocumentEditor *editor, uint32_t id)
{
    yyjson_mut_val *root;
    yyjson_mut_doc *json = new_message(editor, "drop", id, &root);
    if (json) send_message(editor, json, true);
}

void zist_document_editor_destroy(Zist_DocumentEditor *editor)
{
    free(editor);
}
