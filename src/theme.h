#pragma once

#include "agent.h"

#include <causality.h>
#include <stdint.h>

/** Visual style: the shape of the chrome and controls. Every style comes in each theme. */
typedef enum { ZIST_STYLE_RETRO, ZIST_STYLE_COUNT } Zist_Style;

/** Light or dark colours for a style. */
typedef enum { ZIST_THEME_LIGHT, ZIST_THEME_DARK, ZIST_THEME_COUNT } Zist_Theme;

/** Colours painted from code rather than the stylesheet, for one style and theme. Values are RGBA. */
typedef struct {
    uint32_t tint_base;                 /* Node accents are mixed toward this colour. */
    float tint_amount;                  /* Share of a node accent that is kept; 1 keeps it unchanged. */
    uint32_t running[2], waiting[2];    /* Node border at the dim and bright ends of its pulse. */
    uint32_t blocked, done, failed, bypassed;
    uint32_t wire[2], feedback[2];      /* Wire colour when idle and when fully lit by its source. */
    uint32_t meter_ok, meter_warn, meter_full;
} Zist_Palette;

/** Display names, for the settings page. */
extern const char *const zist_style_names[ZIST_STYLE_COUNT];
extern const char *const zist_theme_names[ZIST_THEME_COUNT];

/** Stable identifiers, for the settings file. */
extern const char *const zist_style_ids[ZIST_STYLE_COUNT];
extern const char *const zist_theme_ids[ZIST_THEME_COUNT];

/**
 * Build the palette variables, window chrome, button, input, and scrollbar styles of a style and theme.
 * Out-of-range values fall back to the first style or theme.
 * @return An owned string, or NULL on allocation failure.
 */
char *zist_theme_css(Zist_Style style, Zist_Theme theme);

/**
 * Build a script that sets the palette variables and colour scheme on a web page's root element.
 * @return An owned string, or NULL on allocation failure.
 */
char *zist_theme_web_script(Zist_Style style, Zist_Theme theme);

/** Return the code-painted colours of a style and theme. Out-of-range values fall back to the first. */
const Zist_Palette *zist_theme_palette(Zist_Style style, Zist_Theme theme);

/**
 * Blend two RGBA colours channel by channel.
 * @param amount 0 returns from, 1 returns to; values outside are clamped.
 */
uint32_t zist_theme_mix(uint32_t from, uint32_t to, float amount);

/** Adapt a pastel node accent to the palette's surfaces. */
uint32_t zist_theme_tint(const Zist_Palette *palette, uint32_t accent);

/** Return the icon that stands for a provider wherever its agents are shown. */
const char *zist_provider_icon(Zist_AgentProvider provider);

/**
 * Enable or disable a button and restyle it immediately.
 * Causality resolves :disabled only when a node is rebuilt, so runtime changes carry a `disabled` class.
 * @param button  Button to update.
 * @param style   Base class list without the state class, at most 96 bytes.
 * @param enabled Whether the button accepts input.
 */
void zist_button_set_enabled(Ca_Button *button, const char *style, bool enabled);
