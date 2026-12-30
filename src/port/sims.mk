#
# sims.mk - the IBM 360/370 simulator's sources BMMainframe builds.
#
# third_party/sims is the part of Richard Cornwell's sims that is needed: the
# IBM360 simulator, with the changes in src/patches/sims, and the SIMH headers
# it includes. src/port/simh.c stands in for the rest of SIMH, and tape.c and
# console.c for its tape drives and typewriter (ibm360_mt.c and ibm360_con.c, which
# aren't built).
# tools/update_sims.sh fetches another version (see docs/UPDATING.md).
#

SIMS_ROOT ?= .
SIMS := $(SIMS_ROOT)/third_party/sims

SIMS_SRCS = \
	ibm360_cdp.c \
	ibm360_cdr.c \
	ibm360_chan.c \
	ibm360_com.c \
	ibm360_cpu.c \
	ibm360_dasd.c \
	ibm360_lpr.c \
	ibm360_scom.c \
	ibm360_scon.c \
	ibm360_sys.c \
	ibm360_vma.c

# BMMainframe's own code around it, built with the simulator's headers...
SIMS_GLUE_SRCS = mainframe.c simh.c tape.c console.c
# ...and without.
SIMS_PORT_SRCS = audio.c input.c screen.c screen_capture.c term3270.c shutdown.c tapefile.c diskcache.c cckd.c bunzip2.c newdisk.c terminals.c netconsole.c cardport.c tcpip.c

# SIMH's own warnings are left alone (-w). Its integers alias each other.
SIMS_CFLAGS = -std=gnu11 -w -fno-strict-aliasing -DIBM360 -DUSE_INT64 -DUSE_SIM_CARD \
	-I $(SIMS) -I $(SIMS)/IBM360
# The simulator's own files are built without their tracing.
SIMS_NOTRACE = -include $(SIMS_ROOT)/src/port/notrace.h
