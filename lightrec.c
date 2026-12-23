#if defined(__WIIU__)
#include <wut.h>
#endif

#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <unistd.h>
#include <signal.h>
#include <assert.h>
#include <sys/stat.h>

#include "cdrom.h"
#include "gte.h"
#include "mdec.h"
#include "psxdma.h"
#include "psxhw.h"
#include "psxmem.h"
#include "r3000a.h"
#include "psxinterpreter.h"
#include "psxhle.h"
#if defined(__WIIU__)
#include <coreinit/cache.h>
#include <coreinit/codegen.h>
#include <coreinit/core.h>
#include <coreinit/memorymap.h>
#include <malloc.h>
#include <coreinit/time.h>
#include "Gamecube/platform/wiiu/wiiu_ctr.h"
#include "Gamecube/platform/wiiu/wiiu_cfg.h"
extern OSTime wiiu_tb_now(void);
extern u64 wiiu_tb_us(OSTime dt);
extern void wiiu_log_write_safe(const char *);
#else
#include "Gamecube/MEM2.h"
#include "Gamecube/PadSSSPSX.h"
#endif
#include "deps/lightrec/lightrec.h"

#define ARRAY_SIZE(x) (sizeof(x) ? sizeof(x) / sizeof((x)[0]) : 0)

#ifdef __GNUC__
#	define likely(x)       __builtin_expect(!!(x),1)
#	define unlikely(x)     __builtin_expect(!!(x),0)
#else
#	define likely(x)       (x)
#	define unlikely(x)     (x)
#endif

#define BUF_SIZE 0x400000 // 4 MiB code buffer for Lightrec and DYNAREC
static s8 *code_buffer = NULL;
#if defined(__WIIU__)
static s8 code_buffer_array[BUF_SIZE] __attribute__((section(".text.jit"), aligned(64)));

static int wiiu_cg_active = 0;
static int wiiu_cg_depth  = 0;

unsigned int wiiu_jit_emits       = 0;
unsigned int wiiu_jit_invalidates = 0;
unsigned int wiiu_wx_switches     = 0;

void wiiu_codegen_write(void)
{
	if (wiiu_cg_active && wiiu_cg_depth++ == 0) {
		wiiu_wx_switches++;
		OSSwitchSecCodeGenMode(CODEGEN_RW_);
	}
}
void wiiu_codegen_exec(void)
{
	if (wiiu_cg_active && --wiiu_cg_depth == 0) {
		wiiu_wx_switches++;
		OSSwitchSecCodeGenMode(CODEGEN_R_X);
	}
}
s8 *wiiu_lightrec_code_buffer(void) { return code_buffer; }
s8 *wiiu_lightrec_static_buffer(void) { return code_buffer_array; }
#endif
static struct lightrec_state *lightrec_state;

static char *name = "sd:/WiiStation/WiiStation.elf";

extern u32 event_cycles[PSXINT_COUNT];
extern u32 next_interupt;

static bool use_lightrec_interpreter = false;
static bool use_pcsx_interpreter = false;

void wiiu_lightrec_set_interp(int on) { use_lightrec_interpreter = !!on; }
int  wiiu_lightrec_get_interp(void)    { return use_lightrec_interpreter; }
static bool block_stepping;

enum my_cp2_opcodes {
	OP_CP2_RTPS		= 0x01,
	OP_CP2_NCLIP		= 0x06,
	OP_CP2_OP		= 0x0c,
	OP_CP2_DPCS		= 0x10,
	OP_CP2_INTPL		= 0x11,
	OP_CP2_MVMVA		= 0x12,
	OP_CP2_NCDS		= 0x13,
	OP_CP2_CDP		= 0x14,
	OP_CP2_NCDT		= 0x16,
	OP_CP2_NCCS		= 0x1b,
	OP_CP2_CC		= 0x1c,
	OP_CP2_NCS		= 0x1e,
	OP_CP2_NCT		= 0x20,
	OP_CP2_SQR		= 0x28,
	OP_CP2_DCPL		= 0x29,
	OP_CP2_DPCT		= 0x2a,
	OP_CP2_AVSZ3		= 0x2d,
	OP_CP2_AVSZ4		= 0x2e,
	OP_CP2_RTPT		= 0x30,
	OP_CP2_GPF		= 0x3d,
	OP_CP2_GPL		= 0x3e,
	OP_CP2_NCCT		= 0x3f,
};

static void (*cp2_ops[])(struct psxCP2Regs *) = {
	[OP_CP2_RTPS] = gteRTPS,
	[OP_CP2_NCLIP] = gteNCLIP,
	[OP_CP2_OP] = gteOP,
	[OP_CP2_DPCS] = gteDPCS,
	[OP_CP2_INTPL] = gteINTPL,
	[OP_CP2_MVMVA] = gteMVMVA,
	[OP_CP2_NCDS] = gteNCDS,
	[OP_CP2_CDP] = gteCDP,
	[OP_CP2_NCDT] = gteNCDT,
	[OP_CP2_NCCS] = gteNCCS,
	[OP_CP2_CC] = gteCC,
	[OP_CP2_NCS] = gteNCS,
	[OP_CP2_NCT] = gteNCT,
	[OP_CP2_SQR] = gteSQR,
	[OP_CP2_DCPL] = gteDCPL,
	[OP_CP2_DPCT] = gteDPCT,
	[OP_CP2_AVSZ3] = gteAVSZ3,
	[OP_CP2_AVSZ4] = gteAVSZ4,
	[OP_CP2_RTPT] = gteRTPT,
	[OP_CP2_GPF] = gteGPF,
	[OP_CP2_GPL] = gteGPL,
	[OP_CP2_NCCT] = gteNCCT,
};

static char cache_buf[64 * 1024];

static void cop2_op(struct lightrec_state *state, u32 func)
{
	struct lightrec_registers *regs = lightrec_get_registers(state);

	psxRegs.code = func;

	if (unlikely(!cp2_ops[func & 0x3f])) {
		#ifdef SHOW_DEBUG
		fprintf(stderr, "Invalid CP2 function %u\n", func);
		#endif // SHOW_DEBUG
	} else {
		/* This works because regs->cp2c comes right after regs->cp2d,
		 * so it can be cast to a pcsxCP2Regs pointer. */
		cp2_ops[func & 0x3f]((psxCP2Regs *) regs->cp2d);
	}
}

static bool has_interrupt(void)
{
	struct lightrec_registers *regs = lightrec_get_registers(lightrec_state);

	return ((psxHu32(0x1070) & psxHu32(0x1074)) &&
		(regs->cp0[12] & 0x401) == 0x401) ||
		(regs->cp0[12] & regs->cp0[13] & 0x0300);
}

static void lightrec_tansition_to_pcsx(struct lightrec_state *state)
{
	psxRegs.cycle += lightrec_current_cycle_count(state) / 1024;
	lightrec_reset_cycle_count(state, 0);
}

static void lightrec_tansition_from_pcsx(struct lightrec_state *state)
{
	s32 cycles_left = next_interupt - psxRegs.cycle;

	if (block_stepping || cycles_left <= 0 || has_interrupt()) {
#ifdef __WIIU__
		extern unsigned int wiiu_exit_cause[2];
		wiiu_exit_cause[cycles_left <= 0 ? 0 : 1]++;
#endif
		lightrec_set_exit_flags(state, LIGHTREC_EXIT_CHECK_INTERRUPT);
	} else {
		if (cycles_left > 0x3fffff)
			cycles_left = 0x3fffff;
		lightrec_set_target_cycle_count(state, cycles_left * 1024);
	}
}

static void hw_write_byte(struct lightrec_state *state,
			  u32 op, void *host, u32 mem, u32 val)
{
	lightrec_tansition_to_pcsx(state);

	psxHwWrite8(mem, val);

	lightrec_tansition_from_pcsx(state);
}

static void hw_write_half(struct lightrec_state *state,
			  u32 op, void *host, u32 mem, u32 val)
{
	lightrec_tansition_to_pcsx(state);

	psxHwWrite16(mem, val);

	lightrec_tansition_from_pcsx(state);
}

static void hw_write_word(struct lightrec_state *state,
			  u32 op, void *host, u32 mem, u32 val)
{
	lightrec_tansition_to_pcsx(state);

	psxHwWrite32(mem, val);

	lightrec_tansition_from_pcsx(state);
}

static u8 hw_read_byte(struct lightrec_state *state, u32 op, void *host, u32 mem)
{
	u8 val;

	lightrec_tansition_to_pcsx(state);

	val = psxHwRead8(mem);

	lightrec_tansition_from_pcsx(state);

	return val;
}

static u16 hw_read_half(struct lightrec_state *state,
			u32 op, void *host, u32 mem)
{
	u16 val;

	lightrec_tansition_to_pcsx(state);

	val = psxHwRead16(mem);

	lightrec_tansition_from_pcsx(state);

	return val;
}

static u32 hw_read_word(struct lightrec_state *state,
			u32 op, void *host, u32 mem)
{
	u32 val;

	lightrec_tansition_to_pcsx(state);

	val = psxHwRead32(mem);

	lightrec_tansition_from_pcsx(state);

	return val;
}

static struct lightrec_mem_map_ops hw_regs_ops = {
	.sb = hw_write_byte,
	.sh = hw_write_half,
	.sw = hw_write_word,
	.lb = hw_read_byte,
	.lh = hw_read_half,
	.lw = hw_read_word,
};

static u32 cache_ctrl;

static void cache_ctrl_write_word(struct lightrec_state *state,
				  u32 op, void *host, u32 mem, u32 val)
{
	cache_ctrl = val;
}

static u32 cache_ctrl_read_word(struct lightrec_state *state,
				u32 op, void *host, u32 mem)
{
	return cache_ctrl;
}

static struct lightrec_mem_map_ops cache_ctrl_ops = {
	.sw = cache_ctrl_write_word,
	.lw = cache_ctrl_read_word,
};

static void openbus_write(struct lightrec_state *state, u32 op,
			  void *host, u32 addr, u32 data)
{
	(void)state; (void)op; (void)host; (void)addr; (void)data;
}

static u8 openbus_read_byte(struct lightrec_state *state, u32 op,
			    void *host, u32 addr)
{
	(void)state; (void)op; (void)host; (void)addr;
	return 0xff;
}

static u16 openbus_read_half(struct lightrec_state *state, u32 op,
			     void *host, u32 addr)
{
	(void)state; (void)op; (void)host; (void)addr;
	return 0xffff;
}

static u32 openbus_read_word(struct lightrec_state *state, u32 op,
			     void *host, u32 addr)
{
	(void)state; (void)op; (void)host; (void)addr;
	return 0xffffffff;
}

static struct lightrec_mem_map_ops openbus_ops = {
	.sb = openbus_write,
	.sh = openbus_write,
	.sw = openbus_write,
	.lb = openbus_read_byte,
	.lh = openbus_read_half,
	.lw = openbus_read_word,
};

#define WIIU_MAP_OPENBUS 12

static struct lightrec_mem_map lightrec_map[WIIU_MAP_OPENBUS + 1] = {
	[PSX_MAP_KERNEL_USER_RAM] = {
		/* Kernel and user memory */
		.pc = 0x00000000,
		.length = 0x200000,
	},
	[PSX_MAP_BIOS] = {
		/* BIOS */
		.pc = 0x1fc00000,
		.length = 0x80000,
	},
	[PSX_MAP_SCRATCH_PAD] = {
		/* Scratch pad */
		.pc = 0x1f800000,
		.length = 0x400,
	},
	[PSX_MAP_PARALLEL_PORT] = {
		/* Parallel port */
		.pc = 0x1f000000,
		.length = 0x10000,
	},
	[PSX_MAP_HW_REGISTERS] = {
		/* Hardware registers */
		.pc = 0x1f801000,
		.length = 0x8000,
		.ops = &hw_regs_ops,
	},
	[PSX_MAP_CACHE_CONTROL] = {
		/* Cache control */
		.pc = 0x5ffe0130,
		.length = 4,
		.ops = &cache_ctrl_ops,
	},

	/* Mirrors of the kernel/user memory */
	[PSX_MAP_MIRROR1] = {
		.pc = 0x00200000,
		.length = 0x200000,
		.mirror_of = &lightrec_map[PSX_MAP_KERNEL_USER_RAM],
	},
	[PSX_MAP_MIRROR2] = {
		.pc = 0x00400000,
		.length = 0x200000,
		.mirror_of = &lightrec_map[PSX_MAP_KERNEL_USER_RAM],
	},
	[PSX_MAP_MIRROR3] = {
		.pc = 0x00600000,
		.length = 0x200000,
		.mirror_of = &lightrec_map[PSX_MAP_KERNEL_USER_RAM],
	},

	/* Mirror of the parallel port. Only used by the PS2/PS3 BIOS */
	[PSX_MAP_PPORT_MIRROR] = {
		.pc = 0x1fa00000,
		.length = 0x10000,
		.mirror_of = &lightrec_map[PSX_MAP_PARALLEL_PORT],
	},

	/* Code buffer */
	[PSX_MAP_CODE_BUFFER] = {
		.length = BUF_SIZE, //sizeof(code_buffer),
	},

	[WIIU_MAP_OPENBUS] = {
		.pc = 0x00800000,
		.length = 0x80000000 - 0x00800000,
		.ops = &openbus_ops,
	},
};

static void lightrec_enable_ram(struct lightrec_state *state, bool enable)
{
	if (enable)
		memcpy(psxM, cache_buf, sizeof(cache_buf));
	else
		memcpy(cache_buf, psxM, sizeof(cache_buf));
}
static bool lightrec_can_hw_direct(u32 kaddr, bool is_write, u8 size)
{
#ifdef __WIIU__
	{
		extern int wiiu_nodirect;
		if (wiiu_nodirect && kaddr >= 0x1f801040 && kaddr <= 0x1f801074)
			return false;
	}
#endif
	if (is_write && size != 32) {
		// force32 so must go through handlers
		if (0x1f801000 <= kaddr && kaddr < 0x1f801024)
			return false;
		if ((kaddr & 0x1fffff80) == 0x1f801080) // dma
			return false;
	}

	switch (size) {
	case 8:
		switch (kaddr) {
		case 0x1f801040:
		case 0x1f801050:
		case 0x1f801800:
		case 0x1f801801:
		case 0x1f801802:
		case 0x1f801803:
			return false;
		default:
			return kaddr < 0x1f801c00 || kaddr >= 0x1f802000;
		}
	case 16:
		switch (kaddr) {
		case 0x1f801040:
		case 0x1f801044:
		case 0x1f801048:
		case 0x1f80104a:
		case 0x1f80104e:
		case 0x1f801050:
		case 0x1f801054:
		case 0x1f80105a:
		case 0x1f80105e:
		case 0x1f801100:
		case 0x1f801104:
		case 0x1f801108:
		case 0x1f801110:
		case 0x1f801114:
		case 0x1f801118:
		case 0x1f801120:
		case 0x1f801124:
		case 0x1f801128:
			return false;
		case 0x1f801070:
		case 0x1f801074:
			return !is_write;
		default:
			return kaddr < 0x1f801c00 || kaddr >= 0x1f802000;
		}
	default:
		switch (kaddr) {
		case 0x1f801040:
		case 0x1f801044:
		case 0x1f801050:
		case 0x1f801100:
		case 0x1f801104:
		case 0x1f801108:
		case 0x1f801110:
		case 0x1f801114:
		case 0x1f801118:
		case 0x1f801120:
		case 0x1f801124:
		case 0x1f801128:
		case 0x1f801810:
		case 0x1f801814:
		case 0x1f801820:
		case 0x1f801824:
			return false;
		case 0x1f801070:
		case 0x1f801074:
		case 0x1f801088:
		case 0x1f80108c:
		case 0x1f801098:
		case 0x1f80109c:
		case 0x1f8010a8:
		case 0x1f8010ac:
		case 0x1f8010b8:
		case 0x1f8010bc:
		case 0x1f8010c8:
		case 0x1f8010cc:
		case 0x1f8010e8:
		case 0x1f8010ec:
		case 0x1f8010f4:
			return !is_write;
		default:
			return kaddr < 0x1f801c00 || kaddr >= 0x1f802000;
		}
	}
}

extern void DCFlushRange(void *ptr, u32 len);
extern void ICInvalidateRange(void *ptr, u32 len);

static void lightrec_code_inv(void *ptr, uint32_t len)
{
	DCFlushRange(ptr, len);
	ICInvalidateRange(ptr, len);
}

static const struct lightrec_ops lightrec_ops = {
	.cop2_op = cop2_op,
	.enable_ram = lightrec_enable_ram,
	.hw_direct = lightrec_can_hw_direct,
	.code_inv = lightrec_code_inv,
};

#if defined(__WIIU__)
u32 wiiu_lr_vabase;
extern u32 hSyncCount;
uintptr_t wiiu_addr_gpuIdleAfter = (uintptr_t)&psxRegs.gpuIdleAfter;
uintptr_t wiiu_addr_psxCycle     = (uintptr_t)&psxRegs.cycle;
uintptr_t wiiu_addr_hSyncCount   = (uintptr_t)&hSyncCount;

int wiiu_lr_vm_setup(void)
{
	static const u32 SPAN = 0x20000000;
	static void *ram, *ppt, *scr, *bios;
	struct { u32 gofs; void **buf; u32 size; } pieces[] = {
		{ 0x00000000, &ram,  0x200000 },
		{ 0x00200000, &ram,  0x200000 },
		{ 0x00400000, &ram,  0x200000 },
		{ 0x00600000, &ram,  0x200000 },
		{ 0x1f000000, &ppt,  OS_PAGE_SIZE },
		{ 0x1fa00000, &ppt,  OS_PAGE_SIZE },
		{ 0x1f800000, &scr,  OS_PAGE_SIZE },
		{ 0x1fc00000, &bios, 0x80000 },
	};
	u32 base;
	unsigned i, nmapped = 0;
	if (wiiu_lr_vabase) return 0;
	ram  = memalign(OS_PAGE_SIZE, 0x200000);
	ppt  = memalign(OS_PAGE_SIZE, OS_PAGE_SIZE);
	scr  = memalign(OS_PAGE_SIZE, OS_PAGE_SIZE);
	bios = memalign(OS_PAGE_SIZE, 0x80000);
	base = OSAllocVirtAddr(0, SPAN, 0);
	SysPrintf("[WiiStation] lrmap: va base=%08x ram=%p(%08x) bios=%p\n",
		  base, ram, ram ? OSEffectiveToPhysical((u32)ram) : 0, bios);
	if (!ram || !ppt || !scr || !bios || !base)
		goto fail;

	for (i = 0; i < sizeof(pieces)/sizeof(pieces[0]); i++) {
		u32 phys = OSEffectiveToPhysical((u32)*pieces[i].buf);
		if (!OSMapMemory(base + pieces[i].gofs, phys, pieces[i].size,
				 OS_MAP_MEMORY_READ_WRITE)) {
			SysPrintf("[WiiStation] lrmap: OSMapMemory +%08x phys %08x sz %x failed\n",
				  pieces[i].gofs, phys, pieces[i].size);
			goto fail;
		}
		nmapped = i + 1;
	}

	*(volatile u32 *)(base + 4) = 0xA2F1A2F1;
	if (*(volatile u32 *)(base + 0x200000 + 4) != 0xA2F1A2F1 ||
	    *(volatile u32 *)((u8 *)ram + 4) != 0xA2F1A2F1)
		goto fail_alias;
	*(volatile u32 *)(base + 0x600000 + 8) = 0x5B3C5B3C;
	if (*(volatile u32 *)(base + 8) != 0x5B3C5B3C)
		goto fail_alias;

	memcpy(ram, psxM, 0x200000);
	memcpy(ppt, psxP ? psxP : &psxM[0x200000], 0x10000);
	memcpy(scr, psxH ? psxH : &psxM[0x210000], 0x10000);
	memcpy(bios, psxR, 0x80000);
	psxM = (s8 *)ram;
	psxP = (s8 *)ppt;
	psxH = (s8 *)scr;
	psxR = (s8 *)bios;

	wiiu_lr_vabase = base;
	SysPrintf("[WiiStation] lrmap: guest VA window at %08x (flat map on)\n", base);
	return 0;

fail_alias:
	SysPrintf("[WiiStation] lrmap: mirror alias probe failed (not a phys alias)\n");
fail:
	for (i = 0; i < nmapped; i++)
		OSUnmapMemory(base + pieces[i].gofs, pieces[i].size);
	if (base)
		OSFreeVirtAddr(base, SPAN);
	free(ram); free(ppt); free(scr); free(bios);
	ram = ppt = scr = bios = NULL;
	return -1;
}
#endif

static int lightrec_plugin_init(void)
{
	SysPrintf("[WiiStation] lightrec_plugin_init\n");

#if defined(__WIIU__)
	{
		void *cg = NULL;
		u32 cg_size = 0;
		OSGetCodegenVirtAddrRange(&cg, &cg_size);
		u32 cur_core = OSGetCoreId();
		u32 cg_core  = OSGetCodegenCore();
		int cemu_no_wx = (cg_core == 0);
		BOOL can_wx;
		if (cemu_no_wx) {
			can_wx = TRUE;
		} else {
			can_wx = OSSwitchSecCodeGenMode(CODEGEN_RW_);
			if (can_wx)
				OSSwitchSecCodeGenMode(CODEGEN_R_X);
		}
		SysPrintf("[WiiStation] codegen: va=%p sz=%uMiB core=%u cur=%u wx=%d cemu_no_wx=%d\n",
			  cg, cg_size >> 20, cg_core, cur_core, (int)!!can_wx, cemu_no_wx);
		if (cg && cg_size >= BUF_SIZE && can_wx) {
			code_buffer = cg;
			wiiu_cg_active = !cemu_no_wx;
			SysPrintf("[WiiStation] lightrec: code buffer %p (codegen, %u MiB)\n",
				  code_buffer, cg_size >> 20);
		} else if (cg && cg_size >= BUF_SIZE) {
			SysPrintf("[WiiStation] lightrec: codegen unusable (wx=%d) — dynarec disabled\n",
				  (int)can_wx);
			return -1;
		} else {
			code_buffer = code_buffer_array;
			wiiu_cg_active = 0;
			SysPrintf("[WiiStation] lightrec: code buffer %p (.text.jit fallback)\n",
				  code_buffer);
		}
	}
#else
	code_buffer = (s8 *) LIGHTREC_BUF_LO;
#endif
#if defined(__WIIU__)
	if (wiiu_lr_vabase) {
		u32 b = wiiu_lr_vabase;
		lightrec_map[PSX_MAP_KERNEL_USER_RAM].address = (void *)(b + 0x00000000);
		lightrec_map[PSX_MAP_MIRROR1].address       = (void *)(b + 0x00200000);
		lightrec_map[PSX_MAP_MIRROR2].address       = (void *)(b + 0x00400000);
		lightrec_map[PSX_MAP_MIRROR3].address       = (void *)(b + 0x00600000);
		lightrec_map[PSX_MAP_PARALLEL_PORT].address = (void *)(b + 0x1f000000);
		lightrec_map[PSX_MAP_PPORT_MIRROR].address  = (void *)(b + 0x1fa00000);
		lightrec_map[PSX_MAP_SCRATCH_PAD].address   = (void *)(b + 0x1f800000);
		lightrec_map[PSX_MAP_HW_REGISTERS].address  = (void *)(b + 0x1f801000);
		lightrec_map[PSX_MAP_BIOS].address          = (void *)(b + 0x1fc00000);
	} else
#endif
	{
		lightrec_map[PSX_MAP_KERNEL_USER_RAM].address = psxM;
		lightrec_map[PSX_MAP_BIOS].address = psxR;
		lightrec_map[PSX_MAP_SCRATCH_PAD].address = psxH;
		lightrec_map[PSX_MAP_HW_REGISTERS].address = psxH + 0x1000;
		lightrec_map[PSX_MAP_PARALLEL_PORT].address = psxP;
	}
	lightrec_map[PSX_MAP_CODE_BUFFER].address = code_buffer;

	lightrec_state = lightrec_init(name,
			lightrec_map, ARRAY_SIZE(lightrec_map),
			&lightrec_ops);
	if (!lightrec_state) {
		SysPrintf("[WiiStation] lightrec_plugin_init: lightrec_init failed\n");
		return -1;
	}

	lightrec_set_unsafe_opt_flags(lightrec_state, Config.hacks.lightrec_hacks);

#if !defined(__WIIU__)
	signal(SIGPIPE, exit);
#endif

	SysPrintf("[WiiStation] lightrec_plugin_init: done\n");
	return 0;
}

static void lightrec_plugin_sync_regs_to_pcsx(bool need_cp2);
static void lightrec_plugin_sync_regs_from_pcsx(bool need_cp2);

static void schedule_timeslice(void)
{
	u32 i, c = psxRegs.cycle;
	u32 irqs = psxRegs.interrupt;
	s32 min, dif;

	min = PSXCLK;
	for (i = 0; irqs != 0; i++, irqs >>= 1) {
		if (!(irqs & 1))
			continue;
		dif = event_cycles[i] - c;
		if (0 < dif && dif < min)
			min = dif;
	}
	next_interupt = c + min;
}

static void irqNoOp() {
}

typedef void (irq_func)();

static irq_func * const irq_funcs[] = {
	[PSXINT_SIO]	= sioInterrupt,
	[PSXINT_CDR]	= cdrInterrupt,
	[PSXINT_CDREAD]	= cdrPlayReadInterrupt,
	[PSXINT_GPUDMA]	= gpuInterrupt,
	[PSXINT_MDECOUTDMA] = mdec1Interrupt,
	[PSXINT_SPUDMA]	= spuInterrupt,
	[PSXINT_MDECINDMA] = mdec0Interrupt,
	[PSXINT_GPUOTCDMA] = gpuotcInterrupt,
	[PSXINT_CDRDMA] = cdrDmaInterrupt,
	[PSXINT_NEWDRC_CHECK] = irqNoOp,
	[PSXINT_CDRLID] = cdrLidSeekInterrupt,
	[PSXINT_SPU_UPDATE] = spuUpdate,
	[PSXINT_SPU_IRQ] = spuDelayedIrq,
	[PSXINT_RCNT] = psxRcntUpdate,
	[PSXINT_LIGHTGUN] = irqNoOp,
};

/* local dupe of psxBranchTest, using event_cycles */
void irq_test(psxCP0Regs *cp0)
{
	u32 cycle = psxRegs.cycle;
	u32 irq, irq_bits;

#ifdef __WIIU__
	{ extern unsigned long long wiiu_disp_us; OSTime _d0 = wiiu_tb_now();
	  extern volatile int wiiu_gamecode_seen;
	  if (!wiiu_gamecode_seen && psxRegs.pc >= 0x80010000 &&
	      psxRegs.pc < 0x80800000)
		  wiiu_gamecode_seen = 1;
#endif
	for (irq = 0, irq_bits = psxRegs.interrupt; irq_bits != 0; irq++, irq_bits >>= 1) {
		if (!(irq_bits & 1))
			continue;
		if ((s32)(cycle - event_cycles[irq]) >= 0) {
			// note: irq_funcs() also modify psxRegs.interrupt
			psxRegs.interrupt &= ~(1u << irq);
#ifdef __WIIU__
			{ extern unsigned int wiiu_irq_fire[24]; wiiu_irq_fire[irq]++;
			  extern unsigned long long wiiu_irq_us_ev[24];
			  extern ws_phset wiiu_ph;
			  static const signed char phmap[24] = {
				[0 ... 23] = WS_PH_IRQ,
				[0]=WS_PH_IO,   [1]=WS_PH_CD,  [2]=WS_PH_CD,
				[3]=WS_PH_DMA,  [12]=WS_PH_CD, [14]=WS_PH_SPU,
			  };
			  int _ph = phmap[irq];
			  int _pv = wiiu_ph.cur;
			  OSTime _e0 = wiiu_tb_now();
			  ws_ph_switch(&wiiu_ph, _ph, (unsigned long long)_e0);
			  irq_funcs[irq]();
			  wiiu_irq_us_ev[irq] += wiiu_tb_us(wiiu_tb_now() - _e0);
			  ws_ph_switch(&wiiu_ph, _pv,
				       (unsigned long long)wiiu_tb_now());
			}
#else
			irq_funcs[irq]();
#endif
		}
	}
#ifdef __WIIU__
	  wiiu_disp_us += wiiu_tb_us(wiiu_tb_now() - _d0); }
#endif
#ifdef __WIIU__
	{
		extern unsigned int wiiu_irq_fire[24];
		extern int wiiu_frame_count(void);
		extern void wiiu_cdr_dump(const char *tag);
		static u32 last_cdr, last_cdread, last_sio, last_frm;
		static int cdr_ev_stall, dumps_this_freeze;
		static unsigned int frm_still;
		if (wiiu_irq_fire[PSXINT_SIO] != last_sio) {
			u32 frm = wiiu_frame_count();
			if (frm != last_frm) {
				last_frm = frm;
				frm_still = 0;
				dumps_this_freeze = 0;
			} else {
				frm_still++;
			}
			if (wiiu_irq_fire[PSXINT_CDR] == last_cdr &&
			    wiiu_irq_fire[PSXINT_CDREAD] == last_cdread &&
			    wiiu_irq_fire[PSXINT_CDREAD] > 400 &&
			    frm_still >= 600) {
				if (++cdr_ev_stall == 5 ||
				    ((cdr_ev_stall % 4000) == 0 &&
				     dumps_this_freeze < 3)) {
					dumps_this_freeze++;
					wiiu_cdr_dump("irq-ev-stall");
				}
			} else {
				cdr_ev_stall = 0;
			}
		}
		last_cdr = wiiu_irq_fire[PSXINT_CDR];
		last_cdread = wiiu_irq_fire[PSXINT_CDREAD];
		last_sio = wiiu_irq_fire[PSXINT_SIO];
	}
#endif

	cp0->n.Cause &= ~0x400;
	if (psxHu32(0x1070) & psxHu32(0x1074))
		cp0->n.Cause |= 0x400;
	if (((cp0->n.Cause | 1) & cp0->n.SR & 0x401) == 0x401) {
#ifdef __WIIU__
		extern int wiiu_mcd_trace;
		extern unsigned int sio_mcdst(void);
		extern unsigned long long wiiu_exc_us; extern unsigned int wiiu_exc_n;
		OSTime _e0 = wiiu_tb_now();
		static int irqn;
		u32 st = psxHu32(0x1070);
		if (wiiu_mcd_trace && irqn < 96 && (sio_mcdst() || (st & 0x80))) {
			irqn++;
			SysPrintf("[cpuirq] irq pc=%08x istat=%04x imask=%04x sr=%08x mcdst=%d\n",
				psxRegs.pc, st, psxHu32(0x1074), cp0->n.SR, sio_mcdst());
		}
#endif
		psxException(0, 0, cp0);
		//pending_exception = 1;
#ifdef __WIIU__
		wiiu_exc_us += wiiu_tb_us(wiiu_tb_now() - _e0); wiiu_exc_n++;
#endif
	}

#ifdef __WIIU__
	{
		extern volatile int wiiu_state_request;
		extern void wiiu_state_poll(void);
		if (wiiu_state_request)
			wiiu_state_poll();
	}
	{
		extern void wiiu_emu_tick(void);
		extern unsigned long long wiiu_tick_us;
		OSTime _t0 = wiiu_tb_now();
		wiiu_emu_tick();
		wiiu_tick_us += wiiu_tb_us(wiiu_tb_now() - _t0);
	}
#endif
}

#ifdef __WIIU__
u32 wiiu_pc_ring[64];
int wiiu_pc_ring_i;
int wiiu_pc_ring_frozen;
static u32 wiiu_last_cycle;
static int wiiu_rewind_logged;
#endif
void gen_interupt(psxCP0Regs *cp0)
{
	//printf("%08x, %u->%u (%d)\r\n", psxRegs.pc, psxRegs.cycle,
	//	next_interupt, next_interupt - psxRegs.cycle);
#ifdef __WIIU__
	if (!wiiu_rewind_logged && psxRegs.cycle < wiiu_last_cycle &&
	    wiiu_last_cycle - psxRegs.cycle > 0x1000000) {
		wiiu_rewind_logged = 1;
		SysPrintf("[lr] REWIND pc=%08x cyc %u -> %u nextint=%u\n",
			  psxRegs.pc, wiiu_last_cycle, psxRegs.cycle, next_interupt);
		for (int i = 0; i < PSXINT_COUNT; i++)
			if (psxRegs.interrupt & (1u << i))
				SysPrintf("[lr]   ev[%d] cyc=%u (diff %d)\n", i,
					  event_cycles[i],
					  (int)(event_cycles[i] - psxRegs.cycle));
	}
	wiiu_last_cycle = psxRegs.cycle;
	if (!wiiu_pc_ring_frozen) {
		wiiu_pc_ring[wiiu_pc_ring_i] = psxRegs.pc;
		wiiu_pc_ring_i = (wiiu_pc_ring_i + 1) & 63;
		if ((psxRegs.pc & 0x1fffff) == 0x53d28)
			wiiu_pc_ring_frozen = 1;
	}
#endif
	irq_test(cp0);
	schedule_timeslice();
}

#ifdef __WIIU__
unsigned int wiiu_exec_slices;
unsigned int wiiu_blk_slices;
static u32 wiiu_lr_gen, wiiu_lr_exec_n;
unsigned int wiiu_lrexit[8];
unsigned long long wiiu_irq_us_ev[24];
unsigned int wiiu_exit_cause[2];
unsigned long long wiiu_cyc_req;
#endif
static void lightrec_plugin_execute_internal(bool block_only)
{
	struct lightrec_registers *regs;
	u32 flags, cycles_pcsx;

	regs = lightrec_get_registers(lightrec_state);
#if defined(__WIIU__)
	{ extern volatile unsigned int wiiu_fg_reacq_n;
	  static unsigned int ls_last;
	  if (ls_last != wiiu_fg_reacq_n) { ls_last = wiiu_fg_reacq_n;
		  extern void wiiu_log_write_safe(const char *);
		  wiiu_log_write_safe("[ls] dispatch resumed\n"); } }
	OSTime _irqt0 = wiiu_tb_now();
	{ extern ws_phset wiiu_ph;
	  ws_ph_switch(&wiiu_ph, WS_PH_IRQ, _irqt0); }
#endif
	gen_interupt((psxCP0Regs *)regs->cp0);
#if defined(__WIIU__)
	{ extern unsigned long long wiiu_irq_us;
	  wiiu_irq_us += wiiu_tb_us(wiiu_tb_now() - _irqt0); }
	{ extern ws_phset wiiu_ph;
	  ws_ph_switch(&wiiu_ph, WS_PH_CPU, wiiu_tb_now()); }
	{ extern volatile unsigned int wiiu_fg_reacq_n;
	  static unsigned int gi_last;
	  if (gi_last != wiiu_fg_reacq_n) { gi_last = wiiu_fg_reacq_n;
		  extern void wiiu_log_write_safe(const char *);
		  wiiu_log_write_safe("[g<] post-interupt\n"); } }
#endif
	cycles_pcsx = next_interupt - psxRegs.cycle;
#if defined(__WIIU__)
	if (unlikely((s32)cycles_pcsx <= 0)) {
		extern volatile unsigned int wiiu_probe_epoch;
		static unsigned int pin_n, pin_ep = ~0u;
		if (pin_ep != wiiu_probe_epoch) { pin_ep = wiiu_probe_epoch; pin_n = 0; }
		if (++pin_n < 40 || (pin_n % 4000) == 0) {
			u32 ir = psxRegs.interrupt;
			SysPrintf("[pin] #%u pc=%08x cyc=%u nextint=%u armed=%08x\n",
				  pin_n, psxRegs.pc, psxRegs.cycle,
				  next_interupt, ir);
			for (int i = 0; i < PSXINT_COUNT; i++)
				if (ir & (1u << i))
					SysPrintf("[pin]  ev%d abs=%u dif=%d\n", i,
						  event_cycles[i],
						  (int)(event_cycles[i] - psxRegs.cycle));
		}
		cycles_pcsx = 16;
	} else if (unlikely(cycles_pcsx <= 512)) {
		static unsigned int small_n;
		if (++small_n < 40 || (small_n % 20000) == 0) {
			u32 ir = psxRegs.interrupt;
			int best = -1; s32 bd = 0x7fffffff;
			for (int i = 0; i < PSXINT_COUNT; i++) {
				if (!(ir & (1u << i))) continue;
				s32 d = (s32)(event_cycles[i] - psxRegs.cycle);
				if (d > 0 && d < bd) { bd = d; best = i; }
			}
			SysPrintf("[sm] #%u pc=%08x cyc=%u slice=%u min_ev=%d dif=%d armed=%08x\n",
				  small_n, psxRegs.pc, psxRegs.cycle, cycles_pcsx,
				  best, bd, ir);
		}
	}
#else
	assert((s32)cycles_pcsx > 0);
#endif

	// step during early boot so that 0x80030000 fastboot hack works
	block_stepping = block_only;
	if (block_only)
		cycles_pcsx = 0;

	if (cycles_pcsx > 0x100000)
		cycles_pcsx = 0x100000;
#if defined(__WIIU__)
	{
		extern unsigned int wiiu_maxslice;
		if (wiiu_maxslice && cycles_pcsx > wiiu_maxslice)
			cycles_pcsx = wiiu_maxslice;
	}
#endif
	u32 cycles_lightrec = cycles_pcsx * 1024;
#if defined(__WIIU__)
	OSTime _cput0 = wiiu_tb_now();
	wiiu_exec_slices++;
	wiiu_cyc_req += cycles_pcsx;
	if (block_only) { extern unsigned int wiiu_blk_slices; wiiu_blk_slices++; }
#endif
#if defined(__WIIU__)
	{ extern volatile unsigned int wiiu_fg_reacq_n;
	  static unsigned int ex_last;
	  if (ex_last != wiiu_fg_reacq_n) { ex_last = wiiu_fg_reacq_n;
		  extern void wiiu_log_write_safe(const char *);
		  wiiu_log_write_safe("[e>] jit enter\n"); } }
#endif
	if (unlikely(use_lightrec_interpreter)) {
			psxRegs.pc = lightrec_run_interpreter(lightrec_state,
							      psxRegs.pc,
							      cycles_lightrec);
	} else {
#if defined(__WIIU__)
#endif
		psxRegs.pc = lightrec_execute(lightrec_state,
					      psxRegs.pc, cycles_lightrec);
#if defined(__WIIU__)
#endif
	}
#if defined(__WIIU__)
	{ extern volatile unsigned int wiiu_fg_reacq_n;
	  static unsigned int ex2_last;
	  if (ex2_last != wiiu_fg_reacq_n) { ex2_last = wiiu_fg_reacq_n;
		  extern void wiiu_log_write_safe(const char *);
		  wiiu_log_write_safe("[e<] jit exit\n"); } }
#endif
#if defined(__WIIU__)
	{ extern unsigned long long wiiu_cpu_us;
	  wiiu_cpu_us += wiiu_tb_us(wiiu_tb_now() - _cput0); }
	{ u32 n = ++wiiu_lr_exec_n;
	  if (n <= 4 || (n % 2000000) == 0) {
		char b[96];
		snprintf(b, sizeof(b), "[le] g%u n%u pc=%08x blk=%d\n",
			 wiiu_lr_gen, n, psxRegs.pc, (int)block_only);
		wiiu_log_write_safe(b); } }
#endif

	lightrec_tansition_to_pcsx(lightrec_state);

		flags = lightrec_exit_flags(lightrec_state);

#if defined(__WIIU__)
	{ extern unsigned int wiiu_lrexit[8];
	  if (!flags) wiiu_lrexit[0]++;
	  for (int _b = 0; _b < 6; _b++) if (flags & (1u << _b)) wiiu_lrexit[_b + 1]++;
	}
#endif

	if (flags & LIGHTREC_EXIT_SEGFAULT) {
		#ifdef SHOW_DEBUG
		fprintf(stderr, "Exiting at cycle 0x%08x\n",
				psxRegs.cycle);
		#endif // SHOW_DEBUG
		SysPrintf("[WiiStation] lightrec: segfault, pc=%08x cycle=%u\n",
			  psxRegs.pc, psxRegs.cycle);
		exit(1);
	}

	if (flags & LIGHTREC_EXIT_SYSCALL)
		psxException(R3000E_Syscall << 2, 0, (psxCP0Regs *)regs->cp0);
	if (flags & LIGHTREC_EXIT_BREAK)
		psxException(R3000E_Bp << 2, 0, (psxCP0Regs *)regs->cp0);
	else if (flags & LIGHTREC_EXIT_UNKNOWN_OP) {
		u32 op = intFakeFetch(psxRegs.pc);
		u32 hlec = op & 0x03ffffff;
		if ((op >> 26) == 0x3b && hlec < ARRAY_SIZE(psxHLEt) && Config.HLE) {
			lightrec_plugin_sync_regs_to_pcsx(0);
			psxHLEt[hlec]();
			lightrec_plugin_sync_regs_from_pcsx(0);
		}
		else {
#if defined(__WIIU__)
			{ static int ri_n;
			  if (++ri_n <= 30 || (ri_n & 0xfffff) == 0)
				SysPrintf("[ri] pc=%08x op=%08x epc_will=%08x cyc=%u\n",
					  psxRegs.pc, op, psxRegs.pc, psxRegs.cycle);
			  if (ri_n == 1) {
				u32 base = psxRegs.pc & 0x1fffff, i;
				SysPrintf("[ri] ra=%08x sp=%08x sr=%08x cause=%08x epc=%08x\n",
					  regs->gpr[31], regs->gpr[29],
					  regs->cp0[12], regs->cp0[13], regs->cp0[14]);
				for (i = 0x60; i < 0xe0; i += 4)
					SysPrintf("[rim] %06x: %08x\n", i, psxMu32(i));
				base &= ~0xfu;
				for (i = 0; i < 0x40; i += 4)
					SysPrintf("[rim] %06x: %08x\n",
						  base + i, psxMu32(base + i));
			  } }
#endif
			psxException(R3000E_RI << 2, 0, (psxCP0Regs *)regs->cp0);
		}
	}

	if ((regs->cp0[13] & regs->cp0[12] & 0x300) && (regs->cp0[12] & 0x1)) {
		/* Handle software interrupts */
		regs->cp0[13] &= ~0x7c;
		psxException(regs->cp0[13], 0, (psxCP0Regs *)regs->cp0);
	}
}

static void lightrec_plugin_execute(void)
{
	extern int stop;

#if defined(__WIIU__)
	wiiu_log_write_safe("[le0] lr Execute enter\n");
#endif
	lightrec_set_unsafe_opt_flags(lightrec_state, Config.hacks.lightrec_hacks);

	while (!stop)
		lightrec_plugin_execute_internal(false);
#if defined(__WIIU__)
	wiiu_log_write_safe("[le9] lr Execute ret\n");
#endif
}

static void lightrec_plugin_execute_block(enum blockExecCaller caller)
{
#if defined(__WIIU__)
	static int blk_mark;
	if (!blk_mark) { blk_mark = 1;
		wiiu_log_write_safe("[lb0] blk exec\n"); }
#endif
	lightrec_plugin_execute_internal(true);
}

unsigned int wiiu_inv_store_n; static unsigned int inv_dma_n, inv_dma_kb;
#define JH 32
static struct { u32 key, n; } jh_emit[JH], jh_dma[JH];
static void jh_add(typeof(jh_emit) *h, u32 key, u32 add)
{
	int lo = 0;
	for (int i = 0; i < JH; i++) {
		if ((*h)[i].key == key && (*h)[i].n) { (*h)[i].n += add; return; }
		if ((*h)[i].n < (*h)[lo].n) lo = i;
	}
	(*h)[lo].key = key; (*h)[lo].n = add;
}
static void jh_top(char *b, size_t bs, typeof(jh_emit) *h, int k)
{
	size_t o = 0; b[0] = 0;
	for (int t = 0; t < k; t++) {
		int best = -1;
		for (int i = 0; i < JH; i++)
			if ((*h)[i].n && (best < 0 || (*h)[i].n > (*h)[best].n)) best = i;
		if (best < 0) break;
		o += snprintf(b + o, bs - o, " %08x:%u", (*h)[best].key, (*h)[best].n);
		(*h)[best].n = 0;
		if (o >= bs) break;
	}
}
static void jh_report(void)
{
	extern unsigned int frame_counter;
	static unsigned int last_fc, emits;
	if (frame_counter - last_fc < 600) return;
	last_fc = frame_counter;
	char a[200], b[200];
	jh_top(a, sizeof a, &jh_emit, 8);
	jh_top(b, sizeof b, &jh_dma, 6);
	SysPrintf("[jitsrc] fc=%u inv_store=%u inv_dma=%u/%ukB top-emit:%s | dma-dst:%s\n",
		  frame_counter, wiiu_inv_store_n, inv_dma_n, inv_dma_kb, a, b);
	memset(jh_emit, 0, sizeof jh_emit); memset(jh_dma, 0, sizeof jh_dma);
	wiiu_inv_store_n = inv_dma_n = inv_dma_kb = 0;
}
void wiiu_jit_note_emit(u32 pc, u32 nops)
{
	(void)nops;
	jh_add(&jh_emit, pc, 1);
	jh_report();
}

static void lightrec_plugin_clear(u32 addr, u32 size)
{
	inv_dma_n++; inv_dma_kb += (size * 4) >> 10;
	jh_add(&jh_dma, addr & ~0xfffu, 1);
	jh_report();
	if ((addr == 0 && size == UINT32_MAX)
	    || (Config.hacks.lightrec_hacks & LIGHTREC_OPT_INV_DMA_ONLY))
		lightrec_invalidate_all(lightrec_state);
	else
		/* size * 4: PCSX uses DMA units */
		lightrec_invalidate(lightrec_state, addr, size * 4);
}

static void lightrec_plugin_notify(enum R3000Anote note, void *data)
{
	switch (note)
	{
	case R3000ACPU_NOTIFY_CACHE_ISOLATED:
		// Sent from psxDma3().
		break;
	case R3000ACPU_NOTIFY_CACHE_UNISOLATED:
		//lightrec_plugin_clear(0, 0x200000/4);
		break;
	case R3000ACPU_NOTIFY_BEFORE_SAVE:
		/* non-null 'data' means this is HLE related sync */
		lightrec_plugin_sync_regs_to_pcsx(data == NULL);
		break;
	case R3000ACPU_NOTIFY_AFTER_LOAD:
		lightrec_plugin_sync_regs_from_pcsx(data == NULL);
		if (data == NULL)
			lightrec_invalidate_all(lightrec_state);
		break;
	}
}

static void lightrec_plugin_apply_config()
{
	static u32 cycles_per_op_old;
	u32 cycle_mult = Config.cycle_multiplier_override && Config.cycle_multiplier == CYCLE_MULT_DEFAULT
		? Config.cycle_multiplier_override : Config.cycle_multiplier;
	u32 cycles_per_op = cycle_mult * 1024 / 100;
	assert(cycles_per_op);

	if (cycles_per_op_old && cycles_per_op_old != cycles_per_op) {
		SysPrintf("lightrec: reinit block cache for cycles_per_op %.2f\n",
			cycles_per_op / 1024.f);
	}
	cycles_per_op_old = cycles_per_op;
	lightrec_set_cycles_per_opcode(lightrec_state, cycles_per_op);
}

static void lightrec_plugin_shutdown(void)
{
	lightrec_destroy(lightrec_state);
}

static void lightrec_plugin_reset(void)
{
	struct lightrec_registers *regs;

#if defined(__WIIU__)
	wiiu_lr_gen++; wiiu_lr_exec_n = 0;
	wiiu_log_write_safe("[lr0] reset enter\n");
#endif
	regs = lightrec_get_registers(lightrec_state);

	/* Invalidate all blocks */
	lightrec_invalidate_all(lightrec_state);
#if defined(__WIIU__)
	wiiu_log_write_safe("[lr1] invalidate done\n");
#endif

	/* Reset registers */
	memset(regs, 0, sizeof(*regs));

	regs->cp0[12] = 0x10900000; // COP0 enabled | BEV = 1 | TS = 1
	regs->cp0[15] = 0x00000002; // PRevID = Revision ID, same as R3000A

	lightrec_set_unsafe_opt_flags(lightrec_state, Config.hacks.lightrec_hacks);
#if defined(__WIIU__)
	wiiu_log_write_safe("[lr2] reset done\n");
#endif
}

static void lightrec_plugin_sync_regs_from_pcsx(bool need_cp2)
{
	struct lightrec_registers *regs;

	regs = lightrec_get_registers(lightrec_state);
	memcpy(regs->gpr, &psxRegs.GPR, sizeof(regs->gpr));
	memcpy(regs->cp0, &psxRegs.CP0, sizeof(regs->cp0));
	if (need_cp2)
		memcpy(regs->cp2d, &psxRegs.CP2, sizeof(regs->cp2d) + sizeof(regs->cp2c));
}

static void lightrec_plugin_sync_regs_to_pcsx(bool need_cp2)
{
	struct lightrec_registers *regs;

	regs = lightrec_get_registers(lightrec_state);
	memcpy(&psxRegs.GPR, regs->gpr, sizeof(regs->gpr));
	memcpy(&psxRegs.CP0, regs->cp0, sizeof(regs->cp0));
	if (need_cp2)
		memcpy(&psxRegs.CP2, regs->cp2d, sizeof(regs->cp2d) + sizeof(regs->cp2c));
}

#if defined(__WIIU__)
const u32 *wiiu_lightrec_gprs(void)
{
	return lightrec_get_registers(lightrec_state)->gpr;
}

u32 wiiu_lightrec_card_bioscall(u32 pc)
{
	extern int wiiu_cardhle;
	extern int wiiu_card_bioscall(void);
	struct lightrec_registers *regs = lightrec_get_registers(lightrec_state);
	u32 vec = pc & 0x1fffff;

	if (vec == 0xa0 || vec == 0xb0) {
		static u32 last_fn = 0xffffffff;
		static int vfn_n;
		u32 fn = regs->gpr[9] & 0xff;
		if (fn != last_fn || (++vfn_n & 0x3fff) == 0) {
			SysPrintf("[bvec] vec=%x fn=%02x ra=%08x t1=%08x n=%d\n",
				  vec, fn, regs->gpr[31], regs->gpr[9], vfn_n);
			last_fn = fn;
		}
		if (vec == 0xb0 && (fn == 0x3f || fn == 0x3e) && regs->gpr[4]) {
			static int put_n;
			if (++put_n <= 20 || (put_n & 0x3ff) == 0) {
				char s[73]; int i;
				u32 p = regs->gpr[4];
				for (i = 0; i < 72; i++) {
					char c = (char)psxMu8(p + i);
					if (!c) break;
					s[i] = (c >= 32 && c < 127) ? c : '.';
				}
				s[i] = 0;
				SysPrintf("[bputs] fn=%02x a0=%08x '%s'\n",
					  fn, regs->gpr[4], s);
			}
		}
	}

	if (!wiiu_cardhle || Config.HLE != BIOS_USER_DEFINED)
		return 0;
	if (vec != 0xa0 && vec != 0xb0)
		return 0;

	memcpy(&psxRegs.GPR, regs->gpr, sizeof(regs->gpr));
	psxRegs.pc = vec;
	if (!wiiu_card_bioscall())
		return 0;
	pc = psxRegs.pc;
	memcpy(regs->gpr, &psxRegs.GPR, sizeof(regs->gpr));
	{
		static int dbg_n;
		if (dbg_n < 16) {
			dbg_n++;
			SysPrintf("[cardhle-jit] intercepted vec=%x fn=%02x -> pc=%08x\n",
				  vec, psxRegs.GPR.n.t1 & 0xff, pc);
		}
	}
	return pc;
}
#endif

R3000Acpu psxLightrec =
{
	lightrec_plugin_init,
	lightrec_plugin_reset,
	lightrec_plugin_execute,
	lightrec_plugin_execute_block,
	lightrec_plugin_clear,
	lightrec_plugin_notify,
	lightrec_plugin_apply_config,
	lightrec_plugin_shutdown,
};

