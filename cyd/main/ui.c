/* ui.c — draws the CYD screens into strips. Text uses the generated 5x7 font. */
#include "ui.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "font5x7.h"

#define C_BG        RGB565(0x14, 0x14, 0x13)
#define C_PANEL     RGB565(0x23, 0x22, 0x1F)
#define C_TEXT      RGB565(0xFA, 0xF9, 0xF5)
#define C_MUTED     RGB565(0xC9, 0xC7, 0xBD)
#define C_CLAY      RGB565(0xD9, 0x77, 0x57)
#define C_GREEN     RGB565(0x6F, 0xCF, 0x7F)
#define C_AMBER     RGB565(0xF2, 0xB8, 0x80)
#define C_DENY      RGB565(0x5A, 0x2A, 0x24)
#define C_RULE      RGB565(0x3A, 0x39, 0x36)

/* A strip of the frame: pixels outside [y0, y0 + rows) are clipped. */
typedef struct {
    uint16_t *buf;
    int y0;
    int rows;
} canvas_t;

static void put(canvas_t *c, int x, int y, uint16_t col)
{
    if (x < 0 || x >= LCD_W || y < c->y0 || y >= c->y0 + c->rows) {
        return;
    }
    c->buf[(y - c->y0) * LCD_W + x] = col;
}

static void fill(canvas_t *c, int x, int y, int w, int h, uint16_t col)
{
    for (int yy = y; yy < y + h; yy++) {
        for (int xx = x; xx < x + w; xx++) {
            put(c, xx, yy, col);
        }
    }
}

static const uint8_t *glyph_for(char ch)
{
    char up = (char)toupper((unsigned char)ch);
    for (size_t i = 0; i < FONT5X7_COUNT; i++) {
        if (font5x7[i].ch == up) {
            return font5x7[i].rows;
        }
    }
    return NULL;
}

/* Advance per character in pixels, including the one-pixel gap. */
static int char_advance(int scale)
{
    return 6 * scale;
}

static void text(canvas_t *c, int x, int y, const char *s, int scale, uint16_t col)
{
    for (; *s; s++) {
        const uint8_t *g = glyph_for(*s);
        if (g) {
            for (int r = 0; r < 7; r++) {
                for (int b = 0; b < 5; b++) {
                    if (g[r] & (1 << (4 - b))) {
                        fill(c, x + b * scale, y + r * scale, scale, scale, col);
                    }
                }
            }
        }
        x += char_advance(scale);
    }
}

/* Largest number of characters that fit in `max_w` pixels at `scale`. */
static int chars_that_fit(int max_w, int scale)
{
    return max_w / char_advance(scale);
}

static void text_clipped(canvas_t *c, int x, int y, const char *s, int scale, uint16_t col, int max_w)
{
    char tmp[BP_TEXT];
    int n = chars_that_fit(max_w, scale);
    if (n < 0) n = 0;
    if ((size_t)n >= sizeof tmp) n = (int)sizeof tmp - 1;
    snprintf(tmp, sizeof tmp, "%.*s", n, s);
    text(c, x, y, tmp, scale, col);
}

static void text_centered(canvas_t *c, int x0, int x1, int y, const char *s, int scale, uint16_t col)
{
    int w = (int)strlen(s) * char_advance(scale) - scale;
    text(c, x0 + (x1 - x0 - w) / 2, y, s, scale, col);
}

static void draw_status(canvas_t *c, const ui_model_t *m)
{
    char line[48];

    /* Header */
    text(c, 10, 9, "CLAWD TANK", 2, C_TEXT);
    if (m->link_up) {
        text(c, 200, 12, "LINK UP", 1, C_GREEN);
    } else {
        text(c, 200, 12, "NO LINK", 1, C_AMBER);
    }
    fill(c, 0, 29, LCD_W, 1, C_RULE);

    /* Main status */
    if (!m->link_up) {
        text(c, 10, 44, "OPEN CLAUDE DESKTOP", 2, C_MUTED);
        text(c, 10, 66, "HARDWARE BUDDY MODE ON", 1, C_MUTED);
    } else if (!m->heartbeat_ok) {
        text(c, 10, 44, "WAITING FOR STATUS", 2, C_MUTED);
    } else {
        snprintf(line, sizeof line, "%d SESSIONS", m->total);
        text(c, 10, 40, line, 3, C_TEXT);
        snprintf(line, sizeof line, "%d RUNNING  %d WAITING", m->running, m->waiting);
        text_clipped(c, 10, 72, line, 2, m->waiting ? C_AMBER : C_MUTED, LCD_W - 20);
    }

    /* Latest activity from the desktop */
    if (m->heartbeat_ok && m->msg[0]) {
        text_clipped(c, 10, 110, m->msg, 2, C_TEXT, LCD_W - 20);
    }
    for (int i = 0; i < m->n_entries && i < 3; i++) {
        text_clipped(c, 10, 140 + i * 16, m->entries[i], 1, C_MUTED, LCD_W - 20);
    }

    /* Footer */
    fill(c, 0, 210, LCD_W, 1, C_RULE);
    if (m->heartbeat_ok) {
        snprintf(line, sizeof line, "TOKENS TODAY %ld", m->tokens_today);
        text(c, 10, 220, line, 1, C_MUTED);
    }
}

static void draw_prompt(canvas_t *c, const ui_model_t *m)
{
    fill(c, 0, 0, LCD_W, 28, C_PANEL);
    text(c, 10, 9, "APPROVE?", 2, C_AMBER);
    text(c, 200, 12, "CLAUDE IS WAITING", 1, C_MUTED);

    text_clipped(c, 10, 40, m->prompt_tool[0] ? m->prompt_tool : "TOOL", 4, C_TEXT, LCD_W - 20);
    text_clipped(c, 10, 92, m->prompt_hint, 2, C_MUTED, LCD_W - 20);

    fill(c, UI_DENY_X0, UI_BTN_Y0, UI_DENY_X1 - UI_DENY_X0, UI_BTN_Y1 - UI_BTN_Y0, C_DENY);
    fill(c, UI_APPROVE_X0, UI_BTN_Y0, UI_APPROVE_X1 - UI_APPROVE_X0, UI_BTN_Y1 - UI_BTN_Y0, C_CLAY);
    text_centered(c, UI_DENY_X0, UI_DENY_X1, 191, "DENY", 3, C_TEXT);
    text_centered(c, UI_APPROVE_X0, UI_APPROVE_X1, 191, "APPROVE", 3, C_BG);
}

void ui_render_strip(uint16_t *buf, int y0, int rows, void *ctx)
{
    const ui_model_t *m = (const ui_model_t *)ctx;
    canvas_t c = { .buf = buf, .y0 = y0, .rows = rows };

    fill(&c, 0, y0, LCD_W, rows, C_BG);
    if (m->show_prompt) {
        draw_prompt(&c, m);
    } else {
        draw_status(&c, m);
    }
}
