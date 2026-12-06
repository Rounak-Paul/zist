#pragma once

#include "agent.h"

/** Receive the provider name, resolved UTF-8 executable path and its driver. Path is borrowed. */
typedef void (*Zist_AgentVisitor)(const char *name, const char *executable,
                                  const Zist_AgentDriver *driver, void *context);

/** Find installed CLI agents, visit each match once, and return the count. */
size_t zist_discover_agents(Zist_AgentVisitor visitor, void *context);
