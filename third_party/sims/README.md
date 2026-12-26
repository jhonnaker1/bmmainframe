# rcornwell/sims, IBM360

The IBM System/360 and System/370 simulator from
<https://github.com/rcornwell/sims>, at the commit in [COMMIT](COMMIT), with the
changes in [src/patches/sims](../../src/patches/sims) already made. Only the files
BMMainframe builds are here: the simulator (`IBM360/`) and SIMH's headers. SIMH's
own code (its console, event queue, files and network) is replaced by
[src/port/simh.c](../../src/port/simh.c).

`tools/update_sims.sh COMMIT` replaces it with another commit's.
