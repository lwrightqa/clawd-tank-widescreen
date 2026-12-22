/* buddy_proto.h — parser and reply builder for the Claude desktop "hardware buddy" protocol.
 *
 * Wire format: UTF-8 JSON, one object per line, terminated by '\n'
 * (see the claude-desktop-buddy REFERENCE.md). This module has no BLE or LVGL
 * dependency so it can be built and tested on the host (cyd/test/).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BP_MAX_LINE     1024  /* longest incoming JSON line we keep; longer lines are dropped */
#define BP_MAX_ENTRIES  3
#define BP_STR          48
#define BP_TEXT         96

typedef struct {
    /* Heartbeat snapshot from the desktop app. */
    bool has_heartbeat;
    unsigned heartbeat_count; /* bumped on every heartbeat, so the UI can tell it is fresh */
    int total;
    int running;
    int waiting;
    char msg[BP_TEXT];
    char entries[BP_MAX_ENTRIES][BP_TEXT];
    int n_entries;
    long tokens_today;

    /* Permission prompt, present only while the desktop is waiting for a decision. */
    bool has_prompt;
    char prompt_id[BP_STR];
    char prompt_tool[BP_STR];
    char prompt_hint[BP_TEXT];

    /* One-shot values from the desktop. */
    bool has_time;
    long epoch;
    int tz_offset;
    char owner[BP_STR];
    char name[BP_STR];

    /* Line assembler state. */
    char line[BP_MAX_LINE];
    size_t line_len;
    bool line_overflow;
} bp_t;

void bp_init(bp_t *s, const char *device_name);

/* Feed received bytes. Each complete line is parsed; any reply lines the desktop
 * expects (acks for commands) are appended to `out` as '\n'-terminated JSON.
 * Returns the number of bytes written to `out` (0 if none). `uptime_s` and
 * `free_heap` are reported in the status ack. */
size_t bp_rx(bp_t *s, const uint8_t *data, size_t len,
             uint32_t uptime_s, uint32_t free_heap,
             char *out, size_t out_cap);

/* Build the reply for the current prompt: approve (decision "once") or deny.
 * Returns the number of bytes written, or 0 if it did not fit. */
size_t bp_permission_reply(const char *id, bool approve, char *out, size_t out_cap);
