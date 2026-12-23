/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef WIIU_PADSEAT_API_H
#define WIIU_PADSEAT_API_H

#ifdef __cplusplus
extern "C" {
#endif

enum { WPK_GAMEPAD = 1, WPK_PRO = 2, WPK_CLASSIC = 3 };
#define WPS_AUTO 0xFF
#define WPS_NONE 0x00
#define WPS_CODE(kind, chan) ((unsigned char)(((kind) << 4) | ((chan) & 0x0F)))
#define WPS_KIND(code) ((code) >> 4)
#define WPS_CHAN(code) ((code) & 0x0F)

#define WIIU_PAD_MAXDEV 5
typedef struct {
	unsigned char code;
	unsigned char player;
} wiiu_pad_dev;

int  wiiu_pad_devices(wiiu_pad_dev *out, int max);
unsigned char wiiu_pad_seat(int player);
void wiiu_pad_seat_request(int player, unsigned char code);
const char *wiiu_pad_seat_name(unsigned char code);

#ifdef __cplusplus
}
#endif
#endif
