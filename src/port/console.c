/*
 * console.c - the operator's typewriter, an IBM 1052 or 3215, for the
 * simulator's channels.
 *
 * The stand-alone programs and the starter system that MVS is installed with
 * know no other console. In place of the simulator's own (third_party/sims/
 * IBM360/ibm360_con.c), which writes to SIMH's window.
 *
 * It is shown as a 3270 terminal (term3270.h) that nothing but this writes
 * on: the last lines of the paper, and two lines at the bottom to type in, so
 * that the keyboard, the picture and the rest work as they do for one. Enter
 * is the typewriter's Return. If the mainframe hasn't asked for anything it is the
 * Request key too, and the line waits until it does. Clear is Cancel.
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#include <string.h>

#include "ibm360_defs.h"

#include "console.h"

/* The unit's address, as the channels have it. */
#define DEV_ADDR u3

/* Commands. */
#define WRITE        0x01
#define WRITE_RETURN 0x09
#define READ         0x0a
#define NOP          0x03
#define SENSE        0x04
#define ALARM        0x0b

#define DONE (SNS_CHNEND | SNS_DEVEND)

#define START_TIME 1000         /* instructions, until a line is typed */
#define REQUEST_TIME 5000       /* after a command, before a request */

#define PAPER_ROWS (T3270_ROWS - 2)
#define INPUT_AT   (PAPER_ROWS * T3270_COLS)     /* where its field starts */
#define INPUT_MAX  (2 * T3270_COLS - 2)
#define FIELD_INPUT     0x40    /* the attributes: to type in, ... */
#define FIELD_PROTECTED 0x60    /* ... and not */

#define LINES 8                 /* typed ahead */

static struct typewriter {
	struct term3270 screen;
	uint8 paper[PAPER_ROWS][T3270_COLS];
	int column;                /* on the last row */
	uint8 command;             /* the one it is doing, or 0 */
	uint8 sense;
	int request;               /* the mainframe is to be told of it */
	int cancel;
	struct line {
		uint8 text[INPUT_MAX];
		unsigned n;
	} lines[LINES];
	unsigned line_n;
} typewriters[CONSOLES];

static t_stat run(UNIT *u);
static uint8 start_io(UNIT *u);
static uint8 start_command(UNIT *u, uint8 command);
static uint8 halt_io(UNIT *u);
static void initialize(UNIT *u, t_bool f);

#define TYPEWRITER {UDATA(run, UNIT_DISABLE | UNIT_DIS, 0)}
static UNIT console_units[CONSOLES] = {TYPEWRITER, TYPEWRITER};

static struct dib console_dib = {0xff, 1, start_io, start_command, halt_io, console_units, initialize};

/* The name the simulator's list of devices has. */
DEVICE con_dev = {
	"INQ", console_units, NULL, NULL, CONSOLES, 8, 15, 1, 8, 8,
	NULL, NULL, NULL, NULL, NULL, NULL, &console_dib,
	DEV_UADDR | DEV_DISABLE | DEV_DEBUG, 0, dev_debug
};

static struct typewriter *typewriter_of(const UNIT *u)
{
	return &typewriters[u - console_units];
}

/* ---- The paper ------------------------------------------------------------------------ */

static void new_row(struct typewriter *w)
{
	memmove(w->paper[0], w->paper[1], sizeof w->paper - sizeof w->paper[0]);
	memset(w->paper[PAPER_ROWS - 1], 0x40, sizeof w->paper[0]);
	w->column = 0;
}

static void put(struct typewriter *w, uint8 c)
{
	if (c == 0x15) {               /* new line */
		new_row(w);
		return;
	}
	if (w->column == T3270_COLS)   /* the paper is 80 wide here, not 126 */
		new_row(w);
	w->paper[PAPER_ROWS - 1][w->column++] = c < 0x40 || c == 0xff ? 0x40 : c;
}

static void show(struct typewriter *w)
{
	struct term3270 *t = &w->screen;
	memcpy(t->text, w->paper, sizeof w->paper);
	memset(t->is_field, 0, sizeof t->is_field);
	/* Clear takes the fields off too. The last one's end protects the paper:
	   fields go round. */
	t->is_field[INPUT_AT] = t->is_field[T3270_SIZE - 1] = TRUE;
	t->text[INPUT_AT] = FIELD_INPUT;
	t->text[T3270_SIZE - 1] = FIELD_PROTECTED;
	t->changes++;
}

static void empty_input(struct typewriter *w)
{
	memset(&w->screen.text[INPUT_AT + 1], 0, INPUT_MAX);
	w->screen.cursor = INPUT_AT + 1;
}

/* ---- Typing --------------------------------------------------------------------------- */

/* Enter, or another key that a 3270 would send: called for each piece of what
   it would. */
static int typed(void *arg, const uint8_t *data, unsigned n)
{
	(void) data;
	(void) n;
	sim_activate(&console_units[(int) (intptr_t) arg], 0);
	return TRUE;
}

static void take_input(struct typewriter *w)
{
	struct term3270 *t = &w->screen;
	uint8 aid = t->aid;
	if (t->lock != T3270_LOCK_WAIT)
		return;
	if (w->line_n == LINES)
		return;                    /* it stays there until there is room */
	t->lock = T3270_UNLOCKED;
	if (aid == T3270_ENTER) {
		struct line *l = &w->lines[w->line_n];
		unsigned i;
		l->n = 0;
		for (i = 0; i < INPUT_MAX; i++) {
			uint8 c = t->text[INPUT_AT + 1 + i];
			l->text[i] = c == 0 ? 0x40 : c;
			if (c != 0)
				l->n = i + 1;
		}
		/* Nothing typed is an answer if there was a question. */
		if (l->n > 0 || w->command == READ)
			w->line_n++;
		if (w->command != READ)
			w->request = TRUE;
	} else if (aid == T3270_CLEAR) {
		w->cancel = w->command == READ;
	} else if (aid == T3270_PA1) {
		w->request = w->command != READ;
	} else {
		show(w);                   /* it has no such key: what was typed stays */
		return;
	}
	empty_input(w);
	show(w);
}

/* ---- Commands ------------------------------------------------------------------------- */

static uint8 start_io(UNIT *u)
{
	return typewriter_of(u)->command != 0 ? SNS_BSY : 0;
}

static uint8 start_command(UNIT *u, uint8 command)
{
	struct typewriter *w = typewriter_of(u);
	if (w->command != 0)
		return SNS_BSY;
	sim_debug(DEBUG_CMD, &con_dev, "console command %02X\n", command);
	switch (command) {
	case 0:                        /* "test I/O" asks if it's busy */
	case NOP:
		return DONE;
	case ALARM:
		w->screen.alarms++;
		return DONE;
	case WRITE:
	case WRITE_RETURN:
	case READ:
		w->sense = 0;
		/* Fall through */
	case SENSE:
		w->command = command;
		sim_activate(u, START_TIME);
		return 0;
	}
	w->sense = SNS_CMDREJ;
	return DONE | SNS_UNITCHK;
}

static void end(UNIT *u, uint8 status)
{
	struct typewriter *w = typewriter_of(u);
	w->command = 0;
	chan_end(GET_UADDR(u->DEV_ADDR), status);
	/* More was typed than was asked for. */
	if (w->line_n > 0)
		w->request = TRUE;
	if (w->request)
		sim_activate(u, REQUEST_TIME);
}

static uint8 halt_io(UNIT *u)
{
	if (typewriter_of(u)->command != 0) {
		sim_cancel(u);
		end(u, DONE);
	}
	return 1;
}

static void answer(UNIT *u)
{
	struct typewriter *w = typewriter_of(u);
	uint16 addr = GET_UADDR(u->DEV_ADDR);
	unsigned i;
	if (w->cancel) {
		w->cancel = FALSE;
		put(w, 0x5c);              /* as the typewriter marks it */
		new_row(w);
		show(w);
		end(u, DONE | SNS_UNITEXP);
		return;
	}
	if (w->line_n == 0)
		return;                    /* until something is typed */
	/* It types what is typed on it, even what the mainframe has no room for. */
	for (i = 0; i < w->lines[0].n; i++)
		put(w, w->lines[0].text[i]);
	new_row(w);
	show(w);
	for (i = 0; i < w->lines[0].n; i++)
		if (chan_write_byte(addr, &w->lines[0].text[i]))
			break;
	w->line_n--;
	memmove(&w->lines[0], &w->lines[1], w->line_n * sizeof w->lines[0]);
	end(u, DONE);
}

static t_stat run(UNIT *u)
{
	struct typewriter *w = typewriter_of(u);
	uint16 addr = GET_UADDR(u->DEV_ADDR);
	uint8 c;
	take_input(w);
	switch (w->command) {
	case 0:
		if (w->request) {
			w->request = FALSE;
			set_devattn(addr, SNS_ATTN);
		}
		break;
	case SENSE:
		chan_write_byte(addr, &w->sense);
		w->sense = 0;
		end(u, DONE);
		break;
	case READ:
		answer(u);
		break;
	default:
		while (!chan_read_byte(addr, &c))
			put(w, c);
		if (w->command == WRITE_RETURN)
			new_row(w);
		show(w);
		end(u, DONE);
		break;
	}
	return SCPE_OK;
}

/* Before an IPL. The paper stays. */
static void initialize(UNIT *u, t_bool f)
{
	struct typewriter *w = typewriter_of(u);
	(void) f;
	sim_cancel(u);
	w->command = 0;
	w->sense = 0;
	w->request = w->cancel = FALSE;
	w->line_n = 0;
}

/* ---- The terminal --------------------------------------------------------------------- */

void console_start(int n)
{
	struct typewriter *w = &typewriters[n];
	memset(w, 0, sizeof *w);
	memset(w->paper, 0x40, sizeof w->paper);
	t3270_init(&w->screen, typed, (void *) (intptr_t) n);
	w->screen.lock = T3270_UNLOCKED;
	empty_input(w);
	show(w);
}

struct term3270 *console_terminal(int n)
{
	return n >= 0 && n < CONSOLES ? &typewriters[n].screen : NULL;
}
