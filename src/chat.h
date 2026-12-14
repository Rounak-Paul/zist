#pragma once

#include "markdown.h"
#include "runner.h"
#include "settings.h"

#include <causality.h>

typedef struct Zist_Chat Zist_Chat;

/** The owner's handlers for chat actions. */
typedef struct {
    /** Open a link from a reply. */
    Zist_MarkdownOpenFn open_link;
    /** Open the flow switcher. */
    void (*open_flows)(void *context);
    /** Save the conversation and start a new one. */
    void (*new_conversation)(void *context);
    /** Show the project's saved sessions. */
    void (*show_sessions)(void *context);
    /** Make a flow active by name so a run that went through it can resume. Returns false when it cannot. */
    bool (*activate_flow)(const char *name, void *context);
    /** Move an agent node to another provider so a paused run can continue there. Returns false when it cannot. */
    bool (*switch_provider)(const char *node, Zist_AgentProvider provider, void *context);
    void *context;
} Zist_ChatCallbacks;

/**
 * Mount the chat page in the current UI parent and observe the runner.
 * @param workflow Workflow sent with each message; borrowed for the chat's lifetime.
 * @param settings Preferences for how replies are drawn; borrowed for the chat's lifetime.
 */
Zist_Chat *zist_chat_mount(Ca_Window *window, Zist_Runner *runner, const Zist_Workflow *workflow,
                           const Zist_Settings *settings, const Zist_ChatCallbacks *callbacks);

/** Redraw the transcript after the settings changed. */
void zist_chat_settings_changed(Zist_Chat *chat);

/** Follow a flow rename in the transcript's flow markers. */
void zist_chat_rename_flow(Zist_Chat *chat, const char *previous, const char *name);

/** Show the active flow's name in the composer and empty state. */
void zist_chat_set_flow(Zist_Chat *chat, const char *name);

/** Return the chat page container. */
Ca_Div *zist_chat_page(const Zist_Chat *chat);

/**
 * Add files to the composer's attachments, skipping ones already attached. An unreadable file or one past
 * ZIST_ATTACHMENT_COUNT_LIMIT is reported in the composer.
 * @param paths Absolute UTF-8 paths, borrowed for the call.
 */
void zist_chat_attach(Zist_Chat *chat, const char *const *paths, size_t count);

/** Close the image viewer. Returns false when it was not open. */
bool zist_chat_close_viewer(Zist_Chat *chat);

/** Send the composer's text and attachments through the workflow. */
void zist_chat_send(Zist_Chat *chat);

/** Pause the running message; it can be resumed or discarded from the chat. */
void zist_chat_stop(Zist_Chat *chat);

/** Continue a paused message, or retry the failed steps of the last one. */
void zist_chat_resume(Zist_Chat *chat);

/** Discard the transcript and the composer's state. The runner clears it by itself when its conversation ends. */
void zist_chat_clear(Zist_Chat *chat);

/** Refresh the composer's summary after the workflow changed. */
void zist_chat_workflow_changed(Zist_Chat *chat);

/**
 * Keep the transcript pinned to the newest output while following, and track the viewer's size.
 * @return True while images are still decoding, so the caller keeps frames coming.
 */
bool zist_chat_tick(Zist_Chat *chat);

/** Release the image textures and the file browser. Call before the Causality instance is destroyed. */
void zist_chat_close(Zist_Chat *chat);

/**
 * Release the transcript, closing first if zist_chat_close was not called. The runner must be destroyed first or
 * outlive no further events.
 */
void zist_chat_destroy(Zist_Chat *chat);

extern const char zist_chat_css[];
