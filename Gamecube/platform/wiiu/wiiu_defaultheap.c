/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <malloc.h>
#include <stdint.h>
#include <stdlib.h>
#include <coreinit/memdefaultheap.h>

#define DH_LINE 64u

void *__wut_alloc_from_defaultheap_ex(uint32_t size, int32_t align)
{
	uint32_t a = align < 0 ? (uint32_t)-align : (uint32_t)align;
	if (a < DH_LINE) a = DH_LINE;
	return memalign(a, (size + DH_LINE - 1u) & ~(DH_LINE - 1u));
}

void *__wut_alloc_from_defaultheap(uint32_t size)
{
	return __wut_alloc_from_defaultheap_ex(size, DH_LINE);
}

void __wut_free_to_defaultheap(void *ptr)
{
	free(ptr);
}

void __init_wut_defaultheap(void)
{
	MEMAllocFromDefaultHeap = __wut_alloc_from_defaultheap;
	MEMAllocFromDefaultHeapEx = __wut_alloc_from_defaultheap_ex;
	MEMFreeToDefaultHeap = __wut_free_to_defaultheap;
}

void __fini_wut_defaultheap(void)
{
}
