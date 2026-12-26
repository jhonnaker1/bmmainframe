/*
 * diskcache_test.c - random reads and writes of two "disks" through the
 * track cache (src/port/diskcache.c), against what is really on them.
 *
 * This file is part of BMMainframe. See LICENSE for licensing details.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/port/diskcache.h"

#define TRACKS 90
static const size_t track[2] = {19456, 56832};
static uint8_t *disk[2], buf[4 * 56832];

static int run(size_t slots, unsigned long *hits)
{
	FILE *f[2] = {stdin, stdout};       /* only told apart */
	void *m = malloc(slots * DISKCACHE_SLOT + 100);
	unsigned long asked, found, before;
	unsigned mb;
	int i;
	diskcache_init(m, slots * DISKCACHE_SLOT + 100);
	diskcache_stats(&asked, &before, &mb);
	for (i = 0; i < 60000; i++) {
		int d = rand() & 1, what = rand() % 1000;
		int t = rand() % (rand() & 1 ? TRACKS - 3 : 8), n = rand() % 3 + 1;
		size_t k;
		long at = 512 + (long) (t * track[d]);
		uint8_t *real = disk[d] + t * track[d];
		if (what == 0) {
			diskcache_forget(f[d]);
			/* changed while it was away */
			real[rand() % track[d]] ^= 0x55;
		} else if (what < 250) {
			for (k = 0; k < n * track[d]; k += 997)
				real[k] = (uint8_t) rand();
			diskcache_write(f[d], at, real, n * track[d]);
		} else if (diskcache_read(f[d], at, buf, track[d])) {
			if (memcmp(buf, real, track[d]) != 0) {
				printf("wrong: %zu slots, step %d, disk %d, track %d\n", slots, i, d, t);
				return 1;
			}
		} else {
			diskcache_add(f[d], at, real, track[d]);
		}
	}
	diskcache_stats(&asked, &found, &mb);
	*hits = found - before;
	diskcache_init(NULL, 0);
	free(m);
	return 0;
}

int main(void)
{
	static const size_t sizes[] = {0, 1, 2, 3, 17, 100, 400};
	unsigned long hits, last = 0;
	size_t i;
	disk[0] = calloc(TRACKS, track[0]);
	disk[1] = calloc(TRACKS, track[1]);
	for (i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
		if (run(sizes[i], &hits))
			return 1;
		if ((sizes[i] < 2 && hits != 0) || (sizes[i] >= 2 && hits <= last)) {
			printf("wrong: %zu slots, found %lu, fewer before: %lu\n", sizes[i], hits, last);
			return 1;
		}
		last = hits;
	}
	printf("disk cache: OK\n");
	return 0;
}
