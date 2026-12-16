#pragma once


#include <causality.h>
#include <stdbool.h>

typedef struct Zist_MarkdownLink Zist_MarkdownLink;
typedef struct Zist_MarkdownCode Zist_MarkdownCode;

/** Handle a link target from the currently displayed Markdown document. */
typedef void (*Zist_MarkdownOpenFn)(const char *target, bool wiki, void *context);

/** A rendered document. Code blocks get a Copy button when a window is set. */
typedef struct {
    Ca_Window *window;
    Zist_MarkdownLink *links;
    Zist_MarkdownCode *codes;
    Zist_MarkdownOpenFn open;
    void *context;
} Zist_Markdown;

/** Render Markdown in the current builder, retaining links and code until the view is cleared. */
void zist_markdown_draw(Zist_Markdown *view, const char *source);

/** Release link and code block callbacks after replacing or destroying the rendered view. */
void zist_markdown_clear(Zist_Markdown *view);

extern const char zist_markdown_css[];
