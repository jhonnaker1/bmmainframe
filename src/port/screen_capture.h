/*
 * screen_capture.h - PNG captures of the terminal's screen (screen_capture.c).
 *
 * From BMAtariST. The request functions for the web UI are from BMA800XL's
 * screen_capture_request.h.
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for the
 * Raspberry Pi. See LICENSE for licensing details.
 */

#ifndef BMMAINFRAME_SCREEN_CAPTURE_H_
#define BMMAINFRAME_SCREEN_CAPTURE_H_

/* "000001-name.png", with the system's name (screen_capture.c). */
#define BMMAINFRAME_CAPTURE_NUMBER_WIDTH 6
#define BMMAINFRAME_CAPTURE_NUMBER_MAX 999999U
#define BMMAINFRAME_CAPTURE_LABEL_MAX 40
#define BMMAINFRAME_CAPTURE_FILENAME_MAX \
	(BMMAINFRAME_CAPTURE_NUMBER_WIDTH + 1 + BMMAINFRAME_CAPTURE_LABEL_MAX + 4)

#ifdef __cplusplus
extern "C" {
#endif

/* The key (Print Screen): a capture before the next frame. */
void bmmainframe_capture_key(void);
/* Between frames, and while a menu waits: takes the captures asked for. */
void bmmainframe_do_captures(void);
/* The updater has the screen: the web UI's fail. */
void bmmainframe_refuse_captures(void);

/* For the web UI, which runs on another core. Only the caller whose request
   was accepted (not 0) may collect its result; with TIMEOUT it gives up. */
enum bmmainframe_capture_result {
	BMMAINFRAME_CAPTURE_PENDING, BMMAINFRAME_CAPTURE_SAVED,
	BMMAINFRAME_CAPTURE_FAILED, BMMAINFRAME_CAPTURE_TIMED_OUT
};
int bmmainframe_request_screen_capture(void);
enum bmmainframe_capture_result
bmmainframe_screen_capture_result(char name[BMMAINFRAME_CAPTURE_FILENAME_MAX], int timeout);

#ifdef __cplusplus
}
#endif

#endif
