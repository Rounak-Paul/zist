#include "agent_panel.h"

#include "agent_discovery.h"

#include <ca_components.h>
#include <ca_icons.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

const char zist_agent_panel_css[] =
    ".zist-agent { width: 100%; flex-shrink: 0; border-radius: 0px; border-width: 1px; border-color: var(--zist-ink); background: var(--zist-raised); shadow-color: var(--zist-ink); shadow-offset-x: 2px; shadow-offset-y: 2px; shadow-blur: 0px; }"
    ".zist-agent-head { width: 100%; padding: 12px 14px; gap: 10px; align-items: center; background: var(--zist-title); border-width: 0px; border-bottom-width: 2px; border-bottom-color: var(--zist-ink); }"
    ".zist-agent-avatar { width: 26px; height: 26px; flex-shrink: 0; justify-content: center; align-items: center; border-radius: 2px; border-width: 1px; border-color: var(--zist-ink); background: var(--zist-claude-soft); }"
    ".zist-agent-avatar.codex { background: var(--zist-codex-soft); }"
    ".zist-agent-avatar.cursor { background: var(--zist-cursor-soft); }"
    ".zist-agent-avatar-icon { color: var(--zist-claude); font-size: 14px; }"
    ".zist-agent-avatar-icon.codex { color: var(--zist-codex); }"
    ".zist-agent-avatar-icon.cursor { color: var(--zist-cursor); }"
    ".zist-agent-titles { flex-grow: 1; flex-basis: 0px; min-width: 0px; flex-shrink: 1; gap: 2px; }"
    ".zist-agent-name { color: var(--zist-text); font-size: 14px; font-weight: bold; }"
    ".zist-agent-path { min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-muted); font-size: 11px; }"
    ".zist-agent-pill { flex-shrink: 0; padding: 1px 7px; border-radius: 2px; border-width: 1px; border-color: var(--zist-ink); font-size: 11px; background: var(--zist-raised); color: var(--zist-muted); }"
    ".zist-agent-pill.ready { background: var(--zist-accent-soft); color: var(--zist-accent); }"
    ".zist-agent-pill.bad { background: var(--zist-danger-soft); color: var(--zist-danger); }"
    ".zist-agent-body { width: 100%; padding: 10px 14px 12px; gap: 10px; }"
    ".zist-agent-fact { width: 100%; gap: 10px; align-items: start; }"
    ".zist-agent-fact-label { width: 70px; flex-shrink: 0; color: var(--zist-muted); font-size: 10px; letter-spacing: 1px; }"
    ".zist-agent-fact-text { flex-grow: 1; flex-basis: 0px; min-width: 0px; flex-shrink: 1; color: var(--zist-dim); font-size: 12px; }"
    ".zist-agent-meters { width: 100%; padding: 10px 12px; gap: 10px; border-width: 1px; border-color: var(--zist-bevel-lo); border-top-color: var(--zist-ink); border-left-color: var(--zist-ink); background: var(--zist-field); }"
    ".zist-agent-meter { width: 100%; gap: 5px; }"
    ".zist-agent-meter-head { width: 100%; gap: 8px; align-items: center; }"
    ".zist-agent-meter-name { flex-grow: 1; flex-basis: 0px; min-width: 0px; flex-shrink: 1; white-space: nowrap; text-overflow: ellipsis; color: var(--zist-text); font-size: 12px; }"
    ".zist-agent-meter-used { flex-shrink: 0; color: var(--zist-dim); font-size: 12px; }"
    ".zist-agent-meter-bar { width: 100%; height: 6px; background: var(--zist-surface); }"
    ".zist-agent-meter-reset { color: var(--zist-muted); font-size: 11px; }"
    ".zist-agent-actions { width: 100%; gap: 6px; flex-wrap: wrap; align-items: center; }"
    ".zist-agent-status { flex-grow: 1; min-width: 0px; flex-shrink: 1; padding-left: 6px; color: var(--zist-muted); font-size: 11px; }"
    ".zist-agent-report { width: 100%; padding: 8px 10px; border-width: 1px; border-color: var(--zist-bevel-lo); border-top-color: var(--zist-ink); border-left-color: var(--zist-ink); background: var(--zist-field); color: var(--zist-dim); font-size: 12px; }"
    ".zist-agent-missing { width: 100%; padding: 10px 14px 14px; color: var(--zist-muted); font-size: 12px; }";

typedef struct QuotaRow {
    struct QuotaRow *next;
    char *id;
    char name[96];
    double used;  /* NaN when the CLI sent no percentage. */
    char status[32];
    int64_t resets_at;
    char resets_on[32];
} QuotaRow;

typedef struct AgentCard {
    struct AgentCard *next;
    Zist_AgentPanel *panel;
    Zist_AgentProvider provider;
    char *executable;
    const Zist_AgentDriver *driver;
    Zist_Agent *agent;
    char account[96], models[256], allowance[352], usage[256], status[512], response[512], limit_note[160];
    size_t model_count, response_length;
    char *report;
    bool found, ready, running, showing_report, loaded_report, connecting, refreshing;
    QuotaRow *windows;
} AgentCard;

struct Zist_AgentPanel {
    AgentCard *cards;
    Ca_Div *view;
    bool started;
};

/** Format a UTC seconds timestamp as a local date and time. */
static void format_date(char *text, size_t size, int64_t epoch)
{
    text[0] = '\0';
    if (epoch <= 0) return;
    time_t timestamp = (time_t)epoch;
#ifdef _WIN32
    struct tm buffer;
    const struct tm *local = localtime_s(&buffer, &timestamp) == 0 ? &buffer : NULL;
#else
    const struct tm *local = localtime(&timestamp);
#endif
    if (local) strftime(text, size, "%b %d, %H:%M", local);
}

/** Describe the time until epoch as "in 3h 12m", or "now" once it has passed. */
static void format_until(char *text, size_t size, int64_t epoch)
{
    int64_t seconds = epoch - (int64_t)time(NULL);
    if (seconds <= 60) snprintf(text, size, seconds <= 0 ? "now" : "in under a minute");
    else if (seconds < 3600) snprintf(text, size, "in %" PRId64 "m", seconds / 60);
    else if (seconds < 86400) snprintf(text, size, "in %" PRId64 "h %" PRId64 "m", seconds / 3600, seconds % 3600 / 60);
    else snprintf(text, size, "in %" PRId64 "d %" PRId64 "h", seconds / 86400, seconds % 86400 / 3600);
}

/** Redraw the panel's view after any card changed. */
static void changed(const AgentCard *card)
{
    if (card->panel->view) ca_div_invalidate(card->panel->view);
}

/** Free the card's owned quota rows before a new snapshot or close. */
static void clear_quota(AgentCard *card)
{
    while (card->windows) {
        QuotaRow *row = card->windows;
        card->windows = row->next;
        free(row->id);
        free(row);
    }
}

/** Record each named quota window with its utilization and scheduled reset. */
static void update_quota(AgentCard *card, const Zist_AgentEvent *event)
{
    const Zist_AgentQuota *quota = &event->quota;
    if (!event->id) return;
    bool account_only = strcmp(event->id, "plan") == 0;
    if (card->windows) {
        bool showing_account_only = strcmp(card->windows->id, "plan") == 0;
        if (account_only && !showing_account_only) return;
        if (!account_only && showing_account_only) clear_quota(card);
    }
    QuotaRow **link = &card->windows;
    while (*link && strcmp((*link)->id, event->id)) link = &(*link)->next;
    if (!*link) {
        QuotaRow *row = calloc(1, sizeof(*row));
        if (!row) return;
        size_t id_size = strlen(event->id) + 1;
        row->id = malloc(id_size);
        if (!row->id) {
            free(row);
            return;
        }
        memcpy(row->id, event->id, id_size);
        *link = row;
    }
    QuotaRow *row = *link;
    char window[24] = {0};
    if (quota->window_minutes >= 1440 && quota->window_minutes % 1440 == 0) {
        snprintf(window, sizeof(window), "%" PRIu32 " days", quota->window_minutes / 1440);
    } else if (quota->window_minutes >= 60 && quota->window_minutes % 60 == 0) {
        snprintf(window, sizeof(window), "%" PRIu32 " hours", quota->window_minutes / 60);
    } else if (quota->window_minutes) {
        snprintf(window, sizeof(window), "%" PRIu32 " min", quota->window_minutes);
    }
    const char *name = quota->name ? quota->name : window[0] ? window : "Plan limit";
    const char *duration = quota->name && window[0] ? window : NULL;
    snprintf(row->name, sizeof(row->name), "%s%s%s", name, duration ? " · " : "", duration ? duration : "");
    row->used = isfinite(quota->used_percent) ? quota->used_percent : NAN;
    const char *status = "Percentage unavailable";
    if (quota->status == ZIST_QUOTA_AVAILABLE) status = "Within limit";
    else if (quota->status == ZIST_QUOTA_NEAR_LIMIT) status = "Near limit";
    else if (quota->status == ZIST_QUOTA_LIMIT_REACHED) status = "Limit reached";
    snprintf(row->status, sizeof(row->status), "%s", status);
    row->resets_at = quota->resets_at;
    snprintf(row->resets_on, sizeof(row->resets_on), "%s", quota->resets_on ? quota->resets_on : "");
}

/** Summarize earned resets, expiring offers, and extra usage credits as lines of text. */
static void update_allowance(AgentCard *card, const Zist_AgentAllowance *allowance)
{
    char earned[96] = {0};
    if (allowance->has_reset_count) {
        char expiry[32];
        format_date(expiry, sizeof(expiry), allowance->resets_available ? allowance->next_reset_expiry : 0);
        snprintf(earned, sizeof(earned), "Earned resets available: %" PRIu64 "%s%s",
                 allowance->resets_available, expiry[0] ? " · Next expiry " : "", expiry);
    }
    char credits[96] = {0};
    if (allowance->unlimited_credits) {
        snprintf(credits, sizeof(credits), "Usage credits: Unlimited");
    } else if (allowance->credit_balance && *allowance->credit_balance) {
        snprintf(credits, sizeof(credits), "Usage credit balance: %s", allowance->credit_balance);
    } else if (allowance->has_extra_usage) {
        bool usd = allowance->usage_currency &&
                   (!strcmp(allowance->usage_currency, "USD") || !strcmp(allowance->usage_currency, "usd"));
        if (!allowance->extra_usage_enabled) {
            snprintf(credits, sizeof(credits), "Extra usage: Off");
        } else if (usd && isfinite(allowance->spent_minor) && isfinite(allowance->monthly_limit_minor)) {
            snprintf(credits, sizeof(credits), "Extra usage this month: USD %.2f of %.2f",
                     allowance->spent_minor / 100.0, allowance->monthly_limit_minor / 100.0);
        } else if (usd && isfinite(allowance->spent_minor)) {
            snprintf(credits, sizeof(credits), "Extra usage this month: USD %.2f", allowance->spent_minor / 100.0);
        } else if (isfinite(allowance->extra_usage_percent)) {
            snprintf(credits, sizeof(credits), "Extra usage: %.0f%% of monthly cap", allowance->extra_usage_percent);
        } else {
            snprintf(credits, sizeof(credits), "Extra usage: On");
        }
    } else if (allowance->on_demand) {
        snprintf(credits, sizeof(credits), "On-demand usage: %s", allowance->on_demand);
    }
    char monthly[144] = {0};
    if (allowance->monthly_spend && allowance->monthly_cap) {
        bool unlimited = strcmp(allowance->monthly_cap, "unlimited") == 0;
        char cap[48];
        snprintf(cap, sizeof(cap), "%s", unlimited ? "no cap" : allowance->monthly_cap);
        char resets[32];
        format_date(resets, sizeof(resets), allowance->monthly_resets_at);
        snprintf(monthly, sizeof(monthly), "Monthly spend: %s %s%s%s%s%s%s",
                 allowance->monthly_spend, allowance->monthly_spend_in_usd ? "USD" : "credits",
                 unlimited ? " · " : " of ", cap, allowance->spend_cap_reached ? " · Cap reached" : "",
                 resets[0] ? " · Resets " : "", resets);
    }
    snprintf(card->allowance, sizeof(card->allowance), "%s%s%s%s%s", earned, earned[0] && credits[0] ? "\n" : "",
             credits, monthly[0] && (earned[0] || credits[0]) ? "\n" : "", monthly);
}

/** Apply the shared provider events to a card's connection and usage state. */
static void agent_changed(const Zist_AgentEvent *event, void *context)
{
    AgentCard *card = context;
    switch (event->type) {
    case ZIST_AGENT_ACCOUNT:
        if (event->detail) snprintf(card->account, sizeof(card->account), "Signed in · %s plan", event->detail);
        else snprintf(card->account, sizeof(card->account), "%s", event->text ? "Signed in" : "Sign-in not reported");
        break;
    case ZIST_AGENT_MODEL: {
        ++card->model_count;
        const char *name = event->text ? event->text : event->id;
        size_t length = strlen(card->models);
        if (name && length + strlen(name) + 3 < sizeof(card->models)) {
            snprintf(card->models + length, sizeof(card->models) - length, "%s%s", length ? ", " : "", name);
        }
        break;
    }
    case ZIST_AGENT_READY:
        card->ready = true;
        card->connecting = false;
        snprintf(card->status, sizeof(card->status), "Connected");
        break;
    case ZIST_AGENT_TEXT: {
        if (!event->text) return;
        size_t length = strlen(event->text);
        if (length >= sizeof(card->response) - card->response_length) return;
        memcpy(card->response + card->response_length, event->text, length + 1);
        card->response_length += length;
        snprintf(card->status, sizeof(card->status), "%s", card->response);
        break;
    }
    case ZIST_AGENT_QUOTA:
        update_quota(card, event);
        break;
    case ZIST_AGENT_QUOTA_SNAPSHOT:
        clear_quota(card);
        card->refreshing = false;
        snprintf(card->limit_note, sizeof(card->limit_note), "%s", event->text ? event->text : "");
        break;
    case ZIST_AGENT_ALLOWANCE:
        update_allowance(card, &event->allowance);
        break;
    case ZIST_AGENT_USAGE_REPORT:
        card->refreshing = false;
        if (event->text && (event->success || !card->loaded_report)) {
            char *copy = malloc(strlen(event->text) + 1);
            if (copy) {
                strcpy(copy, event->text);
                free(card->report);
                card->report = copy;
            }
        }
        card->loaded_report = card->loaded_report || event->success;
        break;
    case ZIST_AGENT_USAGE:
        snprintf(card->usage, sizeof(card->usage), "%" PRIu64 " in · %" PRIu64 " out · %" PRIu64 " cached",
                 event->usage.input, event->usage.output, event->usage.cached_input);
        if (event->usage.has_cost) {
            size_t length = strlen(card->usage);
            snprintf(card->usage + length, sizeof(card->usage) - length, " · $%.4f estimate", event->usage.estimated_cost_usd);
        }
        break;
    case ZIST_AGENT_FINISHED:
        card->running = false;
        if (!event->success || !card->response_length) {
            snprintf(card->status, sizeof(card->status), "%s",
                     event->text ? event->text : event->success ? "Test completed" : "Test failed");
        }
        break;
    case ZIST_AGENT_ERROR:
        card->connecting = false;
        snprintf(card->status, sizeof(card->status), "%s", event->text ? event->text : "CLI error");
        break;
    case ZIST_AGENT_DISCONNECTED:
        card->ready = card->running = card->connecting = card->refreshing = false;
        snprintf(card->status, sizeof(card->status), "%s", event->text ? event->text : "CLI disconnected");
        break;
    default:
        return;
    }
    changed(card);
}

/** Open the CLI for a card and begin collecting its account, models, and usage. */
static void connect_card(AgentCard *card)
{
    if (card->agent || !card->found) return;
    clear_quota(card);
    card->account[0] = card->models[0] = card->allowance[0] = card->usage[0] = card->limit_note[0] = '\0';
    card->model_count = 0;
    card->connecting = card->refreshing = true;
    snprintf(card->status, sizeof(card->status), "Connecting…");
    Zist_AgentOptions options = {.access = ZIST_ACCESS_NONE, .usage_report = true};
    card->agent = zist_agent_open(card->driver, card->executable, &options, agent_changed, card);
    if (!card->agent) {
        card->connecting = card->refreshing = false;
        snprintf(card->status, sizeof(card->status), "Could not start the CLI");
    }
}

/** Reconnect after the CLI exited. The old session is closed from a click, outside polling. */
static void reconnect_clicked(Ca_Button *button, void *context)
{
    (void)button;
    AgentCard *card = context;
    zist_agent_close(card->agent);
    card->agent = NULL;
    connect_card(card);
    changed(card);
}

/** Request fresh quota and earned reset information from this CLI. */
static void refresh_clicked(Ca_Button *button, void *context)
{
    (void)button;
    AgentCard *card = context;
    if (zist_agent_refresh_usage(card->agent)) card->refreshing = true;
    changed(card);
}

/** Toggle the native usage report and refresh it when it opens. */
static void report_clicked(Ca_Button *button, void *context)
{
    (void)button;
    AgentCard *card = context;
    card->showing_report = !card->showing_report;
    if (card->showing_report && !card->loaded_report && zist_agent_refresh_usage(card->agent)) card->refreshing = true;
    changed(card);
}

/** Start a small, read-only verification turn or stop that card's active turn. */
static void test_clicked(Ca_Button *button, void *context)
{
    (void)button;
    AgentCard *card = context;
    if (card->running) {
        if (zist_agent_interrupt(card->agent)) snprintf(card->status, sizeof(card->status), "Stopping…");
    } else if (card->ready &&
               zist_agent_send(card->agent, &(Zist_AgentInput){.text = "Reply with exactly: Connection OK. Do not use tools."})) {
        card->response_length = 0;
        card->response[0] = '\0';
        card->running = true;
        snprintf(card->status, sizeof(card->status), "Testing…");
    } else {
        snprintf(card->status, sizeof(card->status), "Could not start a test turn.");
    }
    changed(card);
}

Zist_AgentPanel *zist_agent_panel_create(void)
{
    Zist_AgentPanel *panel = calloc(1, sizeof(*panel));
    if (!panel) return NULL;
    for (int i = ZIST_PROVIDER_COUNT - 1; i >= 0; --i) {
        AgentCard *card = calloc(1, sizeof(*card));
        if (!card) continue;
        card->panel = panel;
        card->provider = (Zist_AgentProvider)i;
        card->next = panel->cards;
        panel->cards = card;
    }
    return panel;
}

void zist_agent_panel_start(Zist_AgentPanel *panel)
{
    if (!panel || panel->started) return;
    panel->started = true;
    for (AgentCard *card = panel->cards; card; card = card->next) {
        Zist_AgentLocation location;
        if (zist_locate_agent(card->provider, &location)) {
            card->found = true;
            card->executable = location.executable;
            card->driver = location.driver;
            connect_card(card);
        }
    }
    if (panel->view) ca_div_invalidate(panel->view);
}

void zist_agent_panel_set_view(Zist_AgentPanel *panel, Ca_Div *view)
{
    panel->view = view;
}

bool zist_agent_panel_pending(const Zist_AgentPanel *panel)
{
    for (const AgentCard *card = panel ? panel->cards : NULL; card; card = card->next) {
        if (card->connecting || card->refreshing || card->running) return true;
    }
    return false;
}

/** Draw a labelled line of facts about an agent. */
static void draw_fact(const char *label, const char *text)
{
    ca_div_begin(&(Ca_DivDesc){.style = "zist-agent-fact"});
    ca_text(&(Ca_TextDesc){.text = label, .style = "zist-agent-fact-label"});
    ca_text(&(Ca_TextDesc){.text = text, .wrap = true, .style = "zist-agent-fact-text"});
    ca_div_end();
}

/** Draw one plan limit: its name and use, a meter coloured from the palette, and when it resets. */
static void draw_meter(const QuotaRow *row, const Zist_Palette *palette)
{
    char used[48], reset[96] = "", until[32], date[32];
    if (isfinite(row->used)) snprintf(used, sizeof(used), "%.0f%% used", row->used);
    else snprintf(used, sizeof(used), "%s", row->status);
    if (row->resets_at > 0) {
        format_date(date, sizeof(date), row->resets_at);
        format_until(until, sizeof(until), row->resets_at);
        snprintf(reset, sizeof(reset), "Resets %s · %s", date, until);
    } else if (row->resets_on[0]) {
        snprintf(reset, sizeof(reset), "Resets %s", row->resets_on);
    }
    float fraction = isfinite(row->used) ? (float)fmin(fmax(row->used / 100.0, 0.0), 1.0) : 0.0f;
    uint32_t color = row->used >= 90.0 ? palette->meter_full : row->used >= 70.0 ? palette->meter_warn : palette->meter_ok;
    ca_reconcile_key(row->id);
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-agent-meter"});
    ca_div_begin(&(Ca_DivDesc){.style = "zist-agent-meter-head"});
    ca_text(&(Ca_TextDesc){.text = row->name, .style = "zist-agent-meter-name"});
    ca_text(&(Ca_TextDesc){.text = used, .style = "zist-agent-meter-used"});
    ca_div_end();
    if (isfinite(row->used)) ca_progress(&(Ca_ProgressDesc){.value = fraction, .bar_color = color, .style = "zist-agent-meter-bar"});
    if (reset[0]) ca_text(&(Ca_TextDesc){.text = reset, .style = "zist-agent-meter-reset"});
    ca_div_end();
}

/** Draw a card's buttons and the one-line result of the last action. */
static void draw_actions(AgentCard *card)
{
    ca_div_begin(&(Ca_DivDesc){.style = "zist-agent-actions"});
    if (!card->agent || (!card->ready && !card->connecting)) {
        ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_DEBUG_RESTART "  Reconnect", .style = "zist-button primary",
                                   .on_click = reconnect_clicked, .click_data = card});
        ca_btn_end();
    } else {
        ca_btn_begin(&(Ca_BtnDesc){.text = card->running ? CA_ICON_NF_COD_DEBUG_STOP "  Stop test" :
                                           CA_ICON_NF_COD_PLAY "  Test connection",
                                   .style = card->ready ? "zist-button" : "zist-button disabled", .disabled = !card->ready,
                                   .on_click = test_clicked, .click_data = card});
        ca_btn_end();
        ca_btn_begin(&(Ca_BtnDesc){.text = CA_ICON_NF_COD_REFRESH "  Refresh usage",
                                   .style = card->ready && !card->refreshing ? "zist-button" : "zist-button disabled",
                                   .disabled = !card->ready || card->refreshing,
                                   .on_click = refresh_clicked, .click_data = card});
        ca_btn_end();
        if (card->report || card->loaded_report) {
            ca_btn_begin(&(Ca_BtnDesc){.text = card->showing_report ? "Hide usage details" : "Usage details",
                                       .style = "zist-button", .on_click = report_clicked, .click_data = card});
            ca_btn_end();
        }
    }
    ca_text(&(Ca_TextDesc){.text = card->status, .style = "zist-agent-status"});
    ca_div_end();
}

/** Draw one detected CLI: connection, account, models, plan limits, credits, and actions. */
static void draw_card(AgentCard *card, const Zist_Palette *palette)
{
    const Zist_ProviderInfo *info = zist_agent_provider_info(card->provider);
    char avatar[48], icon[48];
    snprintf(avatar, sizeof(avatar), "zist-agent-avatar %s", info->id);
    snprintf(icon, sizeof(icon), "zist-agent-avatar-icon %s", info->id);
    const char *pill = !card->found ? "Not installed" : card->ready ? "Ready" : card->connecting ? "Connecting…" : "Disconnected";
    const char *pill_style = card->ready ? "zist-agent-pill ready" : card->found && !card->connecting ? "zist-agent-pill bad" :
                             "zist-agent-pill";
    ca_reconcile_key(info->id);
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-agent"});
    ca_div_begin(&(Ca_DivDesc){.style = "zist-agent-head"});
    ca_div_begin(&(Ca_DivDesc){.style = avatar});
    ca_text(&(Ca_TextDesc){.text = zist_provider_icon(card->provider), .style = icon});
    ca_div_end();
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-agent-titles"});
    ca_text(&(Ca_TextDesc){.text = info->product, .style = "zist-agent-name"});
    ca_text(&(Ca_TextDesc){.text = card->found ? card->executable : info->command, .style = "zist-agent-path"});
    ca_div_end();
    ca_text(&(Ca_TextDesc){.text = pill, .style = pill_style});
    ca_div_end();

    if (!card->found) {
        ca_text(&(Ca_TextDesc){.text = info->missing, .wrap = true, .style = "zist-agent-missing"});
        ca_div_end();
        return;
    }
    ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-agent-body"});
    if (card->account[0]) draw_fact("ACCOUNT", card->account);
    if (card->models[0]) draw_fact("MODELS", card->models);
    if (card->windows) {
        ca_div_begin(&(Ca_DivDesc){.direction = CA_VERTICAL, .style = "zist-agent-meters"});
        for (const QuotaRow *row = card->windows; row; row = row->next) draw_meter(row, palette);
        ca_div_end();
    } else if (card->ready || card->refreshing) {
        draw_fact("LIMITS", card->refreshing ? "Reading plan limits…" :
                  card->limit_note[0] ? card->limit_note : "Plan limits were not reported.");
    }
    if (card->allowance[0]) draw_fact("CREDITS", card->allowance);
    if (card->usage[0]) draw_fact("LAST TEST", card->usage);
    draw_actions(card);
    if (card->showing_report && card->report) {
        ca_text(&(Ca_TextDesc){.text = card->report, .wrap = true, .style = "zist-agent-report"});
    }
    ca_div_end();
    ca_div_end();
}

void zist_agent_panel_draw(Zist_AgentPanel *panel, const Zist_Palette *palette)
{
    for (AgentCard *card = panel->cards; card; card = card->next) draw_card(card, palette);
}

void zist_agent_panel_close(Zist_AgentPanel *panel)
{
    if (!panel) return;
    panel->view = NULL;
    for (AgentCard *card = panel->cards; card; card = card->next) {
        zist_agent_close(card->agent);
        card->agent = NULL;
    }
}

void zist_agent_panel_destroy(Zist_AgentPanel *panel)
{
    if (!panel) return;
    zist_agent_panel_close(panel);
    while (panel->cards) {
        AgentCard *card = panel->cards;
        panel->cards = card->next;
        clear_quota(card);
        free(card->executable);
        free(card->report);
        free(card);
    }
    free(panel);
}
