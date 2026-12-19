#include "runner_internal.h"
#include "agent_discovery.h"
#include "project.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/** How an input stands while its node waits to run. */
typedef enum {
    INPUT_NONE,    /* Not connected. */
    INPUT_WAIT,    /* The source has not settled. */
    INPUT_LIVE,    /* The source produced a value through this port, possibly empty. */
    INPUT_DEAD,    /* The source is on a Decision branch that was not taken. */
    INPUT_FAILED,  /* The source failed or was skipped because something before it failed. */
} InputStatus;

char *runner_copy(const char *text)
{
    if (!text) return NULL;
    size_t size = strlen(text) + 1;
    char *copy = malloc(size);
    if (copy) memcpy(copy, text, size);
    return copy;
}

char *runner_copy_prefix(const char *text, size_t limit)
{
    if (!text) return NULL;
    size_t length = strlen(text);
    if (length > limit) {
        length = limit;
        while (length && ((unsigned char)text[length] & 0xC0) == 0x80) --length;
    }
    char *copy = malloc(length + 1);
    if (!copy) return NULL;
    memcpy(copy, text, length);
    copy[length] = '\0';
    return copy;
}

bool runner_text_append(RunnerText *text, const char *bytes)
{
    size_t length = strlen(bytes);
    if (text->length + length + 1 > text->capacity) {
        size_t capacity = text->capacity ? text->capacity : 256;
        while (capacity < text->length + length + 1) capacity *= 2;
        char *data = realloc(text->data, capacity);
        if (!data) return false;
        text->data = data;
        text->capacity = capacity;
    }
    memcpy(text->data + text->length, bytes, length + 1);
    text->length += length;
    return true;
}

void runner_emit(Zist_Runner *runner, Zist_RunEvent event)
{
    const RunnerObserver *observers = runner->observers.data;
    for (size_t i = 0; i < runner->observers.count; ++i) observers[i].observe(&event, observers[i].context);
}

/** Build a step event carrying the step's identity. */
static Zist_RunEvent step_event(Zist_RunEventType type, const Step *step)
{
    return (Zist_RunEvent){.type = type, .node = step->key, .title = step->title, .provider = step->config.provider,
                           .iteration = step->iteration};
}

/** Tell observers the conversation changed in a way worth saving. */
static void checkpoint(Zist_Runner *runner)
{
    runner_emit(runner, (Zist_RunEvent){.type = ZIST_RUN_CHECKPOINT});
}

RunnerTurn *runner_current_turn(const Zist_Runner *runner)
{
    return runner->turns.count ? ((RunnerTurn **)runner->turns.data)[runner->turns.count - 1] : NULL;
}

/** Release an outcome's strings. */
static void free_item(HistoryItem *item)
{
    free(item->title);
    free(item->text);
    free(item->error);
}

void runner_free_turn(RunnerTurn *turn)
{
    if (!turn) return;
    Zist_Attachment *attachments = turn->attachments.data;
    for (size_t i = 0; i < turn->attachments.count; ++i) zist_attachment_release(&attachments[i]);
    ca_dyn_array_destroy(&turn->attachments);
    HistoryItem *items = turn->items.data;
    for (size_t i = 0; i < turn->items.count; ++i) free_item(&items[i]);
    ca_dyn_array_destroy(&turn->items);
    free(turn->message);
    free(turn);
}

void runner_clear_turns(Zist_Runner *runner)
{
    RunnerTurn **turns = runner->turns.data;
    for (size_t i = 0; i < runner->turns.count; ++i) runner_free_turn(turns[i]);
    ca_dyn_array_clear(&runner->turns);
}

HistoryItem *runner_record(Zist_Runner *runner, HistoryKind kind, const Step *step, const char *text)
{
    RunnerTurn *turn = runner_current_turn(runner);
    if (!turn) return NULL;
    HistoryItem item = {.kind = kind, .state = step ? step->state : ZIST_STEP_NONE,
                        .provider = step ? step->config.provider : ZIST_PROVIDER_CLAUDE,
                        .iteration = step ? step->iteration : 0, .usage = step ? step->usage : (Zist_AgentUsage){0}};
    snprintf(item.key, sizeof(item.key), "%s", step ? step->key : "");
    item.title = runner_copy(step ? step->title : "Workflow");
    item.text = runner_copy(text);
    if (!item.title || (text && !item.text) || !ca_dyn_array_push(&turn->items, &item)) {
        free_item(&item);
        return NULL;
    }
    return ca_dyn_array_back(&turn->items);
}

/** Stop and release a session's CLI process. Must not run inside agent polling. */
static void close_agent(Session *session)
{
    zist_agent_close(session->agent);
    session->agent = NULL;
    session->connected = false;
    session->ended = false;
}

/** Release a session after closing its agent. */
static void free_session(Session *session)
{
    close_agent(session);
    for (int i = 0; i < ZIST_PROVIDER_COUNT; ++i) free(session->lanes[i].resume);
    free(session);
}

Session *runner_session(Zist_Runner *runner, const char *key, bool create)
{
    Session *const *sessions = runner->sessions.data;
    for (size_t i = 0; i < runner->sessions.count; ++i) {
        if (!strcmp(sessions[i]->key, key) && !strcmp(sessions[i]->flow, runner->run_flow)) return sessions[i];
    }
    if (!create) return NULL;
    Session *session = calloc(1, sizeof(*session));
    if (!session || !ca_dyn_array_push(&runner->sessions, &session)) {
        free(session);
        return NULL;
    }
    session->runner = runner;
    snprintf(session->flow, sizeof(session->flow), "%s", runner->run_flow);
    snprintf(session->key, sizeof(session->key), "%s", key);
    return session;
}

void runner_clear_sessions(Zist_Runner *runner)
{
    Session **sessions = runner->sessions.data;
    for (size_t i = 0; i < runner->sessions.count; ++i) free_session(sessions[i]);
    ca_dyn_array_clear(&runner->sessions);
}

/** Release the text a step produced or prepared, keeping its identity and configuration. */
static void clear_output(Step *step)
{
    free(step->value);
    free(step->prompt);
    free(step->reason);
    free(step->reply.data);
    step->value = step->prompt = step->reason = NULL;
    step->reply = (RunnerText){0};
}

void runner_clear_steps(Zist_Runner *runner)
{
    for (size_t i = 0; i < runner->step_count; ++i) {
        Step *step = &runner->steps[i];
        if (step->session && step->session->step == step) step->session->step = NULL;
        clear_output(step);
        free(step->title);
        free(step->source);
    }
    free(runner->steps);
    runner->steps = NULL;
    runner->step_count = 0;
}

/** Find the step for a node key. */
static Step *find_step(const Zist_Runner *runner, const char *key)
{
    for (size_t i = 0; key && i < runner->step_count; ++i) {
        if (!strcmp(runner->steps[i].key, key)) return &runner->steps[i];
    }
    return NULL;
}

/** Report how a step's input stands. A Decision's value only flows through the branch it chose. */
static InputStatus input_status(const Zist_Runner *runner, const Step *step, int input)
{
    StepInput link = step->inputs[input];
    if (link.step == SIZE_MAX || link.step >= runner->step_count) return INPUT_NONE;
    const Step *source = &runner->steps[link.step];
    switch (source->state) {
    case ZIST_STEP_DONE:
        return source->kind == ZIST_NODE_DECISION && source->branch != link.port ? INPUT_DEAD : INPUT_LIVE;
    case ZIST_STEP_FAILED:
        return INPUT_FAILED;
    case ZIST_STEP_SKIPPED:
        return source->upstream_failed ? INPUT_FAILED : INPUT_LIVE;
    case ZIST_STEP_BYPASSED:
        return INPUT_DEAD;
    default:
        return INPUT_WAIT;
    }
}

const char *runner_input_value(const Zist_Runner *runner, const Step *step, int input)
{
    if (input_status(runner, step, input) != INPUT_LIVE) return NULL;
    const char *value = runner->steps[step->inputs[input].step].value;
    return value && *value ? value : NULL;
}

/** The step whose reply is being scanned for facts to remember. */
typedef struct {
    Zist_Runner *runner;
    const Step *step;
} FactScan;

/** Store one fact an agent asked to remember, and report it when it is new to the project's memory. */
static void remember_fact(const char *fact, void *context)
{
    const FactScan *scan = context;
    Zist_Memory *memory = scan->runner->memory;
    uint64_t before = zist_memory_revision(memory);
    if (!zist_memory_add(memory, fact, scan->step->title) || zist_memory_revision(memory) == before) return;
    size_t count;
    const Zist_MemoryEntry *entries = zist_memory_entries(memory, &count);
    const char *stored = count ? entries[count - 1].text : fact;
    runner_record(scan->runner, HISTORY_MEMORY, scan->step, stored);
    Zist_RunEvent event = step_event(ZIST_RUN_MEMORY, scan->step);
    event.text = stored;
    runner_emit(scan->runner, event);
}

/** Record an agent's outcome in the conversation and add the facts it asked to remember. */
static void record_agent(Zist_Runner *runner, Step *step, const char *error)
{
    HistoryItem *item = runner_record(runner, HISTORY_AGENT, step, step->value);
    if (item && error) item->error = runner_copy(error);
    if (step->state != ZIST_STEP_DONE || !step->value || !step->config.use_memory || !runner->memory) return;
    FactScan scan = {.runner = runner, .step = step};
    zist_memory_scan(step->value, remember_fact, &scan);
}

/** Settle a step and notify observers. Agent steps always report their outcome and are recorded. */
static void settle(Zist_Runner *runner, Step *step, Zist_StepState state, const char *reason)
{
    bool was_running = step->state == ZIST_STEP_RUNNING;
    step->state = state;
    if (step->session && step->session->step == step) step->session->step = NULL;
    free(step->prompt);
    step->prompt = NULL;
    if (state == ZIST_STEP_DONE) ++step->generation;
    if (was_running) {
        if (step->kind == ZIST_NODE_AGENT) record_agent(runner, step, state == ZIST_STEP_DONE ? NULL : reason);
        Zist_RunEvent event = step_event(ZIST_RUN_STEP_FINISHED, step);
        event.success = state == ZIST_STEP_DONE;
        event.text = reason;
        event.usage = step->usage;
        runner_emit(runner, event);
        checkpoint(runner);
    } else if (reason) {
        runner_record(runner, HISTORY_NOTICE, step, reason);
        Zist_RunEvent event = step_event(ZIST_RUN_NOTICE, step);
        event.text = reason;
        runner_emit(runner, event);
    }
    runner->advance = true;
}

/**
 * Stop a step so that it runs again when the run resumes.
 * @param interrupted The agent had started on its prompt, so the next attempt says it was cut short.
 */
static void block(Zist_Runner *runner, Step *step, const char *reason, bool interrupted)
{
    bool was_running = step->state == ZIST_STEP_RUNNING;
    step->state = ZIST_STEP_BLOCKED;
    step->interrupted = step->interrupted || interrupted;
    if (step->session && step->session->step == step) step->session->step = NULL;
    free(step->prompt);
    free(step->reply.data);
    step->prompt = NULL;
    step->reply = (RunnerText){0};
    free(step->reason);
    step->reason = runner_copy(reason);
    if (!runner->pause_reason) {
        runner->pause_reason = runner_copy(reason);
        snprintf(runner->pause_node, sizeof(runner->pause_node), "%s", step->key);
    }
    if (was_running) {
        Zist_RunEvent event = step_event(ZIST_RUN_STEP_PAUSED, step);
        event.text = reason;
        runner_emit(runner, event);
    }
    runner->advance = true;
}

/** Send a prepared prompt on a connected session and bring the session's lane up to date once it is accepted. */
static void send_prompt(Zist_Runner *runner, Step *step)
{
    Session *session = step->session;
    if (!step->prompt || !session->connected) return;
    Zist_AgentImage images[ZIST_ATTACHMENT_COUNT_LIMIT];
    size_t image_count = 0;
    RunnerTurn *turn = runner_current_turn(runner);
    const Zist_Attachment *attachments = turn ? turn->attachments.data : NULL;
    size_t attachment_count = turn ? turn->attachments.count : 0;
    for (size_t i = 0; step->sees_message && i < attachment_count && image_count < ZIST_ATTACHMENT_COUNT_LIMIT; ++i) {
        if (attachments[i].kind != ZIST_ATTACHMENT_IMAGE) continue;
        images[image_count++] = (Zist_AgentImage){.path = attachments[i].path, .media_type = attachments[i].media_type};
    }
    Zist_AgentInput input = {.text = step->prompt, .images = images, .image_count = image_count};
    if (!zist_agent_send(session->agent, &input)) {
        settle(runner, step, ZIST_STEP_FAILED, "The agent did not accept the prompt.");
        return;
    }
    SessionLane *lane = &session->lanes[session->config.provider];
    lane->seen = step->pending.seen;
    lane->context_hash = step->pending.context_hash;
    lane->memory_hash = step->pending.memory_hash;
    step->interrupted = false;
    free(step->prompt);
    step->prompt = NULL;
}

/**
 * Handle a turn refused for a usage limit: continue on another installed provider when the node allows it, otherwise
 * stop the step so the user can switch it or wait and resume.
 */
static void usage_limited(Zist_Runner *runner, Step *step, const char *text)
{
    Zist_AgentProvider from = step->config.provider;
    Zist_AgentProvider to = step->config.fallback && !step->switched ? zist_fallback_provider(from) : ZIST_PROVIDER_COUNT;
    if (to != ZIST_PROVIDER_COUNT) {
        step->switched = true;
        step->config.provider = to;
        step->config.model[0] = '\0';
        if (step->session && step->session->step == step) step->session->step = NULL;
        step->state = ZIST_STEP_PENDING;
        free(step->reply.data);
        step->reply = (RunnerText){0};
        char notice[256];
        snprintf(notice, sizeof(notice), "%s reached its usage limit, so %s continues on %s with the conversation so far.",
                 zist_agent_provider_name(from), step->title, zist_agent_provider_name(to));
        Zist_RunEvent finished = step_event(ZIST_RUN_STEP_FINISHED, step);
        finished.provider = from;
        finished.text = text ? text : "Usage limit reached.";
        runner_emit(runner, finished);
        runner_record(runner, HISTORY_NOTICE, step, notice);
        Zist_RunEvent event = step_event(ZIST_RUN_NOTICE, step);
        event.text = notice;
        runner_emit(runner, event);
        runner->advance = true;
        return;
    }
    char reason[320];
    snprintf(reason, sizeof(reason), "%s reached %s's usage limit. Switch the agent to another provider, or wait "
             "until the limit resets, then resume.", step->title, zist_agent_provider_name(from));
    block(runner, step, reason, true);
}

/** Decide what a failed or lost turn means: a usage limit, a stale stored session, a stop, or a real failure. */
static void agent_failed(Zist_Runner *runner, Step *step, Session *session, const char *text, bool limited)
{
    if (runner->pausing) {
        block(runner, step, "Stopped.", true);
        return;
    }
    if (limited || session->limited || runner_usage_limited(text)) {
        session->limited = false;
        session->ended = true;
        usage_limited(runner, step, text);
        return;
    }
    SessionLane *lane = &session->lanes[session->config.provider];
    if (lane->resume && !step->reply.length && !step->retried_fresh && runner_missing_session(text)) {
        free(lane->resume);
        *lane = (SessionLane){0};
        step->retried_fresh = true;
        step->state = ZIST_STEP_PENDING;
        session->step = NULL;
        session->ended = true;
        runner->advance = true;
        return;
    }
    settle(runner, step, ZIST_STEP_FAILED, text ? text : "The agent turn failed.");
}

/** Route one agent event to its session's active step. */
static void agent_event(const Zist_AgentEvent *event, void *context)
{
    Session *session = context;
    Zist_Runner *runner = session->runner;
    Step *step = session->step;
    switch (event->type) {
    case ZIST_AGENT_READY:
        session->connected = true;
        if (step) send_prompt(runner, step);
        return;
    case ZIST_AGENT_SESSION: {
        SessionLane *lane = &session->lanes[session->config.provider];
        if (!event->id || (lane->resume && !strcmp(lane->resume, event->id))) return;
        char *resume = runner_copy(event->id);
        if (!resume) return;
        free(lane->resume);
        lane->resume = resume;
        checkpoint(runner);
        return;
    }
    case ZIST_AGENT_QUOTA:
        if (event->quota.status == ZIST_QUOTA_LIMIT_REACHED && step && step->state == ZIST_STEP_RUNNING) {
            session->limited = true;
        }
        return;
    case ZIST_AGENT_DISCONNECTED:
        session->connected = false;
        session->ended = true;
        if (step && step->state == ZIST_STEP_RUNNING) agent_failed(runner, step, session, event->text, false);
        return;
    case ZIST_AGENT_ERROR:
        if (step && step->state == ZIST_STEP_RUNNING && !session->connected) {
            session->ended = true;
            agent_failed(runner, step, session, event->text, false);
        } else if (step) {
            Zist_RunEvent notice = step_event(ZIST_RUN_NOTICE, step);
            notice.text = event->text;
            runner_emit(runner, notice);
        }
        return;
    default:
        break;
    }
    if (!step || step->state != ZIST_STEP_RUNNING) return;
    Zist_RunEvent out = step_event(ZIST_RUN_STEP_TEXT, step);
    switch (event->type) {
    case ZIST_AGENT_TEXT:
        if (!event->text || !runner_text_append(&step->reply, event->text)) return;
        out.text = event->text;
        runner_emit(runner, out);
        break;
    case ZIST_AGENT_THINKING:
        if (!event->text) return;
        out.type = ZIST_RUN_STEP_THINKING;
        out.text = event->text;
        runner_emit(runner, out);
        break;
    case ZIST_AGENT_ACTIVITY:
        out.type = ZIST_RUN_STEP_ACTIVITY;
        out.id = event->id;
        out.text = event->text;
        out.detail = event->detail;
        out.success = event->success;
        out.error = event->error;
        runner_emit(runner, out);
        break;
    case ZIST_AGENT_APPROVAL:
        out.type = ZIST_RUN_STEP_APPROVAL;
        out.id = event->id;
        out.text = event->text;
        out.detail = event->detail;
        /* The request is stored before the event is published, so it can be answered from here. */
        out.success = (step->config.auto_approve || runner->auto_approve) && session->agent &&
                      zist_agent_approve(session->agent, event->id, true);
        runner_emit(runner, out);
        break;
    case ZIST_AGENT_USAGE:
        step->usage.input += event->usage.input;
        step->usage.output += event->usage.output;
        step->usage.cached_input += event->usage.cached_input;
        step->usage.cache_write += event->usage.cache_write;
        step->usage.reasoning += event->usage.reasoning;
        if (event->usage.has_cost) {
            step->usage.estimated_cost_usd += event->usage.estimated_cost_usd;
            step->usage.has_cost = true;
        }
        break;
    case ZIST_AGENT_FINISHED:
        if (!event->success) {
            agent_failed(runner, step, session, event->text, event->limited);
            break;
        }
        if (event->limited || (session->limited && step->reply.length <= RUNNER_LIMIT_NOTICE_SIZE &&
                               (!step->reply.length || runner_usage_limited(step->reply.data)))) {
            char *notice = step->reply.length ? runner_copy(step->reply.data) : NULL;
            agent_failed(runner, step, session, notice, true);
            free(notice);
            break;
        }
        session->limited = false;
        free(step->value);
        step->value = step->reply.data ? step->reply.data : runner_copy("");
        step->reply = (RunnerText){0};
        settle(runner, step, step->value ? ZIST_STEP_DONE : ZIST_STEP_FAILED, step->value ? NULL : "Out of memory.");
        break;
    default:
        break;
    }
}

/**
 * Report whether the value at a step's input carries the user's message, through Concat, Loop, and Decision nodes.
 * @param depth Steps already walked; bounds the search through loops.
 */
static bool carries_message(const Zist_Runner *runner, size_t source, size_t depth)
{
    if (source == SIZE_MAX || source >= runner->step_count || depth > runner->step_count) return false;
    const Step *step = &runner->steps[source];
    switch (step->kind) {
    case ZIST_NODE_CHAT:
        return true;
    case ZIST_NODE_CONCAT:
    case ZIST_NODE_MERGE:
    case ZIST_NODE_LOOP:
        return carries_message(runner, step->inputs[0].step, depth + 1) ||
               carries_message(runner, step->inputs[1].step, depth + 1);
    case ZIST_NODE_DECISION:
        return carries_message(runner, step->inputs[ZIST_DECISION_VALUE].step, depth + 1);
    default:
        return false;
    }
}

/** Report whether two agent configurations would launch identical CLI sessions. */
static bool same_config(const Zist_AgentConfig *a, const Zist_AgentConfig *b)
{
    return a->provider == b->provider && a->access == b->access && !strcmp(a->model, b->model);
}

/** Open or reuse a session for an agent step and queue its prompt. */
static void start_agent(Zist_Runner *runner, Step *step)
{
    const char *prompt = runner_input_value(runner, step, ZIST_AGENT_PROMPT);
    if (!prompt) {
        settle(runner, step, ZIST_STEP_SKIPPED, step->inputs[ZIST_AGENT_PROMPT].step == SIZE_MAX ?
               "Skipped: its Prompt input is not connected." : "Skipped: its prompt was empty.");
        return;
    }
    if (runner->agent_turns >= RUNNER_AGENT_TURN_LIMIT) {
        char reason[160];
        snprintf(reason, sizeof(reason), "This message has used %d agent turns. Resume to allow more.",
                 RUNNER_AGENT_TURN_LIMIT);
        block(runner, step, reason, false);
        return;
    }
    Session *session = runner_session(runner, step->key, true);
    if (!session) {
        settle(runner, step, ZIST_STEP_FAILED, "Out of memory.");
        return;
    }
    if (session->agent && (session->ended || !same_config(&session->config, &step->config) ||
                           session->context_limit != runner->context_limit)) close_agent(session);
    session->config = step->config;
    step->session = session;
    if (!runner_compose_prompt(runner, step, prompt)) {
        settle(runner, step, ZIST_STEP_FAILED, "Out of memory.");
        return;
    }
    step->sees_message = carries_message(runner, step->inputs[ZIST_AGENT_PROMPT].step, 0);
    session->step = step;
    step->state = ZIST_STEP_RUNNING;
    ++runner->agent_turns;
    runner_emit(runner, step_event(ZIST_RUN_STEP_STARTED, step));
    if (!session->agent) {
        Zist_AgentLocation location;
        if (!zist_locate_agent(step->config.provider, &location)) {
            settle(runner, step, ZIST_STEP_FAILED, zist_agent_provider_info(step->config.provider)->missing);
            return;
        }
        session->agent = zist_agent_open(location.driver, location.executable, &(Zist_AgentOptions){
            .directory = runner->root, .resume_id = session->lanes[step->config.provider].resume,
            .model = step->config.model[0] ? step->config.model : NULL,
            .access = step->config.access, .context_limit = runner->context_limit, .isolated = true,
        }, agent_event, session);
        session->context_limit = runner->context_limit;
        free(location.executable);
        if (!session->agent) {
            settle(runner, step, ZIST_STEP_FAILED, "Could not start the agent CLI.");
            return;
        }
    }
    send_prompt(runner, step);
}

/** Read a document node's file from the active flow's folder or the open project. */
static void load_document(Zist_Runner *runner, Step *step)
{
    const char *note = NULL;
    Zist_Project project = {.root = step->scope == ZIST_SOURCE_PROJECT ? runner->root : runner->flow};
    char *content = step->source ? zist_project_read_file(&project, step->source, &note) : NULL;
    if (!content) {
        char reason[256];
        snprintf(reason, sizeof(reason), "Skipped %s: %s.", step->source ? step->source : "an unlinked document",
                 note ? note : "the file could not be read");
        settle(runner, step, ZIST_STEP_SKIPPED, reason);
        return;
    }
    free(step->value);
    if (step->kind == ZIST_NODE_SKILL) {
        size_t size = strlen(step->title) + strlen(content) + 8;
        step->value = malloc(size);
        if (step->value) snprintf(step->value, size, "## %s\n\n%s", step->title, content);
        free(content);
    } else {
        step->value = content;
    }
    settle(runner, step, step->value ? ZIST_STEP_DONE : ZIST_STEP_FAILED, step->value ? NULL : "Out of memory.");
}

/** Resolve the Chat node to the user's message followed by its attachments. */
static void resolve_chat(Zist_Runner *runner, Step *step)
{
    RunnerTurn *turn = runner_current_turn(runner);
    free(step->value);
    step->value = turn ? zist_attachment_compose(turn->message, turn->attachments.data, turn->attachments.count) : NULL;
    settle(runner, step, step->value ? ZIST_STEP_DONE : ZIST_STEP_FAILED, step->value ? NULL : "Out of memory.");
}

/** Join two optional texts with a blank line; an input that is absent, empty, or on a branch not taken is left out. */
static void concatenate(Zist_Runner *runner, Step *step)
{
    const char *a = runner_input_value(runner, step, 0);
    const char *b = runner_input_value(runner, step, 1);
    size_t size = (a ? strlen(a) : 0) + (b ? strlen(b) : 0) + 3;
    free(step->value);
    step->value = malloc(size);
    if (step->value) snprintf(step->value, size, "%s%s%s", a ? a : "", a && b ? "\n\n" : "", b ? b : "");
    settle(runner, step, step->value ? ZIST_STEP_DONE : ZIST_STEP_FAILED, step->value ? NULL : "Out of memory.");
}

/**
 * Send a Decision's value down one branch.
 * @param value The settled Decision input, or NULL if absent or empty.
 * @param note Optional reviewer note appended to the value.
 */
static void decide_step(Zist_Runner *runner, Step *step, const char *value, bool pass, const char *note)
{
    bool noted = note && *note;
    size_t size = (value ? strlen(value) : 0) + (noted ? strlen(note) + 32 : 0) + 1;
    free(step->value);
    step->value = malloc(size);
    if (step->value) {
        snprintf(step->value, size, "%s%s%s", value ? value : "", noted ? (value ? "\n\nReviewer note: " : "Reviewer note: ") : "",
                 noted ? note : "");
    }
    step->branch = pass ? ZIST_DECISION_PASS : ZIST_DECISION_FAIL;
    char rule[ZIST_PATTERN_SIZE + 128];
    if (step->decision.mode == ZIST_DECISION_ASK) snprintf(rule, sizeof(rule), "%s", noted ? note : "");
    else {
        const char *result = "";
        if (!pass) {
            bool empty = !value || !value[strspn(value, " \t\r\n\v\f")];
            result = empty ? " The input was empty." : " The input did not match the rule.";
        }
        snprintf(rule, sizeof(rule), "%s \"%s\" (%s).%s", zist_decision_mode_name(step->decision.mode),
                 step->decision.pattern, step->decision.case_sensitive ? "case-sensitive" : "case-insensitive", result);
    }
    HistoryItem *item = runner_record(runner, HISTORY_DECISION, step, rule);
    if (item) {
        item->success = pass;
        item->state = ZIST_STEP_DONE;
    }
    Zist_RunEvent event = step_event(ZIST_RUN_DECISION, step);
    event.success = pass;
    event.text = rule;
    runner_emit(runner, event);
    settle(runner, step, step->value ? ZIST_STEP_DONE : ZIST_STEP_FAILED, step->value ? NULL : "Out of memory.");
}

/** Judge a Decision by its rule, or wait for the user when it asks. */
static void run_decision(Zist_Runner *runner, Step *step)
{
    const char *value = runner_input_value(runner, step, ZIST_DECISION_VALUE);
    if (step->decision.mode != ZIST_DECISION_ASK) {
        decide_step(runner, step, value, runner_decision_passes(&step->decision, value), NULL);
        return;
    }
    step->state = ZIST_STEP_WAITING;
    Zist_RunEvent event = step_event(ZIST_RUN_DECISION_REQUEST, step);
    event.text = value ? value : "";
    runner_emit(runner, event);
    checkpoint(runner);
}

/** Start a loop's first pass with its Start value. */
static void start_loop(Zist_Runner *runner, Step *step)
{
    const char *start = runner_input_value(runner, step, ZIST_LOOP_START);
    free(step->value);
    step->value = runner_copy(start ? start : "");
    step->iteration = 1;
    StepInput feedback = step->inputs[ZIST_LOOP_FEEDBACK];
    if (feedback.step != SIZE_MAX) step->consumed = runner->steps[feedback.step].generation;
    settle(runner, step, step->value ? ZIST_STEP_DONE : ZIST_STEP_FAILED, step->value ? NULL : "Out of memory.");
}

/**
 * Mark every step downstream of a loop, the loop body and what follows it, setting Feedback wires aside.
 * @param body Receives one flag per step.
 */
static void loop_body(const Zist_Runner *runner, size_t loop, bool *body)
{
    size_t *stack = malloc(runner->step_count * sizeof(*stack));
    if (!stack) return;
    size_t depth = 0;
    stack[depth++] = loop;
    while (depth) {
        size_t current = stack[--depth];
        for (size_t i = 0; i < runner->step_count; ++i) {
            const Step *step = &runner->steps[i];
            if (body[i] || i == loop) continue;
            for (int input = 0; input < ZIST_NODE_INPUT_LIMIT; ++input) {
                if (step->inputs[input].step != current) continue;
                if (step->kind == ZIST_NODE_LOOP && input == ZIST_LOOP_FEEDBACK) continue;
                body[i] = true;
                stack[depth++] = i;
                break;
            }
        }
    }
    free(stack);
}

/**
 * Start a loop's next pass when its Feedback brought a new value: the loop outputs the feedback and everything
 * downstream of it runs again. Agents keep their sessions, so they remember the earlier passes.
 * @return True when the run's state changed.
 */
static bool iterate_loop(Zist_Runner *runner, size_t index)
{
    Step *loop = &runner->steps[index];
    StepInput feedback = loop->inputs[ZIST_LOOP_FEEDBACK];
    if (loop->state != ZIST_STEP_DONE || feedback.step == SIZE_MAX) return false;
    const Step *source = &runner->steps[feedback.step];
    if (input_status(runner, loop, ZIST_LOOP_FEEDBACK) != INPUT_LIVE || source->generation == loop->consumed) return false;
    bool *body = calloc(runner->step_count, sizeof(*body));
    if (!body) return false;
    loop_body(runner, index, body);
    for (size_t i = 0; i < runner->step_count; ++i) {
        Zist_StepState state = runner->steps[i].state;
        if (body[i] && (state == ZIST_STEP_RUNNING || state == ZIST_STEP_WAITING || state == ZIST_STEP_BLOCKED)) {
            free(body);
            return false;
        }
    }
    if (loop->iteration >= loop->loop.max_iterations) {
        loop->consumed = source->generation;
        free(body);
        char notice[192];
        snprintf(notice, sizeof(notice), "%s reached its limit of %d %s, so its feedback was not sent round again.",
                 loop->title, loop->loop.max_iterations, loop->loop.max_iterations == 1 ? "pass" : "passes");
        runner->loop_exhausted = true;
        runner_record(runner, HISTORY_NOTICE, loop, notice);
        Zist_RunEvent event = step_event(ZIST_RUN_NOTICE, loop);
        event.text = notice;
        runner_emit(runner, event);
        return true;
    }
    const char *start = runner_input_value(runner, loop, ZIST_LOOP_START);
    RunnerText round = {0};
    char heading[96];
    snprintf(heading, sizeof(heading), "Revision round %d of %d. Feedback on the previous round:\n\n",
             loop->iteration + 1, loop->loop.max_iterations);
    bool composed = runner_text_append(&round, heading) &&
                    runner_text_append(&round, source->value && *source->value ? source->value : "(no feedback text)") &&
                    (!start || (runner_text_append(&round, "\n\n---\n\nThe original input of this loop, for reference:\n\n") &&
                                runner_text_append(&round, start)));
    if (!composed) {
        free(round.data);
        free(body);
        return false;
    }
    char *value = round.data;
    loop->consumed = source->generation;
    free(loop->value);
    loop->value = value;
    ++loop->iteration;
    ++loop->generation;
    for (size_t i = 0; i < runner->step_count; ++i) {
        if (!body[i]) continue;
        Step *step = &runner->steps[i];
        clear_output(step);
        step->state = ZIST_STEP_PENDING;
        step->branch = -1;
        step->interrupted = step->upstream_failed = step->retried_fresh = false;
        step->usage = (Zist_AgentUsage){0};
        if (step->kind == ZIST_NODE_LOOP) step->iteration = 0;
        else step->iteration = loop->iteration;
    }
    free(body);
    HistoryItem *item = runner_record(runner, HISTORY_LOOP, loop, source->value ? source->value : "");
    if (item) item->iteration = loop->iteration;
    Zist_RunEvent event = step_event(ZIST_RUN_LOOP, loop);
    event.detail = source->value ? source->value : "";
    runner_emit(runner, event);
    checkpoint(runner);
    return true;
}

/** Return the steps of the current run as a count of each unfinished state. */
static void count_states(const Zist_Runner *runner, size_t counts[ZIST_STEP_BYPASSED + 1])
{
    memset(counts, 0, sizeof(size_t) * (ZIST_STEP_BYPASSED + 1));
    for (size_t i = 0; i < runner->step_count; ++i) ++counts[runner->steps[i].state];
}

/** End the run as paused, keeping every unfinished step for zist_runner_resume. */
static void pause_run(Zist_Runner *runner)
{
    runner->phase = ZIST_RUN_HALTED;
    runner->pausing = false;
    RunnerTurn *turn = runner_current_turn(runner);
    if (turn) turn->outcome = TURN_PAUSED;
    if (!runner->pause_reason) runner->pause_reason = runner_copy("Paused.");
    runner_emit(runner, (Zist_RunEvent){.type = ZIST_RUN_STATES_CHANGED});
    runner_emit(runner, (Zist_RunEvent){.type = ZIST_RUN_PAUSED, .node = runner->pause_node[0] ? runner->pause_node : NULL,
                                        .text = runner->pause_reason});
    checkpoint(runner);
}

/** Finish the run once no step can make progress. */
static void finish_run(Zist_Runner *runner, const char *reason)
{
    bool failed = false;
    for (size_t i = 0; i < runner->step_count; ++i) failed |= runner->steps[i].state == ZIST_STEP_FAILED;
    bool success = !failed && !runner->loop_exhausted && !reason;
    runner->phase = ZIST_RUN_IDLE;
    runner->pausing = false;
    RunnerTurn *turn = runner_current_turn(runner);
    if (turn) turn->outcome = reason ? TURN_CANCELLED : success ? TURN_DONE : TURN_FAILED;
    const char *text = reason ? reason : failed ? "Some steps did not finish." :
                       runner->loop_exhausted ? "A loop ran out of passes before its check passed." : NULL;
    runner_emit(runner, (Zist_RunEvent){.type = ZIST_RUN_STATES_CHANGED});
    runner_emit(runner, (Zist_RunEvent){.type = ZIST_RUN_FINISHED, .success = success, .text = text});
    checkpoint(runner);
}

/** Start every pending step whose inputs have settled, run loops round again, and finish or pause when done. */
static void advance(Zist_Runner *runner)
{
    runner->advance = false;
    if (runner->phase != ZIST_RUN_ACTIVE) return;
    bool progressed = true, changed = false;
    while (progressed) {
        progressed = false;
        for (size_t i = 0; !runner->pausing && i < runner->step_count; ++i) {
            if (runner->steps[i].kind == ZIST_NODE_LOOP && iterate_loop(runner, i)) progressed = changed = true;
        }
        for (size_t i = 0; !runner->pausing && i < runner->step_count; ++i) {
            Step *step = &runner->steps[i];
            if (step->state != ZIST_STEP_PENDING) continue;
            bool ready = true, failed = false, dead = false, live = false;
            for (int input = 0; input < ZIST_NODE_INPUT_LIMIT; ++input) {
                if (step->kind == ZIST_NODE_LOOP && input == ZIST_LOOP_FEEDBACK) continue;
                InputStatus status = input_status(runner, step, input);
                ready &= status != INPUT_WAIT;
                failed |= status == INPUT_FAILED;
                dead |= status == INPUT_DEAD;
                live |= status == INPUT_LIVE;
            }
            if (!ready) continue;
            /* A Merge joins the paths a Decision split, so a branch not taken only bypasses it when nothing arrives. */
            if (step->kind == ZIST_NODE_MERGE && live) dead = false;
            progressed = changed = true;
            if (failed) {
                step->upstream_failed = true;
                settle(runner, step, ZIST_STEP_SKIPPED, step->kind == ZIST_NODE_AGENT ?
                       "Skipped because an upstream step failed." : NULL);
            } else if (dead) {
                step->state = ZIST_STEP_BYPASSED;
            } else {
                switch (step->kind) {
                case ZIST_NODE_CHAT: resolve_chat(runner, step); break;
                case ZIST_NODE_CONCAT:
                case ZIST_NODE_MERGE: concatenate(runner, step); break;
                case ZIST_NODE_AGENT: start_agent(runner, step); break;
                case ZIST_NODE_DECISION: run_decision(runner, step); break;
                case ZIST_NODE_LOOP: start_loop(runner, step); break;
                default: load_document(runner, step); break;
                }
            }
        }
    }
    runner->advance = false;
    if (changed) runner_emit(runner, (Zist_RunEvent){.type = ZIST_RUN_STATES_CHANGED});
    size_t counts[ZIST_STEP_BYPASSED + 1];
    count_states(runner, counts);
    if (counts[ZIST_STEP_RUNNING]) return;
    if (counts[ZIST_STEP_WAITING] && !runner->pausing) return;
    if (counts[ZIST_STEP_BLOCKED] || counts[ZIST_STEP_WAITING] || counts[ZIST_STEP_PENDING]) pause_run(runner);
    else finish_run(runner, NULL);
}

/** Copy the workflow into run-owned steps so graph edits cannot disturb a running message. */
static bool snapshot(Zist_Runner *runner, const Zist_Workflow *workflow)
{
    size_t count = workflow->nodes.count;
    runner->steps = calloc(count ? count : 1, sizeof(Step));
    if (!runner->steps) return false;
    runner->step_count = count;
    const Zist_WorkflowNode *nodes = workflow->nodes.data;
    for (size_t i = 0; i < count; ++i) {
        Step *step = &runner->steps[i];
        snprintf(step->key, sizeof(step->key), "%s", nodes[i].key);
        step->kind = nodes[i].type->kind;
        step->config = nodes[i].agent;
        step->decision = nodes[i].decision;
        step->loop = nodes[i].loop;
        step->state = ZIST_STEP_PENDING;
        step->branch = -1;
        step->iteration = 1;
        step->title = runner_copy(zist_workflow_title(&nodes[i]));
        step->source = runner_copy(nodes[i].source_path);
        step->scope = nodes[i].scope;
        for (int input = 0; input < ZIST_NODE_INPUT_LIMIT; ++input) step->inputs[input] = (StepInput){.step = SIZE_MAX};
        if (!step->title || (nodes[i].source_path && !step->source)) return false;
    }
    const Zist_WorkflowLink *links = workflow->links.data;
    for (size_t i = 0; i < workflow->links.count; ++i) {
        size_t from = zist_workflow_index(workflow, links[i].from);
        size_t to = zist_workflow_index(workflow, links[i].to);
        if (from != SIZE_MAX && to != SIZE_MAX && links[i].input >= 0 && links[i].input < ZIST_NODE_INPUT_LIMIT)
            runner->steps[to].inputs[links[i].input] = (StepInput){.step = from, .port = links[i].output};
    }
    return true;
}

/** Report why a workflow cannot answer a chat message, or NULL when it can. */
static const char *validate(const Zist_Workflow *workflow)
{
    const Zist_WorkflowNode *chat = zist_workflow_chat(workflow);
    if (!chat) return "Add a Chat node to the graph and connect it to an agent's Prompt.";
    const Zist_WorkflowNode *nodes = workflow->nodes.data;
    bool agent = false;
    for (size_t i = 0; i < workflow->nodes.count; ++i) agent |= nodes[i].type->kind == ZIST_NODE_AGENT;
    if (!agent) return "Add an Agent node to the graph and connect the Chat message to its Prompt.";
    const Zist_WorkflowLink *links = workflow->links.data;
    for (size_t i = 0; i < workflow->links.count; ++i) {
        if (!strcmp(links[i].from, chat->key)) return NULL;
    }
    return "Connect the Chat node's Message output to an agent's Prompt.";
}

Zist_Runner *zist_runner_create(void)
{
    Zist_Runner *runner = calloc(1, sizeof(*runner));
    if (!runner) return NULL;
    ca_dyn_array_init(&runner->observers, sizeof(RunnerObserver));
    ca_dyn_array_init(&runner->sessions, sizeof(Session *));
    ca_dyn_array_init(&runner->turns, sizeof(RunnerTurn *));
    return runner;
}

bool zist_runner_observe(Zist_Runner *runner, Zist_RunObserver observer, void *context)
{
    RunnerObserver entry = {.observe = observer, .context = context};
    return observer && ca_dyn_array_push(&runner->observers, &entry);
}

/** Forget why the last run paused. */
static void clear_pause(Zist_Runner *runner)
{
    free(runner->pause_reason);
    runner->pause_reason = NULL;
    runner->pause_node[0] = '\0';
}

/** End an active or paused run immediately, closing its agents. Must not run inside agent polling. */
static void abort_run(Zist_Runner *runner, const char *reason)
{
    if (runner->phase == ZIST_RUN_IDLE) return;
    runner->pausing = false;
    for (size_t i = 0; i < runner->step_count; ++i) {
        Step *step = &runner->steps[i];
        if (step->state == ZIST_STEP_RUNNING) {
            if (step->session) close_agent(step->session);
            settle(runner, step, ZIST_STEP_FAILED, reason);
        } else if (step->state == ZIST_STEP_PENDING || step->state == ZIST_STEP_BLOCKED ||
                   step->state == ZIST_STEP_WAITING) {
            step->state = ZIST_STEP_SKIPPED;
        }
    }
    clear_pause(runner);
    finish_run(runner, reason);
}

/** Forget the conversation entirely and tell observers to start over. */
static void clear_conversation(Zist_Runner *runner)
{
    runner_emit(runner, (Zist_RunEvent){.type = ZIST_RUN_CLEARING});
    runner_clear_steps(runner);
    runner_clear_sessions(runner);
    runner_clear_turns(runner);
    clear_pause(runner);
    runner->phase = ZIST_RUN_IDLE;
    runner_emit(runner, (Zist_RunEvent){.type = ZIST_RUN_CLEARED});
    runner_emit(runner, (Zist_RunEvent){.type = ZIST_RUN_STATES_CHANGED});
}

bool zist_runner_set_project(Zist_Runner *runner, const char *root)
{
    char *copy = runner_copy(root);
    if (!copy) return false;
    abort_run(runner, "The project changed.");
    clear_conversation(runner);
    free(runner->root);
    runner->root = copy;
    return true;
}

bool zist_runner_set_flow(Zist_Runner *runner, const char *directory)
{
    char *copy = runner_copy(directory);
    if (!copy) return false;
    if (runner->phase == ZIST_RUN_ACTIVE && !runner->pausing) {
        free(runner->pause_reason);
        runner->pause_reason = runner_copy("You switched to another flow.");
        zist_runner_stop(runner);
    }
    free(runner->flow);
    runner->flow = copy;
    snprintf(runner->flow_name, sizeof(runner->flow_name), "%s", zist_project_basename(directory));
    runner_emit(runner, (Zist_RunEvent){.type = ZIST_RUN_STATES_CHANGED});
    return true;
}

/** Replace one flow name field when it names the renamed flow. */
static void replace_flow(char *name, size_t size, const char *previous, const char *current)
{
    if (!strcmp(name, previous)) snprintf(name, size, "%s", current);
}

void zist_runner_rename_flow(Zist_Runner *runner, const char *previous, const char *current)
{
    if (!previous || !current || strlen(current) >= RUNNER_FLOW_SIZE) return;
    replace_flow(runner->flow_name, sizeof(runner->flow_name), previous, current);
    replace_flow(runner->run_flow, sizeof(runner->run_flow), previous, current);
    Session **sessions = runner->sessions.data;
    for (size_t i = 0; i < runner->sessions.count; ++i) {
        replace_flow(sessions[i]->flow, sizeof(sessions[i]->flow), previous, current);
    }
    RunnerTurn **turns = runner->turns.data;
    for (size_t i = 0; i < runner->turns.count; ++i) replace_flow(turns[i]->flow, sizeof(turns[i]->flow), previous, current);
}

bool zist_runner_move_flow(Zist_Runner *runner, const char *directory)
{
    char *copy = runner_copy(directory);
    if (!copy) return false;
    char previous[RUNNER_FLOW_SIZE];
    snprintf(previous, sizeof(previous), "%s", runner->flow_name);
    zist_runner_rename_flow(runner, previous, zist_project_basename(directory));
    free(runner->flow);
    runner->flow = copy;
    return true;
}

void zist_runner_set_memory(Zist_Runner *runner, Zist_Memory *memory)
{
    runner->memory = memory;
}

/** Forget the oldest messages past the conversation limit, keeping each session's place in the rest. */
static void trim_turns(Zist_Runner *runner)
{
    if (runner->turns.count <= RUNNER_TURN_LIMIT) return;
    size_t drop = runner->turns.count - RUNNER_TURN_LIMIT;
    RunnerTurn **turns = runner->turns.data;
    for (size_t i = 0; i < drop; ++i) runner_free_turn(turns[i]);
    ca_dyn_array_erase(&runner->turns, 0, drop);
    Session **sessions = runner->sessions.data;
    for (size_t i = 0; i < runner->sessions.count; ++i) {
        for (int lane = 0; lane < ZIST_PROVIDER_COUNT; ++lane) {
            size_t *seen = &sessions[i]->lanes[lane].seen;
            *seen = *seen > drop ? *seen - drop : 0;
        }
    }
}

/** Append a new message with copies of its attachments. */
static bool push_turn(Zist_Runner *runner, const char *message, const Zist_Attachment *attachments, size_t count)
{
    RunnerTurn *turn = calloc(1, sizeof(*turn));
    if (!turn) return false;
    ca_dyn_array_init(&turn->attachments, sizeof(Zist_Attachment));
    ca_dyn_array_init(&turn->items, sizeof(HistoryItem));
    snprintf(turn->flow, sizeof(turn->flow), "%s", runner->run_flow);
    turn->message = runner_copy(message ? message : "");
    bool ok = turn->message && ca_dyn_array_reserve(&turn->attachments, count ? count : 1);
    for (size_t i = 0; ok && i < count; ++i) {
        Zist_Attachment copy;
        ok = zist_attachment_copy(&copy, &attachments[i]);
        if (ok && !ca_dyn_array_push(&turn->attachments, &copy)) {
            zist_attachment_release(&copy);
            ok = false;
        }
    }
    if (!ok || !ca_dyn_array_push(&runner->turns, &turn)) {
        runner_free_turn(turn);
        return false;
    }
    trim_turns(runner);
    return true;
}

bool zist_runner_start(Zist_Runner *runner, const Zist_Workflow *workflow, const char *message,
                       const Zist_Attachment *attachments, size_t attachment_count, const char **error)
{
    *error = NULL;
    if (runner->phase == ZIST_RUN_ACTIVE) *error = "Wait for the current message to finish.";
    else if (!runner->root) *error = "Open a project first.";
    else if (!runner->flow) *error = "Choose a flow first.";
    else if ((!message || !*message) && !attachment_count) *error = "Write a message first.";
    else if (attachment_count > ZIST_ATTACHMENT_COUNT_LIMIT) *error = "Attach at most 10 files to a message.";
    else if (attachment_count && !attachments) *error = "The attachments are missing.";
    else *error = validate(workflow);
    if (*error) return false;

    if (runner->phase == ZIST_RUN_HALTED) zist_runner_discard(runner);
    runner_clear_steps(runner);
    snprintf(runner->run_flow, sizeof(runner->run_flow), "%s", runner->flow_name);
    if (!snapshot(runner, workflow) || !push_turn(runner, message, attachments, attachment_count)) {
        runner_clear_steps(runner);
        *error = "Out of memory.";
        return false;
    }
    RunnerTurn *turn = runner_current_turn(runner);
    clear_pause(runner);
    runner->phase = ZIST_RUN_ACTIVE;
    runner->pausing = runner->loop_exhausted = false;
    runner->agent_turns = 0;
    runner_emit(runner, (Zist_RunEvent){.type = ZIST_RUN_STARTED, .text = turn->message, .title = turn->flow,
                                        .attachments = turn->attachments.data,
                                        .attachment_count = turn->attachments.count});
    checkpoint(runner);
    advance(runner);
    return true;
}

void zist_runner_stop(Zist_Runner *runner)
{
    if (runner->phase != ZIST_RUN_ACTIVE || runner->pausing) return;
    runner->pausing = true;
    if (!runner->pause_reason) runner->pause_reason = runner_copy("Stopped.");
    for (size_t i = 0; i < runner->step_count; ++i) {
        Step *step = &runner->steps[i];
        if (step->state != ZIST_STEP_RUNNING || !step->session) continue;
        if (step->prompt || !zist_agent_interrupt(step->session->agent)) {
            bool started = !step->prompt;
            close_agent(step->session);
            block(runner, step, "Stopped.", started);
        }
    }
    advance(runner);
}

/** Take the current provider, model, access, and switches of every unfinished agent step from the workflow. */
static void refresh_configs(Zist_Runner *runner, const Zist_Workflow *workflow)
{
    for (size_t i = 0; workflow && i < runner->step_count; ++i) {
        Step *step = &runner->steps[i];
        if (step->kind != ZIST_NODE_AGENT || step->state == ZIST_STEP_DONE) continue;
        const Zist_WorkflowNode *node = ca_dyn_array_at_const(&workflow->nodes, zist_workflow_index(workflow, step->key));
        if (!node || node->type->kind != ZIST_NODE_AGENT) continue;
        step->config = node->agent;
        step->switched = false;
    }
}

bool zist_runner_can_resume(const Zist_Runner *runner)
{
    if (runner->phase == ZIST_RUN_HALTED) return true;
    if (runner->phase != ZIST_RUN_IDLE || !runner->turns.count) return false;
    RunnerTurn *turn = runner_current_turn(runner);
    if (!turn || turn->outcome != TURN_FAILED) return false;
    for (size_t i = 0; i < runner->step_count; ++i) {
        if (runner->steps[i].state == ZIST_STEP_FAILED) return true;
    }
    return false;
}

bool zist_runner_resume(Zist_Runner *runner, const Zist_Workflow *workflow, const char **error)
{
    *error = NULL;
    if (!zist_runner_can_resume(runner)) {
        *error = runner->phase == ZIST_RUN_ACTIVE ? "The message is still running." : "There is nothing to resume.";
        return false;
    }
    if (strcmp(runner->run_flow, runner->flow_name)) {
        *error = "This message ran through another flow. Switch back to that flow to resume it.";
        return false;
    }
    bool halted = runner->phase == ZIST_RUN_HALTED;
    refresh_configs(runner, workflow);
    for (size_t i = 0; i < runner->step_count; ++i) {
        Step *step = &runner->steps[i];
        bool retry = step->state == ZIST_STEP_BLOCKED || step->state == ZIST_STEP_FAILED ||
                     (step->state == ZIST_STEP_SKIPPED && step->upstream_failed);
        if (!retry) continue;
        free(step->reason);
        free(step->reply.data);
        step->reason = NULL;
        step->reply = (RunnerText){0};
        step->state = ZIST_STEP_PENDING;
        step->upstream_failed = step->retried_fresh = false;
    }
    clear_pause(runner);
    runner->phase = ZIST_RUN_ACTIVE;
    runner->pausing = false;
    runner->agent_turns = 0;
    if (!halted) runner->loop_exhausted = false;
    RunnerTurn *turn = runner_current_turn(runner);
    if (turn) turn->outcome = TURN_RUNNING;
    runner_emit(runner, (Zist_RunEvent){.type = ZIST_RUN_RESUMED});
    for (size_t i = 0; i < runner->step_count; ++i) {
        Step *step = &runner->steps[i];
        if (step->state != ZIST_STEP_WAITING) continue;
        Zist_RunEvent event = step_event(ZIST_RUN_DECISION_REQUEST, step);
        const char *value = runner_input_value(runner, step, ZIST_DECISION_VALUE);
        event.text = value ? value : "";
        runner_emit(runner, event);
    }
    checkpoint(runner);
    advance(runner);
    return true;
}

void zist_runner_discard(Zist_Runner *runner)
{
    if (runner->phase != ZIST_RUN_HALTED) return;
    for (size_t i = 0; i < runner->step_count; ++i) {
        Step *step = &runner->steps[i];
        if (step->state == ZIST_STEP_PENDING || step->state == ZIST_STEP_BLOCKED || step->state == ZIST_STEP_WAITING) {
            step->state = ZIST_STEP_SKIPPED;
        }
    }
    clear_pause(runner);
    finish_run(runner, "Discarded.");
}

bool zist_runner_decide(Zist_Runner *runner, const char *node, bool pass, const char *note)
{
    Step *step = find_step(runner, node);
    if (!step || step->kind != ZIST_NODE_DECISION || step->state != ZIST_STEP_WAITING) return false;
    decide_step(runner, step, runner_input_value(runner, step, ZIST_DECISION_VALUE), pass, note);
    checkpoint(runner);
    advance(runner);
    return true;
}

void zist_runner_set_auto_approve(Zist_Runner *runner, bool enabled)
{
    runner->auto_approve = enabled;
}

void zist_runner_set_context_limit(Zist_Runner *runner, uint32_t tokens)
{
    runner->context_limit = tokens;
}

bool zist_runner_approve(Zist_Runner *runner, const char *node, const char *id, bool allow)
{
    Session *session = node ? runner_session(runner, node, false) : NULL;
    return session && session->agent && zist_agent_approve(session->agent, id, allow);
}

bool zist_runner_reset(Zist_Runner *runner)
{
    if (runner->phase == ZIST_RUN_ACTIVE) return false;
    clear_conversation(runner);
    return true;
}

bool zist_runner_busy(const Zist_Runner *runner)
{
    return runner && runner->phase == ZIST_RUN_ACTIVE;
}

Zist_RunPhase zist_runner_phase(const Zist_Runner *runner)
{
    return runner->phase;
}

size_t zist_runner_turn_count(const Zist_Runner *runner)
{
    return runner->turns.count;
}

const char *zist_runner_first_message(const Zist_Runner *runner)
{
    return runner->turns.count ? ((RunnerTurn **)runner->turns.data)[0]->message : NULL;
}

bool zist_runner_turn(const Zist_Runner *runner, size_t index, const char **message, const char **flow)
{
    if (index >= runner->turns.count) return false;
    const RunnerTurn *turn = ((RunnerTurn *const *)runner->turns.data)[index];
    *message = turn->message;
    *flow = turn->flow;
    return true;
}

const char *zist_runner_run_flow(const Zist_Runner *runner)
{
    return runner->step_count && runner->run_flow[0] ? runner->run_flow : NULL;
}

Zist_StepState zist_runner_step_state(const Zist_Runner *runner, const char *node)
{
    if (strcmp(runner->run_flow, runner->flow_name)) return ZIST_STEP_NONE;
    const Step *step = find_step(runner, node);
    return step ? step->state : ZIST_STEP_NONE;
}

bool zist_runner_tick(Zist_Runner *runner)
{
    bool pending = zist_agents_poll();
    Session **sessions = runner->sessions.data;
    for (size_t i = 0; i < runner->sessions.count; ++i) {
        if (sessions[i]->ended && !sessions[i]->step) close_agent(sessions[i]);
    }
    if (runner->advance) advance(runner);
    return pending || runner->phase == ZIST_RUN_ACTIVE;
}

void zist_runner_destroy(Zist_Runner *runner)
{
    if (!runner) return;
    ca_dyn_array_clear(&runner->observers);
    abort_run(runner, "Closing");
    runner_clear_steps(runner);
    runner_clear_sessions(runner);
    runner_clear_turns(runner);
    zist_agents_shutdown();
    ca_dyn_array_destroy(&runner->sessions);
    ca_dyn_array_destroy(&runner->turns);
    ca_dyn_array_destroy(&runner->observers);
    clear_pause(runner);
    free(runner->root);
    free(runner->flow);
    free(runner);
}
