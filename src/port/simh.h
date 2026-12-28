/*
 * simh.h - runs Richard Cornwell's IBM 360/370 simulator without SIMH's
 * command shell (simh.c).
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#ifndef BMMAINFRAME_SIMH_H_
#define BMMAINFRAME_SIMH_H_

#include <stdint.h>
#include <stdio.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Runs the CPU and its devices until UNTIL (host_time() seconds), or until
   it stops. */
enum simh_stop {
	SIMH_RUNNING,          /* the time is up */
	SIMH_HALTED,           /* a disabled wait state: nothing can wake it */
	SIMH_ERROR
};
enum simh_stop simh_run(double until);

/* Runs only the devices (the terminals' first exchange, before an IPL), for at
   most EVENTS events. */
void simh_run_devices(int events);

/* The date and time the mainframe starts with at its next IPL, where the C
   library's clock isn't set (0: that clock's). */
void simh_set_time(time_t t);

/* Instructions run since the start, and how long the CPU sat in a wait
   state, in seconds. */
uint64_t simh_instructions(void);
double simh_idle_seconds(void);
#ifdef BMMAINFRAME_HOST_LIBC
void simh_dump(void);
#endif

/* ---- 3270 terminal lines -------------------------------------------------------- */

/* The 3270 controller has SIMH_LINES lines. Each has a terminal at the other
   end that speaks TN3270 (telnet): term3270.c's, or one on the network. */
#define SIMH_LINES 8

/* Disks, at most (mainframe.h's MF_DEVICES). */
#define SIMH_DISKS 128
/* Writes a disk's or a printer's file out; a compressed disk is changed only
   by this. Returns 0 or -1. */
int simh_save_file(FILE *f);
/* Why a disk's file couldn't be attached, or NULL. */
extern const char *simh_file_problem;

/* The cards for the next reader's attach, which takes them over, instead of a
   file (mainframe.h's cards); and what they, or a file's, are. */
struct card_chunk;
void simh_next_cards(struct card_chunk *first, int format);
/* What a printer or punch writes goes on in another file, at its end. Returns 0,
   or -1 and nothing has changed. */
struct UNIT;
int simh_change_output(struct UNIT *u, const char *name);

/* A terminal is switched on, or off. */
void simh_line_connect(int line);
void simh_line_hangup(int line);
int simh_line_connected(int line);
/* What the terminal sends. Returns how many bytes there was room for. */
unsigned simh_line_input(int line, const uint8_t *data, unsigned n);
/* What the controller sends goes to this, a byte at a time. */
void simh_set_line_output(void (*output)(int line, uint8_t byte));

#ifdef __cplusplus
}
#endif

#endif /* BMMAINFRAME_SIMH_H_ */
