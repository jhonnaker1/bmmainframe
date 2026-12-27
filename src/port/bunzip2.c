/*
 * bunzip2.c - reads what bzip2 compressed.
 *
 * Hercules can compress a tape's blocks and a disk's tracks with bzip2. They
 * are small (64 KB at most) and only read here: what BMMainframe writes is
 * compressed with zlib, which both kinds of file allow for each block.
 *
 * A stream is "BZh1" to "BZh9" and blocks. In each the bytes were run length
 * coded, sorted (Burrows and Wheeler's transform), moved to front, run length
 * coded again and given Huffman codes, a table for each 50; this undoes them
 * from the last to the first, and checks the CRC of each block and of all.
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#include <stdlib.h>
#include <string.h>

#include "bunzip2.h"

#define GROUP 50               /* symbols to a table */
#define TABLES 6
#define SYMBOLS 258            /* two for runs, 255 to move, and the end */
#define LONGEST 20             /* bits of a code */
#define SELECTORS 18002

struct input {
	const uint8_t *data;
	size_t n;
	size_t at;                 /* in bits */
	int over;                  /* read past the end */
};

struct table {
	int count[LONGEST + 1];    /* codes of this length */
	uint16_t symbol[SYMBOLS];  /* by code */
};

struct work {
	struct table table[TABLES];
	uint8_t selector[SELECTORS];
	uint32_t next[];           /* the block: a byte, and 24 bits of what follows */
};

static unsigned bits(struct input *in, int count)
{
	unsigned value = 0;
	while (count-- > 0) {
		size_t byte = in->at >> 3;
		if (byte >= in->n) {
			in->over = 1;
			return 0;
		}
		value = value << 1 | (in->data[byte] >> (7 - (in->at & 7)) & 1);
		in->at++;
	}
	return value;
}

static uint32_t bits32(struct input *in)
{
	uint32_t high = bits(in, 16);
	return high << 16 | bits(in, 16);
}

static uint32_t crc_byte(uint32_t crc, uint8_t byte)
{
	static uint32_t table[256];
	if (table[1] == 0) {
		uint32_t i, c;
		int bit;
		for (i = 0; i < 256; i++) {
			for (c = i << 24, bit = 0; bit < 8; bit++)
				c = c & 0x80000000u ? c << 1 ^ 0x04c11db7u : c << 1;
			table[i] = c;
		}
	}
	return crc << 8 ^ table[(crc >> 24 ^ byte) & 0xff];
}

/* The codes from their lengths: in order of length, then of symbol. */
static int make_table(struct table *t, const uint8_t *length, int symbols)
{
	int i, size, n = 0, left = 1;
	memset(t->count, 0, sizeof t->count);
	for (size = 1; size <= LONGEST; size++)
		for (i = 0; i < symbols; i++)
			if (length[i] == size) {
				t->symbol[n++] = (uint16_t) i;
				t->count[size]++;
			}
	for (size = 1; size <= LONGEST; size++) {
		left = left * 2 - t->count[size];
		if (left < 0)
			return 0;          /* more codes than there can be */
	}
	return 1;
}

static int symbol(struct input *in, const struct table *t)
{
	int code = 0, first = 0, index = 0, size;
	for (size = 1; size <= LONGEST; size++) {
		code |= (int) bits(in, 1);
		if (in->over)
			return -1;
		if (code - first < t->count[size])
			return t->symbol[index + code - first];
		index += t->count[size];
		first = (first + t->count[size]) << 1;
		code <<= 1;
	}
	return -1;
}

/* A block, after its mark. Returns its size at OUT, or -1. */
static long block(struct input *in, struct work *w, size_t limit, uint8_t *out, size_t size,
                  uint32_t *crc)
{
	uint8_t front[256], order[TABLES];
	uint32_t counts[256] = {0}, start[256], expected, sum = 0xffffffffu, at, origin;
	unsigned used, groups, selectors, i, j, alphabet = 0, n = 0;
	unsigned long run = 0, step = 1;
	size_t done = 0;
	int left = 0, same = 0, last = -1;
	const struct table *t = NULL;
	expected = bits32(in);
	if (bits(in, 1) != 0)          /* "randomised": not made since 1997 */
		return -1;
	origin = bits(in, 24);
	/* The bytes that are in it. */
	used = bits(in, 16);
	for (i = 0; i < 16; i++)
		if (used >> (15 - i) & 1) {
			unsigned some = bits(in, 16);
			for (j = 0; j < 16; j++)
				if (some >> (15 - j) & 1)
					front[alphabet++] = (uint8_t) (i * 16 + j);
		}
	groups = bits(in, 3);
	selectors = bits(in, 15);
	if (in->over || alphabet == 0 || groups < 2 || groups > TABLES || selectors == 0)
		return -1;
	for (i = 0; i < groups; i++)
		order[i] = (uint8_t) i;
	for (i = 0; i < selectors; i++) {
		uint8_t which;
		for (j = 0; bits(in, 1) != 0; j++)
			if (j + 1 >= groups)
				return -1;
		which = order[j];
		memmove(order + 1, order, j);
		order[0] = which;
		if (i < SELECTORS)         /* some programs write more than are used */
			w->selector[i] = which;
	}
	if (selectors > SELECTORS)
		selectors = SELECTORS;
	for (i = 0; i < groups; i++) {
		uint8_t length[SYMBOLS];
		int size_now = (int) bits(in, 5);
		for (j = 0; j < alphabet + 2; j++) {
			for (;;) {
				if (in->over || size_now < 1 || size_now > LONGEST)
					return -1;
				if (bits(in, 1) == 0)
					break;
				size_now += bits(in, 1) ? -1 : 1;
			}
			length[j] = (uint8_t) size_now;
		}
		if (!make_table(&w->table[i], length, (int) alphabet + 2))
			return -1;
	}
	/* The symbols: runs of the byte in front, and bytes from further back. */
	i = 0;
	for (;;) {
		int s;
		if (left == 0) {
			if (i == selectors)
				return -1;
			t = &w->table[w->selector[i++]];
			left = GROUP;
		}
		left--;
		s = symbol(in, t);
		if (s < 0)
			return -1;
		if (s <= 1) {              /* a run's length, in digits 1 and 2 */
			run += step << s;
			step <<= 1;
			if (run > limit - n)
				return -1;
			continue;
		}
		if (run > 0) {
			counts[front[0]] += (uint32_t) run;
			while (run-- > 0)
				w->next[n++] = front[0];
		}
		run = 0;
		step = 1;
		if (s == (int) alphabet + 1)
			break;
		if (n >= limit)
			return -1;
		{
			uint8_t byte = front[s - 1];
			memmove(front + 1, front, (size_t) s - 1);
			front[0] = byte;
			counts[byte]++;
			w->next[n++] = byte;
		}
	}
	if (origin >= n)
		return -1;
	/* Unsorted: each byte's place in the sorted ones says which follows. */
	for (at = 0, i = 0; i < 256; i++) {
		start[i] = at;
		at += counts[i];
	}
	for (i = 0; i < n; i++)
		w->next[start[w->next[i] & 0xff]++] |= i << 8;
	at = w->next[origin] >> 8;
	for (i = 0; i < n; i++) {
		int byte = (int) (w->next[at] & 0xff), times = 1;
		at = w->next[at] >> 8;
		if (same == 4) {           /* after four alike, how many more */
			times = byte;
			byte = last;
			same = 0;
		} else {
			same = byte == last ? same + 1 : 1;
			last = byte;
		}
		for (; times > 0; times--) {
			if (done >= size)
				return -1;
			out[done++] = (uint8_t) byte;
			sum = crc_byte(sum, (uint8_t) byte);
		}
	}
	*crc = ~sum;
	return *crc == expected ? (long) done : -1;
}

long bunzip2(const uint8_t *in, size_t n, uint8_t *out, size_t size)
{
	struct input input = {in, n, 0, 0};
	/* Before its runs were coded a block can be a quarter shorter. */
	size_t limit = size + size / 4 + 8, done = 0;
	uint32_t all = 0, crc;
	struct work *w;
	long result = -1;
	if (n < 14 || memcmp(in, "BZh", 3) != 0 || in[3] < '1' || in[3] > '9')
		return -1;
	if (limit > (size_t) (in[3] - '0') * 100000)
		limit = (size_t) (in[3] - '0') * 100000;
	w = malloc(sizeof *w + limit * sizeof w->next[0]);
	if (w == NULL)
		return -1;
	input.at = 32;
	for (;;) {
		uint32_t mark = bits(&input, 24), rest = bits(&input, 24);
		long got;
		if (mark == 0x177245 && rest == 0x385090) {
			if (bits32(&input) == all && !input.over)
				result = (long) done;
			break;
		}
		if (mark != 0x314159 || rest != 0x265359)
			break;
		got = block(&input, w, limit, out + done, size - done, &crc);
		if (got < 0)
			break;
		done += (size_t) got;
		all = (all << 1 | all >> 31) ^ crc;
	}
	free(w);
	return result;
}
