/*
 * mainframe.c - the emulated System/370: its configuration, devices and
 * operator's panel, on Richard Cornwell's simulator (third_party/sims).
 *
 * The configuration file is in the form Hercules uses, so that a system made
 * for it (MVS 3.8j's) starts as it is. Of its statements these count:
 *
 *   MAINSIZE 8                 memory in MB (up to 16)
 *   IPL 150                    the disk to start from (BMMainframe's own)
 *   0150 3350 dasd/mvsres.3350 a device: address, type and file
 *   0400.8 3270 tso            several alike
 *   0480 3420 tape/x.het noring   a tape drive, with a tape that can't be written to
 *   000C 1442 jobs/x.jcl eof   a card reader, with cards in it
 *   001F 3215                  a typewriter, the operator's console
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ibm360_defs.h"
#include "sim_card.h"

#include "../host.h"
#include "cckd.h"
#include "console.h"
#include "mainframe.h"
#include "newdisk.h"
#include "simh.h"
#include "tape.h"
#include "tcpip.h"

extern uint8 cdr_empty_eof[];   /* ibm360_cdr.c */

extern DEVICE cpu_dev, chan_dev, con_dev, scon_dev, cdr_dev, cdp_dev, lpr_dev,
	mta_dev, mtb_dev, dda_dev, ddb_dev, ddc_dev, ddd_dev, dde_dev, ddf_dev,
	ddg_dev, ddh_dev, ddi_dev, ddj_dev, ddk_dev, ddl_dev, ddm_dev, ddn_dev, ddo_dev, ddp_dev,
	coml_dev, com_dev, scoml_dev, scom_dev;
extern uint8 cdr_empty_eof[];
extern UNIT cpu_unit[], chan_unit[];
extern uint32 *M, PC;
extern uint16 sysmsk;
extern uint8 st_key, cc, pmsk, flags, ec_mode;
extern uint16 loading;

int dasd_save(UNIT *u);
void lpr_set_3211(UNIT *u, int on);
t_stat dasd_set_type(UNIT *u, int32 v, CONST char *type, void *d);
void chan_add_dev(UNIT *u, DEVICE *d);

static struct mf_device devices[MF_DEVICES];
static UNIT *units[MF_DEVICES];
static UNIT *places[MF_DEVICES];       /* a missing disk's drive */
static int device_n;
static char system_config[MF_PATH];
/* What a job's command for Hercules did (mf_command_done()). */
static char tape_folder[MF_PATH], done_text[160];
static int command_done;
static unsigned memory_mb = 8, ipl_from;
static int is_on;
static enum mf_state state;

/* Where the devices keep their address, with their command. */
#define DEV_ADDR u3

#define DECKS 8
static char decks[DECKS][MF_PATH];
static int deck_n;

/* ---- Files ---------------------------------------------------------------------- */

static int is_file(const char *path)
{
	struct stat st;
	return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

/* A configuration's file names are from its own folder, or the one above it
   if that is where the file is, or if the configuration is in conf/ (where
   Hercules's systems keep it). */
static void find_file(char out[MF_PATH], const char *config, const char *name)
{
	const char *slash = strrchr(config, '/');
	int folder = slash != NULL ? (int) (slash - config) : 0, parent = 0, i;
	if (name[0] == '/' || strchr(name, ':') != NULL) {
		snprintf(out, MF_PATH, "%s", name);
		return;
	}
	for (i = 0; i < folder; i++)
		if (config[i] == '/')
			parent = i + 1;
	snprintf(out, MF_PATH, "%.*s%s", slash != NULL ? folder + 1 : 0, config, name);
	if (slash == NULL || is_file(out))
		return;
	if (strncasecmp(config + parent, "conf/", 5) != 0) {
		char above[MF_PATH];
		snprintf(above, sizeof above, "%.*s%s", parent, config, name);
		if (!is_file(above))
			return;
	}
	snprintf(out, MF_PATH, "%.*s%s", parent, config, name);
}

/* Makes the folder that the file PATH goes in, if it isn't there. */
static void make_folder(const char *path)
{
	char folder[MF_PATH];
	char *slash;
	snprintf(folder, sizeof folder, "%s", path);
	slash = strrchr(folder, '/');
	if (slash != NULL && slash != folder) {
		*slash = '\0';
		mkdir(folder, 0777);
	}
}

/* ---- Disks ----------------------------------------------------------------------- */

/* The images the simulator takes: its type name for a device type code, by
   the number of cylinders with the alternate one (an image may have fewer:
   it is the smallest that fits). */
static const struct { const char *type; unsigned code, cylinders; } disk_types[] = {
	{"2305", 0x05, 49}, {"2305-2", 0x05, 97}, {"2311", 0x11, 204}, {"2314", 0x14, 203},
	{"3330", 0x30, 411}, {"3330-2", 0x30, 816}, {"3340", 0x40, 350}, {"3340-2", 0x40, 699},
	{"3350", 0x50, 560}, {"3375", 0x75, 963}, {"3380", 0x80, 886}, {"3380-E", 0x80, 1771},
	{"3380-K", 0x80, 2656}, {"3390", 0x90, 1114}, {"3390-2", 0x90, 2227},
	{"3390-3", 0x90, 3340}, {NULL, 0, 0}
};

static unsigned little(const unsigned char *p)
{
	return p[0] | p[1] << 8 | p[2] << 16 | (unsigned) p[3] << 24;
}

static const char *attach_disk(UNIT *u, const char *path)
{
	unsigned char head[CCKD_HEADERS];
	FILE *f = fopen(path, "rb");
	struct stat st;
	unsigned cylinders, size;
	const char *why;
	int i, kind;
	size_t n;
	if (f == NULL)
		return "file not found";
	n = fread(head, 1, sizeof head, f);
	fclose(f);
	if (n != sizeof head || stat(path, &st) != 0)
		return "can't be read";
	kind = cckd_look(head, &cylinders, &why);
	if (kind < 0)
		return why;
	if (kind == 0 && memcmp(head, "CKD_P370", 8) != 0)
		return "not a disk image";
	size = little(head + 8) * little(head + 12);
	if (size == 0)
		return "not a disk image";
	if (kind == 0)
		cylinders = (unsigned) ((st.st_size - 512) / size);
	for (i = 0; disk_types[i].type != NULL; i++)
		if (disk_types[i].code == head[16] && cylinders > 0 && cylinders <= disk_types[i].cylinders)
			break;
	if (disk_types[i].type == NULL)
		return "not a size that is emulated";
	if (dasd_set_type(u, 0, disk_types[i].type, NULL) != SCPE_OK)
		return "not a type that is emulated";
	simh_file_problem = NULL;
	if (find_dev_from_unit(u)->attach(u, path) == SCPE_OK)
		return NULL;
	return simh_file_problem != NULL ? simh_file_problem : "can't be used";
}

/* ---- The configuration ------------------------------------------------------------ */

static const struct { const char *type; enum mf_kind kind; } device_types[] = {
	{"2305", MF_DISK}, {"2311", MF_DISK}, {"2314", MF_DISK}, {"3330", MF_DISK},
	{"3340", MF_DISK}, {"3350", MF_DISK}, {"3375", MF_DISK}, {"3380", MF_DISK},
	{"3390", MF_DISK}, {"1403", MF_PRINTER}, {"1443", MF_PRINTER}, {"3211", MF_PRINTER},
	{"3410", MF_TAPE}, {"3411", MF_TAPE}, {"3420", MF_TAPE},
	{"1442", MF_READER}, {"2501", MF_READER}, {"3505", MF_READER}, {"3525", MF_PUNCH},
	{"1052", MF_CONSOLE}, {"3215", MF_CONSOLE},
	{"3270", MF_TERMINAL}, {"3277", MF_TERMINAL}, {"3278", MF_TERMINAL}
};

static void add_device(const char *config, unsigned address, const char *type, const char *file, int eof,
                       int ring)
{
	struct mf_device *d = &devices[device_n];
	unsigned i;
	if (device_n == MF_DEVICES)
		return;
	memset(d, 0, sizeof *d);
	d->address = address;
	snprintf(d->type, sizeof d->type, "%.7s", type);
	d->kind = MF_OTHER;
	d->line = -1;
	d->eof = eof;
	d->ring = ring;
	for (i = 0; i < sizeof device_types / sizeof device_types[0]; i++)
		if (strncmp(type, device_types[i].type, 4) == 0)
			d->kind = device_types[i].kind;
	if (d->kind == MF_DISK || d->kind == MF_PRINTER || d->kind == MF_PUNCH
	    || ((d->kind == MF_TAPE || d->kind == MF_READER) && file[0] != '\0' && file[0] != '*'))
		find_file(d->path, config, file);
	device_n++;
}

/* Variables of the configuration: ${NAME}, and ${NAME:=VALUE}, which also
   gives it that value if it has none. */
#define VARIABLES 64
static struct { char name[24], value[96]; } variables[VARIABLES];
static int variable_n;

static const char *variable(const char *name, const char *otherwise)
{
	int i;
	for (i = 0; i < variable_n; i++)
		if (strcmp(variables[i].name, name) == 0)
			return variables[i].value;
	if (otherwise == NULL || variable_n == VARIABLES)
		return otherwise != NULL ? otherwise : "";
	snprintf(variables[variable_n].name, sizeof variables[0].name, "%s", name);
	snprintf(variables[variable_n].value, sizeof variables[0].value, "%s", otherwise);
	return variables[variable_n++].value;
}

static void put_variables(char *out, unsigned size, const char *in)
{
	unsigned n = 0;
	while (*in != '\0' && n + 1 < size) {
		char name[24], value[96];
		const char *end = strchr(in, '}'), *set;
		if (in[0] != '$' || in[1] != '{' || end == NULL) {
			out[n++] = *in++;
			continue;
		}
		in += 2;
		set = memchr(in, '=', (size_t) (end - in));
		snprintf(name, sizeof name, "%.*s", (int) strcspn(in, ":=}"), in);
		if (set != NULL)
			snprintf(value, sizeof value, "%.*s", (int) (end - set - 1), set + 1);
		out[n] = '\0';
		snprintf(out + n, size - n, "%s", variable(name, set != NULL ? value : NULL));
		n += (unsigned) strlen(out + n);
		in = end + 1;
	}
	out[n] = '\0';
}

/* Reads FILE, CONFIG itself or one that it includes. */
/* Whether LINE has the WORD, after its first ones. */
static int has_word(const char *line, const char *word)
{
	size_t n = strlen(word);
	const char *p;
	for (p = line; (p = strstr(p, word)) != NULL; p += n)
		if (p > line && isspace((unsigned char) p[-1]) && (p[n] == '\0' || isspace((unsigned char) p[n])))
			return TRUE;
	return FALSE;
}

static int read_config_file(const char *config, const char *file, int depth)
{
	char line[512], text[512];
	FILE *f = fopen(file, "r");
	if (f == NULL)
		return -1;
	while (fgets(text, sizeof text, f) != NULL) {
		char word[3][MF_PATH];
		char *end;
		unsigned address, count = 1;
		int n;
		text[strcspn(text, "#\r\n")] = '\0';
		put_variables(line, sizeof line, text);
		word[1][0] = word[2][0] = '\0';
		n = sscanf(line, "%255s %255s %255s", word[0], word[1], word[2]);
		if (n < 2)
			continue;
		if (strcasecmp(word[0], "INCLUDE") == 0) {
			char path[MF_PATH];
			find_file(path, config, word[1]);
			if (depth < 5)
				read_config_file(config, path, depth + 1);
			continue;
		}
		if (strcasecmp(word[0], "MAINSIZE") == 0) {
			memory_mb = (unsigned) strtoul(word[1], NULL, 10);
			continue;
		}
		if (strcasecmp(word[0], "IPL") == 0) {
			ipl_from = (unsigned) strtoul(word[1], NULL, 16);
			continue;
		}
		address = (unsigned) strtoul(word[0], &end, 16);
		if (*end == '.')
			count = (unsigned) strtoul(end + 1, &end, 10);
		if (*end != '\0' || !isdigit((unsigned char) word[0][0])
		    || !isdigit((unsigned char) word[1][0]) || address >= MAX_CHAN * 256)
			continue;               /* a statement that means nothing here */
		for (; count > 0; count--, address++)
			add_device(config, address, word[1], word[2], has_word(line, "eof"),
			           !has_word(line, "noring") && word[2][0] != '\0' && word[2][0] != '*');
	}
	fclose(f);
	return 0;
}

static int read_config(const char *config, char *error, unsigned size)
{
	device_n = 0;
	memory_mb = 8;
	ipl_from = 0;
	variable_n = 0;
	/* TK4- and TK5 have a choice of consoles: 3270s, which are the only ones
	   here, or Hercules's own. */
	variable("TK4CONS", "extcons");
	variable("TK5CONS", "extcons");
	if (read_config_file(config, config, 0) != 0) {
		snprintf(error, size, "Can't open %s", config);
		return -1;
	}
	if (memory_mb < 1)
		memory_mb = 1;
	if (memory_mb > 16)
		memory_mb = 16;
	return 0;
}

/* ---- Power --------------------------------------------------------------------------- */

static DEVICE *const disk_devs[] = {
	&dda_dev, &ddb_dev, &ddc_dev, &ddd_dev, &dde_dev, &ddf_dev, &ddg_dev, &ddh_dev,
	&ddi_dev, &ddj_dev, &ddk_dev, &ddl_dev, &ddm_dev, &ddn_dev, &ddo_dev, &ddp_dev
};
#define DISK_CONTROLS 16

static void unit_off(DEVICE *d)
{
	unsigned i;
	for (i = 0; i < d->numunits; i++) {
		if ((d->units[i].flags & UNIT_ATT) && d->detach != NULL)
			d->detach(&d->units[i]);
		d->units[i].flags |= UNIT_DIS;
	}
	d->flags &= ~DEV_DIS;
}

static void all_off(void)
{
	int i;
	static DEVICE *const others[] = {&cdr_dev, &cdp_dev, &lpr_dev, &scoml_dev, &mta_dev, &con_dev};
	static DEVICE *const unused[] = {&scon_dev, &mtb_dev, &coml_dev, &com_dev};
	for (i = 0; i < DISK_CONTROLS; i++)
		unit_off(disk_devs[i]);
	for (i = 0; i < 6; i++)
		unit_off(others[i]);
	for (i = 0; i < 4; i++)
		unused[i]->flags |= DEV_DIS;
	for (i = 4; i < MAX_CHAN; i++)
		chan_unit[i].flags |= UNIT_DIS;
}

static int connect_device(struct mf_device *d, UNIT *u)
{
	UNIT *channel = &chan_unit[d->address >> 8];
	int i;
	for (i = 0; i < d - devices; i++) {
		if (devices[i].address == d->address && units[i] != NULL) {
			d->problem = "its address is taken";
			return FALSE;
		}
	}
	channel->flags &= ~UNIT_DIS;
	u->flags &= ~UNIT_DIS;
	u->DEV_ADDR = UNIT_ADDR(d->address);
	units[d - devices] = u;
	d->online = TRUE;
	return TRUE;
}

int mf_power_on(const char *config, char *error, unsigned size)
{
	unsigned control[DISK_CONTROLS];
	int i, controls = 0, printers = 0, readers = 0, punches = 0, terminals = 0,
	    tapes = 0, consoles = 0;
	mf_power_off();
	if (read_config(config, error, size) != 0)
		return -1;
	snprintf(system_config, sizeof system_config, "%s", config);
	command_done = FALSE;
	all_off();
	memset(units, 0, sizeof units);
	memset(places, 0, sizeof places);
	/* Which units there are, before the channels are told of them. */
	for (i = 0; i < device_n; i++) {
		struct mf_device *d = &devices[i];
		DEVICE *dev = NULL;
		int n = 0;
		switch (d->kind) {
		case MF_DISK:
			/* Eight addresses are a control unit, which does one thing at a
			   time: two channels' disks in one would wait for ever. */
			for (n = 0; n < controls && control[n] != d->address >> 3; n++)
				;
			if (n < DISK_CONTROLS) {
				control[n] = d->address >> 3;
				if (n == controls)
					controls++;
				dev = disk_devs[n];
				n = d->address & 7;
			}
			break;
		case MF_PRINTER: dev = &lpr_dev; n = printers++; break;
		case MF_READER: dev = &cdr_dev; n = readers++; break;
		case MF_PUNCH: dev = &cdp_dev; n = punches++; break;
		case MF_TERMINAL: dev = &scoml_dev; n = terminals++; break;
		case MF_TAPE: dev = &mta_dev; n = tapes++; break;
		case MF_CONSOLE: dev = &con_dev; n = consoles++; break;
		default: d->problem = "not emulated"; continue;
		}
		if (dev == NULL || n >= (int) dev->numunits) {
			d->problem = "too many of its kind";
			continue;
		}
		if (connect_device(d, &dev->units[n]) 
		    && (d->kind == MF_TERMINAL || d->kind == MF_CONSOLE))
			d->line = n;
	}
	free(M);
	M = NULL;
	cpu_unit[0].capac = memory_mb * 1024 * 1024;
	cpu_unit[0].flags |= FEAT_370 | FEAT_UNIV | FEAT_EFP | FEAT_FPROT | FEAT_PROT | FEAT_DAT
	                     | FEAT_STOR | FEAT_TIMER;
	/* The channels first: a CPU reset fills in their devices. */
	if (chan_dev.reset(&chan_dev) != SCPE_OK || cpu_dev.reset(&cpu_dev) != SCPE_OK || M == NULL) {
		snprintf(error, size, "Not enough memory");
		return -1;
	}
	scom_dev.reset(&scom_dev);
	scom_dev.attach(&scom_dev.units[0], "1");
	for (i = 0; i < device_n; i++) {
		struct mf_device *d = &devices[i];
		if (!d->online)
			continue;
		if (d->kind == MF_READER) {
			cdr_empty_eof[units[i] - cdr_dev.units] = (uint8) d->eof;
			/* Without its cards, or with a network address, it is empty. */
			if (!is_file(d->path) || cdr_dev.attach(units[i], d->path) != SCPE_OK)
				d->path[0] = '\0';
		}
		if (d->kind == MF_CONSOLE)
			console_start(d->line);
		if (d->kind == MF_DISK) {
			d->problem = attach_disk(units[i], d->path);
			d->missing = d->problem != NULL && !is_file(d->path);
			if (d->missing)
				places[i] = units[i];
		} else if (d->kind == MF_PRINTER || d->kind == MF_PUNCH) {
			make_folder(d->path);
			if (d->kind == MF_PRINTER)
				lpr_set_3211(units[i], strncmp(d->type, "3211", 4) == 0);
			if (find_dev_from_unit(units[i])->attach(units[i], d->path) != SCPE_OK)
				d->problem = "its file can't be written";
		} else if (d->kind == MF_TAPE && d->path[0] != '\0') {
			/* A drive without its tape is still a drive. */
			const char *why = tape_mount(units[i], d->path, d->ring);
			if (why != NULL) {
				printf("BMMainframe: %03X has no tape: %s: %s\n", d->address, d->path, why);
				d->path[0] = '\0';
				d->ring = FALSE;      /* not for the next one */
			}
		}
		if (d->problem != NULL) {
			d->online = FALSE;
			units[i]->flags |= UNIT_DIS;
			units[i] = NULL;
		}
	}
	is_on = TRUE;
	state = MF_OFF;
	return 0;
}

void mf_power_off(void)
{
	int i;
	if (!is_on)
		return;
	mf_save();
	for (i = 0; i < SIMH_LINES; i++)
		simh_line_hangup(i);
	simh_run_devices(50);           /* the controller notices */
	scom_dev.detach(&scom_dev.units[0]);
	all_off();
	deck_n = 0;
	is_on = FALSE;
	state = MF_OFF;
}

int mf_is_on(void) { return is_on; }
int mf_device_count(void) { return device_n; }
unsigned mf_memory_mb(void) { return memory_mb; }

const struct mf_device *mf_device(int n)
{
	return n >= 0 && n < device_n ? &devices[n] : NULL;
}

/* ---- The panel ------------------------------------------------------------------------ */

unsigned mf_ipl_address(void)
{
	int i;
	if (ipl_from != 0)
		return ipl_from;
	for (i = 0; i < device_n; i++)
		if (devices[i].kind == MF_DISK && devices[i].online)
			return devices[i].address;
	return 0;
}

int mf_ipl(unsigned address)
{
	int i;
	if (!is_on)
		return -1;
	if (address == 0)
		address = mf_ipl_address();
	for (i = 0; i < device_n; i++) {
		if (devices[i].address == address && units[i] != NULL
		    && (devices[i].kind == MF_DISK || devices[i].kind == MF_TAPE
		        || devices[i].kind == MF_READER)) {
			DEVICE *d = find_dev_from_unit(units[i]);
			mf_save();
			if (cpu_dev.reset(&cpu_dev) != SCPE_OK)
				return -1;
			tcpip_reset();
			memset(M, 0, cpu_unit[0].capac);
			if (d->boot((int32) (units[i] - d->units), d) != SCPE_OK)
				return -1;
			state = MF_RUNNING;
			return 0;
		}
	}
	return -1;
}

static void next_deck(void);

enum mf_state mf_run(double until)
{
	if (state != MF_RUNNING)
		return state;
	next_deck();
	switch (simh_run(until)) {
	case SIMH_RUNNING: break;
	case SIMH_HALTED: state = MF_STOPPED; break;
	case SIMH_ERROR: state = MF_FAILED; break;
	}
	return state;
}

enum mf_state mf_state(void) { return state; }

void mf_psw(unsigned psw[2])
{
	psw[0] = (unsigned) sysmsk << 24 | (unsigned) (st_key & 0xf0) << 16
	         | (unsigned) (flags & 0xf) << 16 | (ec_mode ? 1u << 19 : 0);
	psw[1] = PC & 0xffffff;
}

void mf_interrupt(void)
{
	cpu_unit[0].flags |= EXT_IRQ;
}

int mf_save(void)
{
	int i, bad = FALSE;
	for (i = 0; i < device_n; i++) {
		UNIT *u = units[i];
		if (u == NULL || u->fileref == NULL || devices[i].kind == MF_READER)
			continue;
		if (devices[i].kind == MF_DISK && dasd_save(u) < 0)
			bad = TRUE;
		if (simh_save_file(u->fileref) != 0)
			bad = TRUE;
	}
	return bad ? -1 : 0;
}

unsigned mf_disk_activity(void)
{
	/* The disks turn while they have something to do. */
	static unsigned n;
	int i;
	static unsigned tapes;
	if (tape_activity() != tapes) {
		tapes = tape_activity();
		n++;
	}
	for (i = 0; i < device_n; i++)
		if (devices[i].kind == MF_DISK && units[i] != NULL && (units[i]->DEV_ADDR & 0xff) != 0)
			n++;
	return n;
}

/* ---- Blank disks ------------------------------------------------------------------------- */

int mf_disk_fits(int n, const struct disk_model *m)
{
	/* "3350" is any 3350, "3390-3" that one. */
	return n >= 0 && n < device_n && strncmp(devices[n].type, m->name, 4) == 0
	       && (devices[n].type[4] != '-' || strcmp(devices[n].type, m->name) == 0
	           || strcmp(devices[n].type + 4, "-1") == 0);
}

const char *mf_make_disk(int n, const struct disk_model *m, const char *volser,
                         int (*progress)(int percent))
{
	struct mf_device *d;
	UNIT *u;
	char path[MF_PATH];
	const char *why;
	if (n < 0 || n >= device_n || !devices[n].missing || !mf_disk_fits(n, m))
		return "It isn't a disk that is missing.";
	d = &devices[n];
	make_folder(d->path);
	snprintf(path, sizeof path, "%s", d->path);
	why = disk_make(path, m, volser, progress);
	if (why != NULL)
		return why;
	/* The mainframe ran on meanwhile: it can be another system now, which
	   isn't given the disk. */
	if (n >= device_n || !d->missing || strcmp(d->path, path) != 0)
		return NULL;
	u = places[n];
	u->flags &= ~UNIT_DIS;
	why = attach_disk(u, d->path);
	if (why != NULL) {
		u->flags |= UNIT_DIS;
		return why;
	}
	chan_add_dev(u, find_dev_from_unit(u));
	units[n] = u;
	places[n] = NULL;
	d->missing = FALSE;
	d->problem = NULL;
	d->online = TRUE;
	return NULL;
}

/* ---- Tapes ------------------------------------------------------------------------------- */

static UNIT *drive(int n)
{
	return n >= 0 && n < device_n && devices[n].kind == MF_TAPE ? units[n] : NULL;
}

const char *mf_mount(int n, const char *path)
{
	UNIT *u = drive(n);
	const char *why;
	int i;
	if (u == NULL)
		return "there is no such tape drive";
	for (i = 0; i < device_n; i++)
		if (i != n && drive(i) != NULL && tape_mounted(units[i]) && strcasecmp(devices[i].path, path) == 0)
			return "it is on another drive";
	devices[n].path[0] = '\0';
	if (strlen(path) >= MF_PATH)
		return "its name is too long";
	why = tape_mount(u, path, devices[n].ring);
	if (why == NULL)
		strcpy(devices[n].path, path);
	return why;
}

void mf_unmount(int n)
{
	if (drive(n) == NULL)
		return;
	tape_unmount(units[n]);
	devices[n].path[0] = '\0';
}

void mf_set_ring(int n, int ring)
{
	if (drive(n) != NULL)
		devices[n].ring = ring;
}

int mf_tape_writable(int n)
{
	return drive(n) != NULL && tape_mounted(units[n]) && tape_writable(units[n]);
}

int mf_empty_drive(void)
{
	int i;
	for (i = 0; i < device_n; i++)
		if (drive(i) != NULL && !tape_mounted(units[i]))
			return i;
	return -1;
}

int mf_unloaded(char path[MF_PATH])
{
	int i;
	for (i = 0; i < device_n; i++) {
		if (drive(i) != NULL && devices[i].path[0] != '\0' && !tape_mounted(units[i])) {
			strcpy(path, devices[i].path);
			devices[i].path[0] = '\0';
			return i;
		}
	}
	return -1;
}

/* ---- Commands for Hercules --------------------------------------------------------------- */


void mf_set_tape_folder(const char *path)
{
	snprintf(tape_folder, sizeof tape_folder, "%s", path);
}

const char *mf_command_done(void)
{
	if (!command_done)
		return NULL;
	command_done = FALSE;
	return done_text;
}

/* A job's tape: only a name inside the system's folder will do, or in the
   card's folder of tapes. */
static const char *command_mount(int n, char *name, int ring)
{
	char path[MF_PATH], *p;
	const char *dot = strrchr(name, '.'), *why;
	int before = devices[n].ring;
	for (p = name; *p != '\0'; p++)
		if (*p == '\\')
			*p = '/';
	if (name[0] == '/' || strchr(name, ':') != NULL || strstr(name, "..") != NULL)
		return "not in the system's folder";
	if (dot == NULL || (strcasecmp(dot, ".aws") != 0 && strcasecmp(dot, ".het") != 0))
		return "not a tape (.aws or .het)";
	find_file(path, system_config, name);
	if (!is_file(path) && tape_folder[0] != '\0') {
		const char *slash = strrchr(name, '/');
		snprintf(path, sizeof path, "%s/%s", tape_folder, slash != NULL ? slash + 1 : name);
	}
	devices[n].ring = ring;
	why = mf_mount(n, path);
	devices[n].ring = before;
	return why;
}

/* DIAGNOSE 8 (ibm360_cpu.c). */
void sim_command(const char *text, char *answer, unsigned size)
{
	char line[256], *word[8], *p;
	const char *why = NULL;
	int words = 0, n, i, ring = TRUE;
	unsigned address;
	answer[0] = '\0';
	snprintf(line, sizeof line, "%s", text);
	for (p = strtok(line, " "); p != NULL && words < 8; p = strtok(NULL, " "))
		word[words++] = p;
	if (words < 2 || strcasecmp(word[0], "devinit") != 0) {
		printf("Command for Hercules, not done: %s\n", text);
		return;
	}
	address = (unsigned) strtoul(word[1], &p, 16);
	for (n = 0; n < device_n && (*p != '\0' || devices[n].address != address || drive(n) == NULL); n++)
		;
	if (n == device_n) {
		printf("Command for Hercules, not done: %s\n", text);
		snprintf(answer, size, "%.20s is not a tape drive here", word[1]);
		return;
	}
	for (i = 3; i < words; i++)
		if (strcasecmp(word[i], "ro") == 0 || strcasecmp(word[i], "noring") == 0
		    || strncasecmp(word[i], "readonly=1", 10) == 0)
			ring = FALSE;
	if (words == 2) {
		printf("Command for Hercules, not done: %s\n", text);
		snprintf(answer, size, "Which file?");
		return;
	}
	if (strcmp(word[2], "*") == 0) {
		mf_unmount(n);
		snprintf(done_text, sizeof done_text, "A job emptied tape drive %03X", address);
	} else {
		why = command_mount(n, word[2], ring);
		if (why == NULL)
			snprintf(done_text, sizeof done_text, "A job put on tape drive %03X: %.60s", address, word[2]);
		else
			snprintf(done_text, sizeof done_text, "For drive %03X, %.60s: %s", address, word[2], why);
	}
	command_done = TRUE;
	snprintf(answer, size, "%s", done_text);
}

/* ---- Cards ------------------------------------------------------------------------------- */

static UNIT *reader(void)
{
	int i;
	for (i = 0; i < device_n; i++)
		if (devices[i].kind == MF_READER && units[i] != NULL)
			return units[i];
	return NULL;
}

int mf_submit(const char *path)
{
	if (deck_n == DECKS || reader() == NULL || !is_file(path))
		return -1;
	snprintf(decks[deck_n++], MF_PATH, "%s", path);
	return 0;
}

int simh_cards_done(UNIT *u);

int mf_decks_waiting(void)
{
	UNIT *u = reader();
	return deck_n + (u != NULL && (u->flags & UNIT_ATT) && !simh_cards_done(u));
}

/* The next deck goes in when the last one has been read. */
static void next_deck(void)
{
	UNIT *u = reader();
	if (u == NULL || ((u->flags & UNIT_ATT) && !simh_cards_done(u)))
		return;
	if (u->flags & UNIT_ATT)
		cdr_dev.detach(u);
	while (deck_n > 0) {
		char path[MF_PATH];
		snprintf(path, sizeof path, "%s", decks[0]);
		memmove(decks[0], decks[1], sizeof decks[0] * (DECKS - 1));
		deck_n--;
		if (cdr_dev.attach(u, path) == SCPE_OK)
			return;
	}
}
