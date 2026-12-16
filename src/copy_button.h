#pragma once

#include <causality.h>

/** Draw a small icon button that copies something. Its handler calls zist_copy_text. */
void zist_copy_button(const char *tooltip, Ca_ClickFn on_click, void *context);

/** Put text on the clipboard and flash the button that asked for it. Empty text is ignored. */
void zist_copy_text(Ca_Window *window, Ca_Button *button, const char *text);

extern const char zist_copy_button_css[];
