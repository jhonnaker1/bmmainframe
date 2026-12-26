/*
 * web_devices.h - the mainframe's devices, for the web UI's dashboard
 * (platform.c).
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#ifndef BMMAINFRAME_WEB_DEVICES_H_
#define BMMAINFRAME_WEB_DEVICES_H_

#ifdef __cplusplus
extern "C" {
#endif

struct bmmainframe_web_device {
	unsigned address;      /* 0x150 */
	char type[8];          /* "3350" */
	char file[64];         /* its file's name, without its folder, or "" */
	char problem[64];      /* why the mainframe doesn't have it, or "" */
};

/* Device N of the configuration. Returns 0 if there are fewer. From any
   core. */
int bmmainframe_web_device(int n, struct bmmainframe_web_device *device);

#ifdef __cplusplus
}
#endif

#endif /* BMMAINFRAME_WEB_DEVICES_H_ */
