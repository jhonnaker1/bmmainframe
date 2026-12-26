BMMainframe - bare metal IBM System/370 emulator for the Raspberry Pi
===================================================================

Copy everything here to the root of a FAT32 SD card and boot a Raspberry
Pi 5, 500, 4 or 400 from it, with a USB keyboard connected.

An operating system: BMMainframe comes without one. Put yours in a folder in
the mainframe folder, with its Hercules configuration (.cnf) and its disks,
UNCOMPRESSED (see mainframe/README.txt). It is IPLed at power on.

Shut the operating system down before you switch the Pi off: Pause, Shut Down,
Shut MVS Down, then Power Off.

  Pause        BMMainframe's menu (or Ctrl+F12)
  F1-F12       PF1-PF12 (Shift: PF13-PF24)     Alt+1,2,3    PA1, PA2, PA3
  Alt+C        Clear                           Esc          Reset
  Ctrl+F1-F4   terminal 1-4 (1 is usually the operator's console)
  Print Screen saves a screen capture on the card

Jobs: put JCL files (.jcl) in the jobs folder; Pause, Put a Job in the Card
Reader. What is printed is in the files the .cnf names.

Tapes: put .het and .aws files in the tapes folder; Pause, Tape Drives.

Networking: choose Ethernet or Wi-Fi under Network in the menu, then open the
address shown on screen in a browser to manage the card's files. TN3270
programs (x3270) connect to port 3270 at that address. The network also gives
the mainframe the date; without one, set it in the menu (Mainframe).

Updating: the web UI's Update page installs a new release's zip, or copy
the zip here as bmmainframe-update.zip and start BMMainframe.

Licences: BMMainframe is under the GPL version 3 (LICENSE.txt); the licenses
folder has the notices for other projects' code it includes, and the firmware
folder the Raspberry Pi and Wi-Fi firmware's licences.

Options are in cmdline.txt; see docs/USER_GUIDE.md in BMMainframe's source for
all of them: https://github.com/jhonnaker1/bmmainframe
