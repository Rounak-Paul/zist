#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct Zist_Agent Zist_Agent;
typedef struct Zist_AgentDriver Zist_AgentDriver;

typedef enum {
    ZIST_AGENT_ACCOUNT,
    ZIST_AGENT_MODEL,
    ZIST_AGENT_SESSION,
    ZIST_AGENT_READY,
    ZIST_AGENT_TEXT,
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
} Zist_AgentAllowance;

/** Event strings are UTF-8 and borrowed for the duration of the observer call. */
typedef struct {
    Zist_AgentEventType type;
    const char *id;
    const char *text;
    const char *detail;
    bool success;
    Zist_AgentUsage usage;
    Zist_AgentQuota quota;
    Zist_AgentAllowance allowance;
} Zist_AgentEvent;

/** Receive one normalized event on the polling thread. Defer closing the agent until polling returns. */
typedef void (*Zist_AgentObserver)(const Zist_AgentEvent *event, void *context);

typedef struct {
    const char *directory;
    const char *resume_id;
    const char *model;
    bool read_only;
} Zist_AgentOptions;

/** Open the CLI at executable with optional workspace, resume ID and model; start observing events. */
Zist_Agent *zist_agent_open(const Zist_AgentDriver *driver, const char *executable,
                            const Zist_AgentOptions *options, Zist_AgentObserver observe, void *context);

/** Place a UTF-8 prompt into the ready session. Returns false while another turn is active. */
bool zist_agent_send(Zist_Agent *agent, const char *prompt);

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
