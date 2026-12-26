/*
 * terminals.c - the terminals connected to the mainframe: BMMainframe's own
 * (term3270.c), and TN3270 programs on the network (x3270, c3270).
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#include <stdlib.h>
#include <string.h>

#include "../host.h"
#include "mainframe.h"
#include "simh.h"
#include "terminals.h"

static struct term3270 terms[LOCAL_TERMINALS];
static int local_n;
static int typewriters[CONSOLES], typewriter_n;

/* A line with a terminal on the network, and what waits to be sent to it. */
#define SEND_BUFFER 16384
static struct remote {
	int connection;            /* host_tcp's, or -1 */
	uint8_t out[SEND_BUFFER];
	unsigned head, tail;
	int broken;
} remotes[SIMH_LINES];
static int listening;

static int send_to_mainframe(void *arg, const uint8_t *data, unsigned n)
{
	return simh_line_input((int) (intptr_t) arg, data, n) == n;
}

static void output(int line, uint8_t byte)
{
	if (line < local_n) {
		t3270_receive(&terms[line], byte);
	} else if (remotes[line].connection >= 0) {
		struct remote *r = &remotes[line];
		if (r->head - r->tail < SEND_BUFFER)
			r->out[r->head++ % SEND_BUFFER] = byte;
		else
			r->broken = 1;         /* it stopped listening */
	}
}

/* The device on a line, or -1. */
static int device_on(int line)
{
	int i;
	for (i = 0; i < mf_device_count(); i++)
		if (mf_device(i)->kind == MF_TERMINAL && mf_device(i)->line == line)
			return i;
	return -1;
}

static int line_used(int line)
{
	return device_on(line) >= 0;
}

unsigned terminal_address(int n)
{
	int i = n < local_n ? device_on(n) : n < terminals_shown() ? typewriters[n - local_n] : -1;
	return i >= 0 ? mf_device(i)->address : 0;
}

void terminals_start(int local)
{
	int i;
	if (local > LOCAL_TERMINALS)
		local = LOCAL_TERMINALS;
	terminals_hangup_remote();
	local_n = 0;
	while (local_n < local && line_used(local_n))
		local_n++;
	typewriter_n = 0;
	for (i = 0; i < mf_device_count(); i++)
		if (mf_device(i)->kind == MF_CONSOLE && mf_device(i)->online)
			typewriters[typewriter_n++] = i;
	simh_set_line_output(output);
	for (i = 0; i < local_n; i++) {
		t3270_init(&terms[i], send_to_mainframe, (void *) (intptr_t) i);
		simh_line_connect(i);
	}
	/* They tell the controller what they are before anything else runs. */
	simh_run_devices(200);
}

int terminals_local(void) { return local_n; }

int terminals_shown(void) { return local_n + typewriter_n; }

struct term3270 *terminal(int n)
{
	if (n >= local_n && n < terminals_shown())
		return console_terminal(mf_device(typewriters[n - local_n])->line);
	return n >= 0 && n < local_n ? &terms[n] : NULL;
}

/* ---- The network ------------------------------------------------------------------ */

static void drop(int line)
{
	struct remote *r = &remotes[line];
	host_tcp_close(r->connection);
	r->connection = -1;
	simh_line_hangup(line);
}

void terminals_hangup_remote(void)
{
	static int made;
	int i;
	for (i = 0; i < SIMH_LINES; i++) {
		if (!made)
			remotes[i].connection = -1;
		else if (remotes[i].connection >= 0)
			drop(i);
	}
	made = 1;
}

void terminals_listen(int port)
{
	if (port > 0 && !listening)
		listening = host_tcp_listen(port);
}

int terminals_remote(void)
{
	int i, n = 0;
	for (i = local_n; i < SIMH_LINES; i++)
		n += remotes[i].connection >= 0;
	return n;
}

void terminals_network(void)
{
	int i, c;
	if (!listening)
		return;
	while ((c = host_tcp_accept()) >= 0) {
		static const char full[] = "BMMainframe: every terminal is in use.\r\n";
		for (i = local_n; i < SIMH_LINES; i++)
			if (line_used(i) && remotes[i].connection < 0 && !simh_line_connected(i))
				break;
		if (i == SIMH_LINES) {
			host_tcp_send(c, full, sizeof full - 1);
			host_tcp_close(c);
			continue;
		}
		remotes[i].connection = c;
		remotes[i].head = remotes[i].tail = 0;
		remotes[i].broken = 0;
		simh_line_connect(i);
	}
	for (i = local_n; i < SIMH_LINES; i++) {
		struct remote *r = &remotes[i];
		uint8_t buffer[512];
		int n;
		if (r->connection < 0)
			continue;
		/* What doesn't fit the line's buffer would be lost: it holds more
		   than a screen, and a terminal waits for its answer. */
		n = host_tcp_recv(r->connection, buffer, sizeof buffer);
		if (n < 0 || r->broken || (n > 0 && simh_line_input(i, buffer, (unsigned) n) != (unsigned) n)) {
			drop(i);
			continue;
		}
		while (r->tail != r->head) {
			unsigned from = r->tail % SEND_BUFFER, count = r->head - r->tail;
			if (count > SEND_BUFFER - from)
				count = SEND_BUFFER - from;
			n = host_tcp_send(r->connection, r->out + from, count);
			if (n < 0) {
				drop(i);
				break;
			}
			if (n == 0)
				break;
			r->tail += (unsigned) n;
		}
	}
}
