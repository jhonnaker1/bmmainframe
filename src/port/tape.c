/*
 * tape.c - IBM 3420 tape drives, for the simulator's channels.
 *
 * In place of the simulator's own (third_party/sims/IBM360/ibm360_mt.c), which
 * a system that waits for a tape to be mounted can't use: a drive without a
 * tape can't be asked why, writing on a protected tape looks like it worked,
 * and a drive that had to wait for another isn't told when it can go on. Here
 * each drive works by itself, as in Hercules, whose answers these are. The
 * tapes are files (tapefile.c).
 *
 * A block goes over the channel at once. Commands that only move the tape
 * are done at once too, except looking for a tape mark, which goes a
 * block at a time: that can be a long way.
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#include <stdlib.h>
#include <string.h>

#include "ibm360_defs.h"

#include "tape.h"
#include "tapefile.h"

/* The unit's address, as the channels have it. */
#define DEV_ADDR u3

/* Commands. */
#define WRITE     0x01
#define READ      0x02
#define NOP       0x03
#define SENSE     0x04
#define REWIND    0x07
#define READ_BACK 0x0c
#define UNLOAD    0x0f
#define ERASE_GAP 0x17
#define WRITE_MARK 0x1f
#define BACK_BLOCK 0x27
#define BACK_FILE 0x2f
#define NEXT_BLOCK 0x37
#define NEXT_FILE 0x3f
#define ERASE     0x97          /* to the end of the tape */

/* Sense byte 1. */
#define READY     0x40
#define NOT_READY 0x20
#define AT_START  0x08
#define WRITING   0x04
#define PROTECTED 0x02

#define DONE (SNS_CHNEND | SNS_DEVEND)

#define START_TIME 1000         /* instructions, until a block is there */
#define BLOCK_TIME 200          /* while it looks for a tape mark */

static struct drive {
	struct tape tape;
	int mounted, write;
	int read_only;             /* the file */
	uint8 command;             /* the one it is doing, or 0 */
	int chained;               /* more commands wait for its end */
	uint8 sense[24];
} drives[TAPE_DRIVES];

static uint8 block[TAPE_BLOCK];
static unsigned activity;

static t_stat run(UNIT *u);
static uint8 start_command(UNIT *u, uint8 command);
static uint8 start_io(UNIT *u);
static void initialize(UNIT *u, t_bool f);
static t_stat boot(int32 unit, DEVICE *d);
static t_stat detach(UNIT *u);

#define DRIVE {UDATA(run, UNIT_ATTABLE | UNIT_DISABLE | UNIT_DIS, 0)}
static UNIT tape_units[TAPE_DRIVES] = {
	DRIVE, DRIVE, DRIVE, DRIVE, DRIVE, DRIVE, DRIVE, DRIVE,
	DRIVE, DRIVE, DRIVE, DRIVE, DRIVE, DRIVE, DRIVE, DRIVE
};

static struct dib tape_dib = {0xff, 1, start_io, start_command, NULL, tape_units, initialize};

/* The names the simulator's list of devices has for its two controllers. */
DEVICE mta_dev = {
	"MTA", tape_units, NULL, NULL, TAPE_DRIVES, 8, 15, 1, 8, 8,
	NULL, NULL, NULL, boot, NULL, detach, &tape_dib,
	DEV_UADDR | DEV_DISABLE | DEV_DEBUG | DEV_TAPE, 0, dev_debug
};
DEVICE mtb_dev = {
	"MTB", tape_units, NULL, NULL, 0, 8, 15, 1, 8, 8,
	NULL, NULL, NULL, NULL, NULL, NULL, NULL, DEV_DISABLE | DEV_DIS
};

static struct drive *drive_of(const UNIT *u)
{
	return &drives[u - tape_units];
}

/* ---- Sense -------------------------------------------------------------------------- */

/* Why the last command failed, for the next one, which asks. */
static void set_sense(struct drive *d, uint8 why, uint8 more)
{
	memset(d->sense, 0, sizeof d->sense);
	d->sense[0] = why;
	d->sense[1] = more;
}

/* A failed command's status. */
static uint8 fail(struct drive *d, uint8 why, uint8 more)
{
	set_sense(d, why, more);
	return DONE | SNS_UNITCHK;
}

static void send_sense(struct drive *d, uint16 addr)
{
	unsigned i;
	sim_debug(DEBUG_DETAIL, &mta_dev, "%03X sense %02X\n", addr, d->sense[0]);
	if (d->mounted) {
		d->sense[1] |= READY;
		if (tape_at_start(&d->tape))
			d->sense[1] |= AT_START;
		if (!d->write)
			d->sense[1] |= PROTECTED;
	} else {
		d->sense[1] |= NOT_READY;
	}
	d->sense[3] |= 0x04;            /* 1600 bits to the inch */
	d->sense[6] = 0x23;             /* a model 5, for 1600 and 6250 */
	d->sense[13] = 0x80;
	for (i = 0; i < sizeof d->sense; i++)
		if (chan_write_byte(addr, &d->sense[i]))
			break;
	set_sense(d, 0, 0);
}

/* The status for what the tape did. */
static uint8 status_of(struct drive *d, enum tape_result r)
{
	switch (r) {
	case TAPE_OK: return DONE;
	case TAPE_MARK:
	/* Beyond the last block: as if there were a tape mark. A real tape runs off
	   its reel there. */
	case TAPE_END: return DONE | SNS_UNITEXP;
	case TAPE_START: return fail(d, 0, 0);
	case TAPE_BAD: return fail(d, SNS_DATCHK, 0);
	default:
		sim_printf("BMMainframe: a tape can't be written to: is the card full?\n");
		return fail(d, SNS_EQUCHK, WRITING);
	}
}

/* ---- Commands ----------------------------------------------------------------------- */

static uint8 start_io(UNIT *u)
{
	return drive_of(u)->command != 0 ? SNS_BSY : 0;
}

static uint8 start_command(UNIT *u, uint8 command)
{
	struct drive *d = drive_of(u);
	uint16 addr = GET_UADDR(u->DEV_ADDR);
	unsigned n;
	if (d->command != 0)
		return SNS_BSY;
	sim_debug(DEBUG_CMD, &mta_dev, "%03X command %02X at %ld\n", addr, command, d->tape.at);
	if (command == 0)                       /* "test I/O" asks if it's busy */
		return DONE;
	activity++;
	if (command == SENSE) {
		d->command = command;
		sim_activate(u, 100);
		return 0;
	}
	/* Also for NOP, with which MVS asks if there is a tape. */
	if (!d->mounted)
		return fail(d, SNS_INTVENT, 0);
	if (command == NOP)
		return DONE;
	set_sense(d, 0, 0);
	switch (command) {
	case WRITE:
	case WRITE_MARK:
	case ERASE_GAP:
	case ERASE:
		if (!d->write)
			return fail(d, SNS_CMDREJ, 0);
		break;
	}
	switch (command) {
	case READ_BACK:
		if (tape_at_start(&d->tape))
			return status_of(d, TAPE_START);
		/* Fall through */
	case READ:
	case WRITE:
		d->command = command;
		sim_activate(u, START_TIME);
		return 0;
	case BACK_FILE:
		if (tape_at_start(&d->tape))
			return status_of(d, TAPE_START);
		/* Fall through */
	case NEXT_FILE:
		d->command = command;
		d->chained = chan_chained(addr);
		sim_activate(u, START_TIME);
		return SNS_CHNEND;
	case REWIND:
		tape_rewind(&d->tape);
		return DONE;
	case UNLOAD:
		detach(u);
		return DONE;
	case WRITE_MARK: return status_of(d, tape_write(&d->tape, NULL, 0));
	case BACK_BLOCK: return status_of(d, tape_read_back(&d->tape, NULL, &n));
	case NEXT_BLOCK: return status_of(d, tape_read(&d->tape, NULL, &n));
	case ERASE_GAP:
	case ERASE: return DONE;            /* a file has no gaps */
	}
	/* How the tape is written: a file has no density either. */
	if ((command & 0x07) == 0x03)
		return DONE;
	return fail(d, SNS_CMDREJ, 0);
}

/* The end of a command that only moved the tape: the channel is free since it
   started, unless there are more commands. */
static void moved(UNIT *u, uint8 status)
{
	struct drive *d = drive_of(u);
	uint16 addr = GET_UADDR(u->DEV_ADDR);
	d->command = 0;
	if (d->chained)
		chan_end(addr, status);
	else
		set_devattn(addr, status & ~SNS_CHNEND);
}

static t_stat run(UNIT *u)
{
	struct drive *d = drive_of(u);
	uint16 addr = GET_UADDR(u->DEV_ADDR);
	uint8 command = d->command;
	enum tape_result r;
	unsigned n = 0;
	if (!d->mounted && command != SENSE) {      /* taken off while it ran */
		uint8 status = fail(d, SNS_INTVENT, 0);
		if (command == NEXT_FILE || command == BACK_FILE) {
			moved(u, status);
		} else {
			d->command = 0;
			chan_end(addr, status);
		}
		return SCPE_OK;
	}
	switch (command) {
	case SENSE:
		d->command = 0;
		send_sense(d, addr);
		chan_end(addr, DONE);
		break;
	case READ:
	case READ_BACK:
		d->command = 0;
		r = command == READ ? tape_read(&d->tape, block, &n) : tape_read_back(&d->tape, block, &n);
		sim_debug(DEBUG_DETAIL, &mta_dev, "%03X read %u, result %d\n", addr, n, r);
		if (r == TAPE_OK) {
			unsigned i;
			/* The channel says when it has enough. */
			for (i = 0; i < n; i++)
				if (chan_write_byte(addr, &block[command == READ ? i : n - 1 - i]))
					break;
		}
		chan_end(addr, status_of(d, r));
		break;
	case WRITE: {
		uint8 byte;
		d->command = 0;
		while (!chan_read_byte(addr, &byte)) {
			if (n == TAPE_BLOCK) {      /* data chaining can send more */
				chan_end(addr, fail(d, SNS_CMDREJ, 0));
				return SCPE_OK;
			}
			block[n++] = byte;
		}
		sim_debug(DEBUG_DETAIL, &mta_dev, "%03X write %u\n", addr, n);
		chan_end(addr, n == 0 ? DONE : status_of(d, tape_write(&d->tape, block, n)));
		break;
	}
	case NEXT_FILE:
	case BACK_FILE:
		activity++;
		r = command == NEXT_FILE ? tape_read(&d->tape, NULL, &n) : tape_read_back(&d->tape, NULL, &n);
		if (r == TAPE_OK)
			sim_activate(u, BLOCK_TIME);
		else if (r == TAPE_MARK)
			moved(u, DONE);
		else
			moved(u, r == TAPE_END ? fail(d, SNS_EQUCHK, 0) : status_of(d, r));
		break;
	}
	return SCPE_OK;
}

/* Before an IPL: whatever it did is forgotten, but not where the tape is. */
static void initialize(UNIT *u, t_bool f)
{
	struct drive *d = drive_of(u);
	(void) f;
	sim_cancel(u);
	d->command = 0;
	set_sense(d, 0, 0);
}

static t_stat boot(int32 unit, DEVICE *dev)
{
	if (!drives[unit].mounted)
		return SCPE_UNATT;
	/* It isn't rewound, as on the real drives: MVS's first tapes have two
	   programs, and the second IPL loads the second. Mounting it does. */
	return chan_boot(GET_UADDR(tape_units[unit].DEV_ADDR), dev);
}

/* ---- Tapes -------------------------------------------------------------------------- */

static t_stat detach(UNIT *u)
{
	struct drive *d = drive_of(u);
	int bad;
	if (!d->mounted)
		return SCPE_OK;
	bad = tape_close(&d->tape) != 0;
	d->mounted = FALSE;
	u->flags &= ~UNIT_ATT;
	u->fileref = NULL;
	return bad ? SCPE_IOERR : SCPE_OK;
}

const char *tape_mount(UNIT *u, const char *path, int write)
{
	struct drive *d = drive_of(u);
	const char *why;
	detach(u);
	why = tape_open(&d->tape, path, &d->read_only);
	if (why != NULL)
		return why;
	d->mounted = TRUE;
	d->write = write && !d->read_only;
	u->flags |= UNIT_ATT;
	u->fileref = d->tape.file;      /* mainframe.c writes it out */
	if (d->command == 0) {
		set_sense(d, 0, 0);
		set_devattn(GET_UADDR(u->DEV_ADDR), SNS_DEVEND);
	}
	return NULL;
}

void tape_unmount(UNIT *u)
{
	detach(u);
}

int tape_mounted(const UNIT *u) { return drive_of(u)->mounted; }
int tape_writable(const UNIT *u) { return drive_of(u)->write; }
unsigned tape_activity(void) { return activity; }
