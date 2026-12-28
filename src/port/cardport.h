/*
 * cardport.h - card readers that take their cards from the network
 * (cardport.c), as Hercules's do with "sockdev".
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#ifndef BMMAINFRAME_CARDPORT_H_
#define BMMAINFRAME_CARDPORT_H_

#ifdef __cplusplus
extern "C" {
#endif

/* With the mainframe's devices as they are now: the ports are opened if ON,
   once the network is up. What was coming in is dropped. */
void cardport_start(int on);
/* Takes what has come in. A connection is a deck, which goes in the reader when
   the far end has closed it. */
void cardport_network(void);
/* Who is sending cards. */
int cardport_connections(void);
/* What happened since the last call, for the user, or NULL. */
const char *cardport_news(void);

#ifdef __cplusplus
}
#endif

#endif /* BMMAINFRAME_CARDPORT_H_ */
