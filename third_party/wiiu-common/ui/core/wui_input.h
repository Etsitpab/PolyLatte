/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once
#include <stdint.h>
#ifndef __cplusplus
#include <stdbool.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

enum WuiDevice {
	WUI_DEV_GAMEPAD = 1, WUI_DEV_PRO = 2, WUI_DEV_CLASSIC = 4, WUI_DEV_WIIMOTE = 8, WUI_DEV_NUNCHUK = 16,
	WUI_DEV_KEYBOARD = 32, WUI_DEV_TOUCH = 64,
	WUI_DEV_MOUSE = 128
};

enum WuiEventType {
	WUI_EV_BUTTON = 1,
	WUI_EV_AXIS,
	WUI_EV_KEY,
	WUI_EV_TOUCH_DOWN, WUI_EV_TOUCH_MOVE, WUI_EV_TOUCH_UP,
	WUI_EV_CONNECTED, WUI_EV_REMOVED,
	WUI_EV_SCROLL
};

typedef struct WuiInputEvent {
	uint8_t  type;
	uint8_t  device;
	uint8_t  channel;
	uint8_t  screen;
	uint16_t control;
	int16_t  value;
	int16_t  x, y;
	uint32_t ms;
} WuiInputEvent;

bool wui_input(const WuiInputEvent *e);

void wui_on_foreground(void);

#ifdef __cplusplus
}
#endif
