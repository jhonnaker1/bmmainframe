/*
 * shutdown.c - shuts MVS down from its console.
 *
 * Types the operator's commands on terminal 1 one after the other, each when
 * the message that says the one before is done is on the screen, as the
 * scripts that TK4- and TK5 have for Hercules do ("hao" in scripts/shutdown).
 * Those systems have a program that ends everything that runs (BSPPILOT). On
 * one without it TSO and VTAM are stopped here.
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#include <string.h>

#include "../host.h"
#include "mainframe.h"
#include "shutdown.h"
#include "terminals.h"

enum { PILOT, TSO, VTAM, JES2, EOD, QUIESCE, STEPS, NONE };

static const struct {
	const char *command;
	const char *done;      /* a message, and the step after it */
	int next;
	const char *missing;   /* what stands for "there is no such thing", or "", ... */
	int instead;           /* ... and the step then */
	const char *again;     /* "not now", or "": it is asked again */
	int seconds;           /* without any of them in this time: */
	int late;              /* this step, or NONE to give up */
	const char *problem;
} steps[STEPS] = {
	/* It has no time for this while it still starts the system. */
	[PILOT]   = {"f bsppilot,shutnow", "HASP099", JES2, "IEE341I BSPPILOT", TSO, "request ignored",
	             600, NONE, "Something still runs"},
	[TSO]     = {"p tso", "IKT006I", VTAM, "IEE341I TSO", VTAM, "", 30, VTAM, ""},
	[VTAM]    = {"z net,quick", "IST102I", JES2, "IEE341I VTAM", JES2, "", 60, JES2, ""},
	/* Not while anything runs. */
	[JES2]    = {"$pjes2", "HASP085", EOD, "", NONE, "NOT DORMANT", 120, NONE, "Something still runs"},
	[EOD]     = {"z eod", "IEE334I", QUIESCE, "", NONE, "", 60, QUIESCE, ""},
	[QUIESCE] = {"quiesce", "", NONE, "", NONE, "", 60, NONE, "It doesn't stop"},
};

#define PAUSE 3.0              /* seconds before a command, as in the scripts */
#define AGAIN 10.0             /* before the same one again */
/* JES2 4.0, of the system MVS is installed with, doesn't say so itself. */
#define OLD_JES2_ENDED "IEF142I JES2 JES2"
#define STARTUP 300.0          /* the longest to wait for the system's start */
#define TRIES 30              /* of the same */
#define ANSWER 1.5             /* until the last time it was typed isn't taken for it */
/* The console's lines above those to type in: on a typewriter, all its paper. */
#define MESSAGES (terminals_local() > 0 ? 19 : 22)

static int step = NONE, typed, tries;
static double due, late, begun;
static int repeated;           /* the command was, on the console */
static const char *problem = "";
/* TK4- and TK5: the program that starts and ends the system goes through a
   list of commands. Asked to end it meanwhile, it ignores that, and at worst the
   console stops for good. */
static int starting;
static unsigned seen_changes;

/* The last line of the console with TEXT, or -1; not of what is typed. */
static int find(const struct term3270 *t, const char *text)
{
	char line[T3270_COLS + 1];
	int row, last = -1;
	for (row = 0; text[0] != '\0' && row < MESSAGES; row++) {
		t3270_line(t, row, line);
		if (strstr(line, text) != NULL)
			last = row;
	}
	return last;
}

/* The answer to the last command has TEXT: it is below the command, which the
   console repeats, or that has gone off its top since. */
static int answered(const struct term3270 *t, const char *text)
{
	return repeated && find(t, text) > find(t, steps[step].command);
}

static void go(int to)
{
	tries = to == step ? tries + 1 : 0;
	due = host_time() + (to == step ? AGAIN : PAUSE);
	step = to;
	typed = 0;
}

static void watch(const struct term3270 *t)
{
	int began, ended;
	if (t->changes == seen_changes)
		return;
	seen_changes = t->changes;
	began = find(t, "BSPPILOT - Running script");
	ended = find(t, "BSPRS99I - End of processing");
	if (began != ended)
		starting = began > ended;
}

void shutdown_new_system(void)
{
	step = NONE;
	starting = 0;
}

int shutdown_start(void)
{
	if (terminal(0) == NULL || mf_state() != MF_RUNNING)
		return -1;
	step = NONE;
	go(PILOT);
	return 0;
}

void shutdown_cancel(void) { step = NONE; }
int shutdown_running(void) { return step != NONE; }
const char *shutdown_problem(void) { return problem; }

static enum shutdown_result fail(void)
{
	problem = steps[step].problem;
	step = NONE;
	return SHUTDOWN_FAILED;
}

static void type_command(struct term3270 *t)
{
	const char *c;
	/* What was half typed goes. */
	t3270_press(t, T3270_ERASE_INPUT);
	for (c = steps[step].command; *c != '\0'; c++)
		t3270_type(t, t3270_from_ascii(*c));
	t3270_send_aid(t, T3270_ENTER);
	typed = 1;
	repeated = 0;
	begun = host_time();
	late = host_time() + steps[step].seconds;
}

enum shutdown_result shutdown_step(void)
{
	struct term3270 *t = terminal(0);
	double now = host_time();
	if (t != NULL)
		watch(t);
	if (step == NONE)
		return SHUTDOWN_NOTHING;
	if (mf_state() != MF_RUNNING) {
		int right = step == QUIESCE && typed && mf_state() == MF_STOPPED;
		if (!right)
			problem = "It stopped too early";
		step = NONE;
		return right ? SHUTDOWN_DONE : SHUTDOWN_FAILED;
	}
	if (t == NULL)
		return fail();
	if (!typed) {
		if (now < due || (step == PILOT && starting && now < due + STARTUP))
			return SHUTDOWN_NOTHING;
		if (step == PILOT && starting) {
			starting = 0;
			due = now;
		}
		t3270_press(t, T3270_RESET);
		if (t->lock == T3270_UNLOCKED)
			type_command(t);
		else if (now > due + 60.0)
			return fail();
		return SHUTDOWN_NOTHING;
	}
	if (now < begun + ANSWER)
		return SHUTDOWN_NOTHING;
	repeated |= find(t, steps[step].command) >= 0;
	if (answered(t, steps[step].done) || (step == JES2 && answered(t, OLD_JES2_ENDED))) {
		go(steps[step].next);
	} else if (answered(t, steps[step].missing)) {
		go(steps[step].instead);
	} else if (answered(t, steps[step].again)) {
		if (tries == TRIES)
			return fail();
		go(step);
	} else if (now >= late) {
		if (steps[step].late == NONE)
			return fail();
		go(steps[step].late);
	}
	return SHUTDOWN_NOTHING;
}
