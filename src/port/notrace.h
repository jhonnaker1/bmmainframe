/*
 * notrace.h - the simulator without its tracing, included before each of its
 * files (sims.mk). The tests for it at every instruction and memory access
 * took 5% of the time. "make TRACE=1" of tools/hostsim has it.
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#ifndef BMMAINFRAME_NOTRACE_H_
#define BMMAINFRAME_NOTRACE_H_

#include "sim_defs.h"
#define sim_deb ((FILE *) 0)
#define sim_brk_summ 0

#endif /* BMMAINFRAME_NOTRACE_H_ */
