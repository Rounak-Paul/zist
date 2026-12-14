#pragma once

#include "dialog.h"
#include "sessions.h"

#include <causality.h>

/**
 * The Sessions tab of the navigation pane: the open project's saved conversations, newest first, filtered by a search
 * over titles, flows, and messages. Clicking a conversation opens it in the chat; each can be renamed or deleted.
 * The list redraws when the store changes; the search text survives pane rebuilds.
 */
typedef struct Zist_SessionPanel Zist_SessionPanel;

/** The owner's handlers for panel actions. Strings are borrowed for the duration of each call. */
typedef struct {
    /** Open a saved session in the chat. */
    void (*open_session)(const char *id, void *context);
    /** Save the conversation and start a new one. */
    void (*new_conversation)(void *context);
    /** Show the project's memory. */
    void (*show_memory)(void *context);
    void *context;
} Zist_SessionPanelCallbacks;

/** Styles for the panel; append them to the window stylesheet. */
extern const char zist_session_panel_css[];

/**
 * Create the panel and start observing the store. It draws nothing until mounted.
 * @param sessions Borrowed store; it must outlive the panel.
 * @param dialogs  Borrowed dialog service for renames and confirmations.
 */
Zist_SessionPanel *zist_session_panel_create(Zist_Sessions *sessions, Zist_Dialogs *dialogs,
                                             const Zist_SessionPanelCallbacks *callbacks);

/**
 * Draw the panel in the current UI parent when mount is true. Call with false whenever the widgets drawn last time
 * are about to be destroyed, so the panel stops updating them.
 * @param focus Put the cursor in the search field.
 */
void zist_session_panel_mount(Zist_SessionPanel *panel, bool mount, bool focus);

/** Release the panel's state; its widgets belong to the window. */
void zist_session_panel_destroy(Zist_SessionPanel *panel);
