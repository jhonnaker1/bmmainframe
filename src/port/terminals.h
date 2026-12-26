/*
 * terminals.h - the terminals connected to the mainframe (terminals.c).
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#ifndef BMMAINFRAME_TERMINALS_H_
#define BMMAINFRAME_TERMINALS_H_

#include "console.h"
#include "term3270.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The terminals BMMainframe has itself, one shown at a time: the console,
   and more for TSO. */
#define LOCAL_TERMINALS 4
/* With the typewriters (console.c). */
#define SHOWN_TERMINALS (LOCAL_TERMINALS + CONSOLES)

/* Switches the terminals on for the mainframe's lines, once it is on:
   the first LOCAL are BMMainframe's, the rest for the network. */
void terminals_start(int local);
int terminals_local(void);
/* Those and the typewriters, which come after them: a typewriter is the
   first terminal only of a system that has no other. */
int terminals_shown(void);
struct term3270 *terminal(int n);
/* The device address of terminal N, or 0. */
unsigned terminal_address(int n);

/* Terminals on the network (TN3270): takes their connections on PORT
   (0: none), and passes data both ways. Call it regularly. */
void terminals_listen(int port);
void terminals_network(void);
/* How many are connected from the network. */
int terminals_remote(void);
void terminals_hangup_remote(void);

#ifdef __cplusplus
}
#endif

#endif /* BMMAINFRAME_TERMINALS_H_ */
