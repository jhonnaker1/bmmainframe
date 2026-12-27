/*
 * scom_test.c - what the simulator's 3270 controller sends to a network
 * terminal when a write ends anywhere, by itself or because the system halts it:
 * TN3270 programs refuse a record that ends within an order.
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#include "../../third_party/sims/IBM360/ibm360_scom.c"

/* An order of each kind, with 0xFF as a character and as an operand. */
static const uint8 screen[] = {
	0xC3, 0x11, 0x40, 0x40, 0x1D, 0xF8, 0xC1, 0xFF, 0x11, 0xC5, 0xE8, 0x29, 0x02, 0xC0, 0xF0,
	0x42, 0xF6, 0xC2, 0x28, 0x42, 0xF2, 0x3C, 0xC5, 0xE8, 0x00, 0x3C, 0xC6, 0x50, 0x08, 0xAD,
	0x08, 0xAE, 0x2C, 0x01, 0x41, 0xF4, 0x29, 0x00, 0x12, 0x5D, 0x7F, 0x13, 0x05, 0x3C, 0x5D,
	0x7F, 0xFF, 0xC4,
};

/* ---- What it is linked with in the simulator ---- */

static unsigned given, limit, ended, out_n;
static uint8 out[4096];

int chan_read_byte(uint16 addr, uint8 *data)
{
	(void) addr;
	if (given >= limit)
		return 1;
	*data = screen[given++];
	return 0;
}
void chan_end(uint16 addr, uint8 flags) { (void) addr; (void) flags; ended++; }
int chan_write_byte(uint16 addr, uint8 *data) { (void) addr; (void) data; return 1; }
int chan_chained(uint16 addr) { (void) addr; return 0; }
void set_devattn(uint16 addr, uint8 flags) { (void) addr; (void) flags; }
t_stat tmxr_putc_ln(TMLN *lp, int32 c) { (void) lp; out[out_n++] = (uint8) c; return SCPE_OK; }

DEBTAB dev_debug[] = { {0} };
DEVICE *find_dev_from_unit(UNIT *u) { (void) u; return &scoml_dev; }
void sim_printf(const char *text, ...) { (void) text; }
t_stat tmxr_activate(UNIT *u, int32 n) { (void) u; (void) n; return SCPE_OK; }

/* Never called here. */
t_stat set_dev_addr(UNIT *u, int32 v, CONST char *c, void *d) { (void) u; (void) v; (void) c; (void) d; return SCPE_OK; }
t_stat show_dev_addr(FILE *f, UNIT *u, int32 v, CONST void *d) { (void) f; (void) u; (void) v; (void) d; return SCPE_OK; }
void fprint_set_help(FILE *f, DEVICE *d) { (void) f; (void) d; }
void fprint_show_help(FILE *f, DEVICE *d) { (void) f; (void) d; }
t_stat sim_cancel(UNIT *u) { (void) u; return SCPE_OK; }
t_stat tmxr_attach_ex(TMXR *m, UNIT *u, CONST char *n, t_bool a) { (void) m; (void) u; (void) n; (void) a; return SCPE_OK; }
t_stat tmxr_detach(TMXR *m, UNIT *u) { (void) m; (void) u; return SCPE_OK; }
t_stat tmxr_reset_ln(TMLN *lp) { (void) lp; return SCPE_OK; }
t_stat tmxr_set_notelnet(TMXR *m) { (void) m; return SCPE_OK; }
t_stat tmxr_set_get_modem_bits(TMLN *lp, int32 s, int32 c, int32 *b)
{ (void) lp; (void) s; (void) c; (void) b; return SCPE_OK; }
int32 tmxr_getc_ln(TMLN *lp) { (void) lp; return 0; }
int32 tmxr_rqln(CONST TMLN *lp) { (void) lp; return 0; }
int32 tmxr_poll_conn(TMXR *m) { (void) m; return -1; }
void tmxr_poll_rx(TMXR *m) { (void) m; }
void tmxr_poll_tx(TMXR *m) { (void) m; }
int32 tmxr_send_buffered_data(TMLN *lp) { (void) lp; return 0; }

/* ---- */

/* Whether a write's data is made of whole orders. */
static int whole(const uint8 *p, unsigned n)
{
	unsigned i = 1;
	while (i < n) {
		uint8 c = p[i];
		if (c == ORDER_SBA || c == ORDER_EUA || c == ORDER_SA)
			i += 3;
		else if (c == ORDER_RA)
			i += i + 3 < n && p[i + 3] == ORDER_GE ? 5 : 4;
		else if (c == ORDER_SF || c == ORDER_GE)
			i += 2;
		else if (c == ORDER_SFE || c == ORDER_MF)
			i += i + 1 < n ? 2 + 2 * p[i + 1] : 2;
		else
			i++;
	}
	return i == n || n == 0;
}

int main(void)
{
	UNIT *u = &scoml_unit[0];
	unsigned halt, wrong = 0;
	for (halt = 0; halt < 2; halt++) {
		for (limit = 1; limit <= sizeof screen; limit++) {
			uint8 got[4096];
			unsigned i, n = 0, turns = 0;
			memset(line_data, 0, sizeof line_data);
			u->up7 = &line_data[0];
			scom_ldsc[0].conn = 1;
			scom_unit[0].flags |= UNIT_ATT;
			u->STATUS = ENAB;
			u->CMD = 0;
			given = ended = out_n = 0;
			scoml_startcmd(u, CMD_WRER);
			while ((u->CMD & 0xff) != 0 && turns++ < 1000) {
				if (halt && given == limit && (u->CMD & HALT) == 0)
					scoml_haltio(u);
				scoml_srv(u);
			}
			for (i = 1; i + 2 < out_n; i++) {
				got[n++] = out[i];
				if (out[i] == IAC)
					i++;
			}
			if (out_n < 3 || out[0] != REMOTE_EW || out[out_n - 2] != IAC || out[out_n - 1] != EOR
			    || memcmp(got, screen, n) != 0 || !whole(got, n) || n + 5 < limit
			    || (whole(screen, limit) && n != limit) || ended != 1) {
				printf("wrong: %s after %u bytes: %u sent, %s, ended %u times\n",
				       halt ? "halted" : "over", limit, n, whole(got, n) ? "whole" : "cut off", ended);
				wrong++;
			}
		}
	}
	printf("%u wrong of %u\n", wrong, 2 * (unsigned) sizeof screen);
	return wrong != 0;
}
