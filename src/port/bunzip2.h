/*
 * bunzip2.h - reads what bzip2 compressed (bunzip2.c).
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#ifndef BMMAINFRAME_BUNZIP2_H_
#define BMMAINFRAME_BUNZIP2_H_

#include <stddef.h>
#include <stdint.h>

/* Returns the size of what N bytes at IN are, at OUT, or -1: they are damaged,
   or it is more than SIZE. */
long bunzip2(const uint8_t *in, size_t n, uint8_t *out, size_t size);

#endif /* BMMAINFRAME_BUNZIP2_H_ */
