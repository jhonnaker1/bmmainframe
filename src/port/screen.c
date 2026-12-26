/*
 * screen.c - the terminal on the display, for BMMainframe.
 *
 * The picture is a 3278 model 2's: 24 lines of 80 characters, 9x19 pixels
 * each (in x3270's 3270 font), and under a line the status line that IBM
 * calls the operator information area: whether the terminal is connected,
 * why the keyboard is locked, insert mode and the cursor's place, where a
 * 3278 has them, and between those which terminal it is, the disks' light
 * and what the mainframe is doing.
 *
 * The picture is made of a few colour numbers (picture[]), for captures,
 * and drawn into the display's frame buffer as it changes, a character at a
 * time.
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../host.h"
#include "bmmainframe.h"
#include "font_3270.h"
#include "mainframe.h"
#include "profiles.h"
#include "terminals.h"

#define CELL_W 9
#define CELL_H 19
#define FONT_Y 2                       /* blank lines above a character */
#define RULE_Y (T3270_ROWS * CELL_H + 1)
#define STATUS_Y (RULE_Y + 3)
#define STATUS_ROW T3270_ROWS          /* the status line's row in cells[] */
_Static_assert(T3270_COLS * CELL_W == BMMAINFRAME_PICTURE_W, "the picture's width");
_Static_assert(STATUS_Y + CELL_H <= BMMAINFRAME_PICTURE_H, "the picture's height");

/* Colour numbers: characters by their field, then the status line's. */
enum {
	C_BACK, C_INPUT, C_INPUT_BRIGHT, C_PROTECTED, C_PROTECTED_BRIGHT,
	C_STATUS, C_LIGHT, C_COLOURS
};

static const struct {
	const char *name;
	uint8_t rgb[C_COLOURS][3];
} palettes[BMMAINFRAME_PALETTES] = {
	{"Green (3278)", {{0x00, 0x08, 0x00}, {0x20, 0xc0, 0x40}, {0x90, 0xff, 0xa0},
	                  {0x20, 0xc0, 0x40}, {0x90, 0xff, 0xa0}, {0x20, 0xc0, 0x40}, {0xff, 0x50, 0x30}}},
	{"Colour (3279)", {{0x00, 0x00, 0x00}, {0x30, 0xe0, 0x50}, {0xff, 0x60, 0x50},
	                   {0x60, 0x98, 0xff}, {0xff, 0xff, 0xff}, {0x60, 0x98, 0xff}, {0xff, 0x50, 0x30}}},
	{"Amber", {{0x08, 0x04, 0x00}, {0xe0, 0x90, 0x10}, {0xff, 0xd8, 0x80},
	           {0xe0, 0x90, 0x10}, {0xff, 0xd8, 0x80}, {0xe0, 0x90, 0x10}, {0xff, 0x50, 0x30}}},
	{"White", {{0x00, 0x00, 0x00}, {0xb8, 0xb8, 0xb8}, {0xff, 0xff, 0xff},
	           {0xb8, 0xb8, 0xb8}, {0xff, 0xff, 0xff}, {0xb8, 0xb8, 0xb8}, {0xff, 0x50, 0x30}}},
};

static uint16_t *fb;                   /* the display's */
static int fb_pitch;
static int palette = -1;
static uint16_t rgb565[C_COLOURS];
static uint8_t picture[BMMAINFRAME_PICTURE_H][BMMAINFRAME_PICTURE_W];

/* What each character's place shows now. */
struct cell {
	uint16_t glyph;
	uint8_t colour, reverse;
};
static struct cell cells[T3270_ROWS + 1][T3270_COLS];
static int all_dirty = TRUE, bottom_dirty;
static int shown_terminal;             /* 0 to terminals_shown() - 1 */

/* ---- Colours ---------------------------------------------------------------- */

int bmmainframe_palette(void)
{
	if (palette < 0) {
		int c;
		palette = atoi(bmmainframe_option("palette", "0"));
		if (palette < 0 || palette >= BMMAINFRAME_PALETTES)
			palette = 0;
		for (c = 0; c < C_COLOURS; c++) {
			const uint8_t *p = palettes[palette].rgb[c];
			rgb565[c] = (uint16_t) ((p[0] >> 3) << 11 | (p[1] >> 2) << 5 | p[2] >> 3);
		}
		all_dirty = TRUE;
	}
	return palette;
}

void bmmainframe_set_palette(int p)
{
	char text[4];
	if (p < 0 || p >= BMMAINFRAME_PALETTES)
		return;
	snprintf(text, sizeof text, "%d", p);
	bmmainframe_save_setting("palette", text);
	bmmainframe_reload_palette();
}

void bmmainframe_reload_palette(void)
{
	palette = -1;
	bmmainframe_palette();
}

const char *bmmainframe_palette_name(int p)
{
	return p >= 0 && p < BMMAINFRAME_PALETTES ? palettes[p].name : "";
}

/* ---- Which terminal ----------------------------------------------------------- */

int bmmainframe_shown_terminal(void)
{
	return shown_terminal < terminals_shown() ? shown_terminal : 0;
}

void bmmainframe_show_terminal(int n)
{
	if (n >= 0 && n < terminals_shown())
		shown_terminal = n;
}

/* ---- Drawing ------------------------------------------------------------------ */

void bmmainframe_screen_init(uint16_t *pixels, int pitch_px)
{
	fb = pixels;
	fb_pitch = pitch_px;
	bmmainframe_palette();
}

static void draw_cell(int row, int col)
{
	const struct cell *c = &cells[row][col];
	int x0 = col * CELL_W, y0 = row == STATUS_ROW ? STATUS_Y : row * CELL_H, x, y;
	uint8_t on = c->reverse ? C_BACK : c->colour, off = c->reverse ? c->colour : C_BACK;
	for (y = 0; y < CELL_H; y++) {
		unsigned bits = y >= FONT_Y && y < FONT_Y + FONT3270_H ? font_3270[c->glyph][y - FONT_Y] : 0;
		uint8_t *p = &picture[y0 + y][x0];
		uint16_t *d = fb + (size_t) (y0 + y) * fb_pitch + x0;
		for (x = 0; x < CELL_W; x++) {
			p[x] = bits & (0x100u >> x) ? on : off;
			d[x] = rgb565[p[x]];
		}
	}
}

/* Returns TRUE if that place shows something else now. */
static int set_cell(int row, int col, unsigned glyph, uint8_t colour, int reverse)
{
	struct cell *c = &cells[row][col];
	if (c->glyph == glyph && c->colour == colour && c->reverse == reverse)
		return FALSE;
	c->glyph = (uint16_t) glyph;
	c->colour = colour;
	c->reverse = (uint8_t) reverse;
	draw_cell(row, col);
	return TRUE;
}

static void draw_all(void)
{
	int x, y;
	memset(picture, C_BACK, sizeof picture);
	memset(picture[RULE_Y], C_STATUS, sizeof picture[RULE_Y]);
	for (y = 0; y < BMMAINFRAME_PICTURE_H; y++)
		for (x = 0; x < BMMAINFRAME_PICTURE_W; x++)
			fb[(size_t) y * fb_pitch + x] = rgb565[picture[y][x]];
	for (y = 0; y <= STATUS_ROW; y++)
		for (x = 0; x < T3270_COLS; x++)
			draw_cell(y, x);
}

/* ---- The status line ---------------------------------------------------------- */

struct status {
	uint16_t glyph[T3270_COLS];
	uint8_t colour[T3270_COLS];
};

static void put(struct status *s, int col, unsigned glyph)
{
	if (col >= 0 && col < T3270_COLS)
		s->glyph[col] = (uint16_t) glyph;
}

static void put_text(struct status *s, int col, const char *text)
{
	for (; *text != '\0'; text++)
		put(s, col++, t3270_from_ascii((unsigned char) *text));
}

static void make_status(struct status *s, const struct term3270 *t, int n)
{
	char text[40];
	unsigned psw[2];
	int i;
	for (i = 0; i < T3270_COLS; i++) {
		s->glyph[i] = 0x40;
		s->colour[i] = C_STATUS;
	}
	put(s, 0, FONT3270_BOX4);
	if (t != NULL && t->lock != T3270_LOCK_OFF)
		put(s, 1, FONT3270_UNDERA);
	/* Why the keyboard is locked. */
	if (t != NULL && t->lock != T3270_UNLOCKED && t->lock != T3270_LOCK_OFF) {
		put_text(s, 8, "X");
		switch (t->lock) {
		case T3270_LOCK_WAIT:
			put(s, 10, FONT3270_CLOCKL);
			put(s, 11, FONT3270_CLOCKR);
			break;
		case T3270_LOCK_PROTECTED: put(s, 10, FONT3270_HUMAN); break;
		case T3270_LOCK_FULL:
			put(s, 10, FONT3270_HUMAN);
			put_text(s, 11, ">");
			break;
		default:
			put(s, 10, FONT3270_HUMAN);
			put_text(s, 11, "NUM");
			break;
		}
	}
	if (t != NULL && terminals_shown() > 1) {
		snprintf(text, sizeof text, "Terminal %d", n + 1);
		put_text(s, 18, text);
	}
	switch (mf_state()) {
	case MF_OFF: put_text(s, 31, !mf_is_on() ? "Off" : bmmainframe_status_text()[0] ? bmmainframe_status_text()
		                                                                   : "Not IPLed"); break;
	case MF_RUNNING: put_text(s, 31, bmmainframe_status_text()); break;
	case MF_STOPPED:
	case MF_FAILED:
		mf_psw(psw);
		snprintf(text, sizeof text, "Stopped %06X", psw[1]);
		put_text(s, 31, text);
		break;
	}
	if (bmmainframe_disk_activity() && bmmainframe_disk_light()) {
		put(s, 47, FONT3270_BOXSOLID);
		s->colour[47] = C_LIGHT;
	}
	if (t != NULL && t->insert)
		put(s, 51, FONT3270_INSERT);
	put_text(s, 55, "Pause: menu");
	if (t != NULL) {
		snprintf(text, sizeof text, "%03d/%03d", t->cursor / T3270_COLS + 1,
		         t->cursor % T3270_COLS + 1);
		put_text(s, 73, text);
	}
}

/* ---- The picture -------------------------------------------------------------- */

void bmmainframe_screen_dirty_bottom(void)
{
	bottom_dirty = TRUE;
}

int bmmainframe_screen_copy(int force)
{
	static struct status last_status;
	static const struct term3270 *last_terminal;
	static unsigned last_changes;
	static int last_cursor;
	struct status s;
	int n = bmmainframe_shown_terminal(), changed = FALSE, row, col;
	const struct term3270 *t = terminal(n);

	if (fb == NULL)
		return FALSE;
	bmmainframe_palette();
	if (force)
		all_dirty = TRUE;
	make_status(&s, t, n);
	if (!all_dirty && !bottom_dirty && t == last_terminal
	    && (t == NULL || (t->changes == last_changes && t->cursor == last_cursor))
	    && memcmp(&s, &last_status, sizeof s) == 0)
		return FALSE;

	if (all_dirty || bottom_dirty) {
		/* Something else was drawn over it: all of it again. */
		draw_all();
		all_dirty = bottom_dirty = FALSE;
		changed = TRUE;
	}
	for (row = 0; row < T3270_ROWS; row++) {
		for (col = 0; col < T3270_COLS; col++) {
			int pos = row * T3270_COLS + col, cursor = FALSE;
			unsigned glyph = 0x40;
			uint8_t colour = C_INPUT;
			if (t != NULL) {
				unsigned look = t3270_look(t, pos);
				cursor = t->lock != T3270_LOCK_OFF && pos == t->cursor;
				if (!t->is_field[pos] && !(look & T3270_HIDDEN))
					glyph = t->text[pos];
				colour = look & T3270_PROTECTED
				         ? (look & T3270_BRIGHT ? C_PROTECTED_BRIGHT : C_PROTECTED)
				         : (look & T3270_BRIGHT ? C_INPUT_BRIGHT : C_INPUT);
			}
			changed |= set_cell(row, col, glyph, colour, cursor);
		}
	}
	for (col = 0; col < T3270_COLS; col++)
		changed |= set_cell(STATUS_ROW, col, s.glyph[col], s.colour[col], FALSE);
	last_status = s;
	last_terminal = t;
	if (t != NULL) {
		last_changes = t->changes;
		last_cursor = t->cursor;
	}
	return changed;
}

int bmmainframe_screen_line(int y, uint8_t line[BMMAINFRAME_PICTURE_W])
{
	if (y < 0 || y >= BMMAINFRAME_PICTURE_H)
		return FALSE;
	memcpy(line, picture[y], BMMAINFRAME_PICTURE_W);
	return TRUE;
}

void bmmainframe_screen_palette(uint8_t rgb[16][3])
{
	memset(rgb, 0, 16 * 3);
	memcpy(rgb, palettes[bmmainframe_palette()].rgb, sizeof palettes[0].rgb);
}

void bmmainframe_screen_view(int *w, int *h, double *aspect)
{
	*w = BMMAINFRAME_PICTURE_W;
	*h = BMMAINFRAME_PICTURE_H;
	*aspect = 4.0 / 3.0;
}
