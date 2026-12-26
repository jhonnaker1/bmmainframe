/*
 * console.h - the operator's typewriter, an IBM 1052 or 3215 (console.c).
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#ifndef BMMAINFRAME_CONSOLE_H_
#define BMMAINFRAME_CONSOLE_H_

#include "term3270.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CONSOLES 2

/* Puts new paper in typewriter N, when the mainframe is switched on. */
void console_start(int n);
/* Typewriter N as a terminal: its paper above, and two lines to type in. */
struct term3270 *console_terminal(int n);

#ifdef __cplusplus
}
#endif

#endif /* BMMAINFRAME_CONSOLE_H_ */
