/*
 * tcpip.c - TCP/IP for programs on the mainframe: the instruction X'75' that
 * Hercules has for it, by which TK5's web and FTP servers and other programs
 * reach the network.
 *
 * Written from what the programs do with it: the C library of TK5's servers
 * (github.com/mvslovers/libc370 and crent370, src/dyn75) and its description of
 * the calls. No Hercules code is used.
 *
 * A program does each call in two halves, with the same registers:
 *
 *   R0  0                        R7  the function; a socket or more above it
 *   R1  bytes for the call       R8, R9  socket, address, port, length...
 *   R3  0: to the network, with the operand the bytes' address; then
 *       1: from it, with the operand where the answer goes
 *   R4  comes back: the result, -1 for an error (which another call asks for),
 *       or -2: nothing yet, wait and call again
 *   R14 comes back from the first half and tells the second which it belongs to
 *   R15 comes back: 0
 *
 * The network is never waited for here. tcpip_network(), once a frame, moves the
 * data between it and the sockets' buffers, which are all the calls see.
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../host.h"
#include "tcpip.h"

/* Functions, in R7's low byte. */
enum {
	F_INIT = 1, F_ERROR, F_LAST_ERROR, F_HOST_BY_NAME, F_SOCKET, F_BIND, F_CONNECT, F_LISTEN,
	F_ACCEPT, F_SEND, F_RECV, F_CLOSE, F_IOCTL = 15, F_SOCKET_NAME, F_SELECT, F_HOST_BY_ADDRESS,
	F_PEER_NAME
};

/* The programs' error numbers. */
enum {
	E_INVALID = 22, E_TOO_MANY = 24, E_AGAIN = 35, E_IN_PROGRESS = 36, E_ALREADY = 37, E_NOT_SOCKET = 38,
	E_SOCKET_TYPE = 44, E_NOT_SUPPORTED = 45, E_FAMILY = 47, E_PORT_IN_USE = 48, E_NOT_OUR_ADDRESS = 49,
	E_NET_DOWN = 50, E_RESET = 54, E_NO_MEMORY = 55, E_CONNECTED = 56, E_NOT_CONNECTED = 57, E_REFUSED = 61
};

#define WAIT_FOR_IT (-2)

#define SOCKETS 64             /* numbers 1 to 63 */
#define CONNECTIONS 32         /* host_tcp's are for the terminals too */
#define BACKLOG 8
#define RX_SIZE 32768u         /* powers of 2 */
#define TX_SIZE 65536u
#define ADDRESS_SIZE 16

/* A connection being made, in the background. */
struct job {
	char host[16], port[8];
	int connection, done;
};

enum state { S_FREE, S_NEW, S_BOUND, S_LISTENING, S_CONNECTING, S_FAILED, S_OPEN, S_CLOSING };

static struct sock {
	enum state state;
	int no_wait;               /* the program asked for that */
	int from;                  /* waits to be accepted from this socket, or 0 */
	uint32_t address, peer;    /* 192.168.1.2 is 0xC0A80102 */
	int port, peer_port;
	int listener, backlog;     /* host_tcp_open_port's, or -1 */
	int connection;            /* host_tcp's, or -1 */
	int ended, broken;         /* the other end has sent all; it is gone */
	int told;                  /* the program knows it is connected */
	int stalled;
	double since;              /* closing, or a full buffer */
	unsigned order;
	struct job *job;
	uint8_t *rx, *tx;
	unsigned rx_head, rx_tail, tx_head, tx_tail;
} socks[SOCKETS];

static int errors[SOCKETS], last_error;
static int allowed, own_ports[6];

/* Between the two halves of a call. */
#define CALLS 32
static struct call {
	uint32_t id;
	unsigned n;
	uint8_t *data;
} calls[CALLS];
static uint32_t next_call;

/* select() takes several calls. */
#define SELECTS 16
#define SET_WORDS 32
static struct selection {
	int used;
	uint32_t key, space, task;
	unsigned order, bytes[3];
	uint32_t want[3][SET_WORDS], ready[3][SET_WORDS];
} selections[SELECTS];
static unsigned order;

/* A name being looked up, in the background: one at a time. */
static struct {
	char name[256];
	int state;                 /* 0 none, 1 busy, 2 done */
	uint32_t address;
	double when;
} lookup;

int sim_tcpip_on(void) { return allowed; }

/* ---- Sockets --------------------------------------------------------------------- */

static struct sock *sock(int n)
{
	if (n < 1 || n >= SOCKETS || socks[n].state == S_FREE || socks[n].state == S_CLOSING || socks[n].from != 0)
		return NULL;
	return &socks[n];
}

static int new_sock(void)
{
	int i;
	for (i = 1; i < SOCKETS; i++) {
		if (socks[i].state == S_FREE) {
			memset(&socks[i], 0, sizeof socks[i]);
			socks[i].state = S_NEW;
			socks[i].listener = socks[i].connection = -1;
			errors[i] = 0;
			return i;
		}
	}
	return -1;
}

static void free_sock(struct sock *s)
{
	if (s->connection >= 0)
		host_tcp_close(s->connection);
	if (s->listener >= 0)
		host_tcp_close_port(s->listener);
	free(s->rx);
	free(s->tx);
	memset(s, 0, sizeof *s);
}

static int buffers(struct sock *s)
{
	if (s->rx == NULL)
		s->rx = malloc(RX_SIZE);
	if (s->tx == NULL)
		s->tx = malloc(TX_SIZE);
	return s->rx != NULL && s->tx != NULL;
}

/* What is left to send still goes. */
static void close_sock(int n)
{
	struct sock *s = &socks[n];
	int i;
	if (s->state == S_LISTENING)
		for (i = 1; i < SOCKETS; i++)
			if (socks[i].from == n)
				free_sock(&socks[i]);
	if (s->state == S_CONNECTING || (s->state == S_OPEN && !s->broken && s->tx_head != s->tx_tail)) {
		s->state = S_CLOSING;
		s->since = host_time();
	} else {
		free_sock(s);
	}
}

int tcpip_connections(void)
{
	int i, n = 0;
	for (i = 1; i < SOCKETS; i++)
		n += socks[i].state == S_OPEN || socks[i].state == S_CLOSING || socks[i].state == S_CONNECTING;
	return n;
}

void tcpip_reset(void)
{
	int i;
	for (i = 1; i < SOCKETS; i++) {
		if (socks[i].state == S_CONNECTING) {
			socks[i].state = S_CLOSING;
			socks[i].since = host_time();
		} else if (socks[i].state != S_CLOSING && socks[i].state != S_FREE) {
			free_sock(&socks[i]);
		}
		errors[i] = 0;
	}
	last_error = 0;
	memset(selections, 0, sizeof selections);
	for (i = 0; i < CALLS; i++)
		calls[i].id = 0;
}

void tcpip_allow(int on, int web_port, int terminal_port)
{
	tcpip_reset();
	allowed = on;
	own_ports[0] = web_port;
	own_ports[1] = terminal_port;
}

void tcpip_keep_port(int n, int port)
{
	own_ports[2 + n] = port;
}

/* One that BMMainframe has itself. */
static int kept(int port)
{
	unsigned i;
	for (i = 0; i < sizeof own_ports / sizeof own_ports[0]; i++)
		if (port == own_ports[i])
			return 1;
	return 0;
}

static uint32_t own_address(void)
{
	char text[32];
	unsigned a, b, c, d;
	if (!host_network_address(text, sizeof text) || sscanf(text, "%u.%u.%u.%u", &a, &b, &c, &d) != 4)
		return 0;
	return a << 24 | b << 16 | c << 8 | d;
}

/* ---- The network, once a frame --------------------------------------------------------- */

static void take_connections(int n)
{
	struct sock *s = &socks[n];
	int i, waiting = 0;
	for (i = 1; i < SOCKETS; i++)
		waiting += socks[i].from == n;
	while (waiting < s->backlog && tcpip_connections() < CONNECTIONS) {
		uint32_t ip;
		int port, connection, c;
		struct sock *t;
		for (c = 1; c < SOCKETS && socks[c].state != S_FREE; c++)
			;
		if (c == SOCKETS)
			return;
		connection = host_tcp_port_accept(s->listener, &ip, &port);
		if (connection < 0)
			return;
		t = &socks[new_sock()];
		t->connection = connection;
		if (!buffers(t)) {
			free_sock(t);
			return;
		}
		t->state = S_OPEN;
		t->told = 1;
		t->from = n;
		t->order = ++order;
		t->address = own_address();
		t->port = s->port;
		t->peer = ip;
		t->peer_port = port;
		waiting++;
	}
}

static void move_data(struct sock *s)
{
	while (s->state == S_OPEN && !s->ended && !s->broken && s->rx_head - s->rx_tail < RX_SIZE) {
		unsigned at = s->rx_head % RX_SIZE, room = RX_SIZE - (s->rx_head - s->rx_tail);
		int got;
		if (room > RX_SIZE - at)
			room = RX_SIZE - at;
		got = host_tcp_recv(s->connection, s->rx + at, room);
		if (got == 0)
			break;
		if (got < 0) {
			if (host_tcp_ended(s->connection))
				s->ended = 1;
			else
				s->broken = 1;
			break;
		}
		s->rx_head += (unsigned) got;
	}
	while (!s->broken && s->tx_head != s->tx_tail) {
		unsigned at = s->tx_tail % TX_SIZE, n = s->tx_head - s->tx_tail;
		int sent;
		if (n > TX_SIZE - at)
			n = TX_SIZE - at;
		sent = host_tcp_send(s->connection, s->tx + at, n);
		if (sent == 0)
			break;
		if (sent < 0) {
			s->broken = 1;
			break;
		}
		s->tx_tail += (unsigned) sent;
	}
}

static void check_job(int n)
{
	struct sock *s = &socks[n];
	if (!__atomic_load_n(&s->job->done, __ATOMIC_ACQUIRE))
		return;
	s->connection = s->job->connection;
	free(s->job);
	s->job = NULL;
	if (s->state == S_CLOSING) {
		free_sock(s);
	} else if (s->connection < 0 || !buffers(s)) {
		if (s->connection >= 0)
			host_tcp_close(s->connection);
		s->connection = -1;
		s->state = S_FAILED;
		errors[n] = E_REFUSED;
	} else {
		s->state = S_OPEN;
		s->address = own_address();
	}
}

void tcpip_network(void)
{
	static double tried;
	double now = host_time();
	int i, try_ports = now - tried >= 0.5 && own_address() != 0;
	if (try_ports)
		tried = now;
	for (i = 1; i < SOCKETS; i++) {
		struct sock *s = &socks[i];
		if (s->job != NULL) {
			check_job(i);
		} else if (s->state == S_LISTENING) {
			/* The network may come up after the system has. */
			if (s->listener < 0 && s->address >> 24 != 127 && try_ports) {
				s->listener = host_tcp_open_port(s->port);
				if (s->listener >= 0)
					printf("TCP/IP: a program listens on port %d\n", s->port);
			}
			if (s->listener >= 0)
				take_connections(i);
		} else if (s->state == S_OPEN) {
			move_data(s);
		} else if (s->state == S_CLOSING) {
			move_data(s);
			if (s->broken || s->tx_head == s->tx_tail || now - s->since > 60.0)
				free_sock(s);
		}
	}
}

/* ---- The calls ------------------------------------------------------------------------- */

static int fail(int n, int error)
{
	last_error = error;
	if (n > 0 && n < SOCKETS)
		errors[n] = error;
	return -1;
}

static int not_yet(int n, const struct sock *s)
{
	return s->no_wait ? fail(n, E_AGAIN) : WAIT_FOR_IT;
}

static unsigned put_address(uint8_t *out, uint32_t address, int port)
{
	memset(out, 0, ADDRESS_SIZE);
	out[1] = 2;                /* Internet */
	out[2] = (uint8_t) (port >> 8);
	out[3] = (uint8_t) port;
	out[4] = (uint8_t) (address >> 24);
	out[5] = (uint8_t) (address >> 16);
	out[6] = (uint8_t) (address >> 8);
	out[7] = (uint8_t) address;
	return ADDRESS_SIZE;
}

static int do_socket(uint32_t r8)
{
	int n;
	if (r8 >> 16 != 2)
		return fail(0, E_FAMILY);
	if ((r8 & 0xffff) != 1)    /* only TCP */
		return fail(0, E_SOCKET_TYPE);
	n = new_sock();
	return n < 0 ? fail(0, E_TOO_MANY) : n;
}

static int do_bind(int n, uint32_t address, int port)
{
	struct sock *s = sock(n);
	uint32_t own = own_address();
	int i;
	if (s == NULL)
		return fail(n, E_NOT_SOCKET);
	if (s->state != S_NEW)
		return fail(n, E_INVALID);
	if (address != 0 && address >> 24 != 127 && own != 0 && address != own)
		return fail(n, E_NOT_OUR_ADDRESS);
	if (port == 0) {
		for (port = 49152; port < 60000; port++) {
			for (i = 1; i < SOCKETS && socks[i].port != port; i++)
				;
			if (i == SOCKETS && !kept(port))
				break;
		}
	}
	if (kept(port))
		return fail(n, E_PORT_IN_USE);
	for (i = 1; i < SOCKETS; i++)
		if (socks[i].port == port && (socks[i].state == S_BOUND || socks[i].state == S_LISTENING))
			return fail(n, E_PORT_IN_USE);
	s->address = address;
	s->port = port;
	s->state = S_BOUND;
	return 0;
}

static int do_listen(int n, int backlog)
{
	struct sock *s = sock(n);
	if (s == NULL)
		return fail(n, E_NOT_SOCKET);
	if (s->state != S_BOUND && s->state != S_LISTENING)
		return fail(n, E_INVALID);
	s->backlog = backlog < 1 ? 1 : backlog > BACKLOG ? BACKLOG : backlog;
	if (s->state != S_LISTENING) {
		s->state = S_LISTENING;
		if (s->address >> 24 != 127 && own_address() != 0) {
			s->listener = host_tcp_open_port(s->port);
			if (s->listener == -2) {
				s->listener = -1;
				s->state = S_BOUND;
				return fail(n, E_PORT_IN_USE);
			}
			if (s->listener >= 0)
				printf("TCP/IP: a program listens on port %d\n", s->port);
		}
	}
	return 0;
}

static int oldest_from(int n)
{
	int i, found = 0;
	for (i = 1; i < SOCKETS; i++)
		if (socks[i].from == n && (found == 0 || (int) (socks[i].order - socks[found].order) < 0))
			found = i;
	return found;
}

static int do_accept(int n, uint8_t *out, unsigned *out_n)
{
	struct sock *s = sock(n);
	int c;
	if (s == NULL)
		return fail(n, E_NOT_SOCKET);
	if (s->state != S_LISTENING)
		return fail(n, E_INVALID);
	c = oldest_from(n);
	if (c == 0)
		return not_yet(n, s);
	socks[c].from = 0;
	*out_n = put_address(out, socks[c].peer, socks[c].peer_port);
	return c;
}

static void make_connection(void *arg)
{
	struct job *job = arg;
	job->connection = host_tcp_connect(job->host, job->port);
	__atomic_store_n(&job->done, 1, __ATOMIC_RELEASE);
}

static int do_connect(int n, uint32_t address, int port)
{
	struct sock *s = sock(n);
	if (s == NULL)
		return fail(n, E_NOT_SOCKET);
	switch (s->state) {
	case S_NEW:
	case S_BOUND:
		if (own_address() == 0)
			return fail(n, E_NET_DOWN);
		if (port == 0 || tcpip_connections() >= CONNECTIONS)
			return fail(n, E_REFUSED);
		s->job = calloc(1, sizeof *s->job);
		if (s->job == NULL)
			return fail(n, E_NO_MEMORY);
		snprintf(s->job->host, sizeof s->job->host, "%u.%u.%u.%u", (unsigned) (address >> 24),
		         (unsigned) (address >> 16 & 255), (unsigned) (address >> 8 & 255), (unsigned) (address & 255));
		snprintf(s->job->port, sizeof s->job->port, "%d", port & 0xffff);
		s->job->connection = -1;
		if (!host_run_in_background(make_connection, s->job)) {
			free(s->job);
			s->job = NULL;
			return fail(n, E_NO_MEMORY);
		}
		s->state = S_CONNECTING;
		s->peer = address;
		s->peer_port = port;
		return s->no_wait ? fail(n, E_IN_PROGRESS) : WAIT_FOR_IT;
	case S_CONNECTING:
		return s->no_wait ? fail(n, E_ALREADY) : WAIT_FOR_IT;
	case S_FAILED:
		s->state = S_NEW;
		return fail(n, E_REFUSED);
	case S_OPEN:
		if (s->told)
			return fail(n, E_CONNECTED);
		s->told = 1;
		return 0;
	default:
		return fail(n, E_INVALID);
	}
}

static int do_send(int n, const uint8_t *data, unsigned len)
{
	struct sock *s = sock(n);
	unsigned i;
	if (s == NULL)
		return fail(n, E_NOT_SOCKET);
	if (s->state != S_OPEN)
		return fail(n, E_NOT_CONNECTED);
	if (s->broken)
		return fail(n, E_RESET);
	if (len == 0)              /* sim_tcpip_wants() has seen to the room */
		return TX_SIZE == s->tx_head - s->tx_tail ? not_yet(n, s) : 0;
	for (i = 0; i < len; i++)
		s->tx[s->tx_head++ % TX_SIZE] = data[i];
	return (int) len;
}

static int do_recv(int n, uint32_t len, uint8_t *out, unsigned *out_n)
{
	struct sock *s = sock(n);
	unsigned i, have;
	if (s == NULL)
		return fail(n, E_NOT_SOCKET);
	if (s->state != S_OPEN)
		return fail(n, E_NOT_CONNECTED);
	have = s->rx_head - s->rx_tail;
	if (len == 0 || (have == 0 && s->ended))
		return 0;
	if (have == 0)
		return s->broken ? fail(n, E_RESET) : not_yet(n, s);
	if (have > len)
		have = len;
	if (have > TCPIP_DATA)
		have = TCPIP_DATA;
	for (i = 0; i < have; i++)
		out[i] = s->rx[s->rx_tail++ % RX_SIZE];
	*out_n = have;
	return (int) have;
}

static int do_ioctl(int n, uint32_t what, uint32_t value)
{
	struct sock *s = sock(n);
	if (s == NULL)
		return fail(n, E_NOT_SOCKET);
	switch (what) {
	case 1:                    /* FIONBIO */
		s->no_wait = value != 0;
		return 0;
	case 2:                    /* FIONREAD */
		return (int) (s->rx_head - s->rx_tail);
	}
	return fail(n, E_INVALID);
}

static int do_name(int n, int peer, uint8_t *out, unsigned *out_n)
{
	struct sock *s = sock(n);
	if (s == NULL)
		return fail(n, E_NOT_SOCKET);
	if (peer && s->state != S_OPEN)
		return fail(n, E_NOT_CONNECTED);
	*out_n = peer ? put_address(out, s->peer, s->peer_port) : put_address(out, s->address, s->port);
	return 0;
}

/* ---- select() */

/* The calls of one select() have only its highest socket in common, which two
   tasks can share, so the program and the task count too. (Not control register 1:
   it changes when MVS swaps a program out and in.) If none fits, it isn't MVS
   that runs, and those words say nothing. */
static struct selection *selection(uint32_t key, uint32_t space, uint32_t task)
{
	struct selection *other = NULL;
	int i;
	for (i = 0; i < SELECTS; i++) {
		struct selection *q = &selections[i];
		if (q->used && q->key == key) {
			if (q->space == space && q->task == task)
				return q;
			if (other == NULL || (int) (q->order - other->order) > 0)
				other = q;
		}
	}
	return other;
}

static void new_selection(uint32_t key, uint32_t space, uint32_t task)
{
	struct selection *q = selection(key, space, task);
	int i;
	if (q == NULL || q->space != space || q->task != task) {
		q = &selections[0];
		for (i = 1; i < SELECTS && q->used; i++)
			if (!selections[i].used || (int) (selections[i].order - q->order) < 0)
				q = &selections[i];
	}
	memset(q, 0, sizeof *q);
	q->used = 1;
	q->key = key;
	q->space = space;
	q->task = task;
	q->order = ++order;
}

static int is_ready(int n, const struct sock *s, int which)
{
	switch (which) {
	case 0:                    /* to read */
		return s->state == S_LISTENING ? oldest_from(n) != 0
		       : s->state == S_FAILED
		         || (s->state == S_OPEN && (s->rx_head != s->rx_tail || s->ended || s->broken));
	case 1:                    /* to write */
		return s->state == S_FAILED
		       || (s->state == S_OPEN && (s->broken || s->tx_head - s->tx_tail < TX_SIZE));
	default:
		return s->state == S_FAILED;
	}
}

static int do_select(uint32_t r7, uint32_t space, uint32_t task, uint32_t what, const uint8_t *data, unsigned n,
                     uint8_t *out, unsigned *out_n)
{
	struct selection *q;
	unsigned i;
	int which, count = 0;
	if (what == 0) {
		new_selection(r7 >> 16, space, task);
		return 0;
	}
	q = selection(r7 >> 16, space, task);
	if (q == NULL)
		return what == 4 ? fail(0, E_NOT_SOCKET) : 0;
	switch (what) {
	case 1: case 2: case 3:
		/* Words of 32 sockets, the first in the lowest bit. */
		q->bytes[what - 1] = n & ~3u;
		for (i = 0; i + 3 < n; i += 4)
			q->want[what - 1][i / 4] = (uint32_t) data[i] << 24 | (uint32_t) data[i + 1] << 16
			                           | (uint32_t) data[i + 2] << 8 | data[i + 3];
		return 0;
	case 4:
		memset(q->ready, 0, sizeof q->ready);
		for (which = 0; which < 3; which++) {
			for (i = 0; i < SET_WORDS * 32; i++) {
				const struct sock *s;
				if ((q->want[which][i / 32] >> (i % 32) & 1) == 0)
					continue;
				s = sock((int) i);
				if (s == NULL) {
					memset(q->ready, 0, sizeof q->ready);
					return fail((int) i, E_NOT_SOCKET);
				}
				if (is_ready((int) i, s, which)) {
					q->ready[which][i / 32] |= 1u << (i % 32);
					count++;
				}
			}
		}
		return count > 0 ? count : WAIT_FOR_IT;
	case 5: case 6: case 7:
		for (i = 0; i < q->bytes[what - 5]; i++)
			out[i] = (uint8_t) (q->ready[what - 5][i / 4] >> (24 - i % 4 * 8));
		*out_n = q->bytes[what - 5];
		return 0;
	case 8:
		q->used = 0;
		return 0;
	}
	return fail(0, E_INVALID);
}

/* ---- Names */

static void look_up(void *arg)
{
	uint32_t address = 0;
	(void) arg;
	if (!host_tcp_resolve(lookup.name, &address))
		address = 0;
	lookup.address = address;
	__atomic_store_n(&lookup.state, 2, __ATOMIC_RELEASE);
}

/* A name in EBCDIC, up to its end or a blank. */
static void name_text(char out[256], const uint8_t *data, unsigned n)
{
	unsigned i;
	for (i = 0; i < n && i < 255; i++) {
		uint8_t c = data[i], low = c & 15;
		char ch;
		if (c == 0 || c == 0x40)
			break;
		if ((c | 0x40) >= 0xc1 && (c | 0x40) <= 0xc9)
			ch = (char) ('a' + low - 1);
		else if ((c | 0x40) >= 0xd1 && (c | 0x40) <= 0xd9)
			ch = (char) ('j' + low - 1);
		else if ((c | 0x40) >= 0xe2 && (c | 0x40) <= 0xe9)
			ch = (char) ('s' + low - 2);
		else if (c >= 0xf0 && c <= 0xf9)
			ch = (char) ('0' + low);
		else
			ch = c == 0x4b ? '.' : c == 0x60 ? '-' : c == 0x6d ? '_' : '?';
		out[i] = ch;
	}
	out[i] = '\0';
}

/* Returns 0 while it isn't known yet. */
static int host_by_name(const uint8_t *data, unsigned n, uint32_t *address)
{
	char name[256], end;
	unsigned a, b, c, d;
	int state = __atomic_load_n(&lookup.state, __ATOMIC_ACQUIRE);
	name_text(name, data, n);
	*address = 0;
	if (name[0] == '\0' || strchr(name, '?') != NULL)
		return 1;
	if (sscanf(name, "%u.%u.%u.%u%c", &a, &b, &c, &d, &end) == 4 && a < 256 && b < 256 && c < 256 && d < 256) {
		*address = a << 24 | b << 16 | c << 8 | d;
		return 1;
	}
	if (strcmp(name, "localhost") == 0) {
		*address = 0x7f000001;
		return 1;
	}
	if (state == 1)
		return 0;
	if (state == 2 && strcmp(name, lookup.name) == 0 && host_time() - lookup.when < 60.0) {
		*address = lookup.address;
		return 1;
	}
	if (own_address() == 0)
		return 1;
	strcpy(lookup.name, name);
	lookup.when = host_time();
	lookup.state = 1;
	if (!host_run_in_background(look_up, NULL)) {
		lookup.state = 0;
		return 1;
	}
	return 0;
}

/* ---- The instruction ----------------------------------------------------------------------- */

int sim_tcpip_wants(const uint32_t regs[16])
{
	uint32_t n = regs[1];
	switch (regs[7] & 0xff) {
	case F_SEND: {
		struct sock *s = sock((int) regs[8]);
		unsigned room;
		if (s == NULL || s->state != S_OPEN || s->broken)
			return 0;
		if (n > TCPIP_DATA)
			n = TCPIP_DATA;
		room = TX_SIZE - (s->tx_head - s->tx_tail);
		if (n <= room) {
			s->stalled = 0;
			s->since = 0.0;
			return (int) n;
		}
		/* Programs that wait expect all of it to go, so the instruction is
		   repeated for up to a second; then they are told. */
		if (!s->no_wait && !s->stalled) {
			double now = host_time();
			if (s->since == 0.0)
				s->since = now;
			if (now - s->since < 1.0)
				return -1;
			s->stalled = 1;
		}
		return (int) room;
	}
	case F_HOST_BY_NAME:
		return n > 255 ? 255 : (int) n;
	case F_SELECT:
		return regs[8] >= 1 && regs[8] <= 3 ? (int) (n > SET_WORDS * 4 ? SET_WORDS * 4 : n) : 0;
	}
	return 0;
}

int sim_tcpip_request(uint32_t regs[16], uint32_t space, uint32_t task, const uint8_t *data, unsigned n)
{
	static uint32_t told[8];
	uint32_t r7 = regs[7], r8 = regs[8], r9 = regs[9], f = r7 & 0xff;
	struct call *call = &calls[next_call % CALLS];
	int high = (int) (r7 >> 16), result = 0;
	unsigned out_n = 0;

	if (call->data == NULL)
		call->data = malloc(TCPIP_DATA);
	if (call->data == NULL) {
		regs[4] = (uint32_t) fail(0, E_NO_MEMORY);
		regs[15] = 0;
		return 1;
	}
	switch (f) {
	case F_INIT: break;
	case F_ERROR: result = r8 < SOCKETS && errors[r8] != 0 ? errors[r8] : last_error; break;
	case F_LAST_ERROR: result = last_error; break;
	case F_HOST_BY_NAME: {
		uint32_t address;
		if (!host_by_name(data, n, &address))
			return 0;
		result = (int) address;
		break;
	}
	case F_SOCKET: result = do_socket(r8); break;
	case F_BIND: result = do_bind(high, r8, (int) (r9 & 0xffff)); break;
	case F_CONNECT: result = do_connect(high, r8, (int) (r9 & 0xffff)); break;
	case F_LISTEN: result = do_listen((int) r8, (int) r9); break;
	case F_ACCEPT: result = do_accept((int) r8, call->data, &out_n); break;
	case F_SEND: result = regs[1] == 0 && sock((int) r8) != NULL ? 0 : do_send((int) r8, data, n); break;
	case F_RECV: result = do_recv((int) r8, r9, call->data, &out_n); break;
	case F_CLOSE:
		if (sock((int) r8) != NULL)
			close_sock((int) r8);
		else
			result = fail((int) r8, E_NOT_SOCKET);
		break;
	case F_IOCTL: result = do_ioctl(high, r8, r9); break;
	case F_SOCKET_NAME: result = do_name((int) r8, 0, call->data, &out_n); break;
	case F_PEER_NAME: result = do_name((int) r8, 1, call->data, &out_n); break;
	case F_SELECT: result = do_select(r7, space, task, r8, data, n, call->data, &out_n); break;
	case F_HOST_BY_ADDRESS: result = 0; break;     /* no name is known */
	default:
		if ((told[f / 32] >> (f % 32) & 1) == 0) {
			told[f / 32] |= 1u << (f % 32);
			printf("TCP/IP: a program asked for function %u, which isn't there\n", (unsigned) f);
		}
		result = fail(high, E_NOT_SUPPORTED);
		break;
	}
	call->n = out_n;
	call->id = ++next_call;
	regs[0] = 1;
	regs[1] = out_n;
	regs[4] = (uint32_t) result;
	regs[14] = call->id;
	regs[15] = 0;
	return 1;
}

unsigned sim_tcpip_answer(const uint32_t regs[16], const uint8_t **data)
{
	struct call *call = &calls[(regs[14] - 1) % CALLS];
	if (regs[14] == 0 || call->id != regs[14])
		return 0;
	*data = call->data;
	return call->n;
}

void sim_tcpip_done(uint32_t regs[16])
{
	struct call *call = &calls[(regs[14] - 1) % CALLS];
	if (regs[14] != 0 && call->id == regs[14])
		call->id = 0;
	regs[0] = 1;
	regs[1] = 0;
	regs[15] = 0;
}
