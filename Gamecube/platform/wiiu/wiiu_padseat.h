/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef WIIU_PADSEAT_H
#define WIIU_PADSEAT_H

static inline int wiiu_padseat_port1(unsigned ctrl)
{
	return (ctrl & 0x2002) == 0x0002;
}

static inline int wiiu_padseat_port2(unsigned ctrl)
{
	return (ctrl & 0x2002) == 0x2002;
}

static inline int wiiu_padseat_released(unsigned ctrl, int p2_plugged)
{
	return wiiu_padseat_port1(ctrl) || (wiiu_padseat_port2(ctrl) && p2_plugged);
}

static inline int wiiu_padseat_bufc(unsigned padst, unsigned parp)
{
	if (padst == 1) return 1;
	if (padst == 2) return parp < 4 ? (int)parp + 1 : 5;
	return 5;
}

#endif
