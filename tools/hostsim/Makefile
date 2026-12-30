#
# Builds the PC test harness for the emulator port (see host_sim.c).
#
#   make -C tools/hostsim
#   tools/hostsim/run_tests.sh
#

ROOT := ../..
SIMS_ROOT := $(ROOT)
include $(ROOT)/src/port/sims.mk

CC ?= cc
OUT := build

CFLAGS = -O2 -g -DBMMAINFRAME_HOST_LIBC
PORT_SRCS = platform.c menu.c osd.c fswrap.c usbsticks.c profiles.c $(SIMS_PORT_SRCS)
PORT_HEADERS = $(wildcard $(ROOT)/src/port/*.h) $(ROOT)/src/host.h

ZLIB := $(ROOT)/third_party/zlib
include $(ROOT)/src/port/zlib.mk

# The updater (src/update/), with the card's files in the test's folder.
UPDATE_SRCS := update_boot.c update_view.c update_host.c update_apply.c update_plan.c \
               update_manifest.c update_zip.c update_hash.c

MAINFRAME_OBJS := $(addprefix $(OUT)/sims/,$(SIMS_SRCS:.c=.o)) \
        $(addprefix $(OUT)/glue/,$(SIMS_GLUE_SRCS:.c=.o))

OBJS := $(MAINFRAME_OBJS) \
        $(addprefix $(OUT)/port/,$(PORT_SRCS:.c=.o)) \
        $(addprefix $(OUT)/zlib/,$(ZLIB_SRCS:.c=.o)) \
        $(addprefix $(OUT)/update/,$(UPDATE_SRCS:.c=.o) sd_fs_posix.o sd_fs_file.o) \
        $(OUT)/host_sim.o $(OUT)/live.o

all: $(OUT)/bmmainframe_sim $(OUT)/headless $(OUT)/tapefile_test $(OUT)/diskcache_test $(OUT)/cckd_test $(OUT)/tcpip_test $(OUT)/scom_test $(OUT)/netconsole_test

# The mainframe and its terminals alone, by a script (see headless.c).
$(OUT)/headless: $(OUT)/headless.o $(MAINFRAME_OBJS) $(OUT)/port/term3270.o $(OUT)/port/terminals.o $(OUT)/port/tcpip.o \
                 $(OUT)/port/tapefile.o $(OUT)/port/diskcache.o $(OUT)/port/newdisk.o \
                 $(OUT)/port/cckd.o $(OUT)/port/bunzip2.o \
                 $(addprefix $(OUT)/zlib/,$(ZLIB_SRCS:.c=.o))
	$(CC) -o $@ $^ -lm

# Tapes alone (see tapefile_test.c).
$(OUT)/tapefile_test: tapefile_test.c $(OUT)/port/tapefile.o $(OUT)/port/bunzip2.o $(OUT)/port/term3270.o \
                      $(addprefix $(OUT)/zlib/,$(ZLIB_SRCS:.c=.o)) $(PORT_HEADERS)
	$(CC) $(CFLAGS) -std=gnu11 -Wall -Wextra -I $(ZLIB) -o $@ $(filter %.c %.o,$^)

# The disks' tracks in memory alone (see diskcache_test.c).
$(OUT)/diskcache_test: diskcache_test.c $(OUT)/port/diskcache.o $(PORT_HEADERS)
	$(CC) $(CFLAGS) -std=gnu11 -Wall -Wextra -o $@ $(filter %.c %.o,$^)

# Compressed disks alone (see cckd_test.c, which includes cckd.c).
$(OUT)/cckd_test: cckd_test.c $(ROOT)/src/port/cckd.c $(OUT)/port/bunzip2.o \
                  $(addprefix $(OUT)/zlib/,$(ZLIB_SRCS:.c=.o)) $(PORT_HEADERS)
	$(CC) $(CFLAGS) -std=gnu11 -Wall -Wextra -I $(ZLIB) -o $@ cckd_test.c $(filter %.o,$^)

# The programs' TCP/IP alone (see tcpip_test.c).
$(OUT)/tcpip_test: tcpip_test.c $(OUT)/port/tcpip.o $(PORT_HEADERS)
	$(CC) $(CFLAGS) -std=gnu11 -Wall -Wextra -o $@ $(filter %.c %.o,$^)

# The console on the network alone (see netconsole_test.c).
$(OUT)/netconsole_test: netconsole_test.c $(OUT)/port/netconsole.o $(OUT)/port/term3270.o $(PORT_HEADERS)
	$(CC) $(CFLAGS) -std=gnu11 -Wall -Wextra -o $@ $(filter %.c %.o,$^)

# The 3270 controller alone (see scom_test.c, which includes ibm360_scom.c).
$(OUT)/scom_test: scom_test.c $(SIMS)/IBM360/ibm360_scom.c $(wildcard $(SIMS)/*.h) $(wildcard $(SIMS)/IBM360/*.h)
	$(CC) $(CFLAGS) $(SIMS_CFLAGS) $(SIMS_NOTRACE) -o $@ $<

$(OUT)/headless.o: headless.c $(PORT_HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -std=gnu11 -Wall -Wextra -Wno-unused-parameter -c -o $@ $<

$(OUT)/bmmainframe_sim: $(OBJS)
	$(CC) -o $@ $(OBJS) -lm -lpthread

SIMS_HEADERS := $(wildcard $(SIMS)/*.h) $(wildcard $(SIMS)/IBM360/*.h)
$(OUT)/sims/%.o: $(SIMS)/IBM360/%.c $(SIMS_HEADERS) $(ROOT)/src/port/notrace.h
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) $(SIMS_CFLAGS) $(if $(TRACE),,$(SIMS_NOTRACE)) -c -o $@ $<

$(OUT)/glue/%.o: $(ROOT)/src/port/%.c $(PORT_HEADERS) $(SIMS_HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(SIMS_CFLAGS) -c -o $@ $<

$(OUT)/port/%.o: $(ROOT)/src/port/%.c $(PORT_HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -std=gnu11 -I $(ROOT)/src/port -I $(ZLIB) \
	      -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -c -o $@ $<

$(OUT)/zlib/%.o: $(ZLIB)/%.c
	@mkdir -p $(dir $@)
	@$(CC) $(CFLAGS) $(ZLIB_CFLAGS) -c -o $@ $<

UPDATE_HEADERS := $(wildcard $(ROOT)/src/update/*.h) $(ROOT)/src/sdcard/sd_fs.h \
                  $(ROOT)/src/host.h $(ROOT)/src/port/bmmainframe.h
$(OUT)/update/%.o: $(ROOT)/src/update/%.c $(UPDATE_HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -std=gnu11 -I $(ZLIB) -Wall -Wextra -c -o $@ $<

$(OUT)/update/sd_fs_posix.o: $(ROOT)/tools/sdcard/sd_fs_posix.c $(UPDATE_HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -Wall -Wextra -c -o $@ $<

$(OUT)/update/sd_fs_file.o: $(ROOT)/src/sdcard/sd_fs_file.c $(UPDATE_HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -Wall -Wextra -c -o $@ $<

$(OUT)/host_sim.o: host_sim.c live.h $(PORT_HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -Wall -c -o $@ $<

$(OUT)/live.o: live.c live.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -Wall -Wextra -DLIVE_HTML=\"$(abspath live.html)\" -c -o $@ $<

clean:
	rm -rf $(OUT)

.PHONY: all clean
