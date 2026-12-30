/*
 * netconsole.h - the operator's console on the network too (netconsole.c).
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#ifndef BMMAINFRAME_NETCONSOLE_H_
#define BMMAINFRAME_NETCONSOLE_H_

#ifdef __cplusplus
extern "C" {
#endif

#define NETCONSOLE_PORT 3271

/* Takes TN3270 programs that connect to PORT (0: none), and shows them the
   first terminal on the screen. Call it after terminals_start(), each time:
   who is connected stays so, and gets the new screen. */
void netconsole_start(int port);
/* Passes the screen and what is typed. Call it regularly. */
void netconsole_network(void);
int netconsole_connections(void);
/* Who came or went, once, or NULL. */
const char *netconsole_news(void);

#ifdef __cplusplus
}
#endif

#endif /* BMMAINFRAME_NETCONSOLE_H_ */
