#pragma once

#include "dialog.h"
#include "memory.h"

#include <causality.h>

/**
 * The Project memory page: the facts every agent on the open project is told. Facts can be added, edited, or
 * forgotten; the page redraws when the memory changes.
 */
typedef struct Zist_MemoryPage Zist_MemoryPage;

/** Styles for the page; append them to the window stylesheet. */
extern const char zist_memory_page_css[];

/**
 * Build the page at the current UI position. It shows no memory until zist_memory_page_set_memory is called.
 * @param dialogs Borrowed dialog service for edits and confirmations.
 */
Zist_MemoryPage *zist_memory_page_mount(Zist_Dialogs *dialogs);

/** Return the page's root div. */
Ca_Div *zist_memory_page_div(const Zist_MemoryPage *page);

/** Show another project's memory; NULL shows none. The memory is borrowed until the next call. */
void zist_memory_page_set_memory(Zist_MemoryPage *page, Zist_Memory *memory);

/** Release the page's state; its widgets belong to the window. */
void zist_memory_page_destroy(Zist_MemoryPage *page);
