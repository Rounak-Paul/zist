#pragma once

#include "agent.h"

/** Receive the provider name, resolved UTF-8 executable path and its driver. Path is borrowed. */
typedef void (*Zist_AgentVisitor)(const char *name, const char *executable,
                                  const Zist_AgentDriver *driver, void *context);

/** Find installed CLI agents, visit each match once, and return the count. */
size_t zist_discover_agents(Zist_AgentVisitor visitor, void *context);

typedef struct {
    char *executable;  /* Owned; release with free. */
    const Zist_AgentDriver *driver;
} Zist_AgentLocation;

/** Resolve one provider's installed CLI. Returns false and an empty location when it is not installed. */
bool zist_locate_agent(Zist_AgentProvider provider, Zist_AgentLocation *location);

/** Return the first installed provider other than the given one, or ZIST_PROVIDER_COUNT when there is none. */
Zist_AgentProvider zist_fallback_provider(Zist_AgentProvider provider);
