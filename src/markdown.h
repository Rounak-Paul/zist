#pragma once


#include <stdbool.h>
typedef struct Zist_MarkdownLink Zist_MarkdownLink;

/** Handle a link target from the currently displayed Markdown document. */
typedef void (*Zist_MarkdownOpenFn)(const char *target, bool wiki, void *context);

typedef struct {
    Zist_MarkdownLink *links;
    Zist_MarkdownOpenFn open;
    void *context;
} Zist_Markdown;

/** Render Markdown in the current builder, retaining links until the view is cleared. */
void zist_markdown_draw(Zist_Markdown *view, const char *source);

/** Release link callbacks after replacing or destroying the rendered view. */
void zist_markdown_clear(Zist_Markdown *view);

extern const char zist_markdown_css[];
