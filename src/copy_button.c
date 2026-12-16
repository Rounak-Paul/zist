#include "copy_button.h"

#include <ca_components.h>
#include <ca_icons.h>

const char zist_copy_button_css[] =
    "@keyframes zist-copied {"
        " from { background: var(--zist-accent); color: var(--zist-raised); }"
        " to { background: var(--zist-accent-soft); color: var(--zist-accent); } }"
    ".zist-copy { width: 20px; height: 20px; flex-shrink: 0; padding: 0px; justify-content: center;"
        " align-items: center; border-width: 0px; border-radius: 2px; background: transparent;"
        " color: var(--zist-muted); font-size: 12px; }"
    ".zist-copy.copied { animation: zist-copied 900ms ease-out; }"
    ".zist-copy:hover { background: var(--zist-hover); color: var(--zist-text); }"
    ".zist-copy:focus { outline-width: 2px; outline-color: var(--zist-select-ink); outline-offset: -2px; }"
    ".zist-copy:active { background: var(--zist-pressed); }";

void zist_copy_button(const char *tooltip, Ca_ClickFn on_click, void *context)
{
    Ca_Button *button = ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_COPY, .style = "zist-copy",
                                                   .on_click = on_click, .click_data = context});
    ca_btn_end();
    if (button) ca_tooltip_for_widget(button, &(Ca_TooltipDesc){.text = tooltip});
}

void zist_copy_text(Ca_Window *window, Ca_Button *button, const char *text)
{
    if (!text || !*text) return;
    ca_clipboard_set_text(window, text);
    ca_set_style(button, "zist-copy");
    ca_set_style(button, "zist-copy copied");
}
