/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "wui_input.h"
#ifndef __cplusplus
#include <stdbool.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

enum { WUI_PAD_PLAYERS = 4, WUI_PAD_SOURCES = 4, WUI_PAD_NAME = 32, WUI_BIND_TEXT = 24 };

enum WuiPadControl {
	WUI_PC_A, WUI_PC_B, WUI_PC_X, WUI_PC_Y, WUI_PC_L, WUI_PC_R, WUI_PC_ZL, WUI_PC_ZR,
	WUI_PC_L3, WUI_PC_R3, WUI_PC_UP, WUI_PC_DOWN, WUI_PC_LEFT, WUI_PC_RIGHT,
	WUI_PC_PLUS, WUI_PC_MINUS,
	WUI_PC_COUNT
};
enum WuiStickSlot { WUI_SS_LEFT, WUI_SS_RIGHT, WUI_SS_COUNT };
enum WuiStickUse { WUI_SU_OFF, WUI_SU_AXIS, WUI_SU_FOUR };
enum { WUI_SLOT_STICK = 0x40, WUI_SLOT_STICKDIR = 0x80 };
enum { WUI_CH_ANY = 0xFF };

typedef struct WuiBind {
	uint16_t target;
	char     text[WUI_BIND_TEXT];
} WuiBind;

typedef struct WuiStick {
	uint8_t  use;
	uint8_t  fourShape;
	uint8_t  reserved[2];
	uint16_t threshold;
	uint16_t hysteresis;
	uint16_t deadzone;
	uint16_t reserved2;
	WuiBind  axis;
	WuiBind  four[4];
} WuiStick;

typedef struct WuiPadSource {
	uint8_t device;
	uint8_t channel;
} WuiPadSource;

typedef struct WuiPadPlayer {
	WuiPadSource source[WUI_PAD_SOURCES];
	uint8_t      padType;
	uint8_t      reserved[3];
	WuiStick     stick[WUI_SS_COUNT];
	WuiBind      ctl[WUI_PC_COUNT];
	char         dpadText[WUI_BIND_TEXT];
} WuiPadPlayer;

typedef struct WuiPadPreset {
	char         name[WUI_PAD_NAME];
	uint8_t      players;
	uint8_t      readOnly;
	uint8_t      reserved[2];
	WuiPadPlayer player[WUI_PAD_PLAYERS];
} WuiPadPreset;

bool wui_pad_parse(WuiPadPreset *out, const char *text, size_t len, char *err, size_t errLen);
int  wui_pad_serialize(const WuiPadPreset *p, char *buf, size_t n);
bool wui_pad_bind_allowed(const WuiPadPreset *p, int player, int slot, uint16_t target);

typedef struct WuiPadInput {
	uint32_t buttons;
	int16_t  stick[WUI_SS_COUNT][2];
} WuiPadInput;
typedef struct WuiTargetState {
	uint16_t target;
	int16_t  x, y;
} WuiTargetState;
typedef struct WuiPadEvalState {
	uint8_t fourOn[WUI_PAD_SOURCES][WUI_SS_COUNT];
} WuiPadEvalState;
int wui_pad_eval(const WuiPadPreset *p, int player, const WuiPadInput in[WUI_PAD_SOURCES],
                 WuiPadEvalState *state, WuiTargetState *out, int max);

#ifdef __cplusplus
}
#endif
