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
* SIO functions.
*/

#include "sio.h"
#include "Gamecube/fileBrowser/fileBrowser.h"
#include "Gamecube/fileBrowser/fileBrowser-libfat.h"
#include <sys/stat.h>
#include "Gamecube/wiiSXconfig.h"
#include "Gamecube/PadSSSPSX.h"

// *** FOR WORKS ON PADS AND MEMORY CARDS *****

static unsigned char buf[256];
static unsigned char cardh1[4] = { 0xff, 0x00, 0x5a, 0x5d };
static unsigned char cardh2[4] = { 0xff, 0x00, 0x5a, 0x5d };

// Transfer Ready and the Buffer is Empty
// static unsigned short StatReg = 0x002b;
unsigned short StatReg = TX_RDY | TX_EMPTY;
unsigned short ModeReg;
unsigned short CtrlReg;
unsigned short BaudReg;

static unsigned int bufcount;
static unsigned int parp;
static unsigned int mcdst, rdwr;
static unsigned char adrH, adrL;
static unsigned int padst;
#ifdef __WIIU__
unsigned int sio_mcdst(void) { return mcdst; }
unsigned int sio_padst(void) { return padst; }
unsigned int sio_parp(void) { return parp; }
unsigned int sio_bufcount(void) { return bufcount; }
#endif

char mcd1Written = 0;
char mcd2Written = 0;

PadDataS pad;

#ifdef HW_RVL
#include "Gamecube/MEM2.h"
char *Mcd1Data = (char*)MCD1_LO;
char *Mcd2Data = (char*)MCD2_LO;
#else
char Mcd1Data[MCD_SIZE], Mcd2Data[MCD_SIZE];
#endif
char McdDisable[2];

// clk cycle byte
// 4us * 8bits = (PSXCLK / 1000000) * 32; (linuzappz)
// TODO: add SioModePrescaler and BaudReg
#ifdef __WIIU__
int wiiu_sio_cycles = 1258;
int wiiu_sio_cycles_pad = 535;
#define SIO_CYCLES		(mcdst ? wiiu_sio_cycles : wiiu_sio_cycles_pad)
#else
#define SIO_CYCLES		535
#endif

#ifdef __WIIU__
unsigned long wiiu_sio_w8, wiiu_sio_r8, wiiu_sio_irq;
unsigned long wiiu_sio_merged, wiiu_sio_skipped;
u8 wiiu_sio_lastw[64]; int wiiu_sio_lastw_i;
u16 wiiu_sio_lastctrl[64];
unsigned short wiiu_sio_ctrlw[32]; int wiiu_sio_ctrlw_i;
extern void wiiu_mcd_sel_log(unsigned char sel, int slot, unsigned char flag);
extern int wiiu_mcd_trace;
static unsigned char sio_last_sent;
static int sio_card_tx;

#define SIO_RXQ_MASK 0x1ffu
static unsigned char sio_rxq[SIO_RXQ_MASK + 1];
static unsigned int sio_rxq_w, sio_rxq_r;
#define sio_rxq_reset() do { sio_rxq_w = sio_rxq_r = 0; } while (0)

int sio_card_rx_pending(void) { return mcdst != 0 && sio_rxq_r != sio_rxq_w; }

static unsigned char crec_w[150]; static int crec_wn;
static unsigned char crec_r[150]; static int crec_rn;
static void crec_reset(void) { crec_wn = crec_rn = 0; }

#define EVN 192
static char          ev_t[EVN];
static unsigned short ev_v[EVN];
static unsigned int  ev_w;
static void ev_add(char t, unsigned short v) { ev_t[ev_w % EVN] = t; ev_v[ev_w % EVN] = v; ev_w++; }
void sio_ev_add(char t, unsigned short v) { ev_add(t, v); }
static void ev_dump(void) {
	unsigned int i, start = (ev_w > 96) ? ev_w - 96 : 0;
	SysPrintf("[ev] ");
	for (i = start; i < ev_w; i++) {
		char t = ev_t[i % EVN]; unsigned short v = ev_v[i % EVN];
		if (t == 'I' || t == 'i') SysPrintf("%c ", t);
		else SysPrintf("%c%04x ", t, v);
	}
	SysPrintf("\n");
}
void wiiu_sio_ev_dump(void) { ev_dump(); }
static void crec_dump_aborted_write(void) {
	if (crec_wn == 0 || rdwr != 2) return;
	SysPrintf("[wabrt] wn=%d rn=%d rdwr=%d parp=%u bc=%u wh=%02x%02x%02x%02x wt=%02x%02x%02x%02x\n",
		crec_wn, crec_rn, rdwr, parp, bufcount,
		crec_w[0], crec_w[1], crec_w[2], crec_w[3],
		crec_w[crec_wn>4?crec_wn-4:0], crec_w[crec_wn>3?crec_wn-3:0],
		crec_w[crec_wn>2?crec_wn-2:0], crec_w[crec_wn>1?crec_wn-1:0]);
}
static void crec_dump(int why) {
	int i;
	SysPrintf("[card-%s] w:", why ? "done" : "abort");
	for (i = 0; i < crec_wn && i < 24; i++) SysPrintf("%02x", crec_w[i]);
	SysPrintf("  r:");
	for (i = 0; i < crec_rn && i < 24; i++) SysPrintf("%02x", crec_r[i]);
	SysPrintf("  wn=%d rn=%d rdwr=%d\n", crec_wn, crec_rn, rdwr);
	SysPrintf("[kstate] cnt72f0=%02x act75c0=%08x buf75c4=%08x st75c8=%08x chk75cc=%08x h75d0=%08x\n",
		psxMu8(0x72f0), psxMu32(0x75c0), psxMu32(0x75c4),
		psxMu32(0x75c8), psxMu32(0x75cc), psxMu32(0x75d0));
	SysPrintf("[kstat] 7560:");
	for (i = 0; i < 32; i++) SysPrintf(" %02x", psxMu8(0x7560 + i));
	SysPrintf("\n[kstat] 72e0:");
	for (i = 0; i < 32; i++) SysPrintf(" %02x", psxMu8(0x72e0 + i));
	SysPrintf("\n[kstat] A6C10=%08x B4E30=%08x B4E38=%08x istat=%04x imask=%04x\n",
		psxMu32(0xA6C10), psxMu32(0xB4E30), psxMu32(0xB4E38),
		psxHu32(0x1070) & 0xffff, psxHu32(0x1074) & 0xffff);
	ev_dump();
}
#endif
static void sioWrite8_xfer(unsigned char value) {
	int more_data = 0;
#ifdef __WIIU__
	wiiu_sio_w8++;
	sio_last_sent = value;
	{ int i = wiiu_sio_lastw_i & 63; wiiu_sio_lastw[i] = value; wiiu_sio_lastctrl[i] = CtrlReg; wiiu_sio_lastw_i++; }
	ev_add('W', value);
	if (mcdst && value == 0x01) ev_add('P', value);
	if (mcdst && wiiu_mcd_trace) {
		extern void wiiu_mcd_wr_log(int m, unsigned char v);
		wiiu_mcd_wr_log(mcdst, value);
	}
#endif
#ifdef PAD_LOG
	PAD_LOG("sio write8 %x\n", value);
#endif
	switch (padst) {
		case 1: set_event(PSXINT_SIO, SIO_CYCLES);
			if ((value&0x40) == 0x40) {
				padst = 2; parp = 1;
				if (!Config.UseNet) {
					switch (CtrlReg&0x2002) {
						case 0x0002:
							buf[parp] = PAD1_poll(value);
							break;
						case 0x2002:
							buf[parp] = PAD2_poll(value);
							break;
					}
				}/* else {
//					SysPrintf("%x: %x, %x, %x, %x\n", CtrlReg&0x2002, buf[2], buf[3], buf[4], buf[5]);
				}*/

				if (!(buf[parp] & 0x0f)) {
					bufcount = 2 + 32;
				} else {
					bufcount = 2 + (buf[parp] & 0x0f) * 2;
				}
				if (buf[parp] == 0xFF)
					bufcount = 3;

				if (buf[parp] == 0x41) {
					switch (value) {
						case 0x43:
							buf[1] = 0x43;
							break;
						case 0x45:
							buf[1] = 0xf3;
							break;
					}
				}
			}
			else padst = 0;
			return;
		case 2:
			parp++;
			if (!Config.UseNet) {
				switch (CtrlReg&0x2002) {
					case 0x0002: buf[parp] = PAD1_poll(value); break;
					case 0x2002: buf[parp] = PAD2_poll(value); break;
				}
			}

			if (parp == bufcount) { padst = 0; return; }
			set_event(PSXINT_SIO, SIO_CYCLES);
			return;
	}

	switch (mcdst) {
		case 1:
			set_event(PSXINT_SIO, SIO_CYCLES);
			if (rdwr) { parp++; return; }
			parp = 1;
#ifdef __WIIU__
			{
				extern void wiiu_mcd_cmd_log(unsigned char);
				wiiu_mcd_cmd_log(value);
			}
#endif
			switch (value) {
				case 0x52: rdwr = 1; break;
				case 0x57: rdwr = 2; break;
				default: mcdst = 0;
			}
			return;
		case 2: // address H
			set_event(PSXINT_SIO, SIO_CYCLES);
			adrH = value;
			*buf = 0;
			parp = 0;
			bufcount = 1;
			mcdst = 3;
			return;
		case 3: // address L
			set_event(PSXINT_SIO, SIO_CYCLES);
			adrL = value;
			*buf = adrH;
			parp = 0;
			bufcount = 1;
			mcdst = 4;
			return;
		case 4:
			set_event(PSXINT_SIO, SIO_CYCLES);
			parp = 0;
			switch (rdwr) {
				case 1: // read
					buf[0] = 0x5c;
					buf[1] = 0x5d;
					buf[2] = adrH;
					buf[3] = adrL;
					switch (CtrlReg & 0x2002) {
						case 0x0002:
							memcpy(&buf[4], Mcd1Data + (adrL | (adrH << 8)) * 128, 128);
							break;
						case 0x2002:
							memcpy(&buf[4], Mcd2Data + (adrL | (adrH << 8)) * 128, 128);
							break;
					}
					{
					char xor = 0;
					int i;
					for (i = 2; i < 128 + 4; i++)
						xor ^= buf[i];
					buf[132] = xor;
					}
					buf[133] = 0x47;
					bufcount = 133;
#ifdef __WIIU__
					{
						extern void wiiu_mcd_read_log(int slot, int sector,
							unsigned char d0, unsigned char d1, unsigned char chk);
						wiiu_mcd_read_log((CtrlReg & 0x2000) ? 2 : 1,
							(adrH << 8) | adrL, buf[4], buf[5], buf[132]);
					}
#endif
					break;
				case 2: // write
					buf[0] = adrL;
					buf[1] = value;
					buf[129] = 0x5c;
					buf[130] = 0x5d;
					buf[131] = 0x47;
					bufcount = 131;
					break;
			}
			mcdst = 5;
			return;
		case 5:
			parp++;
			if ((rdwr == 1 && parp == 132) ||
			    (rdwr == 2 && parp == 129)) {
#ifdef __WIIU__
				{ extern void wiiu_mcd_flagclr_log(int,int,unsigned int); wiiu_mcd_flagclr_log((CtrlReg&0x2000)?2:1,rdwr,parp); }
#endif
				// clear "new card" flags
				if (CtrlReg & 0x2000)
					cardh2[1] &= ~8;
				else
					cardh1[1] &= ~8;
			}
			if (rdwr == 2) {
				if (parp < 128) buf[parp + 1] = value;
			}
			set_event(PSXINT_SIO, SIO_CYCLES);
			return;
	}

#ifdef __WIIU__
	if (value >= 0x80)
		wiiu_mcd_sel_log(value, (CtrlReg & 0x2000) ? 2 : 1, 0);
#endif
	switch (value) {
		case 0x01: // start pad
		case 0x02: // start pad
		case 0x03: // start pad
		case 0x04: // start pad
			StatReg |= RX_RDY;		// Transfer is Ready

			if (!Config.UseNet) {
				switch (CtrlReg&0x2002) {
					case 0x0002:
						if (padType[0]){
							SSS_SetMultiPad(0, value);
							buf[0] = PAD1_startPoll(1);
							break;
						}
						else{
							buf[0] = 0xff;
							parp = 0;
							bufcount = 0;
							return;
						}

					case 0x2002:
						if (padType[1]){
							SSS_SetMultiPad(1, value);
							buf[0] = PAD1_startPoll(2);
							break;
						}
						else{
							buf[0] = 0xff;
							parp = 0;
							bufcount = 0;
							return;
						}
				}
			} else {
				if ((CtrlReg & 0x2002) == 0x0002) {
					int i, j;

					PAD1_startPoll(1);
					buf[0] = 0;
					buf[1] = PAD1_poll(0x42);
					if (!(buf[1] & 0x0f)) {
						bufcount = 32;
					} else {
						bufcount = (buf[1] & 0x0f) * 2;
					}
					buf[2] = PAD1_poll(0);
					i = 3;
					j = bufcount;
					while (j--) {
						buf[i++] = PAD1_poll(0);
					}
					bufcount+= 3;

					if (NET_sendPadData(buf, bufcount) == -1)
						netError();

					if (NET_recvPadData(buf, 1) == -1)
						netError();
					if (NET_recvPadData(buf+128, 2) == -1)
						netError();
				} else {
					memcpy(buf, buf+128, 32);
				}
			}

			bufcount = 2;
			parp = 0;
			padst = 1;
			set_event(PSXINT_SIO, SIO_CYCLES);
			return;
		case 0x81: // start memcard
		case 0x82: // start memcard
		case 0x83: // start memcard
		case 0x84: // start memcard
			if (CtrlReg & 0x2000)
			{
				if (memCard[1] == MEMCARD_DISABLE || McdDisable[1])
					goto no_device;
				memcpy(buf, cardh2, 4);
			}
			else
			{
				if (memCard[0] == MEMCARD_DISABLE || McdDisable[0])
					goto no_device;
				memcpy(buf, cardh1, 4);
			}
#ifdef __WIIU__
			{
				extern void wiiu_mcd_sel_log(unsigned char sel, int slot,
							     unsigned char f);
				wiiu_mcd_sel_log(value, (CtrlReg & 0x2000) ? 2 : 1,
						 buf[1]);
			}
#endif
			StatReg |= RX_RDY;
			parp = 0;
			bufcount = 3;
			mcdst = 1;
			rdwr = 0;
#ifdef __WIIU__
			if (wiiu_mcd_trace) crec_dump_aborted_write();
			sio_rxq_reset();
			crec_reset();
#endif
			set_event(PSXINT_SIO, SIO_CYCLES);
			return;
		default:
		no_device:
#ifdef __WIIU__
			if (value >= 0x81 && value <= 0x84) {
				extern void wiiu_mcd_nodev_log(int slot);
				wiiu_mcd_nodev_log((CtrlReg & 0x2000) ? 2 : 1);
			}
#endif
			StatReg |= RX_RDY;
			buf[0] = 0xff;
			parp = 0;
			bufcount = 0;
			return;
	}
}

void sioWrite8(unsigned char value) {
	sioWrite8_xfer(value);
#ifdef __WIIU__
	if (mcdst) {
		sio_rxq[sio_rxq_w & SIO_RXQ_MASK] = buf[parp], sio_rxq_w++;
		if (crec_wn < 140) crec_w[crec_wn++] = value;
		if (wiiu_mcd_trace)
			SysPrintf("[wxpc] pc=%08x mcdst=%d parp=%u w=%02x resp=%02x qw=%u\n",
				  psxRegs.pc, mcdst, parp, value, buf[parp], sio_rxq_w);
	}
#endif
}

void sioWriteCtrl16(unsigned short value) {
#ifdef __WIIU__
	if (wiiu_sio_ctrlw_i < 32) wiiu_sio_ctrlw[wiiu_sio_ctrlw_i++] = value;
	{ extern void wiiu_sio_reg_log(int,int,unsigned int); wiiu_sio_reg_log(0x104a,1,value); }
	ev_add('C', value);
#endif
	CtrlReg = value & ~RESET_ERR;
	if (value & RESET_ERR) StatReg &= ~IRQ;
#ifdef __WIIU__
	if ((value & RESET_ERR) && mcdst && wiiu_mcd_trace)
		SysPrintf("[irqack] mcdst=%d parp=%u stat=%04x\n",
			  mcdst, parp, StatReg);
#endif
	if ((CtrlReg & SIO_RESET) || !(CtrlReg & DTR)) {
#ifdef __WIIU__
		ev_add('D', value);
		if (wiiu_mcd_trace && mcdst) {
			extern u32 event_cycles[];
			s32 rem = (s32)(event_cycles[PSXINT_SIO] - psxRegs.cycle);
			SysPrintf("[desync] pend=%d cyc=%u evc=%u int=%08lx istat=%04x imask=%04x stat=%04x\n",
				  rem, psxRegs.cycle, event_cycles[PSXINT_SIO],
				  (unsigned long)psxRegs.interrupt,
				  psxHu32(0x1070) & 0xffff, psxHu32(0x1074) & 0xffff, StatReg);
			crec_dump(0);
		}
#endif
		padst = 0; mcdst = 0; parp = 0;
		StatReg = TX_RDY | TX_EMPTY;
#ifdef __WIIU__
		sio_rxq_reset();
		psxHu32ref(0x1070) &= ~SWAPu32(0x80);
#endif
		clear_event(PSXINT_SIO);
	}
}

unsigned char sioRead8() {
	unsigned char ret = 0;

#ifdef __WIIU__
	wiiu_sio_r8++;
#endif
	if ((StatReg & RX_RDY)/* && (CtrlReg & RX_PERM)*/) {
//		StatReg &= ~RX_OVERRUN;
#ifdef __WIIU__
		if (mcdst && sio_rxq_r != sio_rxq_w)
			ret = sio_rxq[sio_rxq_r & SIO_RXQ_MASK], sio_rxq_r++;
		else {
			ret = buf[parp];
			if (mcdst && wiiu_mcd_trace) {
				extern void wiiu_mcd_underrun_log(int m, unsigned int p, unsigned char v);
				wiiu_mcd_underrun_log(mcdst, parp, ret);
			}
		}
#else
		ret = buf[parp];
#endif
#ifdef __WIIU__
		if (mcdst && crec_rn < 140) crec_r[crec_rn++] = ret;
		if (mcdst && wiiu_mcd_trace)
			SysPrintf("[rxpc] pc=%08x mcdst=%d parp=%u r=%02x qr=%u qw=%u\n",
				  psxRegs.pc, mcdst, parp, ret, sio_rxq_r, sio_rxq_w);
		if (mcdst || (sio_last_sent >= 0x81 && sio_last_sent <= 0x84)) {
			extern void wiiu_mcd_tx_log(int m, int p, unsigned char s, unsigned char r);
			wiiu_mcd_tx_log(mcdst, parp, sio_last_sent, ret);
		}
#endif
		if (parp == bufcount) {
			StatReg &= ~RX_RDY;		// Receive is not Ready now
			if (mcdst == 5) {
				mcdst = 0;
#ifdef __WIIU__
				{ extern void wiiu_mcd_wdone_log(int,unsigned int,unsigned int); wiiu_mcd_wdone_log(rdwr,parp,bufcount); }
				if (wiiu_mcd_trace && rdwr == 1) {
					int i;
					SysPrintf("[rdiff] sec=%02x%02x consumed=%d staged=%d chk=%02x st=%02x\n",
						adrH, adrL, crec_rn, bufcount, buf[132], buf[133]);
					SysPrintf("[rstream] head:");
					for (i = 0; i < crec_rn && i < 10; i++) SysPrintf("%02x", crec_r[i]);
					SysPrintf(" tail:");
					for (i = (crec_rn > 8 ? crec_rn - 8 : 0); i < crec_rn; i++) SysPrintf("%02x", crec_r[i]);
					SysPrintf("\n");
				}
#endif
				if (rdwr == 2) {
					switch (CtrlReg & 0x2002) {
						case 0x0002:
							memcpy(Mcd1Data + (adrL | (adrH << 8)) * 128, &buf[1], 128);
							mcd1Written = 1;
							break;
						case 0x2002:
							memcpy(Mcd2Data + (adrL | (adrH << 8)) * 128, &buf[1], 128);
							mcd2Written = 1;
							break;
					}
				}
			}
			if (padst == 2) padst = 0;
			if (mcdst == 1) {
				mcdst = 2;
				StatReg|= RX_RDY;
			}
		}
	}

#ifdef PAD_LOG
	PAD_LOG("sio read8 ;ret = %x\n", ret);
#endif
#ifdef __WIIU__
	ev_add('R', ret);
#endif
	return ret;
}

void netError() {
	ClosePlugins();
	SysMessage(_("Connection closed!\n"));

	CdromId[0] = '\0';
	CdromLabel[0] = '\0';

	SysRunGui();
}

void sioInterrupt() {
#ifdef __WIIU__
	wiiu_sio_irq++;
#endif
#ifdef PAD_LOG
	PAD_LOG("Sio Interrupt (CP0.Status = %x)\n", psxRegs.CP0.n.Status);
#endif
//	SysPrintf("Sio Interrupt\n");
	if (!(StatReg & IRQ)) {
#ifdef __WIIU__
		if (psxHu32(0x1070) & 0x80) wiiu_sio_merged++;
		ev_add((psxHu32(0x1070) & 0x80) ? 'M' : 'I', 0);
		if (wiiu_mcd_trace) {
			s32 d = (s32)(psxRegs.cycle - psxRegs.intCycle[PSXINT_SIO].sCycle)
			      - (s32)psxRegs.intCycle[PSXINT_SIO].cycle;
			SysPrintf("[irqdt] mcdst=%d parp=%u sched=%u actual=%u over=%d\n",
				  mcdst, parp,
				  psxRegs.intCycle[PSXINT_SIO].cycle,
				  (u32)(psxRegs.cycle - psxRegs.intCycle[PSXINT_SIO].sCycle),
				  d);
		}
#endif
		StatReg |= IRQ;
		psxHu32ref(0x1070) |= SWAPu32(0x80);
#ifdef __WIIU__
	} else {
		ev_add('i', 0);
		wiiu_sio_skipped++;
		if (mcdst && wiiu_mcd_trace)
			SysPrintf("[irqskip] mcdst=%d parp=%u istat=%04x\n",
				  mcdst, parp, psxHu32(0x1070));
#endif
	}
}

//call me from menu, takes slot and save path as args
int LoadMcd(int mcd, fileBrowser_file *savepath) {
	int temp = 0;
	bool ret = 0;
	char *data = NULL;
  fileBrowser_file saveFile;
	memcpy(&saveFile, savepath, sizeof(fileBrowser_file));
	memset(&saveFile.name[0],0,FILE_BROWSER_MAX_PATH_LEN);

	if(mcd == 1) {
	  sprintf((char*)saveFile.name,"%s/%s.mcd",savepath->name,CdromId);
	  data = &Mcd1Data[0];
  }
	if (mcd == 2) {
  	sprintf((char*)saveFile.name,"%s/%s_2.mcd",savepath->name,CdromId);
  	data = &Mcd2Data[0];
	}

	if(saveFile_readFile(&saveFile, &temp, 4) == 4) {  //file exists
		saveFile.offset = 0;
		if(saveFile_readFile(&saveFile, data, MCD_SIZE)==MCD_SIZE)
		  ret = 1;
	}
	else {
		if(CreateMcd(mcd, &saveFile)) {  //created ok
		  saveFile.offset = 0;
			if(saveFile_readFile(&saveFile, data, MCD_SIZE)==MCD_SIZE)
			  ret = 1;
		}
	}
	return ret;
}

//we need to get rid of this joint function and start using the individual versions
int LoadMcds(fileBrowser_file *mcd1, fileBrowser_file *mcd2) {
  if((LoadMcd(1, mcd1)) && (LoadMcd(2, mcd2)))
    return 1;
  return 0;
}

// add xjsxjs197 start
int SaveMcdByNum(int mcd) {
    if (saveFile_dir)
	{
	    return SaveMcd(mcd, saveFile_dir);
	}
    else
	{
	    return -1;
	}
}
// add xjsxjs197 end

//call me from menu, takes slot and save path as args
int SaveMcd(int mcd, fileBrowser_file *savepath) {
  bool ret = 0;
  char *data = NULL;
  fileBrowser_file saveFile;

	memcpy(&saveFile, savepath, sizeof(fileBrowser_file));
	memset(&saveFile.name[0],0,FILE_BROWSER_MAX_PATH_LEN);

	if(mcd == 1) {
	  sprintf((char*)saveFile.name,"%s/%s.mcd",savepath->name,CdromId);
	  data = &Mcd1Data[0];
  }
	if (mcd == 2) {
  	sprintf((char*)saveFile.name,"%s/%s_2.mcd",savepath->name,CdromId);
  	data = &Mcd2Data[0];
	}

  if(saveFile_writeFile(&saveFile, data, MCD_SIZE)==MCD_SIZE)
    ret = 1;

  return ret;
}

//we need to get rid of this joint function and start using the individual versions
int SaveMcds(fileBrowser_file *mcd1, fileBrowser_file *mcd2) {
  if((SaveMcd(1, mcd1)) && (SaveMcd(2, mcd2)))
    return 1;
  return 0;
}

void sio_format_card(char *cardData) {
	int i=0, j=0, curPos =0;

	// setup header
	cardData[curPos++] = 'M';
	cardData[curPos++] = 'C';
	for(i=0; i<125; i++)
	  cardData[curPos++] = 0;
	cardData[curPos++] = 0x0E;

	// 15 blocks
	for(i=0;i<15;i++) {
		cardData[curPos++] = 0xA0;
		for(j=0;j<126;j++) {
			cardData[curPos++] = 0;
		}
		cardData[curPos++] = 0xA0;
	}

	for(i=0;i<20;i++) {
		cardData[curPos++] = 0xFF;
		cardData[curPos++] = 0xFF;
		cardData[curPos++] = 0xFF;
		cardData[curPos++] = 0xFF;
		for(j=0;j<4;j++)
		  cardData[curPos++] = 0;
		cardData[curPos++] = 0xFF;
		cardData[curPos++] = 0xFF;
		for(j=0;j<117;j++)
		  cardData[curPos++] = 0;
		cardData[curPos++] = 0x00;
	}

	for(i=36;i<63;i++)
	  for(j=0;j<128;j++)
	    cardData[i*128 + j] = 0xFF;

	cardData[63*128 + 0] = 'M';
	cardData[63*128 + 1] = 'C';
	for(i=2;i<127;i++)
	  cardData[63*128 + i] = 0;
	cardData[63*128 + 127] = 0x0E;

	for(i = 64*128; i < MCD_SIZE; i++)
	  cardData[i] = 0;
}

void sio_format_all_cards(void) {
	sio_format_card(Mcd1Data);
	sio_format_card(Mcd2Data);
}

bool CreateMcd(int slot, fileBrowser_file *mcd) {
	char *cardData;
	if (slot == 1) cardData = Mcd1Data;
	else /*(slot == 2)*/ cardData = Mcd2Data;

	sio_format_card(cardData);
	if(saveFile_writeFile(mcd, cardData, MCD_SIZE)==MCD_SIZE)
	  return 1;
	return 0;
}

void ConvertMcd(char *mcd, char *data) {
	/*FILE *f;
	int i=0;
	int s = MCD_SIZE;

	if (strstr(mcd, ".gme")) {
		f = fopen(mcd, "wb");
		if (f != NULL) {
			fwrite(data-3904, 1, MCD_SIZE+3904, f);
			fclose(f);
		}
		f = fopen(mcd, "r+");
		s = s + 3904;
		fputc('1', f); s--;
		fputc('2', f); s--;
		fputc('3', f); s--;
		fputc('-', f); s--;
		fputc('4', f); s--;
		fputc('5', f); s--;
		fputc('6', f); s--;
		fputc('-', f); s--;
		fputc('S', f); s--;
		fputc('T', f); s--;
		fputc('D', f); s--;
		for(i=0;i<7;i++) {
			fputc(0, f); s--;
		}
		fputc(1, f); s--;
		fputc(0, f); s--;
		fputc(1, f); s--;
		fputc('M', f); s--;
		fputc('Q', f); s--;
		for(i=0;i<14;i++) {
			fputc(0xa0, f); s--;
		}
		fputc(0, f); s--;
		fputc(0xff, f);
		while (s-- > (MCD_SIZE+1)) fputc(0, f);
		fclose(f);
	} else if(strstr(mcd, ".mem") || strstr(mcd,".vgs")) {
		f = fopen(mcd, "wb");
		if (f != NULL) {
			fwrite(data-64, 1, MCD_SIZE+64, f);
			fclose(f);
		}
		f = fopen(mcd, "r+");
		s = s + 64;
		fputc('V', f); s--;
		fputc('g', f); s--;
		fputc('s', f); s--;
		fputc('M', f); s--;
		for(i=0;i<3;i++) {
			fputc(1, f); s--;
			fputc(0, f); s--;
			fputc(0, f); s--;
			fputc(0, f); s--;
		}
		fputc(0, f); s--;
		fputc(2, f);
		while (s-- > (MCD_SIZE+1)) fputc(0, f);
		fclose(f);
	} else {
		f = fopen(mcd, "wb");
		if (f != NULL) {
			fwrite(data, 1, MCD_SIZE, f);
			fclose(f);
		}
	}*/
}

//void GetMcdBlockInfo(int mcd, int block, McdBlock *Info) {
//	char *data = NULL, *ptr, *str;
//	unsigned short clut[16];
//	int i, x;
//
//	memset(Info, 0, sizeof(McdBlock));
//
//	str = Info->Title;
//
//	if (mcd == 1) data = Mcd1Data;
//	if (mcd == 2) data = Mcd2Data;
//
//	ptr = data + block * 8192 + 2;
//
//	Info->IconCount = *ptr & 0x3;
//
//	ptr+= 2;
//
//	i=0;
//	memcpy(Info->sTitle, ptr, 48*2);
//
//	for (i=0; i < 48; i++) {
//		unsigned short c = *(ptr) << 8;
//		c|= *(ptr+1);
//		if (!c) break;
//
//		// Convert ASCII characters to half-width
//		if (c >= 0x8281 && c <= 0x829A)
//			c = (c - 0x8281) + 'a';
//		else if (c >= 0x824F && c <= 0x827A)
//			c = (c - 0x824F) + '0';
//		else if (c == 0x8140) c = ' ';
//		else if (c == 0x8143) c = ',';
//		else if (c == 0x8144) c = '.';
//		else if (c == 0x8146) c = ':';
//		else if (c == 0x8147) c = ';';
//		else if (c == 0x8148) c = '?';
//		else if (c == 0x8149) c = '!';
//		else if (c == 0x815E) c = '/';
//		else if (c == 0x8168) c = '"';
//		else if (c == 0x8169) c = '(';
//		else if (c == 0x816A) c = ')';
//		else if (c == 0x816D) c = '[';
//		else if (c == 0x816E) c = ']';
//		else if (c == 0x817C) c = '-';
//		else {
//			c = ' ';
//		}
//
//		str[i] = c;
//		ptr+=2;
//	}
//	str[i] = 0;
//
//	ptr = data + block * 8192 + 0x60; // icon palete data
//
//	for (i=0; i<16; i++) {
//		clut[i] = *((unsigned short*)ptr);
//		ptr+=2;
//	}
//
//	for (i=0; i<Info->IconCount; i++) {
//		short *icon = &Info->Icon[i*16*16];
//
//		ptr = data + block * 8192 + 128 + 128 * i; // icon data
//
//		for (x=0; x<16*16; x++) {
//			icon[x++] = clut[*ptr & 0xf];
//			icon[x]   = clut[*ptr >> 4];
//			ptr++;
//		}
//	}
//
//	ptr = data + block * 128;
//
//	Info->Flags = *ptr;
//
//	ptr+= 0xa;
//	strncpy(Info->ID, ptr, 12);
//	Info->ID[12] = 0;
//	ptr+= 12;
//	strncpy(Info->Name, ptr, 16);
//}

int sioFreeze(gzFile f, int Mode) {
	char Unused[4096];

	gzfreezel(buf);
	gzfreezel(&StatReg);
	gzfreezel(&ModeReg);
	gzfreezel(&CtrlReg);
	gzfreezel(&BaudReg);
	gzfreezel(&bufcount);
	gzfreezel(&parp);
	gzfreezel(&mcdst);
	gzfreezel(&rdwr);
	gzfreezel(&adrH);
	gzfreezel(&adrL);
	gzfreezel(&padst);
	gzfreezel(Unused);

	return 0;
}
