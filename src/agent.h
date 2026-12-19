#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct Zist_Agent Zist_Agent;
typedef struct Zist_AgentDriver Zist_AgentDriver;

typedef enum {
    ZIST_AGENT_ACCOUNT,
    ZIST_AGENT_MODEL,
    ZIST_AGENT_MODELS_END,  /* Every ZIST_AGENT_MODEL of this session has been published. */
    ZIST_AGENT_SESSION,
    ZIST_AGENT_READY,
    ZIST_AGENT_TEXT,
    ZIST_AGENT_THINKING,
    ZIST_AGENT_ACTIVITY,
    ZIST_AGENT_APPROVAL,
    ZIST_AGENT_USAGE,
    ZIST_AGENT_QUOTA,
    ZIST_AGENT_QUOTA_SNAPSHOT,
    ZIST_AGENT_ALLOWANCE,
    ZIST_AGENT_USAGE_REPORT,
    ZIST_AGENT_FINISHED,
    ZIST_AGENT_ERROR,
    ZIST_AGENT_DISCONNECTED
} Zist_AgentEventType;

typedef struct {
    uint64_t input, output, cached_input, cache_write, reasoning;
    double estimated_cost_usd;
    bool has_cost;
} Zist_AgentUsage;

typedef enum {
    ZIST_QUOTA_UNKNOWN,
    ZIST_QUOTA_AVAILABLE,
    ZIST_QUOTA_NEAR_LIMIT,
    ZIST_QUOTA_LIMIT_REACHED
} Zist_AgentQuotaStatus;

typedef struct {
    const char *name;
    double used_percent;  /* NaN if the CLI did not supply a percentage. */
    uint32_t window_minutes;
    int64_t resets_at;
    const char *resets_on;  /* The reset day as the CLI words it, when it gives no exact time. */
    Zist_AgentQuotaStatus status;
} Zist_AgentQuota;

/** Account-wide reset credits and extra usage metadata from an authoritative CLI snapshot. */
typedef struct {
    bool has_reset_count;
    uint64_t resets_available;
    int64_t next_reset_expiry;
    const char *credit_balance;
    bool unlimited_credits;
    const char *monthly_spend;
    const char *monthly_cap;
    bool monthly_spend_in_usd;
    bool spend_cap_reached;
    int64_t monthly_resets_at;
    const char *usage_currency;
    bool has_extra_usage;
    bool extra_usage_enabled;
    double extra_usage_percent, spent_minor, monthly_limit_minor;  /* NaN when unavailable. */
    const char *on_demand;  /* Spending beyond the plan and its limit, as the CLI words them. */
} Zist_AgentAllowance;

/**
 * Event strings are UTF-8 and borrowed for the duration of the observer call.
 *
 * TEXT and THINKING carry reply and reasoning deltas in `text`, in the order the model produced them.
 * ACTIVITY reports one tool call twice, keyed by `id`: first with success false (`text` names the tool and `detail`
 * summarizes its input), then with success true (`error` set when it failed, `detail` its output, if any).
 */
typedef struct {
    Zist_AgentEventType type;
    const char *id;
    const char *text;
    const char *detail;
    bool success;
    bool error;    /* A finished tool call that failed (ACTIVITY with success set). */
    bool limited;  /* FINISHED: the turn failed because the account's usage limit was reached. */
    Zist_AgentUsage usage;
    Zist_AgentQuota quota;
    Zist_AgentAllowance allowance;
} Zist_AgentEvent;

/** Receive one normalized event on the polling thread. Defer closing the agent until polling returns. */
typedef void (*Zist_AgentObserver)(const Zist_AgentEvent *event, void *context);

typedef enum {
    ZIST_PROVIDER_CLAUDE,
    ZIST_PROVIDER_CODEX,
    ZIST_PROVIDER_CURSOR,
    ZIST_PROVIDER_COUNT
} Zist_AgentProvider;

/** What tells one provider from another wherever it is stored, named, or styled. */
typedef struct {
    const char *id;       /* Stored in flow and session files, and the CSS modifier for its colours. */
    const char *name;     /* Short display name. */
    const char *product;  /* The CLI's full name. */
    const char *command;  /* What its CLI is usually called. */
    const char *missing;  /* Shown when the CLI is not installed. */
} Zist_ProviderInfo;

/** Tool permissions granted to a session. Requests outside READ are routed to the observer as approvals. */
typedef enum {
    ZIST_ACCESS_NONE,  /* No tools. */
    ZIST_ACCESS_READ,  /* Read-only tools; anything else is denied automatically. */
    ZIST_ACCESS_ASK,   /* Workspace writes and commands each need approval. */
    ZIST_ACCESS_EDIT,  /* File edits are accepted; commands still need approval. */
    ZIST_ACCESS_COUNT
} Zist_AgentAccess;

typedef struct {
    const char *directory;
    const char *resume_id;
    const char *model;
    Zist_AgentAccess access;
    uint32_t context_limit;  /* Tokens a conversation may grow to before the CLI compacts it; 0 keeps the CLI's own. */
    bool isolated;      /* Ignore the CLI's project and user instructions, hooks, skills, and MCP servers. */
    bool usage_report;  /* Fetch the account usage report after connecting. */
} Zist_AgentOptions;

/** An image sent with a prompt: an absolute local path and its MIME type (image/png, jpeg, gif, or webp). */
typedef struct {
    const char *path;
    const char *media_type;
} Zist_AgentImage;

/** One user turn: UTF-8 text with optional images. Borrowed for the duration of zist_agent_send. */
typedef struct {
    const char *text;
    const Zist_AgentImage *images;
    size_t image_count;
} Zist_AgentInput;

/** Return a provider's identity; an invalid provider reads as Claude. */
const Zist_ProviderInfo *zist_agent_provider_info(Zist_AgentProvider provider);

/** Return the provider's display name. */
const char *zist_agent_provider_name(Zist_AgentProvider provider);

/** Return the provider with a stored id, or ZIST_PROVIDER_COUNT when there is none. */
Zist_AgentProvider zist_agent_provider_find(const char *id);

/** Open the CLI at executable with optional workspace, resume ID and model; start observing events. */
Zist_Agent *zist_agent_open(const Zist_AgentDriver *driver, const char *executable,
                            const Zist_AgentOptions *options, Zist_AgentObserver observe, void *context);

/** Place a user turn into the ready session. Returns false while another turn is active or the text is empty. */
bool zist_agent_send(Zist_Agent *agent, const Zist_AgentInput *input);

/** Interrupt the running turn without discarding the session ID. */
bool zist_agent_interrupt(Zist_Agent *agent);

/** Answer an approval event by its ID. */
bool zist_agent_approve(Zist_Agent *agent, const char *id, bool allow);

/** Request a fresh account usage snapshot when the driver supports it. */
bool zist_agent_refresh_usage(Zist_Agent *agent);

/** Stop the provider process and discard the session handle. */
void zist_agent_close(Zist_Agent *agent);

/** Dispatch pending agent I/O without blocking. Returns true while work is pending. */
bool zist_agents_poll(void);

/** Drain terminated child processes and close the shared event loop after all agents are closed. */
void zist_agents_shutdown(void);
