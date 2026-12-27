# BMMainframe Patches

## Circle

The following patches are applied by `make_all.sh`, in this order, while
preparing the Circle dependency. They carry changes that are not part of the
checked-out upstream revision. `make_all.sh --skip-patches` (and
`build_sdcard.sh --skip-patches`) leave Circle and circle-newlib as they are.

Patches are applied to the submodule revisions pinned by circle-stdlib v21
(Circle 51.1.1, tag `Step51.1.1`), the same revisions BMC64 uses.

| Patch | Description |
| --- | --- |
| `circle_bolt_keyboard_patch.diff` | Adds Logitech Bolt keyboard receiver support (from BMC64). |
| `circle_linux_bug_patch.diff` | Turns off `BUG_ON`. Circle's Linux emulation, which VCHIQ uses for the display and sound, asserts with `BUG_ON` that it only runs on core 0; BMMainframe calls it from core 1, where the emulator runs (as BMC64 does with VICE). Without it the Pi halts with `mutex.cpp(9): assertion failed`. From BMC64's `circle_patch.diff`. |
| `circle_fatfs_fastseek_patch.diff` | Turns on FatFs's fast seek (`FF_USE_FASTSEEK` in `addon/fatfs/ffconf.h`), for `newlib_fastseek_patch.diff`. It changes FatFs's `FIL`, so circle-newlib must be built with it too (`make_all.sh` builds both). From BMNeXT. |
| `circle_sysconfig_patch.diff` | Enables multi-core support and the USB FIQ in `sysconfig.h`. From BMC64's `circle_patch.diff`. Also saves the floating point registers on interrupts on the Pi Zero, as Circle already does on the Pi 2 and later with GCC 12 or newer; on its one core, interrupts would otherwise clobber the emulator's (BMC64's Pi Zero build does the same). |
| `circle_tcp_receive_window_patch.diff` | Adds `CTCPConnection::SetReceiveWindow()`, which sets the TCP receive window, in segments, for connections opened after it (1 to 44; Circle's default is 10). BMMainframe uses 10 on Ethernet and 44 (64,240 bytes, the largest that fits without window scaling) on Wi-Fi, for faster web UI uploads. From BMC64. |
| `circle_tcp_repeated_syn_patch.diff` | A TCP connection being opened answers the other side's SYN again when it comes again, because the first answer was late or got lost. Circle went back to listening, or opened a second connection with another socket that listens on the port, and reset the connection with the next segment: when the Pi was slow to answer, some requests to the web UI failed. BMMainframe's. |
| `circle_tcp_unread_data_limit_patch.diff` | A TCP connection's window closes as data waits that the program hasn't read (128 KB at most) and opens again once it has. Circle always offers the whole window, so a big file sent to a mainframe that takes it slowly, by FTP, would fill the memory. BMMainframe's. |
| `circle_wlan_join_timeout_patch.diff` | The Wi-Fi driver waits 10 seconds for the result of a join, not for ever (`addon/wlan/ether4330.c`), and a late result isn't taken for that of the next join. The firmware doesn't always tell one when the access point drops the Pi meanwhile, and wpa_supplicant, which was waiting, never tried again. BMMainframe's. |
| `circle_macb_mxl86110_patch.diff` | Pi 5: Ethernet on boards of hardware revision 1.7 and later, which have a MaxLinear MXL86110 PHY instead of the BCM54213PE. Circle's f345891f (develop). |
| `circle_tcp_min_rto_option_patch.diff` | Adds `CSocket::SetOptionMinRetransmissionTimeout()`: how soon data lost on the way is sent again at the least (Circle's 1 s by default). BMMainframe uses 300 ms for FujiNet's connection. From BMCoco. |
| `circle_dma_cyclic_patch.diff` | Which of the two sound buffers the DMA has finished is read from the DMA channel (`lib/dmachannel.cpp`), not counted by interrupts: when one came so late that two buffers were done, the count was off by one, and the HDMI sound (`src/av/hdmisound.cpp`) refilled the buffer being played. Circle's 5b605c8 (develop, November 2026). |
| `circle_property_tags_lock_patch.diff` | Holds the firmware request page (`CBcmPropertyTags`, `lib/bcmpropertytags.cpp`) with a spinlock for the whole request: only the mailbox was locked, so with the Pi 5's fan reading the temperature on core 0 while another core asked for something else, an answer could reach the wrong core. From BMDOS; in Circle's develop branch since November 2026 (PR #774), so it can go when Circle is updated. |
| `circle_fatfs_sectorcache_patch.diff` | A 4 MB cache of single sectors in FatFs's `addon/fatfs/diskio.cpp` (how FatFs reads directories and the FAT), write-through, from the heap when first used; reads of up to 16 KB are kept in it too. The menu's file browser looks up every name in a folder, each lookup reading the same directory's sectors from the card again. It also counts and times the card's reads and writes (`fatfs_disk_stats()`), for the log's `card:` line. From BMAmiga. Tested by `tools/cardcache`. |
| `circle_fatfs_exfat_patch.diff` | Turns on FatFs's exFAT (`FF_FS_EXFAT` in `addon/fatfs/ffconf.h`), for USB sticks: those over 32 GB are sold formatted with it. It changes FatFs's structures, so circle-newlib must be built with it too. From BMDOS. |
| `circle_timer_tick_patch.diff` | Clears the system timer's match before setting the next one (`lib/timer.cpp`). When the next came due before it was cleared, it was lost, and Circle's timer stopped for up to 72 minutes. Circle's ebf45af (#791, develop, December 2026), without its test. |
| `circle_usb_idle_device_patch.diff` | A USB device Circle has no driver for stays enumerated, unconfigured, until it is unplugged. It was deleted, which freed its address while it still answered there, so the next device could get the same one. Circle's 2b3062e (#710, develop, September 2026). |
| `circle_usb_split_transactions_patch.diff` | Pi Zero, 2 and 3: only one transfer at a time through a USB hub with a single transaction translator, for the keyboards, mice and gamepads behind it. More than one could freeze USB. Circle's b0b0f3f, d4bb377 and 65a1bbf (issue #756, develop, November 2026). |
| `circle_usb_xhci_transfer_patch.diff` | A transfer that can't be started (the device was just unplugged) no longer leaves its endpoint marked busy, on which the next transfer or the device's removal stopped the kernel with an assertion (Pi 4 and 5). Circle's 831acde (#729, develop, November 2026). |

## circle-newlib

Applied by `make_all.sh` after Circle's, to circle-newlib (Circle's C
library), reset first in the same way. From BMNeXT.

| Patch | Description |
| --- | --- |
| `newlib_fastseek_patch.diff` | Fast seek for files of 1 MB or more opened as they are (disk images): their cluster map is made when they are opened, so a seek back no longer follows the cluster chain from the file's start, a read from the SD card for every 128 clusters. A file in fast seek mode can't grow, so the map is let go before a write or seek past its end, and before truncating. |
| `newlib_fread_patch.diff` | `fread()` of more than the file's buffer (1 KB) reads straight into the caller's memory, in one read, instead of through the buffer 1 KB at a time, each a read of the card: a cartridge, which is read whole. From BMAmiga. |
| `newlib_file_times_patch.diff` | File times: `stat()` and `fstat()` give a file's date (it was 0, 1970), and `utimes()` and `utimensat()` set it (they were stubs). For the dates of the updater's files. circle-newlib's own change (PR #3 and the fixes after it, up to 0bbfca780), with the few lines `libgloss/Makefile.in` needs instead of its regenerated build files; it can go when circle-newlib is updated. From BMAtariST. |
| `newlib_open_files_patch.diff` | Raises circle-newlib's open files from 20 to 128 and open directories from 20 to 64, and widens its `fd_set` from one 32-bit `int` to 128 bits (`FD_SETSIZE` 128) so `select()` still covers every file. TK5 has 15 disks, 4 printers and 2 punches, each an open file: its last printer (30E, the console's hardcopy) couldn't be opened, and MVS asked for one with IEA332A. From BMAmiga. |
| `newlib_seek64_patch.diff` | 64-bit file positions in `lseek()` (`CGlueIO::LSeek()` and `_lseek()` took and gave an `int`, so a hard disk image's data past 2 GB couldn't be reached though FAT32's files go to 4 GB). A position past what FatFs can hold is `EOVERFLOW`, not wrapped round. From BMAmiga. |
