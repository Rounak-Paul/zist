#pragma once

#include "theme.h"

#include <causality.h>
#include <stdint.h>

typedef struct Zist_DocumentEditor Zist_DocumentEditor;

typedef enum {
    ZIST_DOC_READY, ZIST_DOC_FAILED, ZIST_DOC_CHANGE, ZIST_DOC_SAVE,
    ZIST_DOC_CLOSE_TAB, ZIST_DOC_CLOSE_WINDOW, ZIST_DOC_LINK, ZIST_DOC_IMAGE,
} Zist_DocumentEvent;

/** Report a typed event from the continuous note editor. Text is borrowed for the call. */
typedef void (*Zist_DocumentEventFn)(Zist_DocumentEvent event, uint32_t id,
                                    const char *text, bool wiki, void *context);

/** Create the document-editor bridge for the central workspace. */
Zist_DocumentEditor *zist_document_editor_create(Ca_Window *window, Zist_DocumentEventFn on_event, void *context);

/** Mount the embedded editor inside the current Causality parent. */
bool zist_document_editor_mount(Zist_DocumentEditor *editor);

/** Report whether the embedded editor can receive messages. */
bool zist_document_editor_ready(const Zist_DocumentEditor *editor);

/** Set the text column's width, the text size, and the line height as a percent of it. Applies once the editor is ready. */
void zist_document_editor_set_style(Zist_DocumentEditor *editor, int width, int font, int line_percent);

/** Colour the editor with a style's light or dark palette. Applies once the editor is ready. */
void zist_document_editor_set_theme(Zist_DocumentEditor *editor, Zist_Style style, Zist_Theme theme);

/** Open or restore a document, using its filename to choose syntax highlighting. */
bool zist_document_editor_open(Zist_DocumentEditor *editor, uint32_t id, const char *filename,
                               const char *text, bool markdown, bool read_only);

/** Return the image data associated with a request, or an empty URI when unavailable. */
void zist_document_editor_image(Zist_DocumentEditor *editor, uint32_t id, const char *target,
                                bool wiki, const char *uri);

/** Request the exact current text for a save or close action. */
bool zist_document_editor_snapshot(Zist_DocumentEditor *editor, uint32_t id, Zist_DocumentEvent action);

/** Remove a closed note and its undo history from the embedded editor. */
void zist_document_editor_drop(Zist_DocumentEditor *editor, uint32_t id);

/** Release the bridge after the Causality instance is destroyed. */
void zist_document_editor_destroy(Zist_DocumentEditor *editor);
