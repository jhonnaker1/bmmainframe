# Third-Party Software

BMMainframe incorporates software and other materials from third-party projects. Third-party components remain subject to their respective copyright and license terms.

The original copyright, license, and attribution notices supplied with these components are retained with their source where applicable. The notices and licences for code BMMainframe adapts from other projects are in [`sdcard/licenses/`](../sdcard/licenses/), which becomes the `licenses` folder of the SD card.

## The IBM 360/370 simulator (SIMH)

BMMainframe incorporates the IBM System/360 and System/370 simulator by Richard Cornwell, from [rcornwell/sims](https://github.com/rcornwell/sims) at commit `3aefc1c`, under its MIT style licence, and the definitions of [SIMH](https://github.com/open-simh/simh) (Robert M Supnik and others) it is written with. The files are in [`third_party/sims`](../third_party/sims), with BMMainframe's changes made; the changes are in [`src/patches/sims`](../src/patches/sims). The notices are in [`sdcard/licenses/sims.txt`](../sdcard/licenses/sims.txt). SIMH's own code isn't used: [`src/port/simh.c`](../src/port/simh.c) is BMMainframe's.

BMMainframe reads configuration files and disk images in the forms the [Hercules](https://github.com/SDL-Hercules-390/hyperion) emulator uses. No Hercules code is used.

The instruction by which the mainframe's programs use TCP/IP ([`src/port/tcpip.c`](../src/port/tcpip.c)) is Hercules's too. It is written from what the programs that call it expect: the C libraries [crent370](https://github.com/mvslovers/crent370) and [libc370](https://github.com/mvslovers/libc370) of TK5's servers, under the BSD 2-clause licence. No code of theirs is used.

## x3270

The terminal's font is the `3270gt16` font of [x3270](https://x3270.bgp.nu) by Paul Mattes and others, under its BSD licence, in [`third_party/x3270`](../third_party/x3270). Its notice is in [`sdcard/licenses/x3270.txt`](../sdcard/licenses/x3270.txt). The terminal itself ([`src/port/term3270.c`](../src/port/term3270.c)) is BMMainframe's, written from IBM's 3270 data stream documentation.

## Operating systems

None is included: the user supplies them (see [MAINFRAMES.txt](MAINFRAMES.txt)).

## zlib

BMMainframe uses [zlib](https://zlib.net) 1.3.1 by Jean-loup Gailly and Mark Adler, unmodified, for the release zips its updater reads, under the zlib licence. The `third_party/zlib` submodule is [its repository](https://github.com/madler/zlib) at that release; its notice is in [`sdcard/licenses/zlib.txt`](../sdcard/licenses/zlib.txt).

## BMAdam

BMMainframe is made from BMAdam, the bare metal Coleco ADAM emulator for the Raspberry Pi, under the GNU General Public License version 3: its kernel, display, sound, network, web UI, updater and test harness code, without its emulator.

## BMTRS80

BMAdam is based on [BMTRS80](https://github.com/jhonnaker1/bmtrs80), the bare metal TRS-80 emulator for the Raspberry Pi, under the GNU General Public License version 3: its repository, with its kernel, display, sound, network, web UI and test harness code.

## BMTI994A

BMTRS80 is based on [BMTI994A](https://github.com/jhonnaker1/bmti994a), the bare metal TI-99/4A emulator for the Raspberry Pi, under the GNU General Public License version 3. Its kernel, display, sound, network, web UI and test harness code is used here, and BMMainframe's front end (`src/port/`: its frame loop, screen, sound, menu and on-screen display with BMTI994A's menu font) was BMTI994A's. The profiles, the updater, the screen captures and the web UI's disk drives are from BMTI994A 0.3.0; the updater is BMTRS80's, from BMA800XL and, through BMAmiga, from BMC64, by aminch.

## BMAtariST

BMTI994A, and so BMTRS80 and BMMainframe, are based on [BMAtariST](https://github.com/jhonnaker1/bmatarist), the bare metal Atari ST emulator for the Raspberry Pi, under the GNU General Public License version 3. Its kernel, display, sound, network, web UI, menu and test harness code is used here.

## BMApple2

BMAtariST is based on [BMApple2](https://github.com/jhonnaker1/bmapple2), the bare metal Apple II emulator for the Raspberry Pi, under the GNU General Public License version 3. Its kernel, display, sound, network, web UI, menu and test harness code is used here.

## BMCoco

BMApple2 is based on [BMCoco](https://github.com/jhonnaker1/bmcoco), the bare metal Tandy Color Computer emulator for the Raspberry Pi, under the GNU General Public License version 3. Its kernel, display, sound, network, web UI, menu and test harness code is used here.

## BMA800XL

BMCoco is a fork of [BMA800XL](https://github.com/aminch/bma800xl), the bare metal Atari 800XL emulator for the Raspberry Pi, under the GNU General Public License version 3. Its kernel, display, sound, network and web UI code is used here, including its Raspberry Pi 4 and Pi 5 display, sound and GPU drivers, merged up to BMA800XL 1.4.7 (through BMAtariST). The screen captures' names, requests and web page, and the clock in the Network menu, are from BMA800XL 2.0; the web UI's drives follow its Media card. The profiles follow its own, which are from BMC64's by aminch.

## circle-stdlib

BMMainframe uses the [circle-stdlib project](https://github.com/smuehlst/circle-stdlib), v21, which includes [Circle](https://github.com/rsta2/circle) by Rene Stange and the newlib C library.

See [`third_party/circle-stdlib/`](https://github.com/smuehlst/circle-stdlib/tree/v21) for the version used by BMMainframe and its accompanying copyright and license information. newlib's notices are in [`sdcard/licenses/newlib.txt`](../sdcard/licenses/newlib.txt) and [`sdcard/licenses/libgloss.txt`](../sdcard/licenses/libgloss.txt).

The Raspberry Pi 4 and Pi 5 HDMI sound ([`src/av/hdmisound.cpp`](../src/av/hdmisound.cpp)) is adapted from Circle's HDMI sound driver, under Circle's GNU General Public License version 3 or later.

## GCC Runtime

BMMainframe links runtime code from the [Arm GNU Toolchain](https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads) 15.2.rel1 (GCC), under the GNU General Public License version 3 with the GCC Runtime Library Exception 3.1. The toolchain's GCC licence section is in [`sdcard/licenses/GCC-Runtime.txt`](../sdcard/licenses/GCC-Runtime.txt).

## BMC64

BMMainframe incorporates source code from the [BMC64 project](https://github.com/randyrossi/bmc64) by Randy Rossi and contributors.

See [BMC64](https://github.com/randyrossi/bmc64) for its source and its accompanying copyright and license information.

BMC64-derived files retain their original license and attribution notices: the Apache License 2.0 (see [the included license](../sdcard/licenses/Apache-2.0.txt)) or BMC64's GNU General Public License version 3. Modifications are identified in their headers.

## Raspberry Pi Firmware

BMMainframe includes the Raspberry Pi boot firmware (`bootcode.bin`, `start.elf`, `fixup.dat`, and for the Raspberry Pi 4 `start4.elf` and `fixup4.dat`) and the Raspberry Pi 4 and Pi 5 device trees from the [Raspberry Pi firmware repository](https://github.com/raspberrypi/firmware).

Their licences are next to them, in [`sdcard/firmware/`](../sdcard/firmware/) and on the SD card: `LICENCE.broadcom` for the firmware and `COPYING.linux` for the device trees. See the [Raspberry Pi firmware repository](https://github.com/raspberrypi/firmware/tree/master/boot) for more.

## crt-pi

BMMainframe uses the crt-pi CRT shader by davej, as included in BMC64, under the GNU General Public License version 2 or later: on the ARM, and compiled for the Raspberry Pi 4 and Pi 5's 3D GPU from [`tools/v3dshader/crt.frag`](../tools/v3dshader/crt.frag). See [`sdcard/licenses/crt-pi.txt`](../sdcard/licenses/crt-pi.txt) and [`sdcard/licenses/GPL-2.0.txt`](../sdcard/licenses/GPL-2.0.txt).

## Mesa

BMMainframe uses the [Mesa 3D graphics library](https://mesa3d.org/)'s Broadcom V3D drivers in three ways. The adapted files, with their copyright notices, and Mesa's MIT licence are in [`sdcard/licenses/Mesa-MIT.txt`](../sdcard/licenses/Mesa-MIT.txt).

- **Adapted into the Raspberry Pi 4 and Pi 5 kernels** ([`src/v3d/`](../src/v3d/)): control list packet layouts and packing rules, the rendering job, texture and tile layouts, and the GPU's device facts. The V3D 4.2 (Pi 4) material is from Mesa 26.2.4, the V3D 7.1 (Pi 5) material from Mesa 25.2.8.
- **Adapted into the shader compiler tool** ([`tools/v3dshader/`](../tools/v3dshader/)): the shader preparation that Mesa's drivers do before compiling. The tool is built on a PC against Mesa 25.2.8 and is not part of the SD card.
- **As the shader compiler:** the compiled shaders in `src/v3d/` (`shader_*.h`, `shader71_*.h`) are output of Mesa 25.2.8's V3D compiler. Compiling with Mesa doesn't make them Mesa code: the crt-pi shaders are under crt-pi's licence (above), the others are BMMainframe's.

## Linux

For the 3D GPU of the Raspberry Pi 4 and Pi 5, BMMainframe adapts parts of the Linux kernel's V3D driver and BCM2835 power domain driver ([`src/v3d/`](../src/v3d/)), from the [Raspberry Pi kernel](https://github.com/raspberrypi/linux/tree/rpi-6.18.y) (`rpi-6.18.y`), under the GNU General Public License version 2 or later. See [`sdcard/licenses/Linux-V3D.txt`](../sdcard/licenses/Linux-V3D.txt) and [`sdcard/licenses/GPL-2.0.txt`](../sdcard/licenses/GPL-2.0.txt).

The Raspberry Pi 4 and Pi 5 display implementation ([`src/kms/pi4/`](../src/kms/pi4/), [`src/kms/pi5/`](../src/kms/pi5/) and the HDMI sound in [`src/av/`](../src/av/)) was independently written using hardware information documented in the Linux vc4 driver (`rpi-6.18.y`). No code from that driver was copied or incorporated.

## Circle ARM stub

For the Raspberry Pi 4, BMMainframe includes `armstub8-rpi4.bin`, built from [Circle's `boot/armstub`](https://github.com/rsta2/circle/tree/master/boot/armstub) source, under Circle's [GNU General Public License version 3](https://github.com/rsta2/circle/blob/master/COPYING).

## Wi-Fi Firmware

BMMainframe includes the Wi-Fi firmware for the Raspberry Pi's wireless chip from the [RPi-Distro firmware-nonfree repository](https://github.com/RPi-Distro/firmware-nonfree), downloaded when BMMainframe is built.

See the `firmware/` folder on the SD card for the Broadcom, Cypress and Synaptics licenses that accompany it.

The Pi 5's files (`brcmfmac43455-sdio.raspberrypi,5-model-b.*`) are copies of the `brcmfmac43455-sdio.*` files under the name Circle looks for on the Pi 5, under the same Cypress license.

## Other Third-Party Components

Additional third-party components and supporting materials may be present in the BMMainframe source tree. Where such material is accompanied by its own copyright, license, or attribution notices, those notices and terms continue to apply.
