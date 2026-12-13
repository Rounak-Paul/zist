#pragma once

#include "settings.h"

#include <causality.h>

typedef struct Zist_SettingsPage Zist_SettingsPage;

/** The owner's reaction to an edit. Called after every change to the settings the page was given. */
typedef struct {
    void (*changed)(void *context);
    void *context;
} Zist_SettingsCallbacks;

/**
 * Mount the settings page in the current UI parent: a section list beside the controls for the selected section.
 * @param settings Edited in place; borrowed for the page's lifetime.
 */
Zist_SettingsPage *zist_settings_page_mount(Zist_Settings *settings, const Zist_SettingsCallbacks *callbacks);

/** Return the page container. */
Ca_Div *zist_settings_page_div(const Zist_SettingsPage *page);

/** Tell the page it is on screen: the agent CLIs connect the first time the Agents section shows. */
void zist_settings_page_shown(Zist_SettingsPage *page);

/** Report whether the page is waiting on a CLI, so the owner keeps frames coming. */
bool zist_settings_page_pending(const Zist_SettingsPage *page);

/** Redraw the controls after the settings were changed elsewhere. */
void zist_settings_page_refresh(Zist_SettingsPage *page);

/** Disconnect the agent CLIs. Call before the Causality instance is destroyed. */
void zist_settings_page_close(Zist_SettingsPage *page);

/** Release the page after zist_settings_page_close. */
void zist_settings_page_destroy(Zist_SettingsPage *page);

extern const char zist_settings_page_css[];
