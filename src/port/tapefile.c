/*
 * tapefile.c - magnetic tapes as files: Hercules's .aws and .het.
 *
 * An AWS file is the tape's blocks one after the other. Each is in one or more
 * chunks, with a header of six bytes: the chunk's length, the length of the
 * chunk before (both with the low byte first), and two bytes of flags. A tape
 * mark is a header alone. A HET file is the same with its blocks compressed,
 * by zlib or bzip2; here new ones always by zlib, also on a tape with others.
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "bunzip2.h"
#include "tapefile.h"
#include "term3270.h"
#include "zlib.h"

#define HEADER 6
/* The first byte of flags; of the second only Bus-Tech's own zlib is known. */
#define FIRST  0x80            /* the block's first chunk */
#define MARK   0x40
#define LAST   0x20
#define PACKED 0x03
#define ZLIB   0x01
#define BZIP2  0x02
#define BUSTECH 0x80

#define PACKED_SIZE (TAPE_BLOCK + 1024)

struct header {
	unsigned length, before, flags, flags2;
};

/* The file is only told to move if it isn't there: each time, it forgets what
   it has read ahead. */
static int go(struct tape *t, long to)
{
	if (t->file_at != to && fseek(t->file, to, SEEK_SET) != 0) {
		t->file_at = -1;
		return 0;
	}
	t->file_at = to;
	return 1;
}

static size_t get(struct tape *t, void *data, size_t n)
{
	size_t got = fread(data, 1, n, t->file);
	t->file_at = got == n ? t->file_at + (long) n : -1;
	return got;
}

static enum tape_result read_header(struct tape *t, long at, struct header *h)
{
	uint8_t b[HEADER];
	size_t n;
	/* Between writing and reading a file has to be told where. */
	if (t->writing)
		t->file_at = -1;
	t->writing = 0;
	if (!go(t, at))
		return TAPE_BAD;
	n = get(t, b, sizeof b);
	if (n == 0)
		return ferror(t->file) ? clearerr(t->file), TAPE_BAD : TAPE_END;
	if (n != sizeof b)
		return TAPE_BAD;
	h->length = b[0] | b[1] << 8;
	h->before = b[2] | b[3] << 8;
	h->flags = b[4];
	h->flags2 = b[5];
	return TAPE_OK;
}

/* A block at t->at, over which it moves. */
enum tape_result tape_read(struct tape *t, uint8_t *data, unsigned *n)
{
	unsigned length = 0, flags = 0, flags2 = 0;
	long at = t->at;
	unsigned before = t->before;
	int first = 1;
	*n = 0;
	t->cut = 0;
	for (;;) {
		struct header h;
		enum tape_result r = read_header(t, at, &h);
		if (r != TAPE_OK)
			return first ? r : TAPE_BAD;
		if (first && (h.flags & MARK)) {
			t->at = at + HEADER + h.length;
			t->before = h.length;
			return TAPE_MARK;
		}
		if (first) {
			flags = h.flags;
			flags2 = h.flags2;
		}
		if (((h.flags & FIRST) != 0) != first || (h.flags & MARK)
		    || length + h.length > PACKED_SIZE)
			return TAPE_BAD;
		if (get(t, t->packed + length, h.length) != h.length)
			return TAPE_BAD;
		length += h.length;
		before = h.length;
		at += HEADER + h.length;
		first = 0;
		if (h.flags & LAST)
			break;
	}
	/* It moves on even over a block that can't be read. */
	t->at = at;
	t->before = before;
	if ((flags & PACKED) == ZLIB || (flags2 & BUSTECH)) {
		uLongf size = TAPE_BLOCK;
		if (data == NULL)
			return TAPE_OK;
		if (uncompress(data, &size, t->packed, length) != Z_OK)
			return TAPE_BAD;
		*n = (unsigned) size;
	} else if ((flags & PACKED) == BZIP2) {
		long size;
		if (data == NULL)
			return TAPE_OK;
		size = bunzip2(t->packed, length, data, TAPE_BLOCK);
		if (size < 0)
			return TAPE_BAD;
		*n = (unsigned) size;
	} else if ((flags & PACKED) != 0 || length > TAPE_BLOCK) {
		return TAPE_BAD;
	} else {
		if (data != NULL)
			memcpy(data, t->packed, length);
		*n = length;
	}
	return TAPE_OK;
}

enum tape_result tape_read_back(struct tape *t, uint8_t *data, unsigned *n)
{
	struct tape start;
	struct header h;
	enum tape_result r;
	long end = t->at;
	unsigned end_before = t->before;
	*n = 0;
	t->cut = 0;
	do {
		if (t->at < HEADER + (long) t->before) {
			if (t->at == 0 && end == 0)
				return TAPE_START;
			t->at = end;
			t->before = end_before;
			return TAPE_BAD;
		}
		t->at -= HEADER + (long) t->before;
		r = read_header(t, t->at, &h);
		if (r != TAPE_OK || h.length != t->before) {
			t->at = end;
			t->before = end_before;
			return TAPE_BAD;
		}
		t->before = h.before;
		if (h.flags & MARK)
			return TAPE_MARK;
	} while ((h.flags & FIRST) == 0);
	if (data == NULL)
		return TAPE_OK;
	/* Read forwards, and left where it starts. */
	start = *t;
	r = tape_read(t, data, n);
	t->at = start.at;
	t->before = start.before;
	return r;
}

enum tape_result tape_write(struct tape *t, const uint8_t *data, unsigned n)
{
	uint8_t b[HEADER];
	const uint8_t *out = data;
	uLongf size = PACKED_SIZE;
	unsigned flags = n == 0 ? MARK : FIRST | LAST;
	/* What is after the place written to is gone; once, as from then on that is
	   the file's end. */
	if (!t->cut) {
		if (fflush(t->file) != 0 || ftruncate(fileno(t->file), t->at) != 0)
			return TAPE_CARD;
		t->file_at = -1;
		t->cut = 1;
	}
	if (t->compress && n > 0 && compress2(t->packed, &size, data, n, 4) == Z_OK && size < n) {
		out = t->packed;
		n = (unsigned) size;
		flags |= ZLIB;
	}
	b[0] = (uint8_t) n;
	b[1] = (uint8_t) (n >> 8);
	b[2] = (uint8_t) t->before;
	b[3] = (uint8_t) (t->before >> 8);
	b[4] = (uint8_t) flags;
	b[5] = 0;
	/* And between reading and writing, but not for each block: it writes out
	   what it has then, and small blocks are gathered. A tape mark is the end
	   of a data set, and the time to hear that the card is full. */
	if (!t->writing)
		t->file_at = -1;
	t->writing = 1;
	if (ferror(t->file) || !go(t, t->at) || fwrite(b, 1, sizeof b, t->file) != sizeof b
	    || (n > 0 && fwrite(out, 1, n, t->file) != n) || (n == 0 && fflush(t->file) != 0)) {
		clearerr(t->file);
		t->file_at = -1;
		return TAPE_CARD;
	}
	t->file_at = t->at + HEADER + (long) n;
	t->at += HEADER + (long) n;
	t->before = n;
	return TAPE_OK;
}

void tape_rewind(struct tape *t)
{
	t->at = 0;
	t->before = 0;
	t->cut = 0;
}

int tape_at_start(const struct tape *t)
{
	return t->at == 0;
}

static int is_het(const char *path)
{
	const char *dot = strrchr(path, '.');
	return dot != NULL && strcasecmp(dot, ".het") == 0;
}

const char *tape_open(struct tape *t, const char *path, int *read_only)
{
	struct header h;
	enum tape_result r;
	memset(t, 0, sizeof *t);
	*read_only = 0;
	t->file = fopen(path, "rb+");
	if (t->file == NULL) {
		t->file = fopen(path, "rb");
		*read_only = 1;
	}
	if (t->file == NULL)
		return "file not found";
	t->packed = malloc(PACKED_SIZE);
	if (t->packed == NULL) {
		fclose(t->file);
		return "not enough memory";
	}
	setvbuf(t->file, NULL, _IOFBF, 65536);
	t->file_at = -1;
	r = read_header(t, 0, &h);
	/* An empty file is a tape nothing was ever written on. */
	if (r != TAPE_END && (r != TAPE_OK || h.before != 0 || (h.flags & ~(FIRST | MARK | LAST | PACKED)) != 0
	                      || (h.flags & (FIRST | MARK)) == 0 || ((h.flags & MARK) && h.length != 0))) {
		tape_close(t);
		return "not a tape (.aws or .het)";
	}
	t->compress = is_het(path) || (r == TAPE_OK && (h.flags & PACKED) != 0);
	return NULL;
}

int tape_close(struct tape *t)
{
	int bad = t->file != NULL && fclose(t->file) != 0;
	free(t->packed);
	t->file = NULL;
	t->packed = NULL;
	return bad ? -1 : 0;
}

/* ---- Labels ------------------------------------------------------------------- */

static void put(uint8_t *label, int at, const char *text)
{
	while (*text != '\0')
		label[at++] = t3270_from_ascii(toupper((unsigned char) *text++));
}

const char *tape_make(const char *path, const char *volser)
{
	struct tape t;
	uint8_t label[80];
	struct stat st;
	size_t n = strlen(volser), i;
	const char *why;
	int read_only, ok;
	FILE *f;
	if (n < 1 || n > 6)
		return "The name has to have 1 to 6 characters.";
	for (i = 0; i < n; i++)
		if (!isalnum((unsigned char) volser[i]) && strchr("$#@", volser[i]) == NULL)
			return "Letters, digits, $, # and @ only.";
	if (stat(path, &st) == 0)
		return "There is a tape with that name already.";
	f = fopen(path, "wb");
	if (f == NULL || fclose(f) != 0)
		return "The card can't be written to.";
	why = tape_open(&t, path, &read_only);
	if (why != NULL)
		return why;
	memset(label, 0x40, sizeof label);
	put(label, 0, "VOL1");
	put(label, 4, volser);
	put(label, 10, "0");
	ok = tape_write(&t, label, sizeof label) == TAPE_OK;
	/* A data set's label with nothing in it, and a tape mark. */
	memset(label, 0xf0, sizeof label);
	put(label, 0, "HDR1");
	ok = ok && tape_write(&t, label, sizeof label) == TAPE_OK && tape_write(&t, NULL, 0) == TAPE_OK;
	if (tape_close(&t) != 0 || !ok) {
		unlink(path);
		return "The card can't be written to.";
	}
	return NULL;
}

void tape_volser(const char *path, char volser[7])
{
	static uint8_t block[TAPE_BLOCK];
	struct tape t;
	unsigned n;
	int read_only, i;
	volser[0] = '\0';
	if (tape_open(&t, path, &read_only) != NULL)
		return;
	if (tape_read(&t, block, &n) == TAPE_OK && n == 80 && block[0] == 0xe5 && block[1] == 0xd6
	    && block[2] == 0xd3 && block[3] == 0xf1) {
		for (i = 0; i < 6; i++)
			volser[i] = (char) t3270_to_ascii(block[4 + i]);
		for (i = 6; i > 0 && volser[i - 1] == ' '; i--)
			;
		volser[i] = '\0';
	}
	tape_close(&t);
}
