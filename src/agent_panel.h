#pragma once

#include <causality.h>

typedef struct Zist_AgentPanel Zist_AgentPanel;

/** Build the detected-agent panel and connect its cards to their CLI sessions. */
Zist_AgentPanel *zist_show_agent_panel(Ca_Window *window);

/** Disconnect the panel's agents and release its card state after the window is closed. */
void zist_close_agent_panel(Zist_AgentPanel *panel);
