/*
 * shutdown.h - shuts MVS down from its console (shutdown.c).
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#ifndef BMMAINFRAME_SHUTDOWN_H_
#define BMMAINFRAME_SHUTDOWN_H_

#ifdef __cplusplus
extern "C" {
#endif

enum shutdown_result {
	SHUTDOWN_NOTHING,      /* it isn't on, or not there yet */
	SHUTDOWN_DONE,         /* the system has stopped */
	SHUTDOWN_FAILED        /* the operator has to look: shutdown_problem() */
};

/* Starts it. Returns 0, or -1 if there is no console or nothing runs. */
int shutdown_start(void);
void shutdown_cancel(void);
/* Before an IPL. */
void shutdown_new_system(void);
int shutdown_running(void);
/* Types the next command, once it is time for it. Call it regularly. */
enum shutdown_result shutdown_step(void);
const char *shutdown_problem(void);

#ifdef __cplusplus
}
#endif

#endif /* BMMAINFRAME_SHUTDOWN_H_ */
