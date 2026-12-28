/*
 * simh.c - what Richard Cornwell's IBM 360/370 simulator needs from SIMH.
 *
 * third_party/sims/IBM360 is written for SIMH, whose command shell, console,
 * sockets and file library (about 45,000 lines) expect an operating system.
 * This is the part of it the simulator calls, for the Pi: the event queue, the
 * clock, files, the terminals' lines and the card reader and punch. The
 * declarations are SIMH's own headers.
 *
 * Time: devices are timed in instructions, as in SIMH, except the CPU's own
 * clock (300 ticks a second), which follows the Pi's: SIMH estimates how
 * many instructions fit in a tick, which needs no estimating here. A clock
 * that is behind catches up with every tick it missed, so the mainframe's time
 * of day stays right after a slow card or the menu.
 *
 * When the CPU waits, the next device event happens at once. If all that is
 * left is looking for new terminals, the Pi waits for the clock's next tick.
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "sim_defs.h"
#include "sim_card.h"
#include "sim_console.h"
#include "sim_fio.h"
#include "sim_sock.h"
#include "sim_timer.h"
#include "sim_tmxr.h"
/* What its macros put in the place of these. */
#undef isspace
#undef isprint
#undef isdigit
#undef isalpha
#undef isalnum
#undef islower
#undef isupper
#undef isgraph
#undef iscntrl
#undef toupper
#undef tolower
#undef strcasecmp
#undef strncasecmp
#undef fprintf
#undef sim_activate
#undef sim_activate_after
#undef sim_cancel

#include "../host.h"
#include "cckd.h"
#include "diskcache.h"
#include "mainframe.h"
#include "simh.h"

extern DEVICE *sim_devices[];
extern DEVICE cpu_dev;
extern UNIT cpu_unit[];

/* ---- SIMH's variables ------------------------------------------------------------ */

int32 sim_interval;
int32 sim_switches;
uint32 sim_brk_summ, sim_brk_types, sim_brk_dflt;
FILE *sim_deb;
t_bool sim_idle_enab = TRUE;
t_bool (*sim_vm_fprint_stopped)(FILE *st, t_stat reason);

/* ---- The clock ------------------------------------------------------------------- */

/* On the Pi this is the real clock. In the PC simulator time stands still
   while the emulator works, so there it is the instructions run, at
   SIM_MIPS. */
#ifdef BMMAINFRAME_HOST_LIBC
#define SIM_MIPS 20.0
static double sim_now;         /* seconds */
#endif

static double slice_end;
static double idle_seconds;
static uint64_t instructions, skipped;

/* ---- The event queue ------------------------------------------------------------- */

#define QUANTUM 4000           /* instructions between looks at the clock */
#define STOP_SLICE 60          /* simh_run()'s time is up */

/* Instruction counts, which wrap around: only differences are used. The
   count now is target - sim_interval (sim_interval counts down to 0). */
static uint32_t target;
static UNIT *queue;            /* by due time, in UNIT.time */

static double clock_due;       /* the CPU's clock: host seconds */
static int clock_active;

static uint32_t count_now(void)
{
	return target - (uint32_t) sim_interval;
}

static int32_t due_in(const UNIT *u, uint32_t now)
{
	return (int32_t) ((uint32_t) u->time - now);
}

/* When sim_instr() should come back: the next event, or a look at the clock. */
static void set_target(uint32_t now)
{
	int32_t next = QUANTUM;
	if (queue != NULL && due_in(queue, now) < next)
		next = due_in(queue, now);
	if (next < 0)
		next = 0;
	target = now + (uint32_t) next;
	sim_interval = next;
}

#ifdef BMMAINFRAME_HOST_LIBC
/* Moves the simulated Pi's clock on (tools/hostsim). */
void host_sim_ran(double until);
#endif

static double time_now(void)
{
#ifdef BMMAINFRAME_HOST_LIBC
	return sim_now;
#else
	return host_time();
#endif
}

static int is_clock(const UNIT *u)
{
	return u == &cpu_unit[0];
}

static int queued(const UNIT *u)
{
	const UNIT *q;
	for (q = queue; q != NULL; q = q->next)
		if (q == u)
			return TRUE;
	return FALSE;
}

t_bool sim_is_active(UNIT *u)
{
	return is_clock(u) ? clock_active : queued(u);
}

t_stat sim_cancel(UNIT *u)
{
	UNIT **q;
	if (is_clock(u)) {
		clock_active = FALSE;
		return SCPE_OK;
	}
	for (q = &queue; *q != NULL; q = &(*q)->next) {
		if (*q == u) {
			uint32_t now = count_now();
			*q = u->next;
			u->next = NULL;
			set_target(now);
			break;
		}
	}
	return SCPE_OK;
}

t_stat sim_activate(UNIT *u, int32 delay)
{
	uint32_t now = count_now();
	UNIT **q;
	if (is_clock(u)) {          /* its first tick, at power on */
		if (!clock_active) {
			clock_active = TRUE;
			clock_due = time_now();
		}
		return SCPE_OK;
	}
	if ((u->dynflags & UNIT_TMR_UNIT) != 0 || queued(u))
		return SCPE_OK;
	if (delay < 0)
		delay = 0;
	u->time = (int32) (now + (uint32_t) delay);
	for (q = &queue; *q != NULL && due_in(*q, now) <= delay; q = &(*q)->next)
		;
	u->next = *q;
	*q = u;
	set_target(now);
	return SCPE_OK;
}

/* As SIMH has it: one more than the time until the unit's event, or 0. */
int32 sim_activate_time(UNIT *u)
{
	int32_t due;
	if (!queued(u))
		return 0;
	due = due_in(u, count_now());
	return due < 0 ? 1 : due + 1;
}

/* Only the CPU's clock asks for real time: a tick after the last one was
   due, so that none is lost. */
t_stat sim_activate_after(UNIT *u, uint32 us)
{
	if (!is_clock(u))
		return sim_activate(u, (int32) us * 10);
	clock_active = TRUE;
	clock_due += us / 1e6;
	return SCPE_OK;
}

double sim_activate_time_usecs(UNIT *u)
{
	double us;
	if (!is_clock(u))
		return 0.0;
#ifdef BMMAINFRAME_HOST_LIBC
	us = (clock_due - sim_now) * 1e6 - (QUANTUM - sim_interval) / SIM_MIPS;
#else
	us = (clock_due - host_time()) * 1e6;
#endif
	return us < 0.0 ? 0.0 : us > 3333.0 ? 3333.0 : us;
}

/* The mainframe's clock, for each tick due by now. */
static t_stat run_clock(void)
{
	while (clock_active && time_now() >= clock_due) {
		t_stat r;
		clock_active = FALSE;
		r = cpu_unit[0].action(&cpu_unit[0]);
		if (r != SCPE_OK)
			return r;
	}
	return SCPE_OK;
}

static uint32_t counted;       /* the count instructions was last brought up to */

static void count_instructions(uint32_t now)
{
	uint32_t n = now - counted;
	counted = now;
	instructions += n;
#ifdef BMMAINFRAME_HOST_LIBC
	sim_now += n / (SIM_MIPS * 1e6);
#endif
}

t_stat sim_process_event(void)
{
	uint32_t now = count_now();
	t_stat r;
	count_instructions(now);
	while (queue != NULL && due_in(queue, now) <= 0) {
		UNIT *u = queue;
		queue = u->next;
		u->next = NULL;
		target = now;           /* what the device sees as the time */
		sim_interval = 0;
		r = u->action != NULL ? u->action(u) : SCPE_OK;
		if (r != SCPE_OK) {
			set_target(now);
			return r;
		}
	}
	set_target(now);
	r = run_clock();
	if (r != SCPE_OK)
		return r;
	return time_now() >= slice_end ? STOP_SLICE : SCPE_OK;
}

static int waits_for_terminal(const UNIT *u);

/* Is a device doing something, other than looking for terminals or waiting
   for what one sends? The network's tasks, which bring that on the Pi, run
   mostly while the CPU is idle. */
static int devices_busy(void)
{
	const UNIT *q;
	for (q = queue; q != NULL; q = q->next)
		if ((q->flags & UNIT_IDLE) == 0 && !waits_for_terminal(q))
			return TRUE;
	return FALSE;
}

/* The CPU is in a wait state, and no interrupt is pending. */
t_bool sim_idle(uint32 tmr, int sin_cyc)
{
	uint32_t now = count_now();
	(void) tmr;
	(void) sin_cyc;
	count_instructions(now);
	if (!devices_busy()) {
		/* Nothing until the clock ticks. */
		double until = clock_active && clock_due < slice_end ? clock_due : slice_end;
		double wait = until - time_now();
		if (wait > 0.0) {
			idle_seconds += wait;
#ifdef BMMAINFRAME_HOST_LIBC
			sim_now = until;
#else
			host_sleep_us((unsigned) (wait * 1e6) + 1);
#endif
		}
	}
	if (queue != NULL && due_in(queue, now) > 0) {
		uint32_t skip = (uint32_t) due_in(queue, now);
		now += skip;
		skipped += skip;
#ifdef BMMAINFRAME_HOST_LIBC
		sim_now += skip / (SIM_MIPS * 1e6);
		idle_seconds += skip / (SIM_MIPS * 1e6);
#endif
	}
	counted = now;                  /* skipped, not run */
	target = now;
	sim_interval = 0;
	return TRUE;
}

/* ---- Running ----------------------------------------------------------------------- */

t_stat sim_instr(void);

#ifdef BMMAINFRAME_HOST_LIBC
/* BMMAINFRAME_TRACE=DA,CH,SCOML: what these devices do, in trace.txt. */
static void trace(void)
{
	static int done;
	const char *names = getenv("BMMAINFRAME_TRACE");
	int i;
	if (done || names == NULL)
		return;
	done = TRUE;
	sim_deb = fopen("trace.txt", "w");
	if (sim_deb == NULL)
		return;
	setvbuf(sim_deb, NULL, _IOLBF, 1024);     /* complete, however it ends */
	for (i = 0; sim_devices[i] != NULL; i++)
		if (strstr(names, sim_devices[i]->name) != NULL)
			sim_devices[i]->dctrl = strcmp(sim_devices[i]->name, "CPU") == 0 ? 0x0d : 0x0f;
}
#endif

enum simh_stop simh_run(double until)
{
	t_stat r;
#ifdef BMMAINFRAME_HOST_LIBC
	trace();
	if (sim_now < host_time())
		sim_now = host_time();
#endif
	slice_end = until;
	r = sim_instr();
	count_instructions(count_now());
#ifdef BMMAINFRAME_HOST_LIBC
	host_sim_ran(until);
#endif
	if (r == STOP_SLICE)
		return SIMH_RUNNING;
	return r == 1 /* STOP_HALT */ ? SIMH_HALTED : SIMH_ERROR;
}

void simh_run_devices(int events)
{
	slice_end = 1e30;
	while (events-- > 0 && queue != NULL) {
		uint32_t now = count_now();
		if (due_in(queue, now) > 0)
			now += (uint32_t) due_in(queue, now);
		counted = now;
		target = now;
		sim_interval = 0;
		sim_process_event();
	}
}

#ifdef BMMAINFRAME_HOST_LIBC
/* The CPU and what the devices are waiting for, for the PC simulator. */
void simh_dump(void)
{
	extern uint32 PC;
	extern uint8 flags;
	const UNIT *q;
	printf("PC %06X flags %X, ran %llu, skipped %llu\n", PC, flags,
	       (unsigned long long) instructions, (unsigned long long) skipped);
	{
		extern uint16 sysmsk;
		extern uint8 ext_en, irq_en, tod_en, intval_en, clk_irq, tod_irq, interval_irq, dev_status[];
		extern uint32 tod_clock[], clk_cmp[], cpu_timer[], cregs[], *M;
		extern int irq_pend;
		extern uint8 chan_pend[];
		int i;
		printf("  mask %04X irq %d ext %d tod_en %d int_en %d; clk_irq %d tod_irq %d interval %d irq_pend %d cr0 %08X\n",
		       sysmsk, irq_en, ext_en, tod_en, intval_en, clk_irq, tod_irq, interval_irq, irq_pend, cregs[0]);
		printf("  TOD %08X %08X compare %08X %08X timer %08X %08X, 50: %08X\n", tod_clock[0], tod_clock[1],
		       clk_cmp[0], clk_cmp[1], cpu_timer[0], cpu_timer[1], M[0x50 / 4]);
		for (i = 0; i < 12; i++)
			if (chan_pend[i])
				printf("  channel %X pending\n", i);
		for (i = 0; i < 12 * 256; i++)
			if (dev_status[i])
				printf("  device %03X status %02X\n", i, dev_status[i]);
	}
	for (q = queue; q != NULL; q = q->next) {
		DEVICE *d = find_dev_from_unit((UNIT *) q);
		printf("  %s%d in %d, command %02X\n", d != NULL ? d->name : "?",
		       d != NULL ? (int) (q - d->units) : 0, due_in(q, count_now()), q->u3 & 0xff);
	}
}
#endif

uint64_t simh_instructions(void)
{
	return instructions;
}

double simh_idle_seconds(void)
{
	return idle_seconds;
}

/* SIMH's estimates of the clock, not needed here. */
int32 sim_rtcn_init_unit(UNIT *u, int32 time, int32 tmr)
{
	(void) u;
	(void) tmr;
	return time;
}

int32 sim_rtcn_calb(uint32 ticks, int32 tmr)
{
	(void) ticks;
	(void) tmr;
	return 1000;
}

uint32 sim_os_msec(void)
{
	return (uint32) (uint64_t) (host_time() * 1000.0);
}

/* The time of day the mainframe starts with: local time, as its operator would
   set it. The C library's clock is the network's, in UTC, and has the time zone
   from the settings (src/network_time_sync.cpp). */
static time_t local_time(time_t t)
{
	struct tm tm;
	long y, m, days;
	if (localtime_r(&t, &tm) == NULL)
		return t;
	/* The days since 1970, in years that start in March. */
	m = tm.tm_mon + 1;
	y = tm.tm_year + 1900L - (m <= 2);
	m += m <= 2 ? 9 : -3;
	days = y * 365 + y / 4 - y / 100 + y / 400 + (153 * m + 2) / 5 + tm.tm_mday - 1 - 719468;
	return (time_t) days * 86400 + tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec;
}

static time_t set_time;
static double set_at;

void simh_set_time(time_t t)
{
	set_time = t;
	set_at = host_time();
}

time_t sim_get_time(time_t *now)
{
	time_t t = set_time != 0 ? set_time + (time_t) (host_time() - set_at) : time(NULL);
#ifdef BMMAINFRAME_HOST_LIBC
	const char *fixed = getenv("BMMAINFRAME_SIM_DATE");
	if (fixed != NULL)
		t = (time_t) atoll(fixed);
#endif
	t = local_time(t);
	if (now != NULL)
		*now = t;
	return t;
}

t_stat sim_set_idle(UNIT *u, int32 v, CONST char *p, void *d) { (void) u; (void) v; (void) p; (void) d; return SCPE_OK; }
t_stat sim_clr_idle(UNIT *u, int32 v, CONST char *p, void *d) { (void) u; (void) v; (void) p; (void) d; return SCPE_OK; }
t_stat sim_show_idle(FILE *f, UNIT *u, int32 v, CONST void *d) { (void) f; (void) u; (void) v; (void) d; return SCPE_OK; }

/* ---- Devices ----------------------------------------------------------------------- */

DEVICE *find_dev_from_unit(UNIT *u)
{
	int i;
	if (u == NULL)
		return NULL;
	if (u->dptr != NULL)
		return u->dptr;
	for (i = 0; sim_devices[i] != NULL; i++) {
		DEVICE *d = sim_devices[i];
		if (u >= d->units && u < d->units + d->numunits)
			return u->dptr = d;
	}
	return NULL;
}

t_stat reset_all(uint32 start)
{
	uint32 i;
	for (i = 0; sim_devices[i] != NULL; i++) {
		t_stat r;
		if (i < start || sim_devices[i]->reset == NULL)
			continue;
		r = sim_devices[i]->reset(sim_devices[i]);
		if (r != SCPE_OK)
			return r;
	}
	return SCPE_OK;
}

uint32 sim_brk_test(t_addr loc, uint32 type)
{
	(void) loc;
	(void) type;
	return 0;
}

/* ---- Messages ------------------------------------------------------------------------ */

void sim_printf(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
}

t_stat sim_messagef(t_stat stat, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
	return stat;
}

/* SIMH's fprintf(), which also takes its own FILEs. */
int Fprintf(FILE *f, const char *fmt, ...)
{
	va_list ap;
	int n;
	va_start(ap, fmt);
	n = vfprintf(f, fmt, ap);
	va_end(ap);
	return n;
}

void _sim_debug_device(uint32 bits, DEVICE *d, const char *fmt, ...)
{
	va_list ap;
	(void) bits;
	if (sim_deb == NULL)
		return;
	fprintf(sim_deb, "%s: ", d->name);
	va_start(ap, fmt);
	vfprintf(sim_deb, fmt, ap);
	va_end(ap);
}

/* Questions the disk code asks ("Initialize dasd?"): always no. */
t_bool get_yn(const char *question, t_bool def)
{
	(void) def;
	printf("%s no\n", question);
	return 0;
}

/* Help and the examine command, which only the shell uses. */
void fprint_set_help(FILE *f, DEVICE *d) { (void) f; (void) d; }
void fprint_show_help(FILE *f, DEVICE *d) { (void) f; (void) d; }
t_stat fprint_val(FILE *f, t_value v, uint32 r, uint32 w, uint32 fmt)
{ (void) f; (void) v; (void) r; (void) w; (void) fmt; return SCPE_OK; }

/* The operator's typewriter console (3215) isn't connected. */
t_stat sim_poll_kbd(void) { return SCPE_OK; }
t_stat sim_putchar(int32 c) { (void) c; return SCPE_OK; }

/* ---- Text ------------------------------------------------------------------------------ */

int sim_isspace(int c) { return c >= 0 && c < 128 && isspace(c); }
int sim_isdigit(int c) { return c >= 0 && c < 128 && isdigit(c); }
int sim_isprint(int c) { return c >= 0 && c < 128 && isprint(c); }
int sim_toupper(int c) { return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c; }
int sim_strcasecmp(const char *a, const char *b) { return strcasecmp(a, b); }
int sim_strncasecmp(const char *a, const char *b, size_t n) { return strncasecmp(a, b, n); }

static CONST char *glyph(const char *in, char *out, char end, int upper)
{
	while (*in != '\0' && !isspace((unsigned char) *in) && *in != end) {
		*out++ = upper ? (char) toupper((unsigned char) *in) : *in;
		in++;
	}
	*out = '\0';
	if (end != '\0' && *in == end)
		in++;
	while (isspace((unsigned char) *in))
		in++;
	return (CONST char *) in;
}

CONST char *get_glyph(const char *in, char *out, char end) { return glyph(in, out, end, TRUE); }
CONST char *get_glyph_quoted(const char *in, char *out, char end) { return glyph(in, out, end, FALSE); }

t_value get_uint(const char *text, uint32 radix, t_value max, t_stat *status)
{
	char *end;
	unsigned long v = strtoul(text, &end, (int) radix);
	while (isspace((unsigned char) *end))
		end++;
	*status = end == text || *end != '\0' || v > max ? SCPE_ARG : SCPE_OK;
	return (t_value) v;
}

t_value strtotv(CONST char *in, CONST char **end, uint32 radix)
{
	return (t_value) strtoul(in, (char **) end, (int) radix);
}

/* ---- Files ------------------------------------------------------------------------------- */

#include <sys/stat.h>
#ifdef BMMAINFRAME_HOST_LIBC
#include <sys/mman.h>
#endif

/* The disks that are compressed (cckd.c). The simulator sees them as if they
   weren't: all that it does with a disk's file is below. */
static struct packed {
	FILE *f;
	struct cckd *disk;
	long at;                   /* where the next read is */
} packed[SIMH_DISKS];

static struct packed *find_packed(const FILE *f)
{
	int i;
	for (i = 0; i < SIMH_DISKS; i++)
		if (packed[i].disk != NULL && packed[i].f == f)
			return &packed[i];
	return NULL;
}

const char *simh_file_problem;

/* Returns FALSE if F is compressed and can't be used. */
static int open_packed(FILE *f, const char *name, int writable)
{
	uint8_t head[CCKD_HEADERS];
	unsigned cylinders;
	const char *why;
	struct stat st;
	int i, kind = 0;
	if (fread(head, 1, sizeof head, f) == sizeof head)
		kind = cckd_look(head, &cylinders, &why);
	rewind(f);
	if (kind <= 0)
		return kind == 0;
	for (i = 0; i < SIMH_DISKS && packed[i].disk != NULL; i++)
		;
	if (i == SIMH_DISKS || stat(name, &st) != 0)
		return FALSE;
	packed[i].f = f;
	packed[i].at = 0;
	packed[i].disk = cckd_open(f, (uint64_t) st.st_size, writable, &why);
	if (packed[i].disk == NULL)
		simh_file_problem = why;
	return packed[i].disk != NULL;
}

int simh_save_file(FILE *f)
{
	struct packed *p = find_packed(f);
	return (p != NULL && cckd_save(p->disk) != 0) || fflush(f) != 0 ? -1 : 0;
}

static FILE *open_file(const char *name, int append)
{
#ifdef BMMAINFRAME_HOST_LIBC
	/* BMMAINFRAME_DISCARD=FOLDER, for tests: what is written to the disks
	   stays in memory, and the printers' files are in FOLDER. */
	const char *folder = getenv("BMMAINFRAME_DISCARD");
	if (folder != NULL && append) {
		char path[1024];
		const char *slash = strrchr(name, '/');
		snprintf(path, sizeof path, "%s/%s", folder, slash != NULL ? slash + 1 : name);
		return fopen(path, "wb");
	}
	if (folder != NULL) {
		FILE *f = fopen(name, "rb"), *m = NULL;
		struct stat st;
		char kind[8] = "";
		if (f != NULL && fread(kind, 1, sizeof kind, f) == sizeof kind && fstat(fileno(f), &st) == 0
		    && memcmp(kind, "CKD_C370", sizeof kind) == 0) {
			/* A compressed one can get longer. (Without the "b" the library
			   puts a zero after what is written.) */
			size_t size = (size_t) st.st_size, room = size + (256 << 20);
			void *p = calloc(1, room);
			rewind(f);
			if (p != NULL && fread(p, 1, size, f) == size)
				m = fmemopen(p, room, "r+b");
		} else if (f != NULL && fstat(fileno(f), &st) == 0) {
			void *p = mmap(NULL, (size_t) st.st_size, PROT_READ | PROT_WRITE, MAP_PRIVATE,
			               fileno(f), 0);
			if (p != MAP_FAILED)
				m = fmemopen(p, (size_t) st.st_size, "r+b");
		}
		if (f != NULL)
			fclose(f);
		return m;
	}
#endif
	return fopen(name, append ? "ab" : "rb+");
}

/* A file for a disk (read and written in place) or, with SIMH's -A switch, a
   printer, which carries on at its end. */
/* What is printed and punched comes a line at a time. From the C library's
   buffer (1 KB) it went to the card a sector at a time, 10,000 of them when
   TK5 starts: 30 seconds. mf_save() empties the buffer every second. */
#define OUTPUT_BUFFER 65536

static void buffer_output(FILE *f)
{
	if (f != NULL)
		setvbuf(f, NULL, _IOFBF, OUTPUT_BUFFER);
}

t_stat attach_unit(UNIT *u, CONST char *name)
{
	int append = (sim_switches & SWMASK('A')) != 0;
	sim_switches = 0;
	if (u->flags & UNIT_ATT)
		return SCPE_ALATT;
	u->flags &= ~UNIT_RO;
	u->fileref = open_file(name, append);
	if (u->fileref == NULL && !append && (u->flags & UNIT_ROABLE)) {
		u->fileref = fopen(name, "rb");
		if (u->fileref != NULL)
			u->flags |= UNIT_RO;
	}
	if (u->fileref == NULL)
		return SCPE_OPENERR;
	if (append) {
		buffer_output(u->fileref);
	} else if (!open_packed(u->fileref, name, (u->flags & UNIT_RO) == 0)) {
		fclose(u->fileref);
		u->fileref = NULL;
		return SCPE_OPENERR;
	}
	u->filename = strdup(name);
	u->flags |= UNIT_ATT;
	u->pos = 0;
	return SCPE_OK;
}

/* A seek that is still to be made (sim_fseek()). */
static FILE *seek_file;
static long seek_to;

static int seek_now(FILE *f)
{
	if (f == NULL || f != seek_file)
		return TRUE;
	seek_file = NULL;
	return fseek(f, seek_to, SEEK_SET) == 0;
}

static int forget_file(FILE *f)
{
	struct packed *p = find_packed(f);
	int bad = 0;
	if (f == seek_file)
		seek_file = NULL;
	diskcache_forget(f);
	if (p != NULL) {
		bad = cckd_save(p->disk);
		cckd_close(p->disk);
		p->disk = NULL;
	}
	return bad;
}

t_stat detach_unit(UNIT *u)
{
	int bad;
	if ((u->flags & UNIT_ATT) == 0)
		return SCPE_OK;
	bad = u->fileref != NULL && forget_file(u->fileref) != 0;
	if (u->fileref != NULL && fclose(u->fileref) != 0)
		bad = TRUE;
	free(u->filename);
	u->filename = NULL;
	u->fileref = NULL;
	u->flags &= ~(UNIT_ATT | UNIT_RO);
	return bad ? SCPE_IOERR : SCPE_OK;
}

/* A seek waits for what comes after it: for a track that is in memory
   (diskcache.c) the file isn't needed. One that waits is forgotten when
   another file's comes: the disks seek before each read and write. */
int sim_fseek(FILE *f, t_addr offset, int whence)
{
	if (whence != SEEK_SET)
		return seek_now(f) ? fseek(f, (long) offset, whence) : -1;
	seek_file = f;
	seek_to = (long) offset;
	return 0;
}

/* From the card, at AT if it is known. */
static size_t read_disk(FILE *f, int known, long at, void *p, size_t size)
{
	struct packed *k = find_packed(f);
	size_t done;
	if (k == NULL)
		return (known && fseek(f, at, SEEK_SET) != 0) ? 0 : fread(p, 1, size, f);
	if (!known)
		at = k->at;
	done = cckd_read(k->disk, (uint64_t) at, p, size);
	k->at = at + (long) done;
	return done;
}

size_t sim_fread(void *p, size_t size, size_t n, FILE *f)
{
	int known = f == seek_file;
	long at = seek_to;
	size_t done;
	if (known && diskcache_read(f, at, p, size * n)) {
#ifdef BMMAINFRAME_HOST_LIBC
		/* Every test checks it. */
		void *real = malloc(size * n);
		/* A compressed disk doesn't keep what is after a track's end. */
		size_t kept = find_packed(f) != NULL ? cckd_track_length(find_packed(f)->disk, p) : size * n;
		if (read_disk(f, TRUE, at, real, size * n) != size * n
		    || memcmp(real, p, kept) != 0) {
			printf("The disk cache is wrong at %ld\n", at);
			abort();
		}
		free(real);
#endif
		seek_to = at + (long) (size * n);
		return n;
	}
	if (known)
		seek_file = NULL;
	done = read_disk(f, known, at, p, size * n) / size;
	if (known && done == n)
		diskcache_add(f, at, p, size * n);
	return done;
}

size_t sim_fwrite(CONST void *p, size_t size, size_t n, FILE *f)
{
	int known = f == seek_file;
	long at = seek_to;
	size_t done;
	if (find_packed(f) != NULL) {
		if (known)
			seek_file = NULL;
		done = known ? cckd_write(find_packed(f)->disk, (uint64_t) at, p, size * n) / size : 0;
	} else {
		if (!seek_now(f))
			return 0;
		done = fwrite(p, size, n, f);
	}
	if (known && done == n)
		diskcache_write(f, at, p, size * n);
	else
		diskcache_forget(f);
	return done;
}

uint32 sim_fsize(FILE *f)
{
	long at, size;
	if (find_packed(f) != NULL)
		return (uint32) cckd_size(find_packed(f)->disk);
	at = ftell(f);
	fseek(f, 0, SEEK_END);
	size = ftell(f);
	fseek(f, at, SEEK_SET);
	return (uint32) size;
}

/* ---- Cards ------------------------------------------------------------------------------- */

/* The reader takes text files, a line to a card, and card images in EBCDIC
   (80 bytes to a card, no line ends); the punch makes text files. */

extern const uint8 ascii_to_ebcdic[128];
extern const uint8 ebcdic_to_ascii[256];

/* A card's column, the punches in rows 12, 11, 0-9 from bit 11 down, for
   each EBCDIC code (System/370 Reference Summary, GX20-1850: the zone
   punches by the code's quarter, the rest from its low digit). */
static uint16 holes[256];

static uint16 punches(int c)
{
	enum { R12 = 0x800, R11 = 0x400, R0 = 0x200, R1 = 0x100, R8 = 0x002, R9 = 0x001 };
	static const uint16 zone_low[4] = {R12, R11, R0, 0};
	int zone = c >> 4, digit = c & 15;
	uint16 h;
	/* Codes that don't follow the pattern. */
	switch (c) {
	case 0x00: return R12 | R0 | R9 | R8 | R1;
	case 0x10: return R12 | R11 | R9 | R8 | R1;
	case 0x20: return R11 | R0 | R9 | R8 | R1;
	case 0x30: return R12 | R11 | R0 | R9 | R8 | R1;
	case 0x40: return 0;
	case 0x50: return R12;
	case 0x60: return R11;
	case 0x70: return R12 | R11 | R0;
	case 0x61: return R0 | R1;
	case 0x6a: return R12 | R11;
	case 0xc0: return R12 | R0;
	case 0xd0: return R11 | R0;
	case 0xe0: return R0 | R8 | (R1 >> 1);
	case 0xe1: return R11 | R0 | R9 | R1;
	case 0xf0: return R0;
	case 0x80: return R12 | R0 | R8 | R1;
	case 0x90: return R12 | R11 | R8 | R1;
	case 0xa0: return R11 | R0 | R8 | R1;
	case 0xb0: return R12 | R11 | R0 | R8 | R1;
	}
	/* The low digit: 1-9 are themselves, A-F are 8 and 2-7. */
	h = digit == 0 ? 0 : digit <= 9 ? (uint16) (R1 >> (digit - 1))
	                                : (uint16) (R8 | (R1 >> (digit - 9)));
	if (digit == 9 && zone >= 4 && zone <= 7)
		h = R8 | R1;
	if (digit == 0)
		h = R8 | R1;
	if (zone < 4)
		return h == (R1 >> 8) ? (uint16) (zone_low[zone] | R9 | R8 | R1)
		                      : (uint16) (zone_low[zone] | R9 | h);
	if (zone < 8) {
		if (digit >= 10 || digit == 9)
			return zone_low[zone - 4] | h;
		/* 41-48 and so on: two zones and 9. */
		{
			static const uint16 z[4] = {R12 | R0, R12 | R11, R11 | R0, R12 | R11 | R0};
			return z[zone - 4] | R9 | h;
		}
	}
	if (zone < 12) {
		static const uint16 z[4] = {R12 | R0, R12 | R11, R11 | R0, R12 | R11 | R0};
		return z[zone - 8] | h;
	}
	if (digit >= 10) {
		static const uint16 z[4] = {R12 | R0, R12 | R11, R11 | R0, R12 | R11 | R0};
		return z[zone - 12] | R9 | h;
	}
	return zone_low[zone - 12] | h;
}

static void make_holes(void)
{
	int c;
	if (holes[0] != 0)
		return;
	for (c = 0; c < 256; c++)
		holes[c] = punches(c);
}

uint16 sim_ebcdic_to_hol(uint8 c)
{
	make_holes();
	return holes[c];
}

uint16 sim_hol_to_ebcdic(uint16 h)
{
	/* By the holes: a card's column has 12. */
	static uint16 code[4096];
	static int made;
	if (!made) {
		int c;
		make_holes();
		for (c = 0; c < 4096; c++)
			code[c] = 0x100;         /* not a character */
		for (c = 255; c >= 0; c--)
			code[holes[c] & 0xfff] = (uint16) c;
		made = TRUE;
	}
	return code[h & 0xfff];
}

/* What is in a reader or punch, in UNIT.filebuf. */
struct cards {
	int binary;             /* EBCDIC card images */
	int ended;              /* the end of file card was read */
	struct card_chunk *memory, *at;   /* from the network, not a file */
	unsigned pos;
	unsigned read;          /* cards */
};

static struct card_chunk *next_cards;
static int next_format;

void simh_next_cards(struct card_chunk *first, int format)
{
	next_cards = first;
	next_format = format;
}

static int next_byte(UNIT *u, struct cards *c)
{
	if (c->memory == NULL)
		return fgetc(u->fileref);
	while (c->at != NULL && c->pos == c->at->n) {
		c->at = c->at->next;
		c->pos = 0;
	}
	return c->at != NULL ? c->at->data[c->pos++] : EOF;
}

static int looks_binary(FILE *f)
{
	unsigned char head[80];
	size_t n = fread(head, 1, sizeof head, f), i;
	long size;
	fseek(f, 0, SEEK_END);
	size = ftell(f);
	rewind(f);
	/* Whole cards, with something a text doesn't have. A program's cards can
	   have what looks like a line end. */
	for (i = 0; i < n; i++)
		if (head[i] >= 0x80 || (head[i] < ' ' && strchr("\t\n\r\f\032", head[i]) == NULL)
		    || head[i] == '\0')
			return size % 80 == 0;
	return n == 80 && size % 80 == 0 && head[0] == 0x61 && head[1] == 0x61;
}

t_stat sim_card_attach(UNIT *u, CONST char *name)
{
	struct cards *c;
	int reader = find_dev_from_unit(u) != NULL && find_dev_from_unit(u)->name[2] == 'R';
	struct card_chunk *memory = reader ? next_cards : NULL;
	int format = reader ? next_format : CARDS_FOUND_OUT;
	sim_switches = 0;
	if (reader) {
		next_cards = NULL;
		next_format = CARDS_FOUND_OUT;
	}
	if (u->flags & UNIT_ATT) {
		mf_free_cards(memory);
		return SCPE_ALATT;
	}
	if (memory == NULL) {
		u->fileref = reader ? fopen(name, "rb") : open_file(name, TRUE);
		if (u->fileref == NULL)
			return SCPE_OPENERR;
	}
	if (!reader)
		buffer_output(u->fileref);
	c = calloc(1, sizeof *c);
	if (c == NULL) {
		mf_free_cards(memory);
		if (u->fileref != NULL)
			fclose(u->fileref);
		u->fileref = NULL;
		return SCPE_MEM;
	}
	c->memory = c->at = memory;
	if (reader)
		c->binary = format != CARDS_FOUND_OUT || memory != NULL ? format == CARDS_EBCDIC
		                                                       : looks_binary(u->fileref);
	u->filebuf = c;
	u->filename = strdup(name);
	u->flags |= UNIT_ATT;
	return SCPE_OK;
}

/* The deck is as it was put in: the CPU has read none of it (its first card is
   taken from the hopper by itself). */
int simh_cards_untouched(UNIT *u)
{
	const struct cards *c = u->filebuf;
	return c != NULL && c->read <= 1 && !sim_is_active(u);
}

/* The deck has been read, and the CPU knows. */
int simh_cards_done(UNIT *u)
{
	const struct cards *c = u->filebuf;
	return c != NULL && c->ended && !sim_is_active(u);
}

t_stat sim_card_detach(UNIT *u)
{
	struct cards *c = u->filebuf;
	if (c != NULL)
		mf_free_cards(c->memory);
	free(c);
	u->filebuf = NULL;
	return detach_unit(u);
}

int simh_change_output(UNIT *u, const char *name)
{
	FILE *f = open_file(name, TRUE);
	if (f == NULL)
		return -1;
	buffer_output(f);
	if (u->fileref != NULL) {
		forget_file(u->fileref);
		fclose(u->fileref);
	}
	free(u->filename);
	u->filename = strdup(name);
	u->fileref = f;
	return 0;
}

t_cdstat sim_read_card(UNIT *u, uint16 image[80])
{
	struct cards *c = u->filebuf;
	int col = 0, ch;
	if ((u->flags & UNIT_ATT) == 0 || c == NULL || c->ended)
		return CDSE_EMPTY;
	c->read++;
	memset(image, 0, 80 * sizeof image[0]);
	ch = next_byte(u, c);
	if (ch == EOF) {
		c->ended = TRUE;         /* once, then the hopper is empty */
		return CDSE_EOF;
	}
	if (c->binary) {
		while (ch != EOF) {
			image[col++] = sim_ebcdic_to_hol((uint8) ch);
			if (col == 80)
				break;
			ch = next_byte(u, c);
		}
		return CDSE_OK;
	}
	while (ch != EOF && ch != '\n') {
		if (ch == '\t') {
			do
				col++;
			while (col % 8 != 0);
		} else if (ch != '\r' && ch != 0x1a) {
			if (col < 80)
				image[col] = sim_ebcdic_to_hol(ascii_to_ebcdic[ch < 128 ? ch : '?']);
			col++;
		}
		ch = next_byte(u, c);
	}
	return CDSE_OK;
}

t_cdstat sim_punch_card(UNIT *u, uint16 image[80])
{
	char text[82];
	int i, n = 0;
	if ((u->flags & UNIT_ATT) == 0)
		return CDSE_EMPTY;
	for (i = 0; i < 80; i++) {
		uint16 c = sim_hol_to_ebcdic(image[i]);
		int a = c < 256 ? ebcdic_to_ascii[c] : '?';
		text[i] = (char) (a >= ' ' && a < 127 ? a : c == 0 ? ' ' : '?');
		if (text[i] != ' ')
			n = i + 1;
	}
	text[n] = '\n';
	fwrite(text, 1, (size_t) n + 1, u->fileref);
	memset(image, 0, 80 * sizeof image[0]);
	return CDSE_OK;
}

t_stat sim_card_set_fmt(UNIT *u, int32 v, CONST char *p, void *d) { (void) u; (void) v; (void) p; (void) d; return SCPE_OK; }
t_stat sim_card_show_fmt(FILE *f, UNIT *u, int32 v, CONST void *d) { (void) f; (void) u; (void) v; (void) d; return SCPE_OK; }
t_stat sim_card_attach_help(FILE *f, DEVICE *d, UNIT *u, int32 fl, const char *p) { (void) f; (void) d; (void) u; (void) fl; (void) p; return SCPE_OK; }

/* ---- Terminal lines ------------------------------------------------------------------------ */

/* SIMH's multiplexer, for the 3270 controller only (ibm360_scom.c): in place
   of its telnet sockets a line has a terminal of BMMainframe's or one that
   lines.c passes on from the network. */

extern TMXR scom_desc;
extern TMLN scom_ldsc[];
extern UNIT scoml_unit[];

#define LINE_BUFFER 8192       /* a screen read back, and room to spare */

static struct line {
	uint8_t in[LINE_BUFFER];
	unsigned head, tail;       /* written, read */
	int wanted;                /* a terminal is there */
} lines[SIMH_LINES];

static void (*line_output)(int line, uint8_t byte);

void simh_set_line_output(void (*output)(int line, uint8_t byte))
{
	line_output = output;
}

void simh_line_connect(int line)
{
	if (line < 0 || line >= SIMH_LINES)
		return;
	lines[line].head = lines[line].tail = 0;
	lines[line].wanted = TRUE;
}

void simh_line_hangup(int line)
{
	if (line >= 0 && line < SIMH_LINES)
		lines[line].wanted = FALSE;
}

int simh_line_connected(int line)
{
	return line >= 0 && line < SIMH_LINES && scom_ldsc[line].conn != 0;
}

static unsigned waiting(const struct line *l)
{
	return l->head - l->tail;
}

/* Is this a terminal (scoml_srv()) that looks for input, being set up or read,
   while there is none? */
static int waits_for_terminal(const UNIT *u)
{
	const uint32 wants = 0x00100 | 0x00800 | 0x01000;     /* its RECV, DATA and INIT1 */
	int i = u >= scoml_unit && u < scoml_unit + SIMH_LINES ? (int) (u - scoml_unit) : -1;
	return i >= 0 && scom_ldsc[i].conn != 0 && ((uint32) u->u4 & wants) != 0
	       && (u->u3 & 0xff) != 0x04 /* sense needs none */ && waiting(&lines[i]) == 0;
}

unsigned simh_line_input(int line, const uint8_t *data, unsigned n)
{
	struct line *l;
	unsigned done = 0;
	if (line < 0 || line >= SIMH_LINES)
		return 0;
	l = &lines[line];
	while (done < n && waiting(l) < LINE_BUFFER)
		l->in[l->head++ % LINE_BUFFER] = data[done++];
	return done;
}

static int line_of(const TMLN *lp)
{
	return lp >= scom_ldsc && lp < scom_ldsc + SIMH_LINES ? (int) (lp - scom_ldsc) : -1;
}

int32 tmxr_poll_conn(TMXR *mp)
{
	int i;
	if (mp != &scom_desc)
		return -1;
	for (i = 0; i < SIMH_LINES; i++) {
		if (lines[i].wanted && scom_ldsc[i].conn == 0) {
			scom_ldsc[i].conn = 1;
			return i;
		}
	}
	return -1;
}

void tmxr_poll_rx(TMXR *mp)
{
	int i;
	if (mp != &scom_desc)
		return;
	for (i = 0; i < SIMH_LINES; i++)
		if (!lines[i].wanted)
			scom_ldsc[i].conn = 0;
}

void tmxr_poll_tx(TMXR *mp) { (void) mp; }

int32 tmxr_getc_ln(TMLN *lp)
{
	int i = line_of(lp);
	if (i < 0 || lp->rcve == 0 || waiting(&lines[i]) == 0)
		return 0;
	return TMXR_VALID | lines[i].in[lines[i].tail++ % LINE_BUFFER];
}

int32 tmxr_rqln(CONST TMLN *lp)
{
	int i = line_of(lp);
	return i < 0 ? 0 : (int32) waiting(&lines[i]);
}

t_stat tmxr_putc_ln(TMLN *lp, int32 c)
{
	int i = line_of(lp);
	if (i < 0 || lp->conn == 0)
		return SCPE_LOST;
	if (line_output != NULL)
		line_output(i, (uint8_t) c);
	return SCPE_OK;
}

int32 tmxr_send_buffered_data(TMLN *lp) { (void) lp; return 0; }

t_stat tmxr_attach_ex(TMXR *mp, UNIT *u, CONST char *name, t_bool async)
{
	(void) name;
	(void) async;
	mp->uptr = u;
	u->flags |= UNIT_ATT;
	return SCPE_OK;
}

t_stat tmxr_detach(TMXR *mp, UNIT *u)
{
	(void) mp;
	u->flags &= ~UNIT_ATT;
	return SCPE_OK;
}

t_stat tmxr_reset_ln(TMLN *lp) { lp->conn = 0; return SCPE_OK; }
t_stat tmxr_set_notelnet(TMXR *mp) { (void) mp; return SCPE_OK; }
t_stat tmxr_set_get_modem_bits(TMLN *lp, int32 s, int32 c, int32 *b)
{ (void) lp; (void) s; (void) c; if (b != NULL) *b = 0; return SCPE_OK; }
t_stat tmxr_activate(UNIT *u, int32 n) { return sim_activate(u, n); }
t_stat tmxr_clock_coschedule(UNIT *u, int32 n) { return sim_activate(u, n); }
