/* ui.h — the CYD screens: the status screen and the approval screen. */
#pragma once

#include <stdbool.h>

#include "board_cyd.h"
#include "buddy_proto.h"
#include "display.h"

/* Touch targets on the approval screen, in screen pixels: x0, y0, x1, y1 (exclusive). */
#define UI_DENY_X0      10
#define UI_DENY_X1      154
#define UI_APPROVE_X0   166
#define UI_APPROVE_X1   310
#define UI_BTN_Y0       170
#define UI_BTN_Y1       230

typedef struct {
    bool link_up;        /* the desktop app is connected over BLE */
    bool heartbeat_ok;   /* a heartbeat arrived recently */
    bool show_prompt;    /* a permission prompt is waiting and has not been answered */
    int total;
    int running;
    int waiting;
    char msg[BP_TEXT];
    char entries[BP_MAX_ENTRIES][BP_TEXT];
    int n_entries;
    long tokens_today;
    char prompt_tool[BP_STR];
    char prompt_hint[BP_TEXT];
} ui_model_t;

/* Draw one strip of the screen described by `m`. Matches display_render_fn. */
void ui_render_strip(uint16_t *buf, int y0, int rows, void *ctx);
