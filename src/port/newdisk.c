/*
 * newdisk.c - makes blank disks, in the form Hercules's dasdinit does (CKD, not
 * compressed): every track has its home address and an empty record 0, and
 * the first a program that stops an IPL from it and the volume's label. An
 * operating system's own program (IBCDASDI, ICKDSF) makes the table of
 * contents.
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "newdisk.h"
#include "term3270.h"

#define HEADER 512

static const struct disk_model models[] = {
	{"2311", 0x11, 10, 4096, 203},
	{"2314", 0x14, 20, 7680, 203},
	{"3330", 0x30, 19, 13312, 411},
	{"3330-11", 0x30, 19, 13312, 815},
	{"3340", 0x40, 12, 8704, 349},
	{"3340-70", 0x40, 12, 8704, 698},
	{"3350", 0x50, 30, 19456, 560},
	{"3375", 0x75, 12, 35840, 962},
	{"3380", 0x80, 15, 47616, 886},
	{"3380-E", 0x80, 15, 47616, 1771},
	{"3380-K", 0x80, 15, 47616, 2656},
	{"3390", 0x90, 15, 56832, 1114},
	{"3390-2", 0x90, 15, 56832, 2227},
	{"3390-3", 0x90, 15, 56832, 3340},
};

const struct disk_model *disk_model(int n)
{
	return n >= 0 && n < (int) (sizeof models / sizeof models[0]) ? &models[n] : NULL;
}

unsigned disk_megabytes(const struct disk_model *m)
{
	return (unsigned) (((uint64_t) m->heads * m->track * m->cylinders) >> 20);
}

static uint8_t *text(uint8_t *p, const char *s)
{
	while (*s != '\0')
		*p++ = t3270_from_ascii((unsigned char) *s++);
	return p;
}

/* A record's count, and its key: its data goes after them. */
static uint8_t *record(uint8_t *p, unsigned number, const char *key, unsigned length)
{
	p[4] = (uint8_t) number;       /* the cylinder and head are 0 */
	p[5] = (uint8_t) strlen(key);
	p[6] = (uint8_t) (length >> 8);
	p[7] = (uint8_t) length;
	return text(p + 8, key);
}

static void make_track(uint8_t *p, unsigned size, unsigned cylinder, unsigned head, const char *volser)
{
	uint8_t *data;
	int i;
	memset(p, 0, size);
	p[1] = (uint8_t) (cylinder >> 8);
	p[2] = (uint8_t) cylinder;
	p[4] = (uint8_t) head;
	memcpy(p + 5, p + 1, 4);
	p[12] = 8;                     /* record 0's length */
	p += 21;
	if (cylinder == 0 && head == 0) {
		static const uint8_t wait[24] = {0x00, 0x0a, 0, 0, 0, 0, 0, 0x0f, 0x03, 0, 0, 0, 0, 0, 0, 0x01};
		data = record(p, 1, "IPL1", 24);
		memcpy(data, wait, sizeof wait);
		p = record(data + 24, 2, "IPL2", 144) + 144;
		data = record(p, 3, "VOL1", 80);
		p = data + 80;
		memset(data, 0x40, 80);
		text(text(data, "VOL1"), volser);
		data[10] = 0xc0;
		for (i = 11; i < 16; i++)      /* the table of contents: none yet */
			data[i] = i < 14 ? 0 : 1;
		text(data + 41, "BMMAINFRAME");
	}
	memset(p, 0xff, 8);
}

const char *disk_make(const char *path, const struct disk_model *m, const char *volser,
                      int (*progress)(int percent))
{
	static const char full[] = "The card is full, or can't be written to.";
	uint8_t header[HEADER] = "CKD_P370";
	char temporary[300], serial[7];
	const char *why = NULL;
	unsigned cylinder, head, i;
	struct stat st;
	uint8_t *buffer;
	FILE *f;
	size_t n = strlen(volser);
	if (n < 1 || n > 6)
		return "The volume serial number has to have 1 to 6 characters.";
	for (i = 0; i < n; i++) {
		if (!isalnum((unsigned char) volser[i]) && strchr("@#$-", volser[i]) == NULL)
			return "The volume serial number can only have letters and numbers.";
		serial[i] = (char) toupper((unsigned char) volser[i]);
	}
	serial[n] = '\0';
	if (stat(path, &st) == 0)
		return "There is a file with this name already.";
	/* It gets its name when it is complete. */
	if ((size_t) snprintf(temporary, sizeof temporary, "%s.new", path) >= sizeof temporary)
		return "Its name is too long.";
	buffer = malloc((size_t) m->heads * m->track);
	if (buffer == NULL)
		return "Not enough memory.";
	f = fopen(temporary, "wb");
	if (f == NULL) {
		free(buffer);
		return "Its folder isn't there, or the card can't be written to.";
	}
	setvbuf(f, NULL, _IONBF, 0);   /* a cylinder at a time */
	for (i = 0; i < 4; i++) {
		header[8 + i] = (uint8_t) (m->heads >> 8 * i);
		header[12 + i] = (uint8_t) (m->track >> 8 * i);
	}
	header[16] = m->code;
	if (fwrite(header, 1, sizeof header, f) != sizeof header)
		why = full;
	for (cylinder = 0; why == NULL && cylinder < m->cylinders; cylinder++) {
		for (head = 0; head < m->heads; head++)
			make_track(buffer + (size_t) head * m->track, m->track, cylinder, head, serial);
		if (fwrite(buffer, m->track, m->heads, f) != m->heads)
			why = full;
		else if (progress != NULL && !progress((int) (cylinder * 100 / m->cylinders)))
			why = "Stopped.";
	}
	free(buffer);
	if (fclose(f) != 0 && why == NULL)
		why = full;
	if (why == NULL && rename(temporary, path) != 0)
		why = full;
	if (why != NULL)
		unlink(temporary);
	return why;
}
