/*
 * cckd_test.c - tests src/port/cckd.c: a compressed disk is written to at
 * random, and what is on the card is looked at as if the Pi had been switched
 * off at any moment: each write since the last sync may or may not be there.
 * With "cckd_test DISK [UNPACKED]" it reads a disk of Hercules's instead, and
 * compares it with the one dasdcopy made; with "cckd_test -w DISK SEED" it
 * changes one, with what "cckd_test -c DISK SEED" then checks.
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* cckd.c's writes are noted, and its syncs. */
static size_t noted_write(const void *p, size_t size, size_t n, FILE *f);
static int noted_sync(int fd);
#define fwrite noted_write
#define fsync noted_sync
#define fileno(f) 0               /* a file in memory has none */
#include "../../src/port/cckd.c"
#undef fwrite
#undef fsync
#undef fileno

#define HEADS 5
#define CYLS 200
#define TSIZE 7680
#define ALL (HEADS * CYLS)

static struct note { long at; size_t n; uint8_t *data; } notes[4096];
static int note_n, noting, full;
static uint8_t *card;          /* what is surely on it */
static size_t card_n;

static void put_on(uint8_t *disk, size_t *n, const struct note *w)
{
	memcpy(disk + w->at, w->data, w->n);
	if ((size_t) w->at + w->n > *n)
		*n = (size_t) w->at + w->n;
}

static size_t noted_write(const void *p, size_t size, size_t n, FILE *f)
{
	if (full)
		return 0;
	if (noting) {
		struct note *w = &notes[note_n++];
		if (note_n == 4096)
			abort();
		w->at = ftell(f);
		w->n = size * n;
		w->data = malloc(w->n);
		memcpy(w->data, p, w->n);
	}
	return fwrite(p, size, n, f);
}

static void check_card(const uint8_t *before, const uint8_t *after, int writes);
/* What the card can have: the last save's end may not be on it yet. */
static uint8_t *older_state, *saved_state;

static int noted_sync(int fd)
{
	int i;
	(void) fd;
	if (noting)
		check_card(older_state, saved_state, note_n);
	for (i = 0; i < note_n; i++) {
		put_on(card, &card_n, &notes[i]);
		free(notes[i].data);
	}
	note_n = 0;
	return 0;
}

static unsigned seed = 1;

static unsigned rnd(unsigned n)
{
	seed = seed * 1103515245u + 12345u;
	return (seed >> 8) % n;
}

/* A track with records of any length, and nothing after its end. */
static void make_track(uint8_t *t, unsigned track, unsigned heads, unsigned size, int kind)
{
	unsigned at = 21, record = 1;
	memset(t, 0, size);
	t[1] = (uint8_t) (track / heads >> 8);
	t[2] = (uint8_t) (track / heads);
	t[4] = (uint8_t) (track % heads);
	memcpy(t + 5, t + 1, 4);
	t[12] = 8;
	while (kind != 0 && at + 8 + 8 + 8 < size) {
		unsigned n = rnd(kind == 1 ? 600 : size), i;
		if (n > size - at - 16)
			n = size - at - 16;
		memcpy(t + at, t + 1, 4);
		t[at + 4] = (uint8_t) record++;
		t[at + 6] = (uint8_t) (n >> 8);
		t[at + 7] = (uint8_t) n;
		for (i = 0; i < n; i++)
			t[at + 8 + i] = (uint8_t) (kind == 1 ? 0x40 + rnd(2) : rnd(256));
		at += 8 + n;
		if (rnd(6) == 0)
			break;
	}
	if (kind == 0) {
		memcpy(t + at, t + 1, 4);
		t[at + 4] = 1;
		at += 8;
	}
	memset(t + at, 0xff, 8);
}

static uint8_t *image(struct cckd *c)
{
	uint8_t *all = malloc(ALL * TSIZE);
	if (cckd_read(c, 512, all, ALL * TSIZE) != ALL * TSIZE) {
		printf("it can't be read\n");
		exit(1);
	}
	return all;
}

static int same_track(const uint8_t *a, const uint8_t *b, unsigned t)
{
	return memcmp(a + t * TSIZE, b + t * TSIZE, TSIZE) == 0;
}

/* The Pi was switched off: is each table's part from before or after a save? */
static void check_card(const uint8_t *before, const uint8_t *after, int writes)
{
	uint8_t *disk = malloc(16 << 20), *all;
	size_t n = card_n;
	const char *why = "";
	struct cckd *c;
	FILE *f;
	unsigned i, t;
	memcpy(disk, card, card_n);
	for (i = 0; i < (unsigned) writes; i++)
		if (rnd(3) != 0)
			put_on(disk, &n, &notes[i]);
	f = fmemopen(disk, n, "rb");
	c = cckd_open(f, n, 0, &why);
	if (c == NULL) {
		printf("switched off, it can't be opened: %s\n", why);
		exit(1);
	}
	all = image(c);
	for (t = 0; t < ALL; t += 256) {
		unsigned end = t + 256 < ALL ? t + 256 : ALL, k;
		for (k = t; k < end && same_track(all, before, k); k++)
			;
		if (k == end)
			continue;
		for (k = t; k < end && same_track(all, after, k); k++)
			;
		if (k != end) {
			printf("switched off, track %u is wrong\n", k);
			exit(1);
		}
	}
	free(all);
	cckd_close(c);
	fclose(f);
	free(disk);
}

/* A disk of Hercules's. */
static int real_disk(int argc, char **argv)
{
	int write = strcmp(argv[1], "-w") == 0, check = strcmp(argv[1], "-c") == 0;
	const char *path = argv[write || check ? 2 : 1], *why = "";
	FILE *f = fopen(path, write ? "rb+" : "rb"), *plain = NULL;
	struct stat st;
	struct cckd *c;
	unsigned t, wrong = 0;
	uint8_t *a = malloc(65536), *b = malloc(65536);
	if (f == NULL || fstat(fileno(f), &st) != 0)
		return 2;
	c = cckd_open(f, (uint64_t) st.st_size, write, &why);
	if (c == NULL) {
		printf("%s: %s\n", path, why);
		return 1;
	}
	if (write || check) {
		seed = (unsigned) atoi(argv[3]);
		for (t = 0; t < 400; t++) {
			unsigned track = t * 7 % c->tracks;
			make_track(a, track, c->heads, c->track_size, (int) rnd(3));
			if (write && cckd_write(c, 512 + (uint64_t) track * c->track_size, a, c->track_size) != c->track_size)
				return 1;
			if (write && t % 50 == 49 && cckd_save(c) != 0)
				return 1;
			if (check && (cckd_read(c, 512 + (uint64_t) track * c->track_size, b, c->track_size) != c->track_size
			              || memcmp(a, b, c->track_size) != 0))
				wrong++;
		}
	} else {
		if (argc > 2 && (plain = fopen(argv[2], "rb")) == NULL)
			return 2;
		if (plain != NULL)
			fseek(plain, 512, SEEK_SET);
		for (t = 0; t < c->tracks; t++) {
			if (cckd_read(c, 512 + (uint64_t) t * c->track_size, a, c->track_size) != c->track_size)
				wrong++;
			else if (plain != NULL && (fread(b, 1, c->track_size, plain) != c->track_size
			                           || memcmp(a, b, cckd_track_length(c, a)) != 0))
				wrong++;
		}
	}
	printf("%s: %u tracks, %u wrong\n", path, c->tracks, wrong);
	cckd_close(c);
	return fclose(f) != 0 || wrong != 0;
}

int main(int argc, char **argv)
{
	uint8_t *now = malloc(ALL * TSIZE), *p;
	uint8_t *space = calloc(1, 16 << 20), *h = space + 512;
	const char *why = "";
	struct cckd *c;
	FILE *f;
	int round, cuts = 0;
	unsigned t;
	size_t most = 0;
	if (argc > 1)
		return real_disk(argc, argv);
	card = calloc(1, 16 << 20);
	memcpy(space, "CKD_C370", 8);
	put4(space + 8, HEADS);
	put4(space + 12, TSIZE);
	put4(h + FIRST_N, (ALL + 255) / 256);
	put4(h + SECOND_N, 256);
	put4(h + CYLINDERS, CYLS);
	card_n = 1024 + 4 * ((ALL + 255) / 256);
	memcpy(card, space, card_n);
	f = fmemopen(space, 16 << 20, "rb+");
	c = cckd_open(f, card_n, 1, &why);
	if (c == NULL) {
		printf("%s\n", why);
		return 1;
	}
	for (t = 0; t < ALL; t++)
		make_track(now + t * TSIZE, t, HEADS, TSIZE, 0);
	p = image(c);
	if (memcmp(p, now, ALL * TSIZE) != 0) {
		printf("an empty disk isn't\n");
		return 1;
	}
	free(p);
	older_state = malloc(ALL * TSIZE);
	saved_state = malloc(ALL * TSIZE);
	memcpy(older_state, now, ALL * TSIZE);
	memcpy(saved_state, now, ALL * TSIZE);
	noting = 1;
	for (round = 0; round < 400; round++) {
		unsigned writes = rnd(12), i;
		size_t used = 0;
		for (i = 0; i < writes; i++) {
			/* Some are written again and again, as a system's are. */
			unsigned track = rnd(2) ? rnd(ALL) : rnd(20) * 13;
			make_track(now + track * TSIZE, track, HEADS, TSIZE, (int) rnd(3));
			full = rnd(30) == 0;
			if (cckd_write(c, 512 + track * TSIZE, now + track * TSIZE, TSIZE) != TSIZE) {
				full = 0;
				if (cckd_write(c, 512 + track * TSIZE, now + track * TSIZE, TSIZE) != TSIZE)
					return 1;
			}
			full = 0;
		}
		check_card(older_state, saved_state, note_n);
		if (rnd(10) == 0) {
			full = 1;
			cckd_save(c);
			full = 0;
		}
		if (cckd_save(c) != 0) {
			printf("it can't be saved\n");
			return 1;
		}
		/* (An empty track written to an empty one changes nothing, nor syncs.) */
		if (memcmp(saved_state, now, ALL * TSIZE) != 0) {
			memcpy(older_state, saved_state, ALL * TSIZE);
			memcpy(saved_state, now, ALL * TSIZE);
		}
		for (i = 0; i <= (unsigned) note_n; i++, cuts++)
			check_card(older_state, saved_state, (int) i);
		if (rnd(3) == 0) {
			noted_sync(0);
			memcpy(older_state, saved_state, ALL * TSIZE);
		}
		p = image(c);
		if (memcmp(p, now, ALL * TSIZE) != 0) {
			printf("round %d: it isn't what was written\n", round);
			return 1;
		}
		free(p);
		for (i = 0; i < c->tables; i++)
			used += c->first[i] != 0 ? TABLE : 0;
		for (i = 0; i < ALL; i++)
			used += entry(c, i) != NULL ? get2(entry(c, i) + 4) : 0;
		if (c->end > used * 2 && round > 50 && c->end > most) {
			most = c->end;
			if (c->end > used * 3) {
				printf("it grows: %llu bytes for %zu\n", (unsigned long long) c->end, used);
				return 1;
			}
		}
	}
	cckd_close(c);
	fclose(f);
	printf("compressed disks: ok (switched off %d times)\n", cuts);
	return 0;
}
