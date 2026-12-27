/*
 * cckd.c - Hercules's compressed disk images, read and written in place.
 *
 * The rest of BMMainframe sees the disk that dasdcopy would make of one: a
 * header, and tracks that are all the same size (simh.c's files).
 *
 * The file (all numbers with the low byte first; Hercules's cckddasd.html):
 * the usual header of 512 bytes, but "CKD_C370"; a second one; the first
 * table, with the place of a second table for each 256 tracks; and anywhere
 * after it the second tables, with the place and length of each track, and
 * the tracks. Each has five bytes in front, how it is compressed and its
 * number, and is as long as what it holds. A track with nothing on it has no
 * place.
 *
 * The Pi can be switched off at any time, so nothing that the tables on the
 * card lead to is written over. A track that changes goes where nothing is.
 * cckd_save() has it safely on the card first, with its second table, also at
 * a new place; then it changes the first table's entry, four bytes. The old
 * places are used again only after a later save.
 *
 * What is free isn't kept in the file as Hercules does: it is all that the
 * tables don't lead to. The header says that the disk was in use, at which
 * Hercules works it out for itself when it next opens the disk.
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "bunzip2.h"
#include "cckd.h"
#include "zlib.h"

#define SECTOR 512
#define TRACKS 256             /* to a second table */
#define TABLE (TRACKS * 8)     /* its size */
#define HOME 5                 /* bytes before a track's count of record 0 */
#define LARGEST 65535          /* of a track, and what is stored of one */
#define EMPTY 0u               /* in the first table: tracks with nothing */
#define ELSEWHERE 0xffffffffu  /* in the first table: in the disk before this one */

/* The second header, after the first. */
enum {
	OPTIONS = 3, FIRST_N = 4, SECOND_N = 8, SIZE = 12, USED = 16, FREE_AT = 20, FREE_ALL = 24,
	FREE_LARGEST = 28, FREE_N = 32, FREE_IN = 36, CYLINDERS = 40, NULL_KIND = 44
};
#define IN_USE 0x80            /* of OPTIONS */
#define BIG_ENDIAN_FILE 0x02

struct place {
	uint32_t at, n;
};

struct places {
	struct place *p;
	unsigned n, room;
};

struct second {
	uint8_t *entries;          /* as in the file; NULL: tracks with nothing */
	int changed;
};

struct cckd {
	FILE *f;
	int writable;
	uint8_t head[CCKD_HEADERS];
	unsigned heads, track_size, tracks, cylinders;
	unsigned tables;
	uint32_t *first;           /* the first table */
	struct second *second;
	uint64_t end;              /* of the file */
	struct places free;        /* by place; none next to another */
	struct places old;         /* what the tables on the card still lead to */
	struct places older;       /* what they did until the last save */
	uint8_t *packed, *plain;
	z_stream deflate;
	int changed;
};

static uint32_t get4(const uint8_t *p)
{
	return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t) p[3] << 24;
}

static void put4(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t) v;
	p[1] = (uint8_t) (v >> 8);
	p[2] = (uint8_t) (v >> 16);
	p[3] = (uint8_t) (v >> 24);
}

static unsigned get2(const uint8_t *p)
{
	return p[0] | p[1] << 8;
}

static void put2(uint8_t *p, unsigned v)
{
	p[0] = (uint8_t) v;
	p[1] = (uint8_t) (v >> 8);
}

int cckd_look(const uint8_t *head, unsigned *cylinders, const char **why)
{
	const uint8_t *h = head + SECTOR;
	unsigned heads = get4(head + 8), tracks;
	if (memcmp(head, "CKD_C064", 8) == 0) {
		*why = "of the 64 bit kind: convert it with Hercules's cckd642ckd";
		return -1;
	}
	if (memcmp(head, "CKD_S370", 8) == 0 || memcmp(head, "CKD_S064", 8) == 0) {
		*why = "a shadow file: merge it with Hercules (sf-)";
		return -1;
	}
	if (memcmp(head, "CKD_C370", 8) != 0)
		return 0;
	*why = "compressed, and damaged: check it with Hercules's cckdcdsk";
	*cylinders = get4(h + CYLINDERS);
	if (h[OPTIONS] & BIG_ENDIAN_FILE) {
		*why = "compressed, from another kind of computer: convert it with Hercules's cckdswap";
		return -1;
	}
	if (heads == 0 || heads > 256 || *cylinders == 0 || *cylinders > 65535
	    || get4(head + 12) < 1024 || get4(head + 12) > LARGEST || get4(h + SECOND_N) != TRACKS)
		return -1;
	tracks = heads * *cylinders;
	return get4(h + FIRST_N) >= (tracks + TRACKS - 1) / TRACKS && get4(h + FIRST_N) <= 65536 ? 1 : -1;
}

/* ---- The file --------------------------------------------------------------- */

static int read_at(struct cckd *c, uint32_t at, void *to, size_t n)
{
	return fseek(c->f, (long) at, SEEK_SET) == 0 && fread(to, 1, n, c->f) == n;
}

static int write_at(struct cckd *c, uint32_t at, const void *from, size_t n)
{
	return fseek(c->f, (long) at, SEEK_SET) == 0 && fwrite(from, 1, n, c->f) == n;
}

static int sync_file(struct cckd *c)
{
	int fd = fileno(c->f);
	if (fflush(c->f) != 0)
		return 0;
	return fd < 0 || fsync(fd) == 0;     /* a test's file is in memory */
}

/* ---- What is free ----------------------------------------------------------- */

static int add_place(struct places *list, uint32_t at, uint32_t n)
{
	if (n == 0)
		return 1;
	if (list->n == list->room) {
		unsigned room = list->room * 2 + 256;
		struct place *p = realloc(list->p, room * sizeof *p);
		if (p == NULL)
			return 0;
		list->p = p;
		list->room = room;
	}
	list->p[list->n].at = at;
	list->p[list->n++].n = n;
	return 1;
}

static int by_place(const void *a, const void *b)
{
	const struct place *x = a, *y = b;
	return x->at < y->at ? -1 : x->at > y->at;
}

/* Puts the free places in order, and those together that touch. */
static void tidy(struct places *list)
{
	unsigned i, n = 0;
	if (list->n < 2)
		return;
	qsort(list->p, list->n, sizeof list->p[0], by_place);
	for (i = 1; i < list->n; i++) {
		if ((uint64_t) list->p[n].at + list->p[n].n == list->p[i].at)
			list->p[n].n += list->p[i].n;
		else
			list->p[++n] = list->p[i];
	}
	list->n = n + 1;
}

/* Finds a place for N bytes; TAKEN are its own from then on. Returns 0 when the
   file would be too long. What is left over of a place, if it is too little to
   be of use, goes with it. */
static uint32_t take(struct cckd *c, uint32_t n, uint32_t *taken)
{
	enum { SCRAP = 32 };
	unsigned i;
	*taken = n;
	for (i = 0; i < c->free.n; i++) {
		struct place *p = &c->free.p[i];
		uint32_t at = p->at;
		if (p->n < n)
			continue;
		if (p->n - n <= SCRAP && p->n <= LARGEST) {
			*taken = p->n;
			memmove(p, p + 1, (c->free.n - i - 1) * sizeof *p);
			c->free.n--;
		} else {
			p->at += n;
			p->n -= n;
		}
		return at;
	}
	if (c->end + n > 0xffffffffu)      /* also a FAT32 card's limit */
		return 0;
	c->end += n;
	return (uint32_t) (c->end - n);
}

/* It was never on the card, or it wasn't written. */
static void give_back(struct cckd *c, uint32_t at, uint32_t n)
{
	if (add_place(&c->free, at, n))
		tidy(&c->free);
}

/* ---- Tracks ----------------------------------------------------------------- */

static uint8_t *entry(struct cckd *c, unsigned track)
{
	struct second *s = &c->second[track / TRACKS];
	return s->entries != NULL ? s->entries + track % TRACKS * 8 : NULL;
}

/* What an entry takes of the file. */
static uint32_t entry_size(const uint8_t *e)
{
	unsigned length = get2(e + 4), size = get2(e + 6);
	return size > length ? size : length;
}

static void home_address(const struct cckd *c, unsigned track, uint8_t *to)
{
	unsigned cylinder = track / c->heads, head = track % c->heads;
	to[0] = 0;
	to[1] = (uint8_t) (cylinder >> 8);
	to[2] = (uint8_t) cylinder;
	to[3] = (uint8_t) (head >> 8);
	to[4] = (uint8_t) head;
}

/* A track with nothing on it, of one of three kinds: with record 0 and an end
   of file, record 0 alone, or Linux's twelve blocks. Returns its length. */
static unsigned empty_track(const struct cckd *c, unsigned track, int kind, uint8_t *to)
{
	unsigned at = HOME + 16, record;
	memset(to, 0, c->track_size);
	home_address(c, track, to);
	memcpy(to + HOME, to + 1, 4);
	to[HOME + 7] = 8;
	for (record = 1; record <= (kind == 0 ? 1u : kind == 2 ? 12u : 0u); record++) {
		unsigned length = kind == 2 ? 4096 : 0;
		if (at + 8 + length + 8 > c->track_size)
			break;
		memcpy(to + at, to + 1, 4);
		to[at + 4] = (uint8_t) record;
		to[at + 6] = (uint8_t) (length >> 8);
		to[at + 7] = (uint8_t) length;
		at += 8 + length;
	}
	memset(to + at, 0xff, 8);
	return at + 8;
}

/* How much of a track is used: to the eight bytes FF after its last record, or
   all of it if they aren't there. */
unsigned cckd_track_length(const struct cckd *c, const uint8_t *track)
{
	static const uint8_t end[8] = {255, 255, 255, 255, 255, 255, 255, 255};
	unsigned at = HOME;
	while (at + 8 <= c->track_size) {
		const uint8_t *count = track + at;
		if (memcmp(count, end, 8) == 0)
			return at + 8;
		at += 8 + count[5] + (count[6] << 8 | count[7]);
	}
	return c->track_size;
}

static int read_track(struct cckd *c, unsigned track, uint8_t *to)
{
	const uint8_t *e = entry(c, track);
	uint32_t at = e != NULL ? get4(e) : 0;
	unsigned length = e != NULL ? get2(e + 4) : c->head[SECTOR + NULL_KIND], room = c->track_size - HOME;
	uint8_t home[HOME];
	uLongf size = room;
	long got;
	if (at == 0) {
		empty_track(c, track, (int) length, to);
		return 1;
	}
	home_address(c, track, home);
	if (length < HOME || !read_at(c, at, c->packed, length) || memcmp(c->packed + 1, home + 1, 4) != 0)
		return 0;
	length -= HOME;
	switch (c->packed[0]) {
	case 0:
		if (length > room)
			return 0;
		memcpy(to + HOME, c->packed + HOME, length);
		size = length;
		break;
	case 1:
		if (uncompress(to + HOME, &size, c->packed + HOME, length) != Z_OK)
			return 0;
		break;
	case 2:
		got = bunzip2(c->packed + HOME, length, to + HOME, room);
		if (got < 0)
			return 0;
		size = (uLongf) got;
		break;
	default:
		return 0;
	}
	memcpy(to, home, HOME);
	memset(to + HOME + size, 0, room - size);
	return 1;
}

static int write_track(struct cckd *c, unsigned track, const uint8_t *from)
{
	struct second *s = &c->second[track / TRACKS];
	uint8_t *e;
	uint32_t at = 0, taken = 0;
	unsigned length = cckd_track_length(c, from), n;
	if (s->entries == NULL) {
		unsigned i, kind = c->head[SECTOR + NULL_KIND];
		s->entries = calloc(1, TABLE);
		if (s->entries == NULL)
			return 0;
		for (i = 0; i < TRACKS; i++) {
			put2(s->entries + i * 8 + 4, kind);
			put2(s->entries + i * 8 + 6, kind);
		}
	}
	e = entry(c, track);
	n = empty_track(c, track, 0, c->plain);
	if (length == n && memcmp(c->plain, from, n) == 0) {
		if (get4(e) == 0 && get2(e + 4) == 0)
			return 1;
		length = 0;
	} else {
		home_address(c, track, c->packed);
		deflateReset(&c->deflate);
		c->deflate.next_in = (Bytef *) (uintptr_t) (from + HOME);
		c->deflate.avail_in = length - HOME;
		c->deflate.next_out = c->packed + HOME;
		c->deflate.avail_out = length - HOME - 1;     /* or it is no gain */
		if (deflate(&c->deflate, Z_FINISH) == Z_STREAM_END) {
			c->packed[0] = 1;
			length = HOME + (unsigned) c->deflate.total_out;
		} else {
			memcpy(c->packed + HOME, from + HOME, length - HOME);
		}
		at = take(c, length, &taken);
		if (at == 0)
			return 0;
		if (!write_at(c, at, c->packed, length)) {
			clearerr(c->f);
			give_back(c, at, taken);
			return 0;
		}
	}
	if (get4(e) != 0 && !add_place(&c->old, get4(e), entry_size(e))) {
		if (at != 0)
			give_back(c, at, taken);
		return 0;
	}
	put4(e, at);
	put2(e + 4, length);
	put2(e + 6, taken);
	s->changed = 1;
	c->changed = 1;
	return 1;
}

/* ---- The disk ----------------------------------------------------------------- */

uint64_t cckd_size(const struct cckd *c)
{
	return SECTOR + (uint64_t) c->tracks * c->track_size;
}

size_t cckd_read(struct cckd *c, uint64_t at, void *to, size_t n)
{
	uint8_t *out = to;
	size_t done = 0;
	while (done < n) {
		uint64_t from = at + done;
		size_t part;
		if (from < SECTOR) {
			part = SECTOR - (size_t) from;
			if (part > n - done)
				part = n - done;
			memcpy(c->plain, c->head, SECTOR);
			memcpy(c->plain, "CKD_P370", 8);
			memcpy(out + done, c->plain + from, part);
		} else {
			unsigned track = (unsigned) ((from - SECTOR) / c->track_size);
			size_t inside = (size_t) ((from - SECTOR) % c->track_size);
			if (track >= c->tracks)
				break;
			part = c->track_size - inside;
			if (part > n - done)
				part = n - done;
			if (part == c->track_size) {
				if (!read_track(c, track, out + done))
					break;
			} else {
				if (!read_track(c, track, c->plain))
					break;
				memcpy(out + done, c->plain + inside, part);
			}
		}
		done += part;
	}
	return done;
}

size_t cckd_write(struct cckd *c, uint64_t at, const void *from, size_t n)
{
	size_t done = 0;
	if (!c->writable || at < SECTOR || (at - SECTOR) % c->track_size != 0 || n % c->track_size != 0)
		return 0;
	for (; done < n; done += c->track_size) {
		uint64_t track = (at + done - SECTOR) / c->track_size;
		if (track >= c->tracks || !write_track(c, (unsigned) track, (const uint8_t *) from + done))
			break;
	}
	return done;
}

int cckd_save(struct cckd *c)
{
	uint8_t *h = c->head + SECTOR;
	uint8_t place[4];
	uint64_t used;
	unsigned i;
	if (!c->changed)
		return 0;
	for (i = 0; i < c->tables; i++) {
		struct second *s = &c->second[i];
		uint32_t at, taken;
		if (s->changed != 1)
			continue;
		at = take(c, TABLE, &taken);
		if (at == 0)
			return -1;
		/* A table's size is always the same: the rest stays free. */
		if (taken > TABLE)
			give_back(c, at + TABLE, taken - TABLE);
		if (!write_at(c, at, s->entries, TABLE)) {
			clearerr(c->f);
			give_back(c, at, TABLE);
			return -1;
		}
		if (c->first[i] != EMPTY && !add_place(&c->old, c->first[i], TABLE)) {
			give_back(c, at, TABLE);
			return -1;
		}
		c->first[i] = at;
		s->changed = 2;            /* and its place is to be written */
	}
	if (!sync_file(c))
		return -1;
	/* So is the last save's first table: what it no longer leads to can be used. */
	for (i = 0; i < c->older.n; i++)
		add_place(&c->free, c->older.p[i].at, c->older.p[i].n);
	c->older.n = 0;
	tidy(&c->free);
	used = c->end;
	for (i = 0; i < c->free.n; i++)
		used -= c->free.p[i].n;
	for (i = 0; i < c->old.n; i++)
		used -= c->old.p[i].n;
	h[OPTIONS] |= IN_USE;
	put4(h + SIZE, (uint32_t) c->end);
	put4(h + USED, (uint32_t) used);
	put4(h + FREE_AT, 0);
	put4(h + FREE_ALL, (uint32_t) (c->end - used));
	put4(h + FREE_LARGEST, 0);
	put4(h + FREE_N, 0);
	put4(h + FREE_IN, 0);
	if (!write_at(c, SECTOR, h, SECTOR)) {
		clearerr(c->f);
		return -1;
	}
	for (i = 0; i < c->tables; i++) {
		if (c->second[i].changed != 2)
			continue;
		put4(place, c->first[i]);
		if (!write_at(c, CCKD_HEADERS + i * 4, place, 4)) {
			clearerr(c->f);
			return -1;
		}
	}
	if (fflush(c->f) != 0) {
		clearerr(c->f);
		return -1;
	}
	for (i = 0; i < c->tables; i++)
		c->second[i].changed = 0;
	{
		struct places p = c->older;    /* it is empty */
		c->older = c->old;
		c->old = p;
	}
	c->changed = 0;
	return 0;
}

/* ---- Opening it ----------------------------------------------------------------- */

/* What is free: all between the places that are used. Returns 0 if two are the
   same or one isn't in the file. */
static int find_free(struct cckd *c)
{
	struct places used = {NULL, 0, 0};
	uint64_t at = CCKD_HEADERS + (uint64_t) c->tables * 4;
	unsigned i, j;
	int ok = 1;
	for (i = 0; i < c->tables; i++) {
		const uint8_t *e = c->second[i].entries;
		if (e == NULL)
			continue;
		ok = ok && add_place(&used, c->first[i], TABLE);
		for (j = 0; j < TRACKS; j++, e += 8)
			if (get4(e) != 0)
				ok = ok && add_place(&used, get4(e), entry_size(e));
	}
	if (ok && used.n > 0)
		qsort(used.p, used.n, sizeof used.p[0], by_place);
	for (i = 0; ok && i < used.n; i++) {
		if (used.p[i].at < at || (uint64_t) used.p[i].at + used.p[i].n > c->end)
			ok = 0;
		else
			ok = add_place(&c->free, (uint32_t) at, (uint32_t) (used.p[i].at - at));
		at = (uint64_t) used.p[i].at + used.p[i].n;
	}
	if (ok && c->end > at)
		ok = add_place(&c->free, (uint32_t) at, (uint32_t) (c->end - at));
	free(used.p);
	return ok;
}

struct cckd *cckd_open(FILE *f, uint64_t size, int writable, const char **why)
{
	struct cckd *c = calloc(1, sizeof *c);
	uint8_t *table = NULL;
	unsigned i;
	if (c == NULL) {
		*why = "not enough memory";
		return NULL;
	}
	c->f = f;
	c->writable = writable;
	c->end = size;
	*why = "compressed, and damaged: check it with Hercules's cckdcdsk";
	if (size > 0xffffffffu || !read_at(c, 0, c->head, sizeof c->head)
	    || cckd_look(c->head, &c->cylinders, why) != 1)
		goto bad;
	c->heads = get4(c->head + 8);
	c->track_size = get4(c->head + 12);
	c->tracks = c->heads * c->cylinders;
	c->tables = get4(c->head + SECTOR + FIRST_N);
	c->first = calloc(c->tables, sizeof c->first[0]);
	c->second = calloc(c->tables, sizeof c->second[0]);
	c->packed = malloc(LARGEST + 1);
	c->plain = malloc(LARGEST + 1);
	table = malloc((size_t) c->tables * 4);
	if (c->first == NULL || c->second == NULL || c->packed == NULL || c->plain == NULL || table == NULL
	    || deflateInit(&c->deflate, 1) != Z_OK) {
		*why = "not enough memory";
		goto bad;
	}
	if (!read_at(c, CCKD_HEADERS, table, (size_t) c->tables * 4))
		goto bad;
	for (i = 0; i < c->tables; i++) {
		c->first[i] = get4(table + i * 4);
		if (c->first[i] == EMPTY)
			continue;
		if (c->first[i] == ELSEWHERE) {
			*why = "a shadow file: merge it with Hercules (sf-)";
			goto bad;
		}
		c->second[i].entries = malloc(TABLE);
		if (c->second[i].entries == NULL) {
			*why = "not enough memory";
			goto bad;
		}
		if (!read_at(c, c->first[i], c->second[i].entries, TABLE))
			goto bad;
	}
	if (!find_free(c))
		goto bad;
	free(table);
	return c;
bad:
	free(table);
	cckd_close(c);
	return NULL;
}

void cckd_close(struct cckd *c)
{
	unsigned i;
	if (c == NULL)
		return;
	if (c->second != NULL)
		for (i = 0; i < c->tables; i++)
			free(c->second[i].entries);
	if (c->deflate.state != NULL)
		deflateEnd(&c->deflate);
	free(c->first);
	free(c->second);
	free(c->packed);
	free(c->plain);
	free(c->free.p);
	free(c->old.p);
	free(c->older.p);
	free(c);
}
