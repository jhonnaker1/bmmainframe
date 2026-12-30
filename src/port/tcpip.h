/*
 * tcpip.h - TCP/IP for programs on the mainframe (tcpip.c).
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#ifndef BMMAINFRAME_TCPIP_H_
#define BMMAINFRAME_TCPIP_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Whether programs may use it, and the ports that are BMMainframe's own (0:
   none). */
void tcpip_allow(int on, int web_port, int terminal_port);
/* Nor on these ports: N is 0 to 3 for the card readers (cardport.c), 4 for the
   console (netconsole.c). */
void tcpip_keep_port(int n, int port);
/* Closes everything, for an IPL. */
void tcpip_reset(void);
/* Passes data between the sockets and the network. Call it regularly. */
void tcpip_network(void);
/* Connections there are now. */
int tcpip_connections(void);

/* ---- For the processor (instruction X'75', ibm360_cpu.c) ---- */

/* The most one instruction takes from the program. */
#define TCPIP_DATA 32768

int sim_tcpip_on(void);
/* A request, first half: how many bytes at the operand's address it takes, or
   -1 if it is to be tried again: nothing has changed then. */
int sim_tcpip_wants(const uint32_t regs[16]);
/* Then does it with them, and sets the registers. Returns 0 if it, too, is to
   be tried again. SPACE and TASK tell the programs apart: MVS's current
   address space and task (its ASCB and TCB). */
int sim_tcpip_request(uint32_t regs[16], uint32_t space, uint32_t task, const uint8_t *data, unsigned n);
/* Second half: the bytes for the program, and once it has them, the end. */
unsigned sim_tcpip_answer(const uint32_t regs[16], const uint8_t **data);
void sim_tcpip_done(uint32_t regs[16]);

#ifdef __cplusplus
}
#endif

#endif /* BMMAINFRAME_TCPIP_H_ */
