# Updating the simulator and Circle

## The simulator

`third_party/sims` is the part of https://github.com/rcornwell/sims BMMainframe
uses, with the changes in `src/patches/sims` already made; `COMMIT` there says
which commit it is from.

1. `tools/update_sims.sh COMMIT` fetches another commit, makes the changes and
   copies the files over. If a change no longer applies, make it again in the
   new source and write a new diff.
2. Compare `IBM360`'s makefile there with `SIMS_SRCS` in `src/port/sims.mk` for
   new files. What a new version needs of SIMH goes in `src/port/simh.c`.
3. Run `tools/hostsim/run_tests.sh`, with `BMMAINFRAME_SYSTEM` set to MVS too (see
   [SIMULATOR.md](SIMULATOR.md)), and try it on a Pi.
4. Change the commit in `docs/THIRD_PARTY.md`.

## circle-stdlib (Circle and newlib)

circle-stdlib is a submodule in `third_party/circle-stdlib`, pinned to the
same revision BMC64 uses. `make_all.sh` resets Circle and circle-newlib
(Circle's C library) and applies the patches in `src/patches/` to them
before building: `circle_*.diff` to Circle (multi-core and the USB FIQ,
`BUG_ON` off for VCHIQ on core 1, Logitech Bolt keyboards, the TCP receive
window for the web UI's uploads and the resend time for terminals, FatFs's
fast seek and exFAT, a cache for the card, the Pi 5's newer Ethernet chip,
and fixes to the timer, HDMI sound refills and USB) and `newlib_*.diff` to
circle-newlib (fast seek in big files, 64-bit file positions). Each is
described in `src/patches/README.md`.

To update, move the submodule to a new circle-stdlib release, run
`git submodule update --init --recursive`, then `./build_sdcard.sh`. If a
patch no longer applies, update it from the matching BMC64 patch or by
hand. `src/fbl.cpp` and `src/vchiqsoundbasedevice.cpp` use Circle's VC4
addon and may need the same changes BMC64 makes when it updates Circle.
