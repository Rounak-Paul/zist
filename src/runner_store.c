#include "runner_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Conversation JSON, written into the object the caller provides:
   turns:  [{message, outcome, attachments: [path], items: [{kind, key, title, text?, error?, provider, state,
             success?, iteration, usage: {input, output, cached, cacheWrite, reasoning}}]}]
   agents: [{key, provider, lanes: [{provider, resume, seen, context, memory}]}]
   run:    {paused, reason?, node?, loopExhausted, steps: [step]} while a run can be resumed. */

enum {
    STORED_TEXT_LIMIT = 64 * 1024,          /* One text of a recent message. */
    STORED_EXCERPT_LIMIT = 4 * 1024,        /* One text of an older message, once recent ones fill the budget. */
    STORED_RECENT_BUDGET = 2 * 1024 * 1024, /* Text kept in full, newest messages first. */
};

static const char *const outcome_ids[] = {"running", "done", "failed", "paused", "cancelled"};
static const char *const history_ids[] = {"agent", "notice", "decision", "loop", "memory"};
static const char *const kind_ids[ZIST_NODE_KIND_COUNT] = {"chat", "document", "skill", "concat", "agent", "decision", "loop"};
static const char *const state_ids[] = {"none", "pending", "running", "waiting", "blocked", "done", "failed", "skipped",
                                        "bypassed"};
static const char *const provider_ids[ZIST_PROVIDER_COUNT] = {"claude", "codex"};

/** Find id in a table, or return count when it is absent. */
static size_t lookup(const char *const *ids, size_t count, const char *id)
{
    size_t i = 0;
    while (i < count && (!id || strcmp(ids[i], id))) ++i;
    return i;
}

/**
 * Add a copy of a nullable string, cut on a UTF-8 boundary and marked when it is longer than limit.
 * @param limit Bytes kept of the text.
 */
static bool add_text(yyjson_mut_doc *doc, yyjson_mut_val *object, const char *key, const char *text, size_t limit)
{
    static const char marker[] = "\n\n[…]";
    if (!text) return true;
    if (strlen(text) <= limit) return yyjson_mut_obj_add_strcpy(doc, object, key, text);
    char *prefix = runner_copy_prefix(text, limit);
    char *marked = prefix ? realloc(prefix, strlen(prefix) + sizeof(marker)) : NULL;
    if (!marked) {
        free(prefix);
        return false;
    }
    strcat(marked, marker);
    bool added = yyjson_mut_obj_add_strcpy(doc, object, key, marked);
    free(marked);
    return added;
}

/** Return the stored size of a nullable text under a limit. */
static size_t stored_size(const char *text, size_t limit)
{
    size_t length = text ? strlen(text) : 0;
    return length < limit ? length : limit;
}

/** Write token usage as an object. */
static bool add_usage(yyjson_mut_doc *doc, yyjson_mut_val *object, const Zist_AgentUsage *usage)
{
    yyjson_mut_val *item = yyjson_mut_obj_add_obj(doc, object, "usage");
    return item && yyjson_mut_obj_add_uint(doc, item, "input", usage->input) &&
           yyjson_mut_obj_add_uint(doc, item, "output", usage->output) &&
           yyjson_mut_obj_add_uint(doc, item, "cached", usage->cached_input) &&
           yyjson_mut_obj_add_uint(doc, item, "cacheWrite", usage->cache_write) &&
           yyjson_mut_obj_add_uint(doc, item, "reasoning", usage->reasoning);
}

/** Write an agent configuration as an object. */
static bool add_config(yyjson_mut_doc *doc, yyjson_mut_val *object, const Zist_AgentConfig *config)
{
    yyjson_mut_val *item = yyjson_mut_obj_add_obj(doc, object, "config");
    return item && yyjson_mut_obj_add_str(doc, item, "provider", provider_ids[config->provider]) &&
           yyjson_mut_obj_add_int(doc, item, "access", config->access) &&
           yyjson_mut_obj_add_strcpy(doc, item, "model", config->model) &&
           yyjson_mut_obj_add_bool(doc, item, "autoApprove", config->auto_approve) &&
           yyjson_mut_obj_add_bool(doc, item, "fallback", config->fallback) &&
           yyjson_mut_obj_add_bool(doc, item, "history", config->share_history) &&
           yyjson_mut_obj_add_bool(doc, item, "memory", config->use_memory);
}

/**
 * Write one message with its attachments' paths and outcomes.
 * @param limit Bytes kept of each text: the full limit for recent messages, an excerpt for older ones.
 */
static bool save_turn(yyjson_mut_doc *doc, yyjson_mut_val *list, const RunnerTurn *turn, size_t limit)
{
    yyjson_mut_val *object = yyjson_mut_arr_add_obj(doc, list);
    yyjson_mut_val *files = object ? yyjson_mut_obj_add_arr(doc, object, "attachments") : NULL;
    yyjson_mut_val *items = files ? yyjson_mut_obj_add_arr(doc, object, "items") : NULL;
    bool ok = items && add_text(doc, object, "message", turn->message, limit) &&
              yyjson_mut_obj_add_strcpy(doc, object, "flow", turn->flow) &&
              yyjson_mut_obj_add_str(doc, object, "outcome", outcome_ids[turn->outcome]);
    const Zist_Attachment *attachments = turn->attachments.data;
    for (size_t i = 0; ok && i < turn->attachments.count; ++i) ok = yyjson_mut_arr_add_strcpy(doc, files, attachments[i].path);
    const HistoryItem *entries = turn->items.data;
    for (size_t i = 0; ok && i < turn->items.count; ++i) {
        const HistoryItem *entry = &entries[i];
        yyjson_mut_val *item = yyjson_mut_arr_add_obj(doc, items);
        ok = item && yyjson_mut_obj_add_str(doc, item, "kind", history_ids[entry->kind]) &&
             yyjson_mut_obj_add_strcpy(doc, item, "key", entry->key) &&
             add_text(doc, item, "title", entry->title, STORED_EXCERPT_LIMIT) &&
             add_text(doc, item, "text", entry->text, limit) && add_text(doc, item, "error", entry->error, limit) &&
             yyjson_mut_obj_add_str(doc, item, "provider", provider_ids[entry->provider]) &&
             yyjson_mut_obj_add_str(doc, item, "state", state_ids[entry->state]) &&
             yyjson_mut_obj_add_bool(doc, item, "success", entry->success) &&
             yyjson_mut_obj_add_int(doc, item, "iteration", entry->iteration) &&
             (entry->kind != HISTORY_AGENT || add_usage(doc, item, &entry->usage));
    }
    return ok;
}

/** Write each agent node's CLI sessions, one lane per provider it has used. */
static bool save_sessions(const Zist_Runner *runner, yyjson_mut_doc *doc, yyjson_mut_val *list)
{
    Session *const *sessions = runner->sessions.data;
    bool ok = true;
    for (size_t i = 0; ok && i < runner->sessions.count; ++i) {
        const Session *session = sessions[i];
        yyjson_mut_val *object = yyjson_mut_arr_add_obj(doc, list);
        yyjson_mut_val *lanes = object ? yyjson_mut_obj_add_arr(doc, object, "lanes") : NULL;
        ok = lanes && yyjson_mut_obj_add_strcpy(doc, object, "key", session->key) &&
             yyjson_mut_obj_add_strcpy(doc, object, "flow", session->flow) &&
             yyjson_mut_obj_add_str(doc, object, "provider", provider_ids[session->config.provider]);
        for (int provider = 0; ok && provider < ZIST_PROVIDER_COUNT; ++provider) {
            const SessionLane *lane = &session->lanes[provider];
            if (!lane->resume) continue;
            yyjson_mut_val *item = yyjson_mut_arr_add_obj(doc, lanes);
            ok = item && yyjson_mut_obj_add_str(doc, item, "provider", provider_ids[provider]) &&
                 yyjson_mut_obj_add_strcpy(doc, item, "resume", lane->resume) &&
                 yyjson_mut_obj_add_uint(doc, item, "seen", lane->seen) &&
                 yyjson_mut_obj_add_uint(doc, item, "context", lane->context_hash) &&
                 yyjson_mut_obj_add_uint(doc, item, "memory", lane->memory_hash);
        }
    }
    return ok;
}

/** Write one step of a resumable run. A step that was running is saved as stopped part way. */
static bool save_step(yyjson_mut_doc *doc, yyjson_mut_val *list, const Step *step)
{
    Zist_StepState state = step->state == ZIST_STEP_RUNNING ? ZIST_STEP_BLOCKED : step->state;
    yyjson_mut_val *object = yyjson_mut_arr_add_obj(doc, list);
    yyjson_mut_val *inputs = object ? yyjson_mut_obj_add_arr(doc, object, "inputs") : NULL;
    bool ok = inputs && yyjson_mut_obj_add_strcpy(doc, object, "key", step->key) &&
              add_text(doc, object, "title", step->title, STORED_EXCERPT_LIMIT) &&
              add_text(doc, object, "source", step->source, STORED_TEXT_LIMIT) &&
              yyjson_mut_obj_add_bool(doc, object, "projectScope", step->scope == ZIST_SOURCE_PROJECT) &&
              yyjson_mut_obj_add_str(doc, object, "kind", kind_ids[step->kind]) && add_config(doc, object, &step->config) &&
              yyjson_mut_obj_add_int(doc, object, "mode", step->decision.mode) &&
              yyjson_mut_obj_add_strcpy(doc, object, "pattern", step->decision.pattern) &&
              yyjson_mut_obj_add_bool(doc, object, "caseSensitive", step->decision.case_sensitive) &&
              yyjson_mut_obj_add_int(doc, object, "maxIterations", step->loop.max_iterations) &&
              yyjson_mut_obj_add_str(doc, object, "state", state_ids[state]) &&
              (state != ZIST_STEP_DONE || yyjson_mut_obj_add_strcpy(doc, object, "value", step->value ? step->value : "")) &&
              add_text(doc, object, "reason", step->state == ZIST_STEP_RUNNING ? "Zist closed while it was running." :
                       step->reason, STORED_EXCERPT_LIMIT) &&
              yyjson_mut_obj_add_bool(doc, object, "interrupted", step->interrupted || step->state == ZIST_STEP_RUNNING) &&
              yyjson_mut_obj_add_bool(doc, object, "upstreamFailed", step->upstream_failed) &&
              yyjson_mut_obj_add_bool(doc, object, "switched", step->switched) &&
              yyjson_mut_obj_add_int(doc, object, "branch", step->branch) &&
              yyjson_mut_obj_add_int(doc, object, "iteration", step->iteration) &&
              yyjson_mut_obj_add_uint(doc, object, "generation", step->generation) &&
              yyjson_mut_obj_add_uint(doc, object, "consumed", step->consumed);
    for (int i = 0; ok && i < ZIST_NODE_INPUT_LIMIT; ++i) {
        yyjson_mut_val *pair = yyjson_mut_arr_add_arr(doc, inputs);
        bool connected = step->inputs[i].step != SIZE_MAX;
        ok = pair && yyjson_mut_arr_add_int(doc, pair, connected ? (int64_t)step->inputs[i].step : -1) &&
             yyjson_mut_arr_add_int(doc, pair, step->inputs[i].port);
    }
    return ok;
}

bool zist_runner_save(const Zist_Runner *runner, yyjson_mut_doc *doc, yyjson_mut_val *object)
{
    yyjson_mut_val *turns = yyjson_mut_obj_add_arr(doc, object, "turns");
    yyjson_mut_val *agents = turns ? yyjson_mut_obj_add_arr(doc, object, "agents") : NULL;
    bool ok = agents && save_sessions(runner, doc, agents);
    RunnerTurn *const *list = runner->turns.data;
    size_t recent = runner->turns.count, used = 0;
    while (recent > 0) {
        const RunnerTurn *turn = list[recent - 1];
        size_t size = stored_size(turn->message, STORED_TEXT_LIMIT);
        const HistoryItem *entries = turn->items.data;
        for (size_t i = 0; i < turn->items.count; ++i) {
            size += stored_size(entries[i].text, STORED_TEXT_LIMIT) + stored_size(entries[i].error, STORED_TEXT_LIMIT);
        }
        if (used && used + size > STORED_RECENT_BUDGET) break;
        used += size;
        --recent;
    }
    for (size_t i = 0; ok && i < runner->turns.count; ++i) {
        ok = save_turn(doc, turns, list[i], i >= recent ? STORED_TEXT_LIMIT : STORED_EXCERPT_LIMIT);
    }
    if (!ok || !runner->step_count || (runner->phase == ZIST_RUN_IDLE && !zist_runner_can_resume(runner))) return ok;
    yyjson_mut_val *run = yyjson_mut_obj_add_obj(doc, object, "run");
    yyjson_mut_val *steps = run ? yyjson_mut_obj_add_arr(doc, run, "steps") : NULL;
    bool paused = runner->phase != ZIST_RUN_IDLE;
    ok = steps && yyjson_mut_obj_add_bool(doc, run, "paused", paused) &&
         add_text(doc, run, "reason", paused ? (runner->pause_reason ? runner->pause_reason : "Zist closed while it was running.") : NULL,
                  STORED_EXCERPT_LIMIT) &&
         (!runner->pause_node[0] || yyjson_mut_obj_add_strcpy(doc, run, "node", runner->pause_node)) &&
         yyjson_mut_obj_add_bool(doc, run, "loopExhausted", runner->loop_exhausted);
    for (size_t i = 0; ok && i < runner->step_count; ++i) ok = save_step(doc, steps, &runner->steps[i]);
    return ok;
}

/** Return a string member, or NULL. */
static const char *read_str(yyjson_val *object, const char *key)
{
    return yyjson_get_str(yyjson_obj_get(object, key));
}

/** Return an unsigned member, or zero. */
static uint64_t read_uint(yyjson_val *object, const char *key)
{
    yyjson_val *value = yyjson_obj_get(object, key);
    return yyjson_is_uint(value) ? yyjson_get_uint(value) : 0;
}

/** Return an integer member clamped to a range, or fallback when absent. */
static int read_int(yyjson_val *object, const char *key, int low, int high, int fallback)
{
    yyjson_val *value = yyjson_obj_get(object, key);
    if (!yyjson_is_int(value)) return fallback;
    int64_t number = yyjson_get_int(value);
    return number < low ? low : number > high ? high : (int)number;
}

/** Read a provider name, defaulting to Claude. */
static Zist_AgentProvider read_provider(yyjson_val *object, const char *key)
{
    size_t provider = lookup(provider_ids, ZIST_PROVIDER_COUNT, read_str(object, key));
    return provider < ZIST_PROVIDER_COUNT ? (Zist_AgentProvider)provider : ZIST_PROVIDER_CLAUDE;
}

/** Read a step state name, or ZIST_STEP_NONE when unknown. */
static Zist_StepState read_state(yyjson_val *object)
{
    size_t state = lookup(state_ids, sizeof(state_ids) / sizeof(state_ids[0]), read_str(object, "state"));
    return state < sizeof(state_ids) / sizeof(state_ids[0]) ? (Zist_StepState)state : ZIST_STEP_NONE;
}

/** Read token usage. */
static Zist_AgentUsage read_usage(yyjson_val *object)
{
    yyjson_val *usage = yyjson_obj_get(object, "usage");
    return (Zist_AgentUsage){.input = read_uint(usage, "input"), .output = read_uint(usage, "output"),
                             .cached_input = read_uint(usage, "cached"), .cache_write = read_uint(usage, "cacheWrite"),
                             .reasoning = read_uint(usage, "reasoning")};
}

/** Read one message. Attachments whose files are gone are left out. */
static RunnerTurn *load_turn(yyjson_val *object)
{
    const char *message = read_str(object, "message");
    yyjson_val *items = yyjson_obj_get(object, "items");
    if (!message || !yyjson_is_arr(items)) return NULL;
    RunnerTurn *turn = calloc(1, sizeof(*turn));
    if (!turn) return NULL;
    ca_dyn_array_init(&turn->attachments, sizeof(Zist_Attachment));
    ca_dyn_array_init(&turn->items, sizeof(HistoryItem));
    turn->message = runner_copy(message);
    const char *flow = read_str(object, "flow");
    snprintf(turn->flow, sizeof(turn->flow), "%s", flow && strlen(flow) < sizeof(turn->flow) ? flow : "");
    size_t outcome = lookup(outcome_ids, sizeof(outcome_ids) / sizeof(outcome_ids[0]), read_str(object, "outcome"));
    turn->outcome = outcome < sizeof(outcome_ids) / sizeof(outcome_ids[0]) ? (TurnOutcome)outcome : TURN_DONE;
    if (turn->outcome == TURN_RUNNING) turn->outcome = TURN_PAUSED;
    bool ok = turn->message != NULL;
    size_t index, count;
    yyjson_val *item;
    yyjson_arr_foreach(yyjson_obj_get(object, "attachments"), index, count, item) {
        const char *path = yyjson_get_str(item), *error;
        Zist_Attachment file;
        if (!ok || !path || turn->attachments.count == ZIST_ATTACHMENT_COUNT_LIMIT ||
            !zist_attachment_open(&file, path, &error)) continue;
        if (!ca_dyn_array_push(&turn->attachments, &file)) zist_attachment_release(&file);
    }
    yyjson_arr_foreach(items, index, count, item) {
        if (!ok) break;
        size_t kind = lookup(history_ids, sizeof(history_ids) / sizeof(history_ids[0]), read_str(item, "kind"));
        const char *key = read_str(item, "key"), *title = read_str(item, "title");
        if (kind == sizeof(history_ids) / sizeof(history_ids[0]) || !key || strlen(key) >= ZIST_NODE_KEY_SIZE || !title) continue;
        HistoryItem entry = {.kind = (HistoryKind)kind, .provider = read_provider(item, "provider"),
                             .state = read_state(item), .success = yyjson_is_true(yyjson_obj_get(item, "success")),
                             .iteration = read_int(item, "iteration", 0, 1000, 0), .usage = read_usage(item)};
        snprintf(entry.key, sizeof(entry.key), "%s", key);
        entry.title = runner_copy(title);
        entry.text = runner_copy(read_str(item, "text"));
        entry.error = runner_copy(read_str(item, "error"));
        ok = entry.title && ca_dyn_array_push(&turn->items, &entry);
        if (!ok) {
            free(entry.title);
            free(entry.text);
            free(entry.error);
        }
    }
    if (!ok) {
        runner_free_turn(turn);
        return NULL;
    }
    return turn;
}

/** Read each node's stored CLI sessions into new sessions owned by the runner's list. */
static bool load_sessions(Zist_Runner *runner, yyjson_val *agents, Ca_DynArray *out)
{
    size_t index, count;
    yyjson_val *item;
    yyjson_arr_foreach(agents, index, count, item) {
        const char *key = read_str(item, "key");
        if (!key || !*key || strlen(key) >= ZIST_NODE_KEY_SIZE) continue;
        Session *session = calloc(1, sizeof(*session));
        if (!session || !ca_dyn_array_push(out, &session)) {
            free(session);
            return false;
        }
        session->runner = runner;
        snprintf(session->key, sizeof(session->key), "%s", key);
        const char *flow = read_str(item, "flow");
        snprintf(session->flow, sizeof(session->flow), "%s", flow && strlen(flow) < sizeof(session->flow) ? flow : "");
        session->config.provider = read_provider(item, "provider");
        size_t lane_index, lane_count;
        yyjson_val *lane;
        yyjson_arr_foreach(yyjson_obj_get(item, "lanes"), lane_index, lane_count, lane) {
            const char *resume = read_str(lane, "resume");
            SessionLane *target = &session->lanes[read_provider(lane, "provider")];
            if (!resume || target->resume) continue;
            target->resume = runner_copy(resume);
            if (!target->resume) return false;
            target->seen = (size_t)read_uint(lane, "seen");
            target->context_hash = read_uint(lane, "context");
            target->memory_hash = read_uint(lane, "memory");
        }
    }
    return true;
}

/** Read an agent configuration. */
static Zist_AgentConfig read_config(yyjson_val *object)
{
    yyjson_val *config = yyjson_obj_get(object, "config");
    Zist_AgentConfig result = {.provider = read_provider(config, "provider"),
                               .access = (Zist_AgentAccess)read_int(config, "access", 0, ZIST_ACCESS_COUNT - 1, ZIST_ACCESS_ASK),
                               .auto_approve = yyjson_is_true(yyjson_obj_get(config, "autoApprove")),
                               .fallback = yyjson_is_true(yyjson_obj_get(config, "fallback")),
                               .share_history = !yyjson_is_false(yyjson_obj_get(config, "history")),
                               .use_memory = !yyjson_is_false(yyjson_obj_get(config, "memory"))};
    const char *model = read_str(config, "model");
    if (model) snprintf(result.model, sizeof(result.model), "%s", model);
    return result;
}

/** Read the steps of a resumable run. Returns false when they do not describe a valid run. */
static bool load_steps(yyjson_val *list, Step **out, size_t *out_count)
{
    size_t count = yyjson_arr_size(list);
    if (!count) return false;
    Step *steps = calloc(count, sizeof(*steps));
    if (!steps) return false;
    bool ok = true;
    size_t index, total;
    yyjson_val *item;
    yyjson_arr_foreach(list, index, total, item) {
        Step *step = &steps[index];
        const char *key = read_str(item, "key"), *title = read_str(item, "title");
        size_t kind = lookup(kind_ids, ZIST_NODE_KIND_COUNT, read_str(item, "kind"));
        Zist_StepState state = read_state(item);
        if (!key || !*key || strlen(key) >= ZIST_NODE_KEY_SIZE || !title || kind == ZIST_NODE_KIND_COUNT ||
            state == ZIST_STEP_NONE) {
            ok = false;
            break;
        }
        snprintf(step->key, sizeof(step->key), "%s", key);
        step->kind = (Zist_NodeKind)kind;
        step->title = runner_copy(title);
        step->source = runner_copy(read_str(item, "source"));
        step->scope = yyjson_is_true(yyjson_obj_get(item, "projectScope")) ? ZIST_SOURCE_PROJECT : ZIST_SOURCE_FLOW;
        step->config = read_config(item);
        step->decision.mode = (Zist_DecisionMode)read_int(item, "mode", 0, ZIST_DECISION_MODE_COUNT - 1, 0);
        step->decision.case_sensitive = yyjson_is_true(yyjson_obj_get(item, "caseSensitive"));
        const char *pattern = read_str(item, "pattern");
        if (pattern) snprintf(step->decision.pattern, sizeof(step->decision.pattern), "%s", pattern);
        step->loop.max_iterations = read_int(item, "maxIterations", 1, ZIST_LOOP_LIMIT, 3);
        step->state = state == ZIST_STEP_RUNNING ? ZIST_STEP_BLOCKED : state;
        step->value = state == ZIST_STEP_DONE ? runner_copy(read_str(item, "value")) : NULL;
        step->reason = runner_copy(read_str(item, "reason"));
        step->interrupted = yyjson_is_true(yyjson_obj_get(item, "interrupted"));
        step->upstream_failed = yyjson_is_true(yyjson_obj_get(item, "upstreamFailed"));
        step->switched = yyjson_is_true(yyjson_obj_get(item, "switched"));
        step->branch = read_int(item, "branch", -1, ZIST_NODE_OUTPUT_LIMIT - 1, -1);
        step->iteration = read_int(item, "iteration", 0, 1000, 1);
        step->generation = read_uint(item, "generation");
        step->consumed = read_uint(item, "consumed");
        yyjson_val *inputs = yyjson_obj_get(item, "inputs");
        for (int input = 0; input < ZIST_NODE_INPUT_LIMIT; ++input) {
            yyjson_val *pair = yyjson_arr_get(inputs, (size_t)input);
            yyjson_val *source = yyjson_arr_get(pair, 0), *port = yyjson_arr_get(pair, 1);
            int64_t at = yyjson_is_int(source) ? yyjson_get_int(source) : -1;
            int64_t out_port = yyjson_is_int(port) ? yyjson_get_int(port) : 0;
            bool valid = at >= 0 && (size_t)at < count && (size_t)at != index && out_port >= 0 &&
                         out_port < ZIST_NODE_OUTPUT_LIMIT;
            step->inputs[input] = valid ? (StepInput){.step = (size_t)at, .port = (int)out_port} : (StepInput){.step = SIZE_MAX};
        }
        if (!step->title || (step->state == ZIST_STEP_DONE && !step->value)) {
            ok = false;
            break;
        }
    }
    if (!ok) {
        for (size_t i = 0; i < count; ++i) {
            free(steps[i].title);
            free(steps[i].source);
            free(steps[i].value);
            free(steps[i].reason);
        }
        free(steps);
        return false;
    }
    *out = steps;
    *out_count = count;
    return true;
}

/** Publish a stored conversation as the events that originally built it, so transcripts can redraw it. */
static void replay(Zist_Runner *runner)
{
    RunnerTurn **turns = runner->turns.data;
    for (size_t i = 0; i < runner->turns.count; ++i) {
        const RunnerTurn *turn = turns[i];
        runner_emit(runner, (Zist_RunEvent){.type = ZIST_RUN_STARTED, .replay = true, .text = turn->message,
                                            .title = turn->flow, .attachments = turn->attachments.data,
                                            .attachment_count = turn->attachments.count});
        const HistoryItem *items = turn->items.data;
        for (size_t j = 0; j < turn->items.count; ++j) {
            const HistoryItem *item = &items[j];
            Zist_RunEvent event = {.replay = true, .node = item->key, .title = item->title, .provider = item->provider,
                                   .iteration = item->iteration, .text = item->text, .success = item->success};
            switch (item->kind) {
            case HISTORY_AGENT:
                event.type = ZIST_RUN_STEP_STARTED;
                runner_emit(runner, event);
                if (item->text && *item->text) {
                    event.type = ZIST_RUN_STEP_TEXT;
                    runner_emit(runner, event);
                }
                event.type = ZIST_RUN_STEP_FINISHED;
                event.success = item->state == ZIST_STEP_DONE;
                event.text = item->error;
                event.usage = item->usage;
                runner_emit(runner, event);
                break;
            case HISTORY_NOTICE: event.type = ZIST_RUN_NOTICE; runner_emit(runner, event); break;
            case HISTORY_DECISION: event.type = ZIST_RUN_DECISION; runner_emit(runner, event); break;
            case HISTORY_MEMORY: event.type = ZIST_RUN_MEMORY; runner_emit(runner, event); break;
            case HISTORY_LOOP:
                event.type = ZIST_RUN_LOOP;
                event.detail = item->text;
                event.text = NULL;
                runner_emit(runner, event);
                break;
            }
        }
        bool last = i + 1 == runner->turns.count;
        if (turn->outcome == TURN_PAUSED && last && runner->phase == ZIST_RUN_HALTED) continue;
        runner_emit(runner, (Zist_RunEvent){.type = ZIST_RUN_FINISHED, .replay = true,
                                            .success = turn->outcome == TURN_DONE,
                                            .text = turn->outcome == TURN_CANCELLED ? "Discarded." :
                                                    turn->outcome == TURN_DONE ? NULL : "Some steps did not finish."});
    }
    runner_emit(runner, (Zist_RunEvent){.type = ZIST_RUN_STATES_CHANGED, .replay = true});
    if (runner->phase == ZIST_RUN_HALTED) {
        runner_emit(runner, (Zist_RunEvent){.type = ZIST_RUN_PAUSED, .replay = true,
                                            .node = runner->pause_node[0] ? runner->pause_node : NULL,
                                            .text = runner->pause_reason});
    }
}

bool zist_runner_load(Zist_Runner *runner, yyjson_val *object, const char **error)
{
    *error = NULL;
    if (runner->phase == ZIST_RUN_ACTIVE) {
        *error = "Wait for the current message to finish.";
        return false;
    }
    yyjson_val *turn_list = yyjson_obj_get(object, "turns");
    yyjson_val *agent_list = yyjson_obj_get(object, "agents");
    if (!yyjson_is_arr(turn_list) || (agent_list && !yyjson_is_arr(agent_list))) {
        *error = "This session is not a Zist conversation.";
        return false;
    }
    Ca_DynArray turns, sessions;
    ca_dyn_array_init(&turns, sizeof(RunnerTurn *));
    ca_dyn_array_init(&sessions, sizeof(Session *));
    bool ok = load_sessions(runner, agent_list, &sessions);
    size_t index, count;
    yyjson_val *item;
    yyjson_arr_foreach(turn_list, index, count, item) {
        if (!ok) break;
        RunnerTurn *turn = load_turn(item);
        if (turn && !ca_dyn_array_push(&turns, &turn)) {
            runner_free_turn(turn);
            ok = false;
        }
    }
    Step *steps = NULL;
    size_t step_count = 0;
    yyjson_val *run = yyjson_obj_get(object, "run");
    bool restored_run = ok && turns.count && run && load_steps(yyjson_obj_get(run, "steps"), &steps, &step_count);
    if (!ok) {
        RunnerTurn **loaded = turns.data;
        for (size_t i = 0; i < turns.count; ++i) runner_free_turn(loaded[i]);
        Session **opened = sessions.data;
        for (size_t i = 0; i < sessions.count; ++i) {
            for (int lane = 0; lane < ZIST_PROVIDER_COUNT; ++lane) free(opened[i]->lanes[lane].resume);
            free(opened[i]);
        }
        ca_dyn_array_destroy(&turns);
        ca_dyn_array_destroy(&sessions);
        *error = "Out of memory.";
        return false;
    }

    zist_runner_discard(runner);
    runner_emit(runner, (Zist_RunEvent){.type = ZIST_RUN_CLEARING});
    runner_clear_steps(runner);
    runner_clear_sessions(runner);
    runner_clear_turns(runner);
    ca_dyn_array_swap(&runner->turns, &turns);
    ca_dyn_array_swap(&runner->sessions, &sessions);
    ca_dyn_array_destroy(&turns);
    ca_dyn_array_destroy(&sessions);
    free(runner->pause_reason);
    runner->pause_reason = NULL;
    runner->pause_node[0] = '\0';
    runner->phase = ZIST_RUN_IDLE;
    runner->pausing = false;
    runner->agent_turns = 0;
    runner->loop_exhausted = false;
    RunnerTurn *newest = runner_current_turn(runner);
    snprintf(runner->run_flow, sizeof(runner->run_flow), "%s", newest ? newest->flow : "");
    if (restored_run) {
        runner->steps = steps;
        runner->step_count = step_count;
        runner->loop_exhausted = yyjson_is_true(yyjson_obj_get(run, "loopExhausted"));
        if (yyjson_is_true(yyjson_obj_get(run, "paused"))) {
            runner->phase = ZIST_RUN_HALTED;
            runner->pause_reason = runner_copy(read_str(run, "reason"));
            const char *node = read_str(run, "node");
            if (node) snprintf(runner->pause_node, sizeof(runner->pause_node), "%s", node);
            RunnerTurn *turn = runner_current_turn(runner);
            if (turn) turn->outcome = TURN_PAUSED;
        }
    }
    runner_emit(runner, (Zist_RunEvent){.type = ZIST_RUN_CLEARED, .replay = true});
    replay(runner);
    return true;
}
