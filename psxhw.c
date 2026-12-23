/***************************************************************************
 *   Copyright (C) 2007 Ryan Schultz, PCSX-df Team, PCSX team              *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 *   This program is distributed in the hope that it will be useful,       *
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of        *
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the         *
 *   GNU General Public License for more details.                          *
 *                                                                         *
 *   You should have received a copy of the GNU General Public License     *
 *   along with this program; if not, write to the                         *
 *   Free Software Foundation, Inc.,                                       *
 *   51 Franklin Street, Fifth Floor, Boston, MA 02111-1307 USA.           *
 ***************************************************************************/

/*
* Functions for PSX hardware control.
*/

#include "psxhw.h"
#include "mdec.h"
#include "cdrom.h"
#include "gpu.h"
#include "Gamecube/DEBUG.h"

#ifdef DISP_DEBUG
char debug[256];
#endif // DISP_DEBUG

#ifdef __WIIU__
#define WIIU_DMA4_EV_N 128
u32 wiiu_dma4_ev[WIIU_DMA4_EV_N * 3];
unsigned int wiiu_dma4_evi;
#define WIIU_SPU_EV_N 64
u32 wiiu_spu_ev[WIIU_SPU_EV_N * 3];
unsigned int wiiu_spu_evi;
void wiiu_dma4_log(unsigned int kind, u32 add, u32 val) {
	u32 *e = &wiiu_dma4_ev[(wiiu_dma4_evi % WIIU_DMA4_EV_N) * 3];
	e[0] = psxRegs.pc;
	e[1] = (kind << 28) | (add & 0xffff);
	e[2] = val;
	wiiu_dma4_evi++;
}

static void wiiu_spu_log(unsigned int kind, u32 add, u32 val) {
	u32 *e = &wiiu_spu_ev[(wiiu_spu_evi % WIIU_SPU_EV_N) * 3];
	e[0] = psxRegs.pc;
	e[1] = (kind << 28) | (add & 0xffff);
	e[2] = val;
	wiiu_spu_evi++;
}

static void wiiu_spu_log_d(unsigned int kind, u32 add, u32 val) {
	if (wiiu_spu_evi) {
		u32 *p = &wiiu_spu_ev[((wiiu_spu_evi - 1) % WIIU_SPU_EV_N) * 3];
		if (p[0] == psxRegs.pc &&
		    p[1] == ((kind << 28) | (add & 0xffff)) && p[2] == val)
			return;
	}
	wiiu_spu_log(kind, add, val);
}

unsigned int wiiu_dma4_chcr_w;

#define WIIU_HWTRACE_DMA(add, kind, val) do { \
	u32 a_ = (add) & 0xffff; \
	if (a_ >= 0x10c0 && a_ <= 0x10cf) { \
		wiiu_dma4_log(kind, add, val); \
		if (a_ == 0x10c8 || a_ == 0x10cc) { \
			if (++wiiu_dma4_chcr_w <= 400) \
				SysPrintf("[d4chcr] #%u pc=%08x k=%u v=%08x cyc=%u\n", \
					  wiiu_dma4_chcr_w, psxRegs.pc, kind, val, \
					  psxRegs.cycle); \
		} \
	} \
} while (0)
#define WIIU_HWTRACE_SPU(add, kind, val) do { \
	u32 a_ = (add) & 0xffff; \
	if (a_ >= 0x1d80 && a_ < 0x1dc0) \
		wiiu_spu_log(kind, add, val); \
	else if (a_ >= 0x1c00 && a_ < 0x1d80 && (a_ & 0xf) == 0xc) \
		wiiu_spu_log_d(kind, add, val); \
} while (0)
#else
#define WIIU_HWTRACE_DMA(add, kind, val)
#define WIIU_HWTRACE_SPU(add, kind, val)
#endif

static u32 (*psxHwReadGpuSRptr)(void) = psxHwReadGpuSR;

void psxHwReset() {
    memset(psxH, 0, 0x10000);

    mdecInit(); // initialize mdec decoder
    cdrReset();
    psxRcntInit();
    HW_GPU_STATUS = SWAP32(0x10802000);
    psxHwReadGpuSRptr = Config.hacks.gpu_busy_hack
        ? psxHwReadGpuSRbusyHack : psxHwReadGpuSR;
}

void psxHwWriteIstat(u32 value)
{
    u16 stat = LOAD_SWAP16p(psxHAddr(0x1070)) & (u16)(value);
#ifdef __WIIU__
	{ extern void sio_ev_add(char, unsigned short); sio_ev_add('s', value); }
#endif
    STORE_SWAP16p(psxHAddr(0x1070), stat);

    psxRegs.CP0.n.Cause &= ~0x400;
    if (stat & LOAD_SWAP16p(psxHAddr(0x1074)))
        psxRegs.CP0.n.Cause |= 0x400;
}

void psxHwWriteImask(u32 value)
{
    u16 stat = LOAD_SWAP16p(psxHAddr(0x1070));
#ifdef __WIIU__
	{
		extern int wiiu_mcd_trace;
		extern unsigned int sio_mcdst(void);
		extern void wiiu_sio_reg_log(int,int,unsigned int);
		{
			static int imn;
			if (wiiu_mcd_trace && imn < 96) { imn++;
				SysPrintf("[imask] wr 1074 val=%04x mcdst=%d\n", value, sio_mcdst()); }
		}
	}
#endif
    STORE_SWAP16p(psxHAddr(0x1074), (u16)(value));
    psxRegs.CP0.n.Cause &= ~0x400;
    if (stat & (u16)(value)) {
        //if ((psxRegs.CP0.n.SR & 0x401) == 0x401)
        //    log_unhandled("irq on unmask @%08x\n", psxRegs.pc);
        set_event(PSXINT_NEWDRC_CHECK, 1);

        psxRegs.CP0.n.Cause |= 0x400;
    }
}

#define DmaExec(char, bcr, madr, n) { \
    STORE_SWAP32p(psxHAddr(char), value); \
 \
    if (value & 0x01000000 && LOAD_SWAP32p(psxHAddr(0x10f0)) & (8u << (n * 4))) { \
        psxDma##n(LOAD_SWAP32p(psxHAddr(madr)), LOAD_SWAP32p(psxHAddr(bcr)), value); \
    } \
}

void psxHwWriteDmaIcr32(u32 value)
{
    u32 tmp = value & 0x00ff803f;
    tmp |= (SWAPu32(HW_DMA_ICR) & ~value) & 0x7f000000;
    if ((tmp & HW_DMA_ICR_GLOBAL_ENABLE && tmp & 0x7f000000)
        || tmp & HW_DMA_ICR_BUS_ERROR) {
        if (!(SWAPu32(HW_DMA_ICR) & HW_DMA_ICR_IRQ_SENT))
            psxHu32ref(0x1070) |= SWAP32(8);
        tmp |= HW_DMA_ICR_IRQ_SENT;
    }
    HW_DMA_ICR = SWAPu32(tmp);
}

void psxHwWriteGpuSR(u32 value)
{
    u32 old_sr = HW_GPU_STATUS, new_sr;
    gpuPtr->writeStatus(value);
    gpuSyncPluginSR();
    new_sr = HW_GPU_STATUS;
    // "The Next Tetris" seems to rely on the field order after enable
    if ((old_sr ^ new_sr) & new_sr & SWAP32(PSXGPU_ILACE))
        frame_counter |= 1;
}

#ifdef __WIIU__
u32 wiiu_gpu_idle_rem(void)
{
    return (u32)(s32)(psxRegs.gpuIdleAfter - psxRegs.cycle);
}
#endif

u32 psxHwReadGpuSR(void)
{
    u32 v, c = psxRegs.cycle;
#ifdef __WIIU__
    extern unsigned int wiiu_gpusrd_n;
    wiiu_gpusrd_n++;
#endif

    // meh2, syncing for img bit, might want to avoid it..
    gpuSyncPluginSR();
    v = SWAP32(HW_GPU_STATUS);
    v |= ((s32)(psxRegs.gpuIdleAfter - c) >> 31) & PSXGPU_nBUSY;

    // XXX: because of large timeslices can't use hSyncCount, using rough
    // approximization instead. Perhaps better use hcounter code here or something.
    if (hSyncCount < 240 && (v & PSXGPU_ILACE_BITS) != PSXGPU_ILACE_BITS)
        v |= PSXGPU_LCF & (c << 20);
    return v;
}

u32 sio1ReadStat16(void)
{
	// Armored Core, F1 Link cable misdetection
	return 0xa0;
}

// a hack due to poor timing of gpu idle bit
// to get rid of this, GPU draw times, DMAs, cpu timing has to fall within
// certain timing window or else games like "ToHeart" softlock
u32 psxHwReadGpuSRbusyHack(void)
{
    u32 v = psxHwReadGpuSR();
    static u32 hack;
    if (!(hack++ & 3))
        v &= ~PSXGPU_nBUSY;
    return v;
}

#ifdef __WIIU__
unsigned int wiiu_io_r8[8], wiiu_io_r16[8], wiiu_io_r32[8];
unsigned int wiiu_io_spu_last, wiiu_io_rcnt_last;
unsigned int wiiu_io_rcnt_pc, wiiu_io_spu_pc, wiiu_io_istat_pc, wiiu_io_gpustat_pc;
static int wiiu_io_class(u32 a) {
	if (a == 0x1800) return 0;
	if (a >= 0x1100 && a <= 0x112f) return 1;
	if (a >= 0x1c00 && a < 0x2000) return 2;
	if (a == 0x1814) return 3;
	if (a == 0x1070) return 4;
	if (a == 0x1074) return 5;
	if (a == 0x1810) return 6;
	return 7;
}
#endif

u8 psxHwRead8(u32 add) {
    u8 hard;

#ifdef __WIIU__
    { int c = wiiu_io_class(add & 0xffff); wiiu_io_r8[c]++;
      if (c == 2) wiiu_io_spu_last = add & 0xffff;
      if (c == 1) wiiu_io_rcnt_last = add & 0xffff; }
#endif
    switch (add & 0xffff) {
        case 0x1040: hard = sioRead8(); break;
        case 0x1800: hard = cdrRead0(); break;
        case 0x1801: hard = cdrRead1(); break;
        case 0x1802: hard = cdrRead2(); break;
        case 0x1803: hard = cdrRead3(); break;

#ifdef __WIIU__
        case 0x1041: case 0x1042: case 0x1043:
        case 0x1044: case 0x1045:
        case 0x1046: case 0x1047:
        case 0x1048: case 0x1049:
        case 0x104a: case 0x104b:
        case 0x104c: case 0x104d:
        case 0x104e: case 0x104f:
        case 0x1050: case 0x1051:
        case 0x1054: case 0x1055:
        case 0x1058: case 0x1059:
        case 0x105a: case 0x105b:
        case 0x105c: case 0x105d: {
            static int sio8n;
            if (sio8n < 48) { sio8n++;
                SysPrintf("[sio8rd] %04x @%08x\n", add & 0xffff, psxRegs.pc); }
            log_unhandled("unhandled r8  %08x @%08x\n", add, psxRegs.pc);
            hard = psxHu8(add);
            break;
        }
#endif
        case 0x1100: case 0x1101:
        case 0x1104: case 0x1105:
        case 0x1108: case 0x1109:
        case 0x1110: case 0x1111:
        case 0x1114: case 0x1115:
        case 0x1118: case 0x1119:
        case 0x1120: case 0x1121:
        case 0x1124: case 0x1125:
        case 0x1128: case 0x1129:
        case 0x1810: case 0x1811:
        case 0x1812: case 0x1813:
        case 0x1814: case 0x1815:
        case 0x1816: case 0x1817:
        case 0x1820: case 0x1821:
        case 0x1822: case 0x1823:
        case 0x1824: case 0x1825:
        case 0x1826: case 0x1827:
            log_unhandled("unhandled r8  %08x @%08x\n", add, psxRegs.pc);
            // falthrough
        default:
            if (0x1f801c00 <= add && add < 0x1f802000) {
                u16 val = SPU_readRegister(add & ~1, psxRegs.cycle);
                hard = (add & 1) ? val >> 8 : val;
                break;
            }
            hard = psxHu8(add);
    }

    return hard;
}

u16 psxHwRead16(u32 add) {
    unsigned short hard;

#ifdef __WIIU__
	extern void wiiu_sio_reg_log(int reg, int is_write, unsigned int val);
	{ int c = wiiu_io_class(add & 0xffff); wiiu_io_r16[c]++;
	  if (c == 2) { wiiu_io_spu_last = add & 0xffff; wiiu_io_spu_pc = psxRegs.pc; }
	  if (c == 1) { wiiu_io_rcnt_last = add & 0xffff; wiiu_io_rcnt_pc = psxRegs.pc; }
	  if (c == 4) wiiu_io_istat_pc = psxRegs.pc;
	  if (c == 3) wiiu_io_gpustat_pc = psxRegs.pc; }
#endif
    switch (add & 0xffff) {
        case 0x1040: hard = sioRead8(); break;
        case 0x1044: hard = StatReg;
#ifdef __WIIU__
			wiiu_sio_reg_log(0x1044, 0, StatReg);
			{ extern void sio_ev_add(char, unsigned short); sio_ev_add('T', StatReg); }
#endif
			break;
        case 0x1048: hard = ModeReg; break;
        case 0x104a: hard = CtrlReg;
#ifdef __WIIU__
			wiiu_sio_reg_log(0x104a, 0, CtrlReg);
#endif
			break;
        case 0x104e: hard = BaudReg; break;
        case 0x1054: hard = sio1ReadStat16(); break;
        case 0x1100: hard = psxRcntRcount(0); break;
        case 0x1104: hard = psxRcntRmode(0); break;
        case 0x1108: hard = psxRcntRtarget(0); break;
        case 0x1110: hard = psxRcntRcount(1); break;
        case 0x1114: hard = psxRcntRmode(1); break;
        case 0x1118: hard = psxRcntRtarget(1); break;
        case 0x1120: hard = psxRcntRcount(2); break;
        case 0x1124: hard = psxRcntRmode(2); break;
        case 0x1128: hard = psxRcntRtarget(2); break;

        case 0x1042:
        case 0x1046:
        case 0x104c:
        case 0x1050:
        case 0x1058:
        case 0x105a:
        case 0x105c:
        case 0x1800:
        case 0x1802:
        case 0x1810:
        case 0x1812:
        case 0x1814:
        case 0x1816:
        case 0x1820:
        case 0x1822:
        case 0x1824:
        case 0x1826:
            log_unhandled("unhandled r16 %08x @%08x\n", add, psxRegs.pc);
            // falthrough
        default:
            if (0x1f801c00 <= add && add < 0x1f802000) {
                hard = SPU_readRegister(add, psxRegs.cycle);
                break;
            }
            hard = psxHu16(add);
    }

#ifdef __WIIU__
	WIIU_HWTRACE_DMA(add, 2, hard);
	WIIU_HWTRACE_SPU(add, 2, hard);
#endif
    return hard;
}

u32 psxHwRead32(u32 add) {
    u32 hard;

#ifdef __WIIU__
    { int c = wiiu_io_class(add & 0xffff); wiiu_io_r32[c]++;
      if (c == 2) { wiiu_io_spu_last = add & 0xffff; wiiu_io_spu_pc = psxRegs.pc; }
      if (c == 1) { wiiu_io_rcnt_last = add & 0xffff; wiiu_io_rcnt_pc = psxRegs.pc; }
      if (c == 4) wiiu_io_istat_pc = psxRegs.pc;
      if (c == 3) wiiu_io_gpustat_pc = psxRegs.pc; }
#endif
    switch (add & 0xffff) {
        case 0x1040: hard = sioRead8(); break;
        case 0x1044: hard = StatReg;
#ifdef __WIIU__
		{ extern void wiiu_sio_reg_log(int,int,unsigned int); wiiu_sio_reg_log(0x1044,0,StatReg); }
		{ extern void sio_ev_add(char, unsigned short); sio_ev_add('t', StatReg); }
#endif
		break;
        case 0x1100: hard = psxRcntRcount(0); break;
        case 0x1104: hard = psxRcntRmode(0); break;
        case 0x1108: hard = psxRcntRtarget(0); break;
        case 0x1110: hard = psxRcntRcount(1); break;
        case 0x1114: hard = psxRcntRmode(1); break;
        case 0x1118: hard = psxRcntRtarget(1); break;
        case 0x1120: hard = psxRcntRcount(2); break;
        case 0x1124: hard = psxRcntRmode(2); break;
        case 0x1128: hard = psxRcntRtarget(2); break;
        case 0x1810: hard = gpuPtr->readData(); break;
        case 0x1814: hard = psxHwReadGpuSRptr(); break;
        case 0x1820: hard = mdecRead0(); break;
        case 0x1824: hard = mdecRead1(); break;

        case 0x1048:
        case 0x104c:
        case 0x1050:
        case 0x1054:
        case 0x1058:
        case 0x105c:
        case 0x1800:
            log_unhandled("unhandled r32 %08x @%08x\n", add, psxRegs.pc);
            // falthrough
        default:
            if (0x1f801c00 <= add && add < 0x1f802000) {
                hard = SPU_readRegister(add, psxRegs.cycle);
                hard |= SPU_readRegister(add + 2, psxRegs.cycle) << 16;
                break;
            }
            hard = psxHu32(add);
    }
#ifdef __WIIU__
	WIIU_HWTRACE_DMA(add, 3, hard);
	WIIU_HWTRACE_SPU(add, 3, hard);
#endif
    return hard;
}

void psxHwWrite8(u32 add, u32 value) {
    switch (add & 0xffff) {
        case 0x1040: sioWrite8(value); return;
        case 0x10f6:
            // nocash documents it as forced w32, but still games use this?
            break;
        case 0x1800: cdrWrite0(value); return;
        case 0x1801: cdrWrite1(value); return;
        case 0x1802: cdrWrite2(value); return;
        case 0x1803: cdrWrite3(value); return;
        case 0x2041: break; // "POST (external 7 segment display)"

        default:
            if (0x1f801c00 <= add && add < 0x1f802000) {
                if (!(add & 1))
                    SPU_writeRegister(add, value, psxRegs.cycle);
                return;
            }
#ifdef __WIIU__
            if (0x1041 <= (add & 0xffff) && (add & 0xffff) <= 0x105f) {
                static int sio8wn;
                if (sio8wn < 48) { sio8wn++;
                    SysPrintf("[sio8wr] %04x=%02x @%08x\n", add & 0xffff,
                              value & 0xff, psxRegs.pc); }
            }
#endif
    }
    psxHu8(add) = value;
}

void psxHwWrite16(u32 add, u32 value) {
#ifdef __WIIU__
	WIIU_HWTRACE_DMA(add, 0, value);
	WIIU_HWTRACE_SPU(add, 0, value);
#endif
    switch (add & 0xffff) {
        case 0x1040: sioWrite8((unsigned char)value);  return;
        case 0x1044: return;
        case 0x1048: ModeReg = value; return;
        case 0x104a: sioWriteCtrl16(value); return;
        case 0x104e: BaudReg = value; return;
        case 0x1070: psxHwWriteIstat(value); return;
        case 0x1074: psxHwWriteImask(value); return;
        case 0x1100: psxRcntWcount(0, value); return;
        case 0x1104: psxRcntWmode(0, value); return;
        case 0x1108: psxRcntWtarget(0, value); return;
        case 0x1110: psxRcntWcount(1, value); return;
        case 0x1114: psxRcntWmode(1, value); return;
        case 0x1118: psxRcntWtarget(1, value); return;
        case 0x1120: psxRcntWcount(2, value); return;
        case 0x1124: psxRcntWmode(2, value); return;
        case 0x1128: psxRcntWtarget(2, value); return;

        // forced write32:
        case 0x1088: // DMA0 chcr (MDEC in DMA)
        case 0x108c: DmaExec(0x1088, 0x1084, 0x1080, 0); return;
        case 0x1098: // DMA1 chcr (MDEC out DMA)
        case 0x109c: DmaExec(0x1098, 0x1094, 0x1090, 1); return;
        case 0x10a8: // DMA2 chcr (GPU DMA)
        case 0x10ac: DmaExec(0x10a8, 0x10a4, 0x10a0, 2); return;
        case 0x10b8: // DMA3 chcr (CDROM DMA)
        case 0x10bc: DmaExec(0x10b8, 0x10b4, 0x10b0, 3); return;
        case 0x10c8: // DMA4 chcr (SPU DMA)
        case 0x10cc: DmaExec(0x10c8, 0x10c4, 0x10c0, 4); return;
        case 0x10e8: // DMA6 chcr (OT clear)
        case 0x10ec: DmaExec(0x10e8, 0x10e4, 0x10e0, 6); return;
        case 0x10f4: psxHwWriteDmaIcr32(value); return;

        // forced write32 with no immediate effect:
        case 0x1014:
        case 0x1060:
        case 0x1080:
        case 0x1090:
        case 0x10a0:
        case 0x10b0:
        case 0x10c0:
        case 0x10d0:
        case 0x10e0:
        case 0x10f0:
            STORE_SWAP32p(psxHAddr(add), value);
            return;

        case 0x1800:
        case 0x1802:
        case 0x1810:
        case 0x1812:
        case 0x1814:
        case 0x1816:
        case 0x1820:
        case 0x1822:
        case 0x1824:
        case 0x1826:
            log_unhandled("unhandled w16 %08x @%08x\n", add, psxRegs.pc);
            break;

        default:
            if (0x1f801c00 <= add && add < 0x1f802000) {
                SPU_writeRegister(add, value, psxRegs.cycle);
                return;
            }
    }
    STORE_SWAP16p(psxHAddr(add), value);
}

void psxHwWrite32(u32 add, u32 value) {
#ifdef __WIIU__
	WIIU_HWTRACE_DMA(add, 1, value);
	WIIU_HWTRACE_SPU(add, 1, value);
#endif
    switch (add & 0xffff) {
        case 0x1040: sioWrite8((unsigned char)value); return;
        case 0x1070: psxHwWriteIstat(value); return;
        case 0x1074: psxHwWriteImask(value); return;
        case 0x1088: // DMA0 chcr (MDEC in DMA)
        case 0x108c: DmaExec(0x1088, 0x1084, 0x1080, 0); return;
        case 0x1098: // DMA1 chcr (MDEC out DMA)
        case 0x109c: DmaExec(0x1098, 0x1094, 0x1090, 1); return;
        case 0x10a8: // DMA2 chcr (GPU DMA)
        case 0x10ac: DmaExec(0x10a8, 0x10a4, 0x10a0, 2); return;
        case 0x10b8: // DMA3 chcr (CDROM DMA)
        case 0x10bc: DmaExec(0x10b8, 0x10b4, 0x10b0, 3); return;
        case 0x10c8: // DMA4 chcr (SPU DMA)
        case 0x10cc: DmaExec(0x10c8, 0x10c4, 0x10c0, 4); return;
        case 0x10e8: // DMA6 chcr (OT clear)
        case 0x10ec: DmaExec(0x10e8, 0x10e4, 0x10e0, 6); return;
        case 0x10f4: psxHwWriteDmaIcr32(value); return;

        case 0x1810: gpuPtr->writeData(value); return;
#ifdef __WIIU__
        case 0x1814: psxHwWriteGpuSR(value); return;
#else
        case 0x1814: psxHwWriteGpuSR(value); return;
#endif
        case 0x1820: mdecWrite0(value); break;
        case 0x1824: mdecWrite1(value); break;

        case 0x1100: psxRcntWcount(0, value & 0xffff); return;
        case 0x1104: psxRcntWmode(0, value); return;
        case 0x1108: psxRcntWtarget(0, value & 0xffff); return;
        case 0x1110: psxRcntWcount(1, value & 0xffff); return;
        case 0x1114: psxRcntWmode(1, value); return;
        case 0x1118: psxRcntWtarget(1, value & 0xffff); return;
        case 0x1120: psxRcntWcount(2, value & 0xffff); return;
        case 0x1124: psxRcntWmode(2, value); return;
        case 0x1128: psxRcntWtarget(2, value & 0xffff); return;

        case 0x1044:
        case 0x1048:
        case 0x104c:
        case 0x1050:
        case 0x1054:
        case 0x1058:
        case 0x105c:
        case 0x1800:
            log_unhandled("unhandled w32 %08x %08x @%08x\n", add, value, psxRegs.pc);
            break;

        default:
            if (0x1f801c00 <= add && add < 0x1f802000) {
                SPU_writeRegister(add, value&0xffff, psxRegs.cycle);
                SPU_writeRegister(add + 2, value>>16, psxRegs.cycle);
                return;
            }

    }
    STORE_SWAP32p(psxHAddr(add), value);
}

int psxHwFreeze(gzFile f, int Mode) {
    return 0;
}
