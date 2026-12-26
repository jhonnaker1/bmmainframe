/*
 * audio.c - the terminal's alarm, for BMMainframe.
 *
 * The only sound a 3270 makes is its alarm, a short beep, which MVS rings for
 * messages the operator should see. The rest is silence, which the output is
 * kept fed with (HDMI sound that stops and starts clicks on some displays).
 *
 * This file is part of BMMainframe, a bare metal IBM System/370 emulator for
 * the Raspberry Pi. See LICENSE for licensing details.
 */

#include <math.h>
#include <stdio.h>

#include "../host.h"
#include "bmmainframe.h"

static unsigned out_rate;            /* 0: no sound */
static unsigned out_latency;         /* frames */
static int volume = -1;              /* 0-100, -1 until read */
static unsigned beep_left;           /* frames still to play */
static unsigned beep_position;

/* ---- Volume ---------------------------------------------------------------- */

int bmmainframe_volume(void)
{
	if (volume < 0) {
		volume = host_option_int("volume", 100);
		if (volume < 0)
			volume = 0;
		if (volume > 100)
			volume = 100;
	}
	return volume;
}

void bmmainframe_set_volume(int v)
{
	char text[8];
	volume = v < 0 ? 0 : v > 100 ? 100 : v;
	snprintf(text, sizeof text, "%d", volume);
	if (!host_option_set("volume", text) || !host_options_save())
		printf("BMMainframe: cannot save volume= in bmmainframe.cfg\n");
}

/* ---- Output ---------------------------------------------------------------- */

#define AO_RATE 48000

unsigned bmmainframe_sound_open(void)
{
	unsigned ms = (unsigned) host_option_int("audio_buffer_ms", 60);
	if (ms < 20)
		ms = 20;
	if (ms > 500)
		ms = 500;
	/* The Pi 5's HDMI sound takes 32 ms blocks and pads a short one with
	   silence, so a buffer shorter than a frame's whole blocks breaks up
	   (from BMA800XL: 40 ms on the Pi 5, 32 ms on the Pi 4). */
	if (ms < host_sound_min_buffer_ms()) {
		printf("BMMainframe: sound buffer %u ms is too short on this Pi; using %u ms\n",
		       ms, host_sound_min_buffer_ms());
		ms = host_sound_min_buffer_ms();
	}
	/* The output may run at another rate (the VideoCore's 44.1 kHz on the
	   Pi Zero to 3): the beep is made at that rate. The
	   latency is asked for in 44.1 kHz frames (host.h). */
	out_rate = host_sound_open(AO_RATE, 2, 44100 * ms / 1000);
	out_latency = (out_rate ? out_rate : AO_RATE) * ms / 1000;
	if (out_rate == 0)
		printf("BMMainframe: no sound\n");
	return out_rate;
}

/* ---- The alarm ------------------------------------------------------------- */

#define BEEP_HZ      780.0
#define BEEP_SECONDS 0.18
#define BEEP_LEVEL   7000.0

void bmmainframe_beep(void)
{
	beep_left = (unsigned) (out_rate * BEEP_SECONDS);
	beep_position = 0;
}

/* Fills the output's buffer up to half. */
void bmmainframe_feed_sound(void)
{
	static int16_t buffer[1024 * 2];
	unsigned frames, n, i;
	if (out_rate == 0)
		return;
	frames = host_sound_free_frames();
	if (frames <= out_latency / 2)
		return;
	for (frames -= out_latency / 2; frames > 0; frames -= n) {
		n = frames > 1024 ? 1024 : frames;
		for (i = 0; i < n; i++) {
			double v = 0.0;
			if (beep_left > 0) {
				/* Faded in and out over 5 ms, which would click. */
				unsigned edge = out_rate / 200;
				unsigned from = beep_position < beep_left ? beep_position : beep_left;
				v = BEEP_LEVEL * bmmainframe_volume() / 100.0
				    * sin(2.0 * M_PI * BEEP_HZ * beep_position / out_rate);
				if (from < edge)
					v = v * from / edge;
				beep_position++;
				beep_left--;
			}
			buffer[i * 2] = buffer[i * 2 + 1] = (int16_t) v;
		}
		host_sound_write(buffer, n);
	}
}
