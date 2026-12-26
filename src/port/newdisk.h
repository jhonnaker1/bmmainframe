/*
 * newdisk.h - makes blank disks (newdisk.c).
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#ifndef BMMAINFRAME_NEWDISK_H_
#define BMMAINFRAME_NEWDISK_H_

#ifdef __cplusplus
extern "C" {
#endif

struct disk_model {
	const char *name;        /* "3350" */
	unsigned char code;      /* in the image: 0x50 */
	unsigned heads, track, cylinders;   /* a track's bytes in the image; with
	                                       the alternate cylinders */
};
/* Model N, or NULL after the last. */
const struct disk_model *disk_model(int n);
unsigned disk_megabytes(const struct disk_model *m);

/* Makes a disk of a model in the file PATH, which must not be there, with
   the volume serial number VOLSER (1 to 6 characters) and nothing on it, as
   Hercules's dasdinit does. PROGRESS is called with a percentage as it goes, if
   it isn't NULL, and stops it with FALSE. Returns NULL, or why it can't. */
const char *disk_make(const char *path, const struct disk_model *m, const char *volser,
                      int (*progress)(int percent));

#ifdef __cplusplus
}
#endif

#endif /* BMMAINFRAME_NEWDISK_H_ */
