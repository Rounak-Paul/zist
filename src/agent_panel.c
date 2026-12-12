#include "agent_panel.h"

#include "agent_discovery.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct QuotaRow {
    struct QuotaRow *next;
    char *id;
    char line[192];
} QuotaRow;

typedef struct AgentCard {
    struct AgentCard *next;
    Zist_Agent *agent;
    Ca_Label *account;
    Ca_Label *models;
    Ca_Label *limits;
    Ca_Label *allowance;
    Ca_Label *usage;
    Ca_Label *status;
    Ca_Label *report;
    Ca_Button *test;
    Ca_Button *details;
    Ca_Button *refresh;
    size_t model_count;
    bool ready, running, showing_report, loaded_report;
    char response[512];
    size_t response_length;
    QuotaRow *windows;
} AgentCard;

struct Zist_AgentPanel {
    AgentCard *cards;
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

/** Display each named quota window with its utilization and scheduled reset. */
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
    char usage[32];
    if (isfinite(quota->used_percent)) {
        snprintf(usage, sizeof(usage), "%.0f%% used", quota->used_percent);
    } else {
        const char *status = "Percentage unavailable";
        if (quota->status == ZIST_QUOTA_AVAILABLE) status = "Within limit";
        else if (quota->status == ZIST_QUOTA_NEAR_LIMIT) status = "Near limit";
        else if (quota->status == ZIST_QUOTA_LIMIT_REACHED) status = "Limit reached";
        snprintf(usage, sizeof(usage), "%s", status);
    }
    char reset[32];
    format_date(reset, sizeof(reset), quota->resets_at);
    snprintf((*link)->line, sizeof((*link)->line), "%s%s%s  %s%s%s", name, duration ? " · " : "",
             duration ? duration : "", usage, reset[0] ? " · Resets " : "", reset);

    size_t capacity = 1;
    for (QuotaRow *row = card->windows; row; row = row->next) capacity += strlen(row->line) + 1;
    char *text = malloc(capacity);
    if (!text) return;
    size_t length = 0;
    for (QuotaRow *row = card->windows; row; row = row->next) {
        if (length) text[length++] = '\n';
        size_t line_length = strlen(row->line);
        memcpy(text + length, row->line, line_length);
        length += line_length;
    }
    text[length] = '\0';
    ca_set_text(card->limits, text);
    free(text);
}

/** Show earned reset availability, expiring offers, and optional extra usage credits. */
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
    char text[sizeof(earned) + sizeof(credits) + sizeof(monthly) + 2];
    snprintf(text, sizeof(text), "%s%s%s%s%s", earned, earned[0] && credits[0] ? "\n" : "", credits,
             monthly[0] && (earned[0] || credits[0]) ? "\n" : "", monthly);
    ca_set_text(card->allowance, text);
    ca_set_hidden(card->allowance, !text[0]);
}

/** Apply the shared provider events to a card's connection and usage labels. */
static void agent_changed(const Zist_AgentEvent *event, void *context)
{
    AgentCard *card = context;
    char text[192];
    switch (event->type) {
    case ZIST_AGENT_ACCOUNT:
        if (event->detail) {
            snprintf(text, sizeof(text), "Signed in · %s plan", event->detail);
            ca_set_text(card->account, text);
        } else {
            ca_set_text(card->account, event->text ? "Signed in" : "Sign-in not reported");
        }
        break;
    case ZIST_AGENT_MODEL:
        ++card->model_count;
        snprintf(text, sizeof(text), "%zu %s reported by CLI", card->model_count,
                 card->model_count == 1 ? "model" : "models");
        ca_set_text(card->models, text);
        break;
    case ZIST_AGENT_READY:
        card->ready = true;
        ca_set_disabled(card->test, false);
        ca_set_disabled(card->refresh, false);
        ca_set_text(card->status, "Ready");
        break;
    case ZIST_AGENT_TEXT: {
        if (!event->text) break;
        size_t length = strlen(event->text);
        if (length >= sizeof(card->response) - card->response_length) break;
        memcpy(card->response + card->response_length, event->text, length + 1);
        card->response_length += length;
        ca_set_text(card->status, card->response);
        break;
    }
    case ZIST_AGENT_QUOTA:
        update_quota(card, event);
        break;
    case ZIST_AGENT_QUOTA_SNAPSHOT:
        clear_quota(card);
        ca_set_text(card->limits, "Plan quota unavailable");
        break;
    case ZIST_AGENT_ALLOWANCE:
        update_allowance(card, &event->allowance);
        break;
    case ZIST_AGENT_USAGE_REPORT:
        ca_set_hidden(card->details, false);
        if (event->success || !card->loaded_report) ca_set_text(card->report, event->text);
        card->loaded_report = card->loaded_report || event->success;
        break;
    case ZIST_AGENT_USAGE: {
        char cache_write[48] = {0}, reasoning[48] = {0}, estimate[48] = {0};
        if (event->usage.cache_write) snprintf(cache_write, sizeof(cache_write), " · %" PRIu64 " cache write", event->usage.cache_write);
        if (event->usage.reasoning) snprintf(reasoning, sizeof(reasoning), " · %" PRIu64 " reasoning", event->usage.reasoning);
        if (event->usage.has_cost) snprintf(estimate, sizeof(estimate), " · $%.4f session estimate", event->usage.estimated_cost_usd);
        char stats[256];
        snprintf(stats, sizeof(stats), "%" PRIu64 " in · %" PRIu64 " out · %" PRIu64 " cached%s%s%s",
                 event->usage.input, event->usage.output, event->usage.cached_input, cache_write, reasoning, estimate);
        ca_set_text(card->usage, stats);
        break;
    }
    case ZIST_AGENT_FINISHED:
        card->running = false;
        ca_set_text(card->test, "Test connection");
        if (!event->success || !card->response_length) {
            ca_set_text(card->status, event->text ? event->text : event->success ? "Test completed" : "Test failed");
        }
        break;
    case ZIST_AGENT_ERROR:
        ca_set_text(card->status, event->text ? event->text : "CLI error");
        break;
    case ZIST_AGENT_DISCONNECTED:
        card->ready = false;
        ca_set_disabled(card->test, true);
        ca_set_disabled(card->refresh, true);
        ca_set_text(card->status, event->text ? event->text : "CLI disconnected");
        break;
    default:
        break;
    }
}

/** Toggle the native usage report and refresh it when it opens. */
static void toggle_usage(Ca_Button *button, void *context)
{
    AgentCard *card = context;
    card->showing_report = !card->showing_report;
    ca_set_hidden(card->report, !card->showing_report);
    ca_set_text(button, card->showing_report ? "Hide usage details" : "Usage details");
    if (card->showing_report) zist_agent_refresh_usage(card->agent);
}

/** Request fresh quota and earned reset information from this CLI. */
static void refresh_usage(Ca_Button *button, void *context)
{
    (void)button;
    AgentCard *card = context;
    zist_agent_refresh_usage(card->agent);
}

/** Start a small, read-only verification turn or stop that card's active turn. */
static void test_connection(Ca_Button *button, void *context)
{
    AgentCard *card = context;
    if (card->running) {
        if (zist_agent_interrupt(card->agent)) ca_set_text(card->status, "Stopping…");
        return;
    }
    if (!card->ready || !zist_agent_send(card->agent, &(Zist_AgentInput){.text = "Reply with exactly: Connection OK. Do not use tools."})) {
        ca_set_text(card->status, "Could not start a test turn.");
        return;
    }
    card->response_length = 0;
    card->response[0] = '\0';
    card->running = true;
    ca_set_text(button, "Stop test");
    ca_set_text(card->status, "Testing…");
}

/** Add a card for a detected provider and open its resolved executable. */
static void add_agent(const char *name, const char *executable, const Zist_AgentDriver *driver, void *context)
{
    Zist_AgentPanel *panel = context;
    AgentCard *card = calloc(1, sizeof(*card));
    if (!card) return;
    card->next = panel->cards;
    panel->cards = card;

    ca_div_begin(&(Ca_DivDesc){
        .direction = CA_VERTICAL,
        .padding = {16, 18, 16, 18}, .gap = 6,
        .background = 0x20252DFF, .corner_radius = 6,
        .border_width = 1, .border_color = 0x343B46FF,
    });
    ca_h2(&(Ca_TextDesc){.text = name, .color = 0xEDF0F5FF});
    card->account = ca_text(&(Ca_TextDesc){.text = "Checking sign-in…", .color = 0xADB7C6FF});
    card->models = ca_text(&(Ca_TextDesc){.text = "Model catalog not reported yet", .color = 0xADB7C6FF});
    card->limits = ca_text(&(Ca_TextDesc){.text = "Plan quota unavailable", .color = 0xADB7C6FF, .wrap = true});
    card->allowance = ca_text(&(Ca_TextDesc){.text = "", .color = 0xADB7C6FF, .wrap = true, .hidden = true});
    card->usage = ca_text(&(Ca_TextDesc){.text = "No token usage reported yet", .color = 0xADB7C6FF, .wrap = true});
    ca_div_begin(&(Ca_DivDesc){.gap = 12});
    card->test = ca_btn_begin(&(Ca_BtnDesc){
        .text = "Test connection", .width = 132, .height = 28, .corner_radius = 4,
        .background = 0x354963FF, .text_color = 0xEDF0F5FF,
        .on_click = test_connection, .click_data = card, .disabled = true,
    });
    ca_btn_end();
    card->refresh = ca_btn_begin(&(Ca_BtnDesc){
        .text = "Refresh usage", .width = 122, .height = 28, .corner_radius = 4,
        .background = 0x354963FF, .text_color = 0xEDF0F5FF,
        .on_click = refresh_usage, .click_data = card, .disabled = true,
    });
    ca_btn_end();
    card->details = ca_btn_begin(&(Ca_BtnDesc){
        .text = "Usage details", .width = 146, .height = 28, .corner_radius = 4,
        .background = 0x354963FF, .text_color = 0xEDF0F5FF,
        .on_click = toggle_usage, .click_data = card, .hidden = true,
    });
    ca_btn_end();
    card->status = ca_text(&(Ca_TextDesc){.text = "Connecting…", .color = 0xEDF0F5FF, .wrap = true});
    ca_div_end();
    card->report = ca_text(&(Ca_TextDesc){.text = "Loading usage…", .color = 0xADB7C6FF, .wrap = true, .hidden = true});
    ca_div_end();

    Zist_AgentOptions options = {.access = ZIST_ACCESS_NONE, .usage_report = true};
    card->agent = zist_agent_open(driver, executable, &options, agent_changed, card);
    if (!card->agent) ca_set_text(card->status, "Could not start the CLI");
}

Zist_AgentPanel *zist_show_agent_panel(Ca_Window *window)
{
    Zist_AgentPanel *panel = calloc(1, sizeof(*panel));
    if (!panel) return NULL;
    ca_ui_begin(window, &(Ca_DivDesc){
        .direction = CA_VERTICAL, .padding = {24, 24, 24, 24}, .gap = 16,
        .background = 0x15191FFF,
    });
    ca_h1(&(Ca_TextDesc){.text = "Detected agents", .color = 0xEDF0F5FF});
    if (zist_discover_agents(add_agent, panel) == 0) {
        ca_text(&(Ca_TextDesc){.text = "No supported agent CLIs found.", .color = 0xADB7C6FF, .wrap = true});
    }
    ca_ui_end();
    return panel;
}

void zist_close_agent_panel(Zist_AgentPanel *panel)
{
    if (!panel) return;
    while (panel->cards) {
        AgentCard *card = panel->cards;
        panel->cards = card->next;
        zist_agent_close(card->agent);
        clear_quota(card);
        free(card);
    }
    free(panel);
}
