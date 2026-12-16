#include "markdown.h"
#include "copy_button.h"

#include <causality.h>
#include <entity.h>
#include <md4c.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char zist_markdown_css[] =
    ".zist-md-flow { width: 100%; flex-wrap: wrap; align-items: center; }"
    ".zist-md-text { min-width: 0px; flex-shrink: 1; color: var(--zist-text); font-size: 14px; }"
    ".zist-md-text.bold { font-weight: bold; }"
    ".zist-md-text.italic { font-style: italic; }"
    ".zist-md-text.strike { text-decoration: line-through; }"
    ".zist-md-text.code { color: var(--zist-warn); background: var(--zist-raised); }"
    ".zist-md-text.link { color: var(--zist-select-ink); text-decoration: underline; }"
    ".zist-md-text.title1 { font-size: 22px; }"
    ".zist-md-text.title2 { font-size: 18px; }"
    ".zist-md-text.title3 { font-size: 16px; }"
    ".zist-md-text.title4 { font-size: 14px; }"
    ".zist-md-text.column-title { color: var(--zist-text); }"
    ".zist-md-stack { width: 100%; gap: 12px; }"
    ".zist-md-quote { width: 100%; padding: 7px 12px; gap: 8px; border-left-width: 3px; border-left-color: var(--zist-select-ink); background: var(--zist-title-hover); }"
    ".zist-md-list { width: 100%; padding-left: 4px; gap: 6px; }"
    ".zist-md-item { width: 100%; gap: 10px; }"
    ".zist-md-code { width: 100%; padding: 10px 12px; border-width: 1px; border-color: var(--zist-bevel-lo); border-top-color: var(--zist-ink); border-left-color: var(--zist-ink); background: var(--zist-field); }"
    ".zist-md-code-text { width: 100%; font-size: 12px; color: var(--zist-dim); }"
    ".zist-md-code-copy { position: absolute; top: -6px; right: -8px; background: var(--zist-field); }"
    ".zist-md-rule { width: 100%; height: 1px; background: var(--zist-edge); }"
    ".zist-md-table { width: 100%; border-width: 1px; border-color: var(--zist-ink); background: var(--zist-field); }"
    ".zist-md-row { width: 100%; border-bottom-width: 1px; border-bottom-color: var(--zist-line); }"
    ".zist-md-cell { flex-grow: 1; flex-basis: 1px; min-width: 0px; flex-wrap: wrap;"
        " padding: 6px 9px; }"
    ".zist-md-link { min-width: 0px; flex-shrink: 1; color: var(--zist-select-ink); background: transparent; padding: 0px;"
        " border-width: 0px; border-radius: 0px; font-size: 14px; text-decoration: underline; user-select: text; }"
    ".zist-md-link:hover { color: var(--zist-select-ink); background: var(--zist-selected); }"
    ".zist-md-cell.heading { background: var(--zist-title); }"
    ".zist-md-link:focus { outline-width: 2px; outline-color: var(--zist-select-ink); outline-offset: -2px; }"
    ".zist-md-link:active { background: var(--zist-pressed); }";

struct Zist_MarkdownLink {
    Zist_MarkdownLink *next;
    Zist_Markdown *view;
    bool wiki;
    char target[];
};

struct Zist_MarkdownCode {
    Zist_MarkdownCode *next;
    Zist_Markdown *view;
    char text[];
};

typedef struct {
    MD_BLOCKTYPE type;
    unsigned ordinal;
    bool has_box, word_flow;
} MarkdownBlock;

enum { MARKDOWN_DEPTH = 128 };

/** Pre-pass state recording which text blocks hold only plain styled text. */
typedef struct {
    bool *plain;
    size_t count, capacity;
    size_t stack[MARKDOWN_DEPTH];
    size_t depth;
} MarkdownScan;

typedef struct {
    Zist_Markdown *view;
    const bool *plain;
    size_t plain_count, text_blocks;
    MarkdownBlock blocks[MARKDOWN_DEPTH];
    size_t depth;
    char *text;
    size_t length, capacity;
    unsigned heading, bold, italic, strike, inline_code;
    bool in_code, column_title;
    Zist_MarkdownLink *link;
} MarkdownDraw;

/** Return whether a block type holds a paragraph-like run of inline text. */
static bool text_block(MD_BLOCKTYPE type)
{
    return type == MD_BLOCK_P || type == MD_BLOCK_H || type == MD_BLOCK_LI;
}

/** Mark the innermost open text block as needing flex layout for its widgets or child blocks. */
static void scan_mark(MarkdownScan *scan)
{
    if (scan->depth && scan->stack[scan->depth - 1] != SIZE_MAX) scan->plain[scan->stack[scan->depth - 1]] = false;
}

/** Record a block in the pre-pass; text blocks start out plain. */
static int scan_enter_block(MD_BLOCKTYPE type, void *detail, void *context)
{
    (void)detail;
    MarkdownScan *scan = context;
    if (scan->depth == MARKDOWN_DEPTH) return 1;
    scan_mark(scan);
    size_t index = SIZE_MAX;
    if (text_block(type)) {
        if (scan->count == scan->capacity) {
            size_t capacity = scan->capacity ? scan->capacity * 2 : 32;
            bool *plain = realloc(scan->plain, capacity * sizeof(*plain));
            if (!plain) return 1;
            scan->plain = plain;
            scan->capacity = capacity;
        }
        index = scan->count++;
        scan->plain[index] = true;
    }
    scan->stack[scan->depth++] = index;
    return 0;
}

/** Close a block in the pre-pass. */
static int scan_leave_block(MD_BLOCKTYPE type, void *detail, void *context)
{
    (void)type;
    (void)detail;
    MarkdownScan *scan = context;
    if (scan->depth) --scan->depth;
    return 0;
}

/** Links render as buttons, which inline text layout cannot host. */
static int scan_enter_span(MD_SPANTYPE type, void *detail, void *context)
{
    (void)detail;
    if (type == MD_SPAN_A || type == MD_SPAN_WIKILINK) scan_mark(context);
    return 0;
}

/** Spans need no pre-pass bookkeeping when they close. */
static int scan_leave_span(MD_SPANTYPE type, void *detail, void *context)
{
    (void)type;
    (void)detail;
    (void)context;
    return 0;
}

/** Hard breaks render as boxes, which inline text layout cannot host. */
static int scan_text(MD_TEXTTYPE type, const MD_CHAR *text, MD_SIZE size, void *context)
{
    (void)text;
    (void)size;
    if (type == MD_TEXT_BR) scan_mark(context);
    return 0;
}

/** Claim the next text block in document order and report whether it can use inline text layout. */
static bool plain_block(MarkdownDraw *draw)
{
    size_t index = draw->text_blocks++;
    return index < draw->plain_count && draw->plain[index];
}

/** Follow the clicked link through the owning workspace. */
static void open_link(Ca_Button *button, void *context)
{
    (void)button;
    Zist_MarkdownLink *link = context;
    link->view->open(link->target, link->wiki, link->view->context);
}

/** Copy a code block from its button. */
static void copy_code(Ca_Button *button, void *context)
{
    Zist_MarkdownCode *code = context;
    zist_copy_text(code->view->window, button, code->text);
}

void zist_markdown_clear(Zist_Markdown *view)
{
    while (view->codes) {
        Zist_MarkdownCode *code = view->codes;
        view->codes = code->next;
        free(code);
    }
    while (view->links) {
        Zist_MarkdownLink *link = view->links;
        view->links = link->next;
        free(link);
    }
}

/** Emit one label of text, as a link button while inside a link span. */
static void emit_text(MarkdownDraw *draw, const char *text, const char *style)
{
    if (draw->link) {
        Ca_Button *button = ca_btn_begin(&(Ca_BtnDesc){.style = "zist-md-link",
            .on_click = open_link, .click_data = draw->link});
        Ca_Label *label = ca_text(&(Ca_TextDesc){.wrap = true, .style = "zist-md-text link"});
        if (label) ca_set_text(label, text);
        ca_btn_end();
        if (button) ca_tooltip_for_widget(button, &(Ca_TooltipDesc){.text = draw->link->target});
    } else {
        Ca_Label *label = ca_text(&(Ca_TextDesc){.wrap = true, .style = style});
        if (label) ca_set_text(label, text);
    }
}

/**
 * Emit the accumulated text with its current inline and block styles. In a flex text flow each word becomes
 * its own label, keeping its trailing spaces, so the wrapping row lays text and links out like inline text.
 */
static void flush_text(MarkdownDraw *draw)
{
    if (!draw->length) return;
    draw->text[draw->length] = '\0';
    static const char *const headings[] = {"", " title1", " title2", " title3", " title4"};
    char style[88];
    snprintf(style, sizeof(style), "zist-md-text%s%s%s%s%s%s",
        draw->bold || draw->heading ? " bold" : "", draw->italic ? " italic" : "",
        draw->strike ? " strike" : "", draw->inline_code ? " code" : "",
        headings[draw->heading > 4 ? 4 : draw->heading],
        draw->column_title ? " column-title" : "");
    const char *text_style = draw->in_code ? "zist-md-code-text" : style;
    bool split = !draw->in_code && draw->depth && draw->blocks[draw->depth - 1].word_flow;
    if (!split) {
        emit_text(draw, draw->text, text_style);
    } else {
        char *word = draw->text;
        while (*word) {
            char *end = word;
            while (*end && *end != ' ') ++end;
            while (*end == ' ') ++end;
            char next = *end;
            *end = '\0';
            emit_text(draw, word, text_style);
            *end = next;
            word = end;
        }
    }
    draw->length = 0;
}

/** Append one parser fragment, or abort parsing if it exceeds the source-sized buffer. */
static int append_text(MarkdownDraw *draw, const char *text, size_t length)
{
    if (length > draw->capacity - draw->length) return 1;
    memcpy(draw->text + draw->length, text, length);
    draw->length += length;
    return 0;
}

/** Append a Unicode scalar from the Markdown entity table or numeric syntax. */
static int append_scalar(MarkdownDraw *draw, unsigned scalar)
{
    if (!scalar || scalar > 0x10FFFF || (scalar >= 0xD800 && scalar <= 0xDFFF)) scalar = 0xFFFD;
    char bytes[4];
    if (scalar < 0x80) {
        bytes[0] = (char)scalar;
        return append_text(draw, bytes, 1);
    }
    size_t length = scalar < 0x800 ? 2 : scalar < 0x10000 ? 3 : 4;
    for (size_t i = length; i > 1; --i) {
        bytes[i - 1] = (char)(0x80 | (scalar & 0x3F));
        scalar >>= 6;
    }
    static const unsigned prefix[] = {0, 0, 0xC0, 0xE0, 0xF0};
    bytes[0] = (char)(prefix[length] | scalar);
    return append_text(draw, bytes, length);
}

/** Decode a recognized entity and leave unknown entities literal. */
static int render_entity(MarkdownDraw *draw, const char *text, size_t length)
{
    if (length > 3 && text[1] == '#' && length < 16) {
        char value[16];
        memcpy(value, text + 2, length - 3);
        value[length - 3] = '\0';
        bool hex = value[0] == 'x' || value[0] == 'X';
        return append_scalar(draw, (unsigned)strtoul(value + hex, NULL, hex ? 16 : 10));
    }
    const ENTITY *entity = entity_lookup(text, length);
    if (!entity) return append_text(draw, text, length);
    int result = append_scalar(draw, entity->codepoints[0]);
    return result || (entity->codepoints[1] && append_scalar(draw, entity->codepoints[1]));
}

/** Mount native containers, headings, lists, and table cells for parser blocks. */
static int enter_block(MD_BLOCKTYPE type, void *detail, void *context)
{
    MarkdownDraw *draw = context;
    flush_text(draw);
    if (draw->depth == MARKDOWN_DEPTH) return 1;
    MarkdownBlock *parent = draw->depth ? &draw->blocks[draw->depth - 1] : NULL;
    MarkdownBlock *block = &draw->blocks[draw->depth++];
    *block = (MarkdownBlock){.type = type};
    const char *style = NULL;
    int direction = CA_VERTICAL;
    switch (type) {
    case MD_BLOCK_DOC: style = "zist-md-stack"; break;
    case MD_BLOCK_QUOTE: style = "zist-md-quote"; break;
    case MD_BLOCK_UL: style = "zist-md-list"; break;
    case MD_BLOCK_OL:
        block->ordinal = ((MD_BLOCK_OL_DETAIL *)detail)->start;
        style = "zist-md-list";
        break;
    case MD_BLOCK_LI: style = "zist-md-item"; direction = CA_HORIZONTAL; break;
    case MD_BLOCK_H:
        draw->heading = ((MD_BLOCK_H_DETAIL *)detail)->level;
        style = "zist-md-flow"; direction = CA_HORIZONTAL; break;
    case MD_BLOCK_P: style = "zist-md-flow"; direction = CA_HORIZONTAL; break;
    case MD_BLOCK_CODE: style = "zist-md-code"; draw->in_code = true; break;
    case MD_BLOCK_TABLE: style = "zist-md-table"; break;
    case MD_BLOCK_TR: style = "zist-md-row"; direction = CA_HORIZONTAL; break;
    case MD_BLOCK_TH: draw->column_title = true; style = "zist-md-cell heading"; direction = CA_HORIZONTAL; break;
    case MD_BLOCK_TD: style = "zist-md-cell"; direction = CA_HORIZONTAL; break;
    case MD_BLOCK_HR:
        ca_div_begin(&(Ca_DivDesc){.style = "zist-md-rule"});
        ca_div_end();
        break;
    default: break;
    }
    if (style) {
        bool inline_text = false;
        if (type == MD_BLOCK_P || type == MD_BLOCK_H) inline_text = plain_block(draw);
        if (!ca_div_begin(&(Ca_DivDesc){.direction = direction, .style = style, .inline_flow = inline_text})) return 1;
        block->has_box = true;
        block->word_flow = (type == MD_BLOCK_P || type == MD_BLOCK_H || type == MD_BLOCK_TH ||
                            type == MD_BLOCK_TD) && !inline_text;
    }
    if (type == MD_BLOCK_LI) {
        const MD_BLOCK_LI_DETAIL *item = detail;
        char marker[24] = "•";
        if (item->is_task) snprintf(marker, sizeof(marker), "%s", item->task_mark == ' ' ? "☐" : "☑");
        else if (parent && parent->type == MD_BLOCK_OL)
            snprintf(marker, sizeof(marker), "%u.", parent->ordinal++);
        ca_text(&(Ca_TextDesc){.text = marker, .style = "zist-md-text"});
        bool inline_text = plain_block(draw);
        if (!ca_div_begin(&(Ca_DivDesc){.style = "zist-md-flow", .inline_flow = inline_text,
            .inline_style = "width: auto; min-width: 0px; flex-grow: 1; flex-shrink: 1;"})) return 1;
        if (draw->depth == MARKDOWN_DEPTH) {
            ca_div_end();
            return 1;
        }
        draw->blocks[draw->depth++] = (MarkdownBlock){.has_box = true, .word_flow = !inline_text};
    }
    return 0;
}

/** Add a Copy button over the corner of the code block whose text is accumulated. */
static void draw_code_copy(MarkdownDraw *draw)
{
    if (!draw->view->window || !draw->length) return;
    Zist_MarkdownCode *code = malloc(sizeof(*code) + draw->length + 1);
    if (!code) return;
    *code = (Zist_MarkdownCode){.next = draw->view->codes, .view = draw->view};
    memcpy(code->text, draw->text, draw->length);
    code->text[draw->length] = '\0';
    draw->view->codes = code;
    ca_div_begin(&(Ca_DivDesc){.style = "zist-md-code-copy"});
    zist_copy_button("Copy code", copy_code, code);
    ca_div_end();
}

/** Finish a block and reset any block-specific text style. */
static int leave_block(MD_BLOCKTYPE type, void *detail, void *context)
{
    (void)detail;
    MarkdownDraw *draw = context;
    if (type == MD_BLOCK_CODE) {
        if (draw->length && draw->text[draw->length - 1] == '\n') --draw->length;
        draw_code_copy(draw);
    }
    flush_text(draw);
    if (type == MD_BLOCK_CODE) draw->in_code = false;
    if (type == MD_BLOCK_LI && draw->blocks[--draw->depth].has_box) ca_div_end();
    if (draw->blocks[--draw->depth].has_box) ca_div_end();
    if (type == MD_BLOCK_H) draw->heading = 0;
    if (type == MD_BLOCK_TH) draw->column_title = false;
    return 0;
}

/** Enter or leave an inline formatting span. Links retain their whole label. */
static int format_span(MD_SPANTYPE type, void *detail, MarkdownDraw *draw, bool entering)
{
    bool link = type == MD_SPAN_A || type == MD_SPAN_WIKILINK;
    if (!draw->link || (link && !entering)) flush_text(draw);
    switch (type) {
    case MD_SPAN_EM: entering ? ++draw->italic : --draw->italic; break;
    case MD_SPAN_STRONG: entering ? ++draw->bold : --draw->bold; break;
    case MD_SPAN_DEL: entering ? ++draw->strike : --draw->strike; break;
    case MD_SPAN_CODE: entering ? ++draw->inline_code : --draw->inline_code; break;
    case MD_SPAN_A:
    case MD_SPAN_WIKILINK:
        if (entering) {
            bool wiki = type == MD_SPAN_WIKILINK;
            const MD_ATTRIBUTE *target = wiki ? &((MD_SPAN_WIKILINK_DETAIL *)detail)->target :
                                                &((MD_SPAN_A_DETAIL *)detail)->href;
            if (!target->size) break;
            Zist_MarkdownLink *link = malloc(sizeof(*link) + target->size + 1);
            if (!link) return 1;
            *link = (Zist_MarkdownLink){.next = draw->view->links, .view = draw->view, .wiki = wiki};
            memcpy(link->target, target->text, target->size);
            link->target[target->size] = '\0';
            draw->link = draw->view->links = link;
        } else draw->link = NULL;
        break;
    default: break;
    }
    return 0;
}

/** Begin a parser inline span. */
static int enter_span(MD_SPANTYPE type, void *detail, void *context)
{
    return format_span(type, detail, context, true);
}

/** End a parser inline span. */
static int leave_span(MD_SPANTYPE type, void *detail, void *context)
{
    return format_span(type, detail, context, false);
}

/** Collect normal and formatted text fragments before emitting native widgets. */
static int render_text(MD_TEXTTYPE type, const MD_CHAR *text, MD_SIZE size, void *context)
{
    MarkdownDraw *draw = context;
    if (type == MD_TEXT_ENTITY) return render_entity(draw, text, size);
    if (type == MD_TEXT_SOFTBR) return append_text(draw, " ", 1);
    if (type == MD_TEXT_BR && !draw->link) {
        flush_text(draw);
        ca_div_begin(&(Ca_DivDesc){.height = 0.1f, .inline_style = "width: 100%; flex-shrink: 0;"});
        ca_div_end();
        return 0;
    }
    return append_text(draw, text, size);
}

void zist_markdown_draw(Zist_Markdown *view, const char *source)
{
    size_t length = strlen(source);
    MarkdownScan scan = {0};
    MD_PARSER scanner = {
        .flags = MD_DIALECT_GITHUB | MD_FLAG_NOHTML | MD_FLAG_WIKILINKS,
        .enter_block = scan_enter_block, .leave_block = scan_leave_block,
        .enter_span = scan_enter_span, .leave_span = scan_leave_span, .text = scan_text,
    };
    if (md_parse(source, (MD_SIZE)length, &scanner, &scan)) scan.count = 0;
    MarkdownDraw draw = {.view = view, .plain = scan.plain, .plain_count = scan.count,
                         .text = malloc(length + 1), .capacity = length};
    if (!draw.text) {
        free(scan.plain);
        return;
    }
    MD_PARSER parser = {
        .flags = MD_DIALECT_GITHUB | MD_FLAG_NOHTML | MD_FLAG_WIKILINKS,
        .enter_block = enter_block, .leave_block = leave_block,
        .enter_span = enter_span, .leave_span = leave_span, .text = render_text,
    };
    int result = md_parse(source, (MD_SIZE)length, &parser, &draw);
    while (draw.depth) {
        if (draw.blocks[--draw.depth].has_box) ca_div_end();
    }
    free(draw.text);
    free(scan.plain);
    if (result) ca_text(&(Ca_TextDesc){.text = "Could not render all Markdown. Open Source to view the file.",
        .wrap = true, .style = "zist-md-text"});
}
