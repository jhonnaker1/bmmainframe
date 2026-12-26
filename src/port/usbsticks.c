/*
 * usbsticks.c - USB sticks for BMMainframe.
 *
 * The kernel mounts up to three FAT USB sticks as the FatFs volumes "USB:",
 * "USB2:" and "USB3:" (src/kernel.cpp, from BMA800XL). The menu's file
 * browser only knows the card's folders, so while a stick is in it shows
 * as a folder of that name in the card's top folder ("/USB:"), and a path
 * in it ("/USB:/jobs/x.jcl") stands for the stick's ("USB:/jobs/x.jcl").
 * On the Pi, fswrap.c puts the folders in the listing and the paths through
 * bmmainframe_usb_path() for every file call.
 *
 * Pulling a stick out with the mainframe's disks on it switches the mainframe
 * off (once a second, from platform.c); bmmainframe.cfg still names the system,
 * which runs again at the next boot with the stick in.
 *
 * From BMTI994A's usbsticks.c (after BMApple2's and BMA800XL's USB sticks).
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for the
 * Raspberry Pi. See LICENSE for licensing details.
 */

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "../host.h"
#include "mainframe.h"
#include "osd.h"
#include "bmmainframe.h"

/* The folder names the sticks have in the card's top folder. */
static const char *const kVolume[HOST_USB_STICKS] = {"USB:", "USB2:", "USB3:"};

/* PATH without the card's root folder ("/" on the Pi, the test's folder in
   the simulator) or the slashes at its start. */
static const char *after_root(const char *path)
{
	const char *root = bmmainframe_sd_root();
	size_t len = strlen(root);
	while (len > 0 && root[len - 1] == '/')
		len--;
	if (len > 0 && strncmp(path, root, len) == 0 && path[len] == '/')
		path += len;
	while (*path == '/')
		path++;
	return path;
}

int bmmainframe_usb_path(const char *path, char *out, size_t size)
{
	const char *p;
	int n;
	if (path == NULL)
		return -1;
	p = after_root(path);
	for (n = 0; n < HOST_USB_STICKS; n++) {
		size_t len = strlen(kVolume[n]);
		const char *root = host_usb_root(n);
		if (root == NULL || strncasecmp(p, kVolume[n], len) != 0 ||
		    (p[len] != '/' && p[len] != '\0'))
			continue;
		p += len;
		while (*p == '/')
			p++;
		if ((size_t)snprintf(out, size, "%s%s", root, p) >= size)
			return -1;
		return n;
	}
	return -1;
}

int bmmainframe_usb_stick_of(const char *path)
{
	char real[1024];
	int n = bmmainframe_usb_path(path, real, sizeof(real));
	if (n >= 0 || path == NULL)
		return n;
	/* A stick's own path ("USB:/x.cnf", or "usb/x.cnf" in the simulator) */
	while (path[0] == '.' && path[1] == '/')
		path += 2;
	for (n = 0; n < HOST_USB_STICKS; n++) {
		const char *root = host_usb_root(n);
		if (root != NULL && strncasecmp(path, root, strlen(root)) == 0)
			return n;
	}
	return -1;
}

int bmmainframe_usb_is_card_root(const char *path)
{
	const char *p;
	if (path == NULL)
		return 0;
	p = after_root(path);
	if (strncasecmp(p, "SD:", 3) == 0)
		p += 3;
	while (*p == '/')
		p++;
	return *p == '\0' || strcmp(p, ".") == 0 || strcmp(p, "./") == 0;
}

const char *bmmainframe_usb_folder(int i)
{
	int n;
	for (n = 0; n < HOST_USB_STICKS; n++) {
		if (host_usb_stick(n) != 0 && i-- == 0)
			return kVolume[n];
	}
	return NULL;
}

/* The mainframe can't run on without its disks: what it wrote in the last
   second is lost. bmmainframe.cfg still names the system. */
static void eject_stick(int n)
{
	int i;
	for (i = 0; mf_is_on() && i < mf_device_count(); i++) {
		if (mf_device(i)->online && bmmainframe_usb_stick_of(mf_device(i)->path) == n) {
			mf_power_off();
			osd_notify("The mainframe's USB stick was removed");
			break;
		}
	}
	printf("BMMainframe: USB stick %s removed\n", kVolume[n]);
}

void bmmainframe_check_usb_sticks(void)
{
	static unsigned last[HOST_USB_STICKS];
	int n;
	for (n = 0; n < HOST_USB_STICKS; n++) {
		unsigned now = host_usb_stick(n);
		if (last[n] != 0 && now != last[n])
			eject_stick(n);
		last[n] = now;
	}
}
