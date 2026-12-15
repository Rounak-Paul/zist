#pragma once

#include "theme.h"

#include <causality.h>

typedef struct Zist_AgentPanel Zist_AgentPanel;

/** Create the panel for the installed agent CLIs. No CLI is started until zist_agent_panel_start. */
Zist_AgentPanel *zist_agent_panel_create(void);

/** Locate the installed CLIs and connect to each one for its account, models, and usage. Safe to call again. */
void zist_agent_panel_start(Zist_AgentPanel *panel);

/**
 * Draw one card per supported CLI in the current builder. Call from a builder owned by zist_agent_panel_set_view.
 * @param palette Colours of the current theme, for the usage meters.
 */
void zist_agent_panel_draw(Zist_AgentPanel *panel, const Zist_Palette *palette);

/** Choose the div that is rebuilt whenever a card's state changes. */
void zist_agent_panel_set_view(Zist_AgentPanel *panel, Ca_Div *view);

/** Report whether a CLI is still connecting or fetching usage, so the owner keeps frames coming. */
bool zist_agent_panel_pending(const Zist_AgentPanel *panel);

/** Disconnect every CLI. Call before the Causality instance is destroyed. */
void zist_agent_panel_close(Zist_AgentPanel *panel);

/** Release the panel after zist_agent_panel_close. */
void zist_agent_panel_destroy(Zist_AgentPanel *panel);

extern const char zist_agent_panel_css[];
