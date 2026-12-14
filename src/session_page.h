#pragma once

#include "dialog.h"
#include "memory.h"
#include "sessions.h"

#include <causality.h>

/**
 * The Sessions page: the open project's saved conversations, which can be opened, renamed, or deleted, and the
 * project's memory, whose facts can be added, edited, or removed. It redraws when either store changes.
 */
typedef struct Zist_SessionPage Zist_SessionPage;

/** The owner's handlers for page actions. Strings are borrowed for the duration of each call. */
typedef struct {
    /** Open a saved session, switching to its flow first. */
    void (*open_session)(const char *id, void *context);
    /** Save the conversation and start a new one. */
    void (*new_conversation)(void *context);
    void *context;
} Zist_SessionPageCallbacks;

/** Styles for the page; append them to the window stylesheet. */
extern const char zist_session_page_css[];

/**
 * Build the page at the current UI position.
 * @param sessions Borrowed store; it must outlive the page.
 * @param dialogs  Borrowed dialog service for renames and confirmations.
 */
Zist_SessionPage *zist_session_page_mount(Zist_Sessions *sessions, Zist_Dialogs *dialogs,
                                          const Zist_SessionPageCallbacks *callbacks);

/** Return the page's root div. */
Ca_Div *zist_session_page_div(const Zist_SessionPage *page);

/** Show another project's memory; NULL shows none. The memory is borrowed until the next call. */
void zist_session_page_set_memory(Zist_SessionPage *page, Zist_Memory *memory);

/** Release the page's state; its widgets belong to the window. */
void zist_session_page_destroy(Zist_SessionPage *page);
