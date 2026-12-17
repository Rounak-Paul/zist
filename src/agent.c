#include "agent_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char *zist_agent_copy(const char *text)
{
    if (!text) return NULL;
    size_t size = strlen(text) + 1;
    char *copy = malloc(size);
    if (copy) memcpy(copy, text, size);
    return copy;
}

void zist_agent_append_bytes(char **buffer, size_t *length, const char *text, size_t size)
{
    if (!*buffer && *length == SIZE_MAX) return;
    char *grown = realloc(*buffer, *length + size + 1);
    if (!grown) {
        free(*buffer);
        *buffer = NULL;
        *length = SIZE_MAX;
        return;
    }
    memcpy(grown + *length, text, size);
    grown[*length + size] = '\0';
    *buffer = grown;
    *length += size;
}

void zist_agent_append(char **buffer, size_t *length, const char *text)
{
    zist_agent_append_bytes(buffer, length, text, strlen(text));
}

const char *zist_json_str(yyjson_val *object, const char *key)
{
    return yyjson_get_str(yyjson_obj_get(object, key));
}

uint64_t zist_json_uint(yyjson_val *object, const char *key)
{
    yyjson_val *value = yyjson_obj_get(object, key);
    return yyjson_is_uint(value) ? yyjson_get_uint(value) : 0;
}

static const Zist_ProviderInfo providers[ZIST_PROVIDER_COUNT] = {
    [ZIST_PROVIDER_CLAUDE] = {"claude", "Claude", "Claude Code", "claude",
                              "Claude Code was not found. Install it and sign in with `claude`."},
    [ZIST_PROVIDER_CODEX] = {"codex", "Codex", "Codex", "codex",
                             "Codex CLI was not found. Install it and sign in with `codex login`."},
    [ZIST_PROVIDER_CURSOR] = {"cursor", "Cursor", "Cursor CLI", "cursor-agent",
                              "Cursor CLI was not found. Install it and sign in with `agent login`."},
};

const Zist_ProviderInfo *zist_agent_provider_info(Zist_AgentProvider provider)
{
    return &providers[(unsigned)provider < ZIST_PROVIDER_COUNT ? provider : ZIST_PROVIDER_CLAUDE];
}

const char *zist_agent_provider_name(Zist_AgentProvider provider)
{
    return zist_agent_provider_info(provider)->name;
}

Zist_AgentProvider zist_agent_provider_find(const char *id)
{
    int provider = 0;
    while (provider < ZIST_PROVIDER_COUNT && (!id || strcmp(providers[provider].id, id))) ++provider;
    return (Zist_AgentProvider)provider;
}

void zist_agent_emit(Zist_Agent *agent, Zist_AgentEvent event)
{
    if (agent->observe) agent->observe(&event, agent->context);
}

void zist_agent_ready(Zist_Agent *agent)
{
    zist_cli_ready(agent->process);
    agent->ready = true;
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_READY});
}

bool zist_agent_write(Zist_Agent *agent, yyjson_mut_doc *doc)
{
    char *record = doc ? yyjson_mut_write(doc, 0, NULL) : NULL;
    bool sent = record && zist_cli_write(agent->process, record);
    free(record);
    yyjson_mut_doc_free(doc);
    return sent;
}

bool zist_agent_set_session(Zist_Agent *agent, const char *id)
{
    if (!id || !*id) return false;
    if (agent->session && strcmp(agent->session, id) == 0) return true;
    char *copy = zist_agent_copy(id);
    if (!copy) return false;
    free(agent->session);
    agent->session = copy;
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_SESSION, .id = copy});
    return true;
}

void zist_agent_request_approval(Zist_Agent *agent, yyjson_val *request, const char *id,
                                 const char *tool, const char *detail)
{
    if (!id) return;
    if (!agent->observe || agent->read_only) {
        agent->driver->approve(agent, request, false);
        return;
    }

    Zist_Approval *entry = calloc(1, sizeof(*entry));
    if (entry) {
        entry->id = zist_agent_copy(id);
        size_t size = 0;
        char *json = yyjson_val_write(request, 0, &size);
        entry->request = json ? yyjson_read(json, size, 0) : NULL;
        free(json);
        if (entry->id && entry->request) {
            entry->next = agent->approvals;
            agent->approvals = entry;
            zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_APPROVAL,
                .id = id, .text = tool, .detail = detail});
            return;
        }
        free(entry->id);
        yyjson_doc_free(entry->request);
        free(entry);
    }
    agent->driver->approve(agent, request, false);
}

/** Release a queued approval and its saved request. */
static void free_approval(Zist_Approval *entry)
{
    yyjson_doc_free(entry->request);
    free(entry->id);
    free(entry);
}

/** Discard stale approval IDs when their turn or process ends. */
static void clear_approvals(Zist_Agent *agent)
{
    while (agent->approvals) {
        Zist_Approval *entry = agent->approvals;
        agent->approvals = entry->next;
        free_approval(entry);
    }
}

void zist_agent_finish(Zist_Agent *agent, bool success, const char *message)
{
    if (!agent->busy) return;
    agent->busy = false;
    bool limited = !success && agent->limited;
    agent->limited = false;
    clear_approvals(agent);
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_FINISHED, .success = success, .text = message,
                                             .limited = limited});
}

void zist_agent_receive_line(const char *line, void *context)
{
    Zist_Agent *agent = context;
    yyjson_doc *doc = yyjson_read(line, strlen(line), 0);
    if (doc) {
        agent->driver->receive(agent, yyjson_doc_get_root(doc));
        yyjson_doc_free(doc);
    }
}

void zist_agent_process_ended(int status, void *context)
{
    Zist_Agent *agent = context;
    agent->process = NULL;
    agent->ready = false;
    char message[96];
    snprintf(message, sizeof(message), "CLI disconnected (exit status %d).", status);
    zist_agent_finish(agent, false, message);
    zist_agent_emit(agent, (Zist_AgentEvent){.type = ZIST_AGENT_DISCONNECTED, .text = message});
}

Zist_Agent *zist_agent_open(const Zist_AgentDriver *driver, const char *executable,
                            const Zist_AgentOptions *options, Zist_AgentObserver observe, void *context)
{
    if (!driver || !executable) return NULL;
    Zist_AgentOptions defaults = {0};
    if (!options) options = &defaults;
    Zist_Agent *agent = calloc(1, sizeof(*agent));
    if (!agent) return NULL;
    agent->driver = driver;
    agent->observe = observe;
    agent->context = context;
    agent->read_only = options->access <= ZIST_ACCESS_READ;
    agent->session = zist_agent_copy(options->resume_id);
    agent->model = zist_agent_copy(options->model);
    if ((options->resume_id && !agent->session) || (options->model && !agent->model) ||
        !driver->start(agent, executable, options)) {
        zist_agent_close(agent);
        return NULL;
    }
    return agent;
}

Zist_AgentInput *zist_agent_input_copy(const Zist_AgentInput *input)
{
    Zist_AgentInput *copy = calloc(1, sizeof(*copy));
    Zist_AgentImage *images = input->image_count ? calloc(input->image_count, sizeof(*images)) : NULL;
    if (!copy || (input->image_count && !images)) {
        free(copy);
        free(images);
        return NULL;
    }
    copy->text = zist_agent_copy(input->text);
    copy->images = images;
    copy->image_count = input->image_count;
    bool complete = copy->text != NULL;
    for (size_t i = 0; complete && i < input->image_count; ++i) {
        images[i].path = zist_agent_copy(input->images[i].path);
        images[i].media_type = zist_agent_copy(input->images[i].media_type);
        complete = images[i].path && images[i].media_type;
    }
    if (complete) return copy;
    zist_agent_input_free(copy);
    return NULL;
}

void zist_agent_input_free(Zist_AgentInput *input)
{
    if (!input) return;
    Zist_AgentImage *images = (Zist_AgentImage *)input->images;
    for (size_t i = 0; i < input->image_count; ++i) {
        free((char *)images[i].path);
        free((char *)images[i].media_type);
    }
    free(images);
    free((char *)input->text);
    free(input);
}

bool zist_agent_send(Zist_Agent *agent, const Zist_AgentInput *input)
{
    if (!agent || !agent->ready || agent->busy || !input || !input->text || !*input->text ||
        (input->image_count && !input->images)) return false;
    agent->busy = true;
    agent->streamed = false;
    agent->cancelled = false;
    if (agent->driver->send(agent, input)) return true;
    agent->busy = false;
    return false;
}

bool zist_agent_interrupt(Zist_Agent *agent)
{
    return agent && agent->busy && agent->driver->interrupt(agent);
}

bool zist_agent_approve(Zist_Agent *agent, const char *id, bool allow)
{
    if (!agent || !id) return false;
    for (Zist_Approval **link = &agent->approvals; *link; link = &(*link)->next) {
        Zist_Approval *entry = *link;
        if (strcmp(entry->id, id) != 0) continue;
        if (!agent->driver->approve(agent, yyjson_doc_get_root(entry->request), allow)) return false;
        *link = entry->next;
        free_approval(entry);
        return true;
    }
    return false;
}

bool zist_agent_refresh_usage(Zist_Agent *agent)
{
    return agent && agent->ready && agent->driver->refresh && agent->driver->refresh(agent);
}

void zist_agent_close(Zist_Agent *agent)
{
    if (!agent) return;
    zist_cli_stop(agent->process, true);
    clear_approvals(agent);
    if (agent->driver->dispose) agent->driver->dispose(agent);
    free(agent->session);
    free(agent->model);
    free(agent);
}

bool zist_agents_poll(void)
{
    return zist_cli_poll();
}

void zist_agents_shutdown(void)
{
    zist_cli_shutdown();
}
