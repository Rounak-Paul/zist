#include "runner.h"
#include "agent_discovery.h"
#include "project.h"

#include <ca_array.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Step Step;

typedef struct {
    char *data;
    size_t length, capacity;
} Text;

/** One agent node's CLI session, retained across messages so the conversation continues. */
typedef struct Session {
    Zist_Runner *runner;
    char key[ZIST_NODE_KEY_SIZE];
    Zist_Agent *agent;
    Zist_AgentConfig config;
    char *resume;
    char *context;
    bool connected, ended;
    Step *step;
} Session;

/** A node of the workflow snapshot taken for one message. */
struct Step {
    char key[ZIST_NODE_KEY_SIZE];
    char *title, *source;
    Zist_SourceScope scope;
    Zist_NodeKind kind;
    Zist_AgentConfig config;
    size_t inputs[3];
    Zist_StepState state;
    char *value;
    char *prompt, *context;
    bool sees_message;
    Text reply;
    Zist_AgentUsage usage;
    Session *session;
};

typedef struct {
    Zist_RunObserver observe;
    void *context;
} Observer;

struct Zist_Runner {
    char *root, *flow;
    char *message;
    Ca_DynArray attachments;
    Ca_DynArray observers;
    Ca_DynArray sessions;
    Step *steps;
    size_t step_count;
    bool busy, stopping, advance, auto_approve;
};

/** Copy a nullable string. */
static char *copy_text(const char *text)
{
    if (!text) return NULL;
    size_t size = strlen(text) + 1;
    char *copy = malloc(size);
    if (copy) memcpy(copy, text, size);
    return copy;
}

/** Append bytes to a growable reply buffer. */
static bool text_append(Text *text, const char *bytes)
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

/** Deliver an event to every registered observer. */
static void emit(Zist_Runner *runner, Zist_RunEvent event)
{
    const Observer *observers = runner->observers.data;
    for (size_t i = 0; i < runner->observers.count; ++i) observers[i].observe(&event, observers[i].context);
}

/** Build a step event carrying the step's identity. */
static Zist_RunEvent step_event(Zist_RunEventType type, const Step *step)
{
    return (Zist_RunEvent){.type = type, .node = step->key, .title = step->title, .provider = step->config.provider};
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
    free(session->resume);
    free(session->context);
    free(session);
}

/** Release the steps of the current or last run. */
static void clear_steps(Zist_Runner *runner)
{
    for (size_t i = 0; i < runner->step_count; ++i) {
        Step *step = &runner->steps[i];
        if (step->session && step->session->step == step) step->session->step = NULL;
        free(step->title);
        free(step->source);
        free(step->value);
        free(step->prompt);
        free(step->context);
        free(step->reply.data);
    }
    free(runner->steps);
    runner->steps = NULL;
    runner->step_count = 0;
}

/** Release a list of attachments and empty it. */
static void clear_attachments(Ca_DynArray *attachments)
{
    Zist_Attachment *items = attachments->data;
    for (size_t i = 0; i < attachments->count; ++i) zist_attachment_release(&items[i]);
    ca_dyn_array_clear(attachments);
}

/** Find the step for a node key. */
static Step *find_step(const Zist_Runner *runner, const char *key)
{
    for (size_t i = 0; key && i < runner->step_count; ++i) {
        if (!strcmp(runner->steps[i].key, key)) return &runner->steps[i];
    }
    return NULL;
}

/** Find a node's session, or NULL. */
static Session *find_session(const Zist_Runner *runner, const char *key)
{
    Session *const *sessions = runner->sessions.data;
    for (size_t i = 0; i < runner->sessions.count; ++i) {
        if (!strcmp(sessions[i]->key, key)) return sessions[i];
    }
    return NULL;
}

/** Settle a step and notify observers. Agent steps always report their outcome. */
static void settle(Zist_Runner *runner, Step *step, Zist_StepState state, const char *reason)
{
    bool was_running = step->state == ZIST_STEP_RUNNING;
    step->state = state;
    if (step->session && step->session->step == step) step->session->step = NULL;
    free(step->prompt);
    step->prompt = NULL;
    if (was_running) {
        Zist_RunEvent event = step_event(ZIST_RUN_STEP_FINISHED, step);
        event.success = state == ZIST_STEP_DONE;
        event.text = reason;
        event.usage = step->usage;
        emit(runner, event);
    } else if (reason) {
        Zist_RunEvent event = step_event(ZIST_RUN_NOTICE, step);
        event.text = reason;
        emit(runner, event);
    }
    runner->advance = true;
}

/** Send a prepared prompt on a connected session. */
static void send_prompt(Zist_Runner *runner, Step *step)
{
    Session *session = step->session;
    if (!step->prompt || !session->connected) return;
    Zist_AgentImage images[ZIST_ATTACHMENT_COUNT_LIMIT];
    size_t image_count = 0;
    const Zist_Attachment *attachments = runner->attachments.data;
    for (size_t i = 0; step->sees_message && i < runner->attachments.count && image_count < ZIST_ATTACHMENT_COUNT_LIMIT; ++i) {
        if (attachments[i].kind != ZIST_ATTACHMENT_IMAGE) continue;
        images[image_count++] = (Zist_AgentImage){.path = attachments[i].path, .media_type = attachments[i].media_type};
    }
    Zist_AgentInput input = {.text = step->prompt, .images = images, .image_count = image_count};
    if (!zist_agent_send(session->agent, &input)) {
        settle(runner, step, ZIST_STEP_FAILED, "The agent did not accept the prompt.");
        return;
    }
    free(session->context);
    session->context = step->context;
    step->context = NULL;
    free(step->prompt);
    step->prompt = NULL;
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
        char *resume = copy_text(event->id);
        if (resume) {
            free(session->resume);
            session->resume = resume;
        }
        return;
    }
    case ZIST_AGENT_DISCONNECTED:
        session->connected = false;
        session->ended = true;
        if (step && step->state == ZIST_STEP_RUNNING) settle(runner, step, ZIST_STEP_FAILED, event->text);
        return;
    case ZIST_AGENT_ERROR:
        if (step && step->state == ZIST_STEP_RUNNING && !session->connected) {
            settle(runner, step, ZIST_STEP_FAILED, event->text);
            session->ended = true;
        } else if (step) {
            Zist_RunEvent notice = step_event(ZIST_RUN_NOTICE, step);
            notice.text = event->text;
            emit(runner, notice);
        }
        return;
    default:
        break;
    }
    if (!step || step->state != ZIST_STEP_RUNNING) return;
    Zist_RunEvent out = step_event(ZIST_RUN_STEP_TEXT, step);
    switch (event->type) {
    case ZIST_AGENT_TEXT:
        if (!event->text || !text_append(&step->reply, event->text)) return;
        out.text = event->text;
        emit(runner, out);
        break;
    case ZIST_AGENT_THINKING:
        if (!event->text) return;
        out.type = ZIST_RUN_STEP_THINKING;
        out.text = event->text;
        emit(runner, out);
        break;
    case ZIST_AGENT_ACTIVITY:
        out.type = ZIST_RUN_STEP_ACTIVITY;
        out.id = event->id;
        out.text = event->text;
        out.detail = event->detail;
        out.success = event->success;
        out.error = event->error;
        emit(runner, out);
        break;
    case ZIST_AGENT_APPROVAL:
        out.type = ZIST_RUN_STEP_APPROVAL;
        out.id = event->id;
        out.text = event->text;
        out.detail = event->detail;
        /* The request is stored before the event is published, so it can be answered from here. */
        out.success = (step->config.auto_approve || runner->auto_approve) && session->agent &&
                      zist_agent_approve(session->agent, event->id, true);
        emit(runner, out);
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
        if (event->success) {
            step->value = step->reply.data;
            step->reply = (Text){0};
            if (!step->value) step->value = copy_text("");
        }
        settle(runner, step, event->success && step->value ? ZIST_STEP_DONE : ZIST_STEP_FAILED,
               event->success ? NULL : event->text ? event->text : "The agent turn failed.");
        break;
    default:
        break;
    }
}

/** Return a settled input's value, or NULL when it is absent or produced nothing. */
static const char *input_value(const Zist_Runner *runner, const Step *step, int input)
{
    size_t source = step->inputs[input];
    if (source == SIZE_MAX) return NULL;
    const char *value = runner->steps[source].value;
    return value && *value ? value : NULL;
}

/** Build the instructions and skills preamble for an agent, or NULL when it has none. */
static char *agent_context(const Zist_Runner *runner, const Step *step, bool *failed)
{
    const char *instructions = input_value(runner, step, ZIST_AGENT_INSTRUCTIONS);
    const char *skills = input_value(runner, step, ZIST_AGENT_SKILLS);
    *failed = false;
    if (!instructions && !skills) return NULL;
    static const char instruction_format[] = "<instructions>\n%s\n</instructions>\n\n";
    static const char skill_format[] = "<skills>\n%s\n</skills>\n\n";
    size_t size = 1 + (instructions ? strlen(instructions) + sizeof(instruction_format) : 0) +
                  (skills ? strlen(skills) + sizeof(skill_format) : 0);
    char *context = malloc(size);
    if (!context) {
        *failed = true;
        return NULL;
    }
    int length = instructions ? snprintf(context, size, instruction_format, instructions) : 0;
    if (skills) snprintf(context + length, size - (size_t)length, skill_format, skills);
    else context[length] = '\0';
    return context;
}

/**
 * Report whether the value at a step's input carries the user's message, through Concat nodes only.
 * @param depth Steps already walked; bounds the search should the graph contain a cycle.
 */
static bool carries_message(const Zist_Runner *runner, size_t source, size_t depth)
{
    if (source == SIZE_MAX || source >= runner->step_count || depth > runner->step_count) return false;
    const Step *step = &runner->steps[source];
    if (step->kind == ZIST_NODE_CHAT) return true;
    return step->kind == ZIST_NODE_CONCAT && (carries_message(runner, step->inputs[0], depth + 1) ||
                                               carries_message(runner, step->inputs[1], depth + 1));
}

/** Report whether two agent configurations would launch identical CLI sessions. */
static bool same_config(const Zist_AgentConfig *a, const Zist_AgentConfig *b)
{
    return a->provider == b->provider && a->access == b->access && !strcmp(a->model, b->model);
}

/** Open or reuse a session for an agent step and queue its prompt. */
static void start_agent(Zist_Runner *runner, Step *step)
{
    const char *prompt = input_value(runner, step, ZIST_AGENT_PROMPT);
    if (!prompt) {
        settle(runner, step, ZIST_STEP_SKIPPED, step->inputs[ZIST_AGENT_PROMPT] == SIZE_MAX ?
               "Skipped: its Prompt input is not connected." : "Skipped: its prompt was empty.");
        return;
    }
    Session *session = find_session(runner, step->key);
    if (!session) {
        session = calloc(1, sizeof(*session));
        if (!session || !ca_dyn_array_push(&runner->sessions, &session)) {
            free(session);
            settle(runner, step, ZIST_STEP_FAILED, "Out of memory.");
            return;
        }
        session->runner = runner;
        snprintf(session->key, sizeof(session->key), "%s", step->key);
        session->config = step->config;
    }
    bool same_provider = session->config.provider == step->config.provider;
    if (session->ended || !same_config(&session->config, &step->config)) close_agent(session);
    if (!same_provider) {
        free(session->resume);
        free(session->context);
        session->resume = NULL;
        session->context = NULL;
    }
    session->config = step->config;

    bool failed;
    step->context = agent_context(runner, step, &failed);
    bool include_context = step->context && (!session->context || strcmp(step->context, session->context));
    size_t size = strlen(prompt) + 1 + (include_context ? strlen(step->context) : 0);
    step->prompt = failed ? NULL : malloc(size);
    if (!step->prompt) {
        settle(runner, step, ZIST_STEP_FAILED, "Out of memory.");
        return;
    }
    snprintf(step->prompt, size, "%s%s", include_context ? step->context : "", prompt);

    step->sees_message = carries_message(runner, step->inputs[ZIST_AGENT_PROMPT], 0);
    step->session = session;
    session->step = step;
    step->state = ZIST_STEP_RUNNING;
    emit(runner, step_event(ZIST_RUN_STEP_STARTED, step));
    if (!session->agent) {
        Zist_AgentLocation location;
        if (!zist_locate_agent(step->config.provider, &location)) {
            settle(runner, step, ZIST_STEP_FAILED, step->config.provider == ZIST_PROVIDER_CODEX ?
                   "Codex CLI was not found. Install it and sign in with `codex login`." :
                   "Claude Code was not found. Install it and sign in with `claude`.");
            return;
        }
        session->agent = zist_agent_open(location.driver, location.executable, &(Zist_AgentOptions){
            .directory = runner->root, .resume_id = session->resume,
            .model = step->config.model[0] ? step->config.model : NULL,
            .access = step->config.access, .isolated = true,
        }, agent_event, session);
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
    step->value = zist_attachment_compose(runner->message, runner->attachments.data, runner->attachments.count);
    settle(runner, step, step->value ? ZIST_STEP_DONE : ZIST_STEP_FAILED, step->value ? NULL : "Out of memory.");
}

/** Join two optional texts with a blank line. */
static void concatenate(Zist_Runner *runner, Step *step)
{
    const char *a = input_value(runner, step, 0);
    const char *b = input_value(runner, step, 1);
    size_t size = (a ? strlen(a) : 0) + (b ? strlen(b) : 0) + 3;
    step->value = malloc(size);
    if (step->value) snprintf(step->value, size, "%s%s%s", a ? a : "", a && b ? "\n\n" : "", b ? b : "");
    settle(runner, step, step->value ? ZIST_STEP_DONE : ZIST_STEP_FAILED, step->value ? NULL : "Out of memory.");
}

/** Finish the run once no step is pending or running. */
static void finish_run(Zist_Runner *runner)
{
    bool success = true;
    for (size_t i = 0; i < runner->step_count; ++i) {
        if (runner->steps[i].state == ZIST_STEP_FAILED) success = false;
    }
    runner->busy = false;
    runner->stopping = false;
    emit(runner, (Zist_RunEvent){.type = ZIST_RUN_STATES_CHANGED});
    emit(runner, (Zist_RunEvent){.type = ZIST_RUN_FINISHED, .success = success,
                                 .text = success ? NULL : "Some steps did not finish."});
}

/** Start every pending step whose inputs have settled, then finish the run when all have. */
static void advance(Zist_Runner *runner)
{
    runner->advance = false;
    if (!runner->busy) return;
    bool progressed = true, changed = false;
    while (progressed) {
        progressed = false;
        for (size_t i = 0; i < runner->step_count; ++i) {
            Step *step = &runner->steps[i];
            if (step->state != ZIST_STEP_PENDING) continue;
            bool ready = true, upstream_failed = false;
            for (size_t input = 0; input < 3; ++input) {
                size_t source = step->inputs[input];
                if (source == SIZE_MAX) continue;
                Zist_StepState state = runner->steps[source].state;
                if (state == ZIST_STEP_PENDING || state == ZIST_STEP_RUNNING) ready = false;
                if (state == ZIST_STEP_FAILED) upstream_failed = true;
            }
            if (!ready) continue;
            progressed = changed = true;
            if (runner->stopping) settle(runner, step, ZIST_STEP_SKIPPED, NULL);
            else if (upstream_failed) settle(runner, step, ZIST_STEP_SKIPPED, step->kind == ZIST_NODE_AGENT ?
                                             "Skipped because an upstream step failed." : NULL);
            else if (step->kind == ZIST_NODE_CHAT) resolve_chat(runner, step);
            else if (step->kind == ZIST_NODE_CONCAT) concatenate(runner, step);
            else if (step->kind == ZIST_NODE_AGENT) start_agent(runner, step);
            else load_document(runner, step);
        }
    }
    runner->advance = false;
    if (changed) emit(runner, (Zist_RunEvent){.type = ZIST_RUN_STATES_CHANGED});
    for (size_t i = 0; i < runner->step_count; ++i) {
        Zist_StepState state = runner->steps[i].state;
        if (state == ZIST_STEP_PENDING || state == ZIST_STEP_RUNNING) return;
    }
    finish_run(runner);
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
        step->state = ZIST_STEP_PENDING;
        step->title = copy_text(zist_workflow_title(&nodes[i]));
        step->source = copy_text(nodes[i].source_path);
        step->scope = nodes[i].scope;
        for (size_t input = 0; input < 3; ++input) step->inputs[input] = SIZE_MAX;
        if (!step->title || (nodes[i].source_path && !step->source)) return false;
    }
    const Zist_WorkflowLink *links = workflow->links.data;
    for (size_t i = 0; i < workflow->links.count; ++i) {
        size_t from = zist_workflow_index(workflow, links[i].from);
        size_t to = zist_workflow_index(workflow, links[i].to);
        if (from != SIZE_MAX && to != SIZE_MAX && links[i].input >= 0 && links[i].input < 3)
            runner->steps[to].inputs[links[i].input] = from;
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
    ca_dyn_array_init(&runner->observers, sizeof(Observer));
    ca_dyn_array_init(&runner->sessions, sizeof(Session *));
    ca_dyn_array_init(&runner->attachments, sizeof(Zist_Attachment));
    return runner;
}

bool zist_runner_observe(Zist_Runner *runner, Zist_RunObserver observer, void *context)
{
    Observer entry = {.observe = observer, .context = context};
    return observer && ca_dyn_array_push(&runner->observers, &entry);
}

/** End the active run immediately, closing its agents. Must not run inside agent polling. */
static void abort_run(Zist_Runner *runner, const char *reason)
{
    if (!runner->busy) return;
    runner->stopping = true;
    for (size_t i = 0; i < runner->step_count; ++i) {
        Step *step = &runner->steps[i];
        if (step->state == ZIST_STEP_RUNNING) {
            if (step->session) close_agent(step->session);
            settle(runner, step, ZIST_STEP_FAILED, reason);
        } else if (step->state == ZIST_STEP_PENDING) {
            step->state = ZIST_STEP_SKIPPED;
        }
    }
    finish_run(runner);
}

/** Close and forget every session. */
static void clear_sessions(Zist_Runner *runner)
{
    Session **sessions = runner->sessions.data;
    for (size_t i = 0; i < runner->sessions.count; ++i) free_session(sessions[i]);
    ca_dyn_array_clear(&runner->sessions);
}

bool zist_runner_set_project(Zist_Runner *runner, const char *root)
{
    char *copy = copy_text(root);
    if (!copy) return false;
    abort_run(runner, "The project changed.");
    clear_steps(runner);
    clear_sessions(runner);
    free(runner->root);
    runner->root = copy;
    return true;
}

bool zist_runner_set_flow(Zist_Runner *runner, const char *directory)
{
    char *copy = copy_text(directory);
    if (!copy) return false;
    abort_run(runner, "The flow changed.");
    clear_steps(runner);
    clear_sessions(runner);
    free(runner->flow);
    runner->flow = copy;
    return true;
}

bool zist_runner_move_flow(Zist_Runner *runner, const char *directory)
{
    char *copy = copy_text(directory);
    if (!copy) return false;
    free(runner->flow);
    runner->flow = copy;
    return true;
}

bool zist_runner_start(Zist_Runner *runner, const Zist_Workflow *workflow, const char *message,
                       const Zist_Attachment *attachments, size_t attachment_count, const char **error)
{
    *error = NULL;
    if (runner->busy) *error = "Wait for the current message to finish.";
    else if (!runner->root) *error = "Open a project first.";
    else if (!runner->flow) *error = "Choose a flow first.";
    else if ((!message || !*message) && !attachment_count) *error = "Write a message first.";
    else if (attachment_count > ZIST_ATTACHMENT_COUNT_LIMIT) *error = "Attach at most 10 files to a message.";
    else if (attachment_count && !attachments) *error = "The attachments are missing.";
    else *error = validate(workflow);
    if (*error) return false;

    clear_steps(runner);
    Ca_DynArray copies;
    ca_dyn_array_init(&copies, sizeof(Zist_Attachment));
    bool copied = ca_dyn_array_reserve(&copies, attachment_count ? attachment_count : 1);
    for (size_t i = 0; copied && i < attachment_count; ++i) {
        Zist_Attachment copy;
        copied = zist_attachment_copy(&copy, &attachments[i]);
        if (copied && !ca_dyn_array_push(&copies, &copy)) {
            zist_attachment_release(&copy);
            copied = false;
        }
    }
    char *text = copy_text(message ? message : "");
    if (!text || !copied || !snapshot(runner, workflow)) {
        free(text);
        clear_attachments(&copies);
        ca_dyn_array_destroy(&copies);
        clear_steps(runner);
        *error = "Out of memory.";
        return false;
    }
    free(runner->message);
    runner->message = text;
    clear_attachments(&runner->attachments);
    ca_dyn_array_swap(&runner->attachments, &copies);
    ca_dyn_array_destroy(&copies);
    runner->busy = true;
    runner->stopping = false;
    emit(runner, (Zist_RunEvent){.type = ZIST_RUN_STARTED, .text = text, .attachments = runner->attachments.data,
                                 .attachment_count = runner->attachments.count});
    advance(runner);
    return true;
}

void zist_runner_stop(Zist_Runner *runner)
{
    if (!runner->busy || runner->stopping) return;
    runner->stopping = true;
    for (size_t i = 0; i < runner->step_count; ++i) {
        Step *step = &runner->steps[i];
        if (step->state != ZIST_STEP_RUNNING || !step->session) continue;
        if (step->prompt || !zist_agent_interrupt(step->session->agent)) {
            close_agent(step->session);
            settle(runner, step, ZIST_STEP_FAILED, "Cancelled");
        }
    }
    advance(runner);
}

void zist_runner_set_auto_approve(Zist_Runner *runner, bool enabled)
{
    runner->auto_approve = enabled;
}

bool zist_runner_approve(Zist_Runner *runner, const char *node, const char *id, bool allow)
{
    Session *session = node ? find_session(runner, node) : NULL;
    return session && session->agent && zist_agent_approve(session->agent, id, allow);
}

bool zist_runner_reset(Zist_Runner *runner)
{
    if (runner->busy) return false;
    clear_steps(runner);
    clear_sessions(runner);
    emit(runner, (Zist_RunEvent){.type = ZIST_RUN_STATES_CHANGED});
    return true;
}

bool zist_runner_busy(const Zist_Runner *runner)
{
    return runner && runner->busy;
}

Zist_StepState zist_runner_step_state(const Zist_Runner *runner, const char *node)
{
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
    return pending || runner->busy;
}

void zist_runner_destroy(Zist_Runner *runner)
{
    if (!runner) return;
    ca_dyn_array_clear(&runner->observers);
    abort_run(runner, "Closing");
    clear_steps(runner);
    clear_sessions(runner);
    zist_agents_shutdown();
    ca_dyn_array_destroy(&runner->sessions);
    ca_dyn_array_destroy(&runner->observers);
    free(runner->root);
    free(runner->flow);
    free(runner->message);
    clear_attachments(&runner->attachments);
    ca_dyn_array_destroy(&runner->attachments);
    free(runner);
}
