/*
 * tapefile_test.c - tests src/port/tapefile.c on the PC.
 *
 *   tapefile_test FOLDER       writes tapes there and reads them back
 *   tapefile_test -d FILE      the tape's blocks: length and CRC-32, "mark"
 *   tapefile_test -m FILE VOLSER   makes a new tape
 *   tapefile_test -v FILE      its volume serial number
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../../src/port/tapefile.h"
#include "zlib.h"

static uint8_t data[TAPE_BLOCK], back[TAPE_BLOCK];

#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

/* Block I: some that compress well, some not at all. */
static unsigned make(int i)
{
	static const unsigned sizes[] = {80, 1, 65535, 32760, 18, 4096};
	unsigned n = sizes[i % 6], k;
	uint32_t r = (uint32_t) i * 2654435761u + 1;
	for (k = 0; k < n; k++) {
		r = r * 1664525u + 1013904223u;
		data[k] = (uint8_t) (i & 1 ? r >> 24 : i + k / 100);
	}
	return n;
}

static void same(struct tape *t, int i, int backwards)
{
	unsigned n, want;
	CHECK((backwards ? tape_read_back(t, back, &n) : tape_read(t, back, &n)) == TAPE_OK);
	want = make(i);
	CHECK(n == want && memcmp(back, data, n) == 0);
}

static void test(const char *folder, const char *name)
{
	char path[600], volser[7];
	struct tape t;
	int ro, i;
	unsigned n;
	struct stat st;
	snprintf(path, sizeof path, "%s/%s", folder, name);
	remove(path);
	CHECK(tape_make(path, "TOOLONG") != NULL && tape_make(path, "A B") != NULL);
	CHECK(tape_make(path, "BMMF01") == NULL);
	CHECK(tape_make(path, "BMMF01") != NULL);        /* it is there now */
	tape_volser(path, volser);
	CHECK(strcmp(volser, "BMMF01") == 0);
	CHECK(tape_open(&t, path, &ro) == NULL && !ro);
	CHECK(tape_at_start(&t) && tape_read_back(&t, NULL, &n) == TAPE_START);
	/* Two files of blocks. */
	for (i = 0; i < 40; i++) {
		if (i == 20)
			CHECK(tape_write(&t, NULL, 0) == TAPE_OK);
		n = make(i);
		CHECK(tape_write(&t, data, n) == TAPE_OK);
	}
	CHECK(tape_write(&t, NULL, 0) == TAPE_OK && tape_write(&t, NULL, 0) == TAPE_OK);
	CHECK(tape_read(&t, back, &n) == TAPE_END);
	/* Backwards, and forwards again. */
	CHECK(tape_read_back(&t, back, &n) == TAPE_MARK && tape_read_back(&t, NULL, &n) == TAPE_MARK);
	for (i = 39; i >= 0; i--) {
		same(&t, i, 1);
		if (i == 20)
			CHECK(tape_read_back(&t, back, &n) == TAPE_MARK);
	}
	CHECK(tape_at_start(&t));
	CHECK(tape_close(&t) == 0 && tape_open(&t, path, &ro) == NULL);
	for (i = 0; i < 40; i++) {
		if (i == 20)
			CHECK(tape_read(&t, NULL, &n) == TAPE_MARK);
		same(&t, i, 0);
	}
	/* Writing in the middle: what came after is gone, also when it goes back
	   over what it just wrote. */
	tape_rewind(&t);
	same(&t, 0, 0);
	n = make(7);
	CHECK(tape_write(&t, data, n) == TAPE_OK);
	n = make(8);
	CHECK(tape_write(&t, data, n) == TAPE_OK && tape_read_back(&t, NULL, &n) == TAPE_OK);
	n = make(9);
	CHECK(tape_write(&t, data, n) == TAPE_OK && tape_read(&t, back, &n) == TAPE_END);
	same(&t, 9, 1);
	same(&t, 7, 1);
	same(&t, 0, 1);
	CHECK(tape_read_back(&t, NULL, &n) == TAPE_START);
	CHECK(tape_close(&t) == 0);
	/* Not a tape, and a damaged one. */
	CHECK(stat(path, &st) == 0 && truncate(path, st.st_size - 5) == 0);
	CHECK(tape_open(&t, path, &ro) == NULL);
	same(&t, 0, 0);
	same(&t, 7, 0);
	CHECK(tape_read(&t, back, &n) == TAPE_BAD && tape_close(&t) == 0);
	{
		FILE *f = fopen(path, "wb");
		CHECK(f != NULL && fputs("//JOB JOB (1)\n", f) >= 0 && fclose(f) == 0);
		CHECK(tape_open(&t, path, &ro) != NULL);
		f = fopen(path, "wb");           /* nothing was ever on it */
		CHECK(f != NULL && fclose(f) == 0 && tape_open(&t, path, &ro) == NULL);
		CHECK(tape_read(&t, back, &n) == TAPE_END && tape_close(&t) == 0);
	}
	remove(path);
}

static int dump(const char *path)
{
	struct tape t;
	int ro;
	unsigned n, blocks = 0;
	enum tape_result r;
	const char *why = tape_open(&t, path, &ro);
	if (why != NULL) {
		printf("%s\n", why);
		return 1;
	}
	while ((r = tape_read(&t, data, &n)) == TAPE_OK || r == TAPE_MARK) {
		if (r == TAPE_OK)
			printf("%u %08lx\n", n, crc32(0, data, n));
		else
			printf("mark\n");
		blocks++;
	}
	printf("%s\n", r == TAPE_END ? "end" : "bad");
	while (tape_read_back(&t, data, &n) != TAPE_START && blocks > 0)
		blocks--;
	return r != TAPE_END || blocks != 0 || !tape_at_start(&t);
}

int main(int argc, char **argv)
{
	if (argc == 3 && strcmp(argv[1], "-d") == 0)
		return dump(argv[2]);
	if (argc == 4 && strcmp(argv[1], "-m") == 0)
		return tape_make(argv[2], argv[3]) != NULL;
	if (argc == 3 && strcmp(argv[1], "-v") == 0) {
		char volser[7];
		tape_volser(argv[2], volser);
		printf("%s\n", volser);
		return 0;
	}
	if (argc != 2)
		return 2;
	test(argv[1], "test.aws");
	test(argv[1], "test.het");
	return 0;
}
