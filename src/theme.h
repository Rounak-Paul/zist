#pragma once

#include <causality.h>

/** Shared palette variables and the window chrome, button, input, and scrollbar styles. */
extern const char zist_theme_css[];

/**
 * Enable or disable a button and restyle it immediately.
 * Causality resolves :disabled only when a node is rebuilt, so runtime changes carry a `disabled` class.
 * @param button  Button to update.
 * @param style   Base class list without the state class, at most 96 bytes.
 * @param enabled Whether the button accepts input.
 */
void zist_button_set_enabled(Ca_Button *button, const char *style, bool enabled);
