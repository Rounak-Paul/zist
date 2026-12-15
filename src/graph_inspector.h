#pragma once

#include "model_catalog.h"
#include "runner.h"
#include "theme.h"
#include "workflow.h"

#include <causality.h>

/**
 * The Graph page's right-hand panel. With one node selected it edits that node and lists its connections;
 * with several it summarizes them; with none it gives the flow's overview and the checks a run depends on.
 * The panel edits the workflow model directly and reports every change through its observer.
 */
typedef struct Zist_GraphInspector Zist_GraphInspector;

typedef enum {
    ZIST_INSPECTOR_EDITED,      /* node: one of its properties changed in the model; save and redraw. */
    ZIST_INSPECTOR_SELECT,      /* node: make it the graph's only selected node. */
    ZIST_INSPECTOR_OPEN_SOURCE, /* node: open the document node's file. */
    ZIST_INSPECTOR_REMOVE,      /* Delete the graph's current selection. */
} Zist_InspectorEventType;

/** An inspector request. node is borrowed for the duration of the observer call. */
typedef struct {
    Zist_InspectorEventType type;
    const char *node;
} Zist_InspectorEvent;

/** Receive an inspector request. The observer may change the model and call back into the inspector. */
typedef void (*Zist_InspectorObserver)(const Zist_InspectorEvent *event, void *context);

/** Styles for the panel; append them to the window stylesheet. */
extern const char zist_graph_inspector_css[];

/**
 * Build the panel at the current UI position, hidden until it is placed.
 * @param workflow Borrowed model the panel edits; it must outlive the panel.
 * @param runner   Borrowed runner whose step states the panel reports.
 * @param models   Borrowed catalog that fills the model dropdown; it must outlive the panel.
 * @param palette  Borrowed colours of the current theme; see zist_graph_inspector_set_palette.
 */
Zist_GraphInspector *zist_graph_inspector_mount(Zist_Workflow *workflow, const Zist_Runner *runner,
                                                Zist_ModelCatalog *models, const Zist_Palette *palette,
                                                Zist_InspectorObserver observer, void *context);

/** Return the panel's root div, for placement by the page that owns it. */
Ca_Div *zist_graph_inspector_div(const Zist_GraphInspector *inspector);

/**
 * Show the given selection. Keys are copied; unknown keys are ignored.
 * @param keys  Selected node keys in graph order, or NULL when count is 0.
 */
void zist_graph_inspector_select(Zist_GraphInspector *inspector, const char *const *keys, size_t count);

/** Redraw the model dropdown after a provider's list arrived. */
void zist_graph_inspector_models_changed(Zist_GraphInspector *inspector, Zist_AgentProvider provider);

/** Name the flow the overview describes. */
void zist_graph_inspector_set_flow(Zist_GraphInspector *inspector, const char *name);

/** Repaint with the colours of a new theme. The palette is borrowed and must outlive the panel or the next call. */
void zist_graph_inspector_set_palette(Zist_GraphInspector *inspector, const Zist_Palette *palette);

/** Follow a change to the model or to run states without recreating the open form's inputs. */
void zist_graph_inspector_refresh(Zist_GraphInspector *inspector);

/** Release the panel's state; its widgets belong to the window. */
void zist_graph_inspector_destroy(Zist_GraphInspector *inspector);
