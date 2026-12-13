#pragma once

#include <causality.h>

/**
 * Zist's popup system. Every confirmation, message, and name prompt is a small separate Causality
 * window, so it is never clipped by the pane that asked for it. One dialog shows at a time; others wait
 * in a queue. The window is styled by the application's stylesheet (`zist_dialog_css`).
 */
typedef struct Zist_Dialogs Zist_Dialogs;

/**
 * Receive the outcome. Called once per dialog.
 * @param confirmed Whether the primary button (or Enter) was used. False for Cancel, Escape, or closing.
 * @param text      For a prompt, the entered text (borrowed for the call); otherwise NULL.
 * @return For a confirmed prompt, an error to show in the dialog, which then stays open. Otherwise NULL.
 */
typedef const char *(*Zist_DialogResultFn)(bool confirmed, const char *text, void *context);

/** What to show. Strings are copied, so they may be freed once zist_dialog_show returns. */
typedef struct {
    const char *title;       /* Window title; NULL is "Zist". */
    const char *heading;     /* Optional bold line above the message. */
    const char *message;     /* Wrapped body text. */
    const char *detail;      /* Optional dimmer text below the message. */
    const char *confirm;     /* Primary button label; NULL is "OK". */
    const char *cancel;      /* Secondary button label; NULL shows only the primary button (a notice). */
    bool danger;             /* Style the primary button as destructive. */
    bool prompt;             /* Show a text field. */
    const char *text;        /* Prompt's initial text. */
    const char *placeholder; /* Prompt's placeholder. */
    size_t max_length;       /* Prompt's byte limit; 0 is 128. */
    Zist_DialogResultFn on_result;
    void *context;
} Zist_DialogDesc;

/** Create the dialog service for an instance. */
Zist_Dialogs *zist_dialogs_create(Ca_Instance *instance);

/** Show a dialog now, or after the ones already waiting. Returns false when it could not be created. */
bool zist_dialog_show(Zist_Dialogs *dialogs, const Zist_DialogDesc *desc);

/** Open the next waiting dialog once the previous window is gone; call every tick. */
void zist_dialogs_tick(Zist_Dialogs *dialogs);

/** Report whether a dialog is open or waiting. */
bool zist_dialogs_active(const Zist_Dialogs *dialogs);

/** Handle Enter and Escape for a dialog window. Returns whether the event belonged to one. */
bool zist_dialogs_key(Zist_Dialogs *dialogs, const Ca_Event *event);

/** Dismiss every dialog without reporting results; call before the instance is destroyed. */
void zist_dialogs_close(Zist_Dialogs *dialogs);

/** Free the service. */
void zist_dialogs_destroy(Zist_Dialogs *dialogs);

extern const char zist_dialog_css[];
