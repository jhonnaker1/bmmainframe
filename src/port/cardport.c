/*
 * cardport.c - card readers that take their cards from the network, as
 * Hercules's do with "sockdev" in the configuration:
 *
 *   000C 3505 3505 sockdev ascii trunc eof
 *
 * A connection to port 3505 is a deck of cards. TK5 has one for text, and one
 * for EBCDIC that is only for the computer itself, which isn't opened here.
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../host.h"
#include "cardport.h"
#include "mainframe.h"
#include "tcpip.h"

#define PORTS 4
#define SENDERS 4
/* A deck, at most: 200,000 cards. */
#define DECK_BYTES (16 << 20)
/* Whoever sends nothing for so long, in seconds, has gone. */
#define PATIENCE 120.0
/* Bytes taken from a sender at a time: the mainframe waits meanwhile. */
#define AT_ONCE 65536

static struct port {
	int device;              /* mf_device()'s, or -1 */
	int listener;            /* host_tcp_open_port()'s, or -1 */
	int failed;
} ports[PORTS];
static int port_n;

static struct sender {
	int connection;          /* or -1 */
	int device;
	uint32_t address;
	struct card_chunk *first, *last;
	unsigned bytes;
	double heard;
	int complete;            /* all is here: waits for a place in the reader */
} senders[SENDERS];
static int made;

static char news[120];
static int news_waits;

static void tell(const struct sender *s, const char *what)
{
	snprintf(news, sizeof news, "Card reader %03X, from %u.%u.%u.%u: %s", mf_device(s->device)->address,
	         (unsigned) (s->address >> 24), (unsigned) (s->address >> 16 & 255),
	         (unsigned) (s->address >> 8 & 255), (unsigned) (s->address & 255), what);
	printf("BMMainframe: %s\n", news);
	news_waits = 1;
}

const char *cardport_news(void)
{
	if (!news_waits)
		return NULL;
	news_waits = 0;
	return news;
}

/* Lets go of a sender, with WHY for it to show, or NULL. */
static void hang_up(struct sender *s, const char *why)
{
	if (why != NULL) {
		char text[100];
		snprintf(text, sizeof text, "BMMainframe: %s.\r\n", why);
		host_tcp_send(s->connection, text, (unsigned) strlen(text));
	}
	host_tcp_close(s->connection);
	s->connection = -1;
	mf_free_cards(s->first);
	s->first = s->last = NULL;
}

void cardport_start(int on)
{
	int i;
	for (i = 0; i < SENDERS; i++) {
		if (made && senders[i].connection >= 0)
			hang_up(&senders[i], NULL);
		senders[i].connection = -1;
	}
	made = 1;
	for (i = 0; i < port_n; i++)
		if (ports[i].listener >= 0)
			host_tcp_close_port(ports[i].listener);
	port_n = 0;
	news_waits = 0;
	for (i = 0; i < mf_device_count(); i++) {
		const struct mf_device *d = mf_device(i);
		if (d->kind != MF_READER || !d->online || d->port == 0)
			continue;
		if (d->port_local) {
			if (on)
				printf("BMMainframe: card reader %03X: port %d is only for the computer itself, not opened\n",
			       d->address, d->port);
			continue;
		}
		if (!on || port_n == PORTS)
			continue;
		ports[port_n].device = i;
		ports[port_n].listener = -1;
		ports[port_n].failed = 0;
		port_n++;
	}
	for (i = 0; i < PORTS; i++)
		tcpip_keep_port(i, i < port_n ? mf_device(ports[i].device)->port : 0);
}

int cardport_connections(void)
{
	int i, n = 0;
	for (i = 0; made && i < SENDERS; i++)
		n += senders[i].connection >= 0;
	return n;
}

static void open_port(struct port *p)
{
	const struct mf_device *d = mf_device(p->device);
	p->listener = host_tcp_open_port(d->port);
	if (p->listener == -1)
		return;                  /* no network yet */
	if (p->listener < 0) {
		printf("BMMainframe: card reader %03X can't listen on port %d\n", d->address, d->port);
		p->failed = 1;
		p->listener = -1;
	} else {
		printf("BMMainframe: card reader %03X takes jobs on port %d\n", d->address, d->port);
	}
}

/* Returns 0, or -1 if there is no memory. */
static int keep(struct sender *s, const uint8_t *data, unsigned n)
{
	while (n > 0) {
		struct card_chunk *c = s->last;
		unsigned part;
		if (c == NULL || c->n == sizeof c->data) {
			c = malloc(sizeof *c);
			if (c == NULL)
				return -1;
			c->next = NULL;
			c->n = 0;
			if (s->last != NULL)
				s->last->next = c;
			else
				s->first = c;
			s->last = c;
		}
		part = (unsigned) sizeof c->data - c->n;
		if (part > n)
			part = n;
		memcpy(c->data + c->n, data, part);
		c->n += part;
		s->bytes += part;
		data += part;
		n -= part;
	}
	return 0;
}

/* The far end is done. */
static void deck_complete(struct sender *s)
{
	char text[48];
	if (s->bytes == 0) {
		hang_up(s, NULL);
		return;
	}
	if (mf_state() != MF_RUNNING) {
		hang_up(s, "the mainframe isn't running");
		return;
	}
	if (mf_submit_cards(s->device, s->first, mf_device(s->device)->ebcdic) != 0) {
		/* The far end waits until there is a place. */
		if (!s->complete) {
			s->complete = 1;
			s->heard = host_time();
		} else if (host_time() > s->heard + PATIENCE) {
			tell(s, "not taken, too many decks are waiting");
			hang_up(s, "too many decks are waiting");
		}
		return;
	}
	s->first = s->last = NULL;       /* the reader has them now */
	snprintf(text, sizeof text, "%u bytes", s->bytes);
	tell(s, text);
	hang_up(s, NULL);
}

static void listen_to(struct sender *s)
{
	static uint8_t buffer[4096];
	unsigned total = 0;
	int n = 0;
	if (s->complete) {
		deck_complete(s);
		return;
	}
	while (total < AT_ONCE && (n = host_tcp_recv(s->connection, buffer, sizeof buffer)) > 0) {
		total += (unsigned) n;
		if (s->bytes + (unsigned) n > DECK_BYTES) {
			tell(s, "not taken, more than 16 MB");
			hang_up(s, "a job can't be longer than 16 MB");
			return;
		}
		if (keep(s, buffer, (unsigned) n) != 0) {
			tell(s, "not taken, not enough memory");
			hang_up(s, "not enough memory");
			return;
		}
	}
	if (total > 0)
		s->heard = host_time();
	if (n < 0 && host_tcp_ended(s->connection)) {
		deck_complete(s);
	} else if (n < 0 || host_time() > s->heard + PATIENCE) {
		/* Half a job must not run. */
		if (s->bytes > 0)
			tell(s, "broken off, not used");
		hang_up(s, NULL);
	}
}

void cardport_network(void)
{
	int i, k;
	for (i = 0; i < port_n; i++) {
		struct port *p = &ports[i];
		if (p->listener < 0) {
			if (!p->failed)
				open_port(p);
			continue;
		}
		/* The others wait to be answered. */
		for (k = 0; k < SENDERS && senders[k].connection >= 0; k++)
			;
		if (k < SENDERS) {
			struct sender *s = &senders[k];
			int from;
			s->connection = host_tcp_port_accept(p->listener, &s->address, &from);
			if (s->connection < 0)
				continue;
			s->device = p->device;
			s->first = s->last = NULL;
			s->bytes = 0;
			s->complete = 0;
			s->heard = host_time();
			if (mf_state() != MF_RUNNING)
				hang_up(s, "the mainframe isn't running");
		}
	}
	for (i = 0; i < SENDERS; i++)
		if (made && senders[i].connection >= 0)
			listen_to(&senders[i]);
}
