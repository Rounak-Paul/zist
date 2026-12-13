#pragma once

#include "agent.h"
#include "workflow.h"

#include <stddef.h>

/** The models each installed CLI offers, read from the CLI on first request and kept for the session. */
typedef struct Zist_ModelCatalog Zist_ModelCatalog;

typedef struct {
    char id[ZIST_MODEL_SIZE];  /* What the CLI's --model or thread request takes. */
    char name[96];             /* What to show. */
} Zist_ModelInfo;

typedef enum {
    ZIST_MODELS_UNKNOWN,      /* Not asked yet. */
    ZIST_MODELS_LOADING,
    ZIST_MODELS_READY,
    ZIST_MODELS_UNAVAILABLE,  /* Not installed, or the CLI listed nothing. */
} Zist_ModelState;

/** A provider's list or state changed. */
typedef void (*Zist_ModelCatalogFn)(Zist_AgentProvider provider, void *context);

/** Create an empty catalog. changed is called from the agents' polling thread and from zist_model_catalog_tick. */
Zist_ModelCatalog *zist_model_catalog_create(Zist_ModelCatalogFn changed, void *context);

/** Ask a provider's CLI for its models, unless it was already asked. */
void zist_model_catalog_request(Zist_ModelCatalog *catalog, Zist_AgentProvider provider);

/** Forget a provider's list and ask again. Must not be called while agents are being polled. */
void zist_model_catalog_reload(Zist_ModelCatalog *catalog, Zist_AgentProvider provider);

Zist_ModelState zist_model_catalog_state(const Zist_ModelCatalog *catalog, Zist_AgentProvider provider);

/** Return a provider's models and their number; the array is valid until the next reload. */
const Zist_ModelInfo *zist_model_catalog_list(const Zist_ModelCatalog *catalog, Zist_AgentProvider provider, size_t *count);

/** Close finished CLI sessions; call every tick. Returns true while a list is loading. */
bool zist_model_catalog_tick(Zist_ModelCatalog *catalog);

/** Stop any CLI still running. Call before the Causality instance is destroyed. */
void zist_model_catalog_close(Zist_ModelCatalog *catalog);

/** Release the catalog. */
void zist_model_catalog_destroy(Zist_ModelCatalog *catalog);
