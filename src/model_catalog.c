#include "model_catalog.h"
#include "agent_discovery.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <uv.h>

enum { MODEL_LIMIT = 128 };
static const uint64_t load_timeout_ns = 30ULL * 1000000000ULL;

typedef struct {
    Zist_ModelCatalog *catalog;
    Zist_AgentProvider provider;
    Zist_Agent *agent;
    Zist_ModelState state;
    Zist_ModelInfo models[MODEL_LIMIT];
    size_t count;
    uint64_t deadline;
    bool finished;  /* The session has nothing more to say and can be closed. */
} ProviderModels;

struct Zist_ModelCatalog {
    ProviderModels providers[ZIST_PROVIDER_COUNT];
    Zist_ModelCatalogFn changed;
    void *context;
};

/** Settle a provider's list and tell the owner. The session is closed later, outside polling. */
static void finish(ProviderModels *entry)
{
    if (entry->state != ZIST_MODELS_LOADING) return;
    entry->state = entry->count ? ZIST_MODELS_READY : ZIST_MODELS_UNAVAILABLE;
    entry->finished = true;
    if (entry->catalog->changed) entry->catalog->changed(entry->provider, entry->catalog->context);
}

/** Collect the models a session publishes. */
static void model_event(const Zist_AgentEvent *event, void *context)
{
    ProviderModels *entry = context;
    if (entry->state != ZIST_MODELS_LOADING) return;
    switch (event->type) {
    case ZIST_AGENT_MODEL: {
        /* "default" is what an unset model already means. */
        if (!event->id || !*event->id || !strcmp(event->id, "default") || entry->count == MODEL_LIMIT ||
            strlen(event->id) >= ZIST_MODEL_SIZE) return;
        for (size_t i = 0; i < entry->count; ++i) if (!strcmp(entry->models[i].id, event->id)) return;
        Zist_ModelInfo *model = &entry->models[entry->count++];
        snprintf(model->id, sizeof(model->id), "%s", event->id);
        snprintf(model->name, sizeof(model->name), "%s", event->text && *event->text ? event->text : event->id);
        break;
    }
    case ZIST_AGENT_MODELS_END:
    case ZIST_AGENT_DISCONNECTED:
        finish(entry);
        break;
    default:
        break;
    }
}

/** Open a tool-less session, whose handshake publishes the models. */
static void load(ProviderModels *entry)
{
    entry->state = ZIST_MODELS_LOADING;
    entry->finished = false;
    entry->count = 0;
    entry->deadline = uv_hrtime() + load_timeout_ns;
    Zist_AgentLocation location;
    if (!zist_locate_agent(entry->provider, &location)) {
        finish(entry);
        return;
    }
    entry->agent = zist_agent_open(location.driver, location.executable,
                                   &(Zist_AgentOptions){.access = ZIST_ACCESS_NONE, .isolated = true},
                                   model_event, entry);
    free(location.executable);
    if (!entry->agent) finish(entry);
}

Zist_ModelCatalog *zist_model_catalog_create(Zist_ModelCatalogFn changed, void *context)
{
    Zist_ModelCatalog *catalog = calloc(1, sizeof(*catalog));
    if (!catalog) return NULL;
    catalog->changed = changed;
    catalog->context = context;
    for (int i = 0; i < ZIST_PROVIDER_COUNT; ++i) {
        catalog->providers[i].catalog = catalog;
        catalog->providers[i].provider = (Zist_AgentProvider)i;
    }
    return catalog;
}

void zist_model_catalog_request(Zist_ModelCatalog *catalog, Zist_AgentProvider provider)
{
    if (!catalog || (unsigned)provider >= ZIST_PROVIDER_COUNT) return;
    ProviderModels *entry = &catalog->providers[provider];
    if (entry->state == ZIST_MODELS_UNKNOWN) load(entry);
}

void zist_model_catalog_reload(Zist_ModelCatalog *catalog, Zist_AgentProvider provider)
{
    if (!catalog || (unsigned)provider >= ZIST_PROVIDER_COUNT) return;
    ProviderModels *entry = &catalog->providers[provider];
    if (entry->state == ZIST_MODELS_LOADING) return;
    zist_agent_close(entry->agent);
    entry->agent = NULL;
    load(entry);
}

Zist_ModelState zist_model_catalog_state(const Zist_ModelCatalog *catalog, Zist_AgentProvider provider)
{
    return catalog && (unsigned)provider < ZIST_PROVIDER_COUNT ? catalog->providers[provider].state : ZIST_MODELS_UNKNOWN;
}

const Zist_ModelInfo *zist_model_catalog_list(const Zist_ModelCatalog *catalog, Zist_AgentProvider provider, size_t *count)
{
    *count = 0;
    if (!catalog || (unsigned)provider >= ZIST_PROVIDER_COUNT) return NULL;
    *count = catalog->providers[provider].count;
    return catalog->providers[provider].models;
}

bool zist_model_catalog_tick(Zist_ModelCatalog *catalog)
{
    bool loading = false;
    for (int i = 0; catalog && i < ZIST_PROVIDER_COUNT; ++i) {
        ProviderModels *entry = &catalog->providers[i];
        if (entry->state == ZIST_MODELS_LOADING && uv_hrtime() >= entry->deadline) finish(entry);
        if (entry->finished) {
            zist_agent_close(entry->agent);
            entry->agent = NULL;
            entry->finished = false;
        }
        loading = loading || entry->state == ZIST_MODELS_LOADING;
    }
    return loading;
}

void zist_model_catalog_close(Zist_ModelCatalog *catalog)
{
    for (int i = 0; catalog && i < ZIST_PROVIDER_COUNT; ++i) {
        zist_agent_close(catalog->providers[i].agent);
        catalog->providers[i].agent = NULL;
    }
}

void zist_model_catalog_destroy(Zist_ModelCatalog *catalog)
{
    zist_model_catalog_close(catalog);
    free(catalog);
}
