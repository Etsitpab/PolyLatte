/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "wui_pad.h"
#include "wui_targets.h"
#include "wui_host_core.h"
#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static_assert(sizeof(WuiBind) == 26, "WuiBind layout");
static_assert(sizeof(WuiStick) == 142, "WuiStick layout");
static_assert(sizeof(WuiPadPlayer) == 736, "WuiPadPlayer layout");
static_assert(sizeof(WuiPadPreset) == 2980, "WuiPadPreset layout");
static_assert(sizeof(WuiPadInput) == 12 && sizeof(WuiTargetState) == 6, "eval I/O layout");

const WuiTarget *wui_target_by_id(uint16_t id) {
	int n = 0;
	const WuiTarget *t = wui_host_targets(&n);
	for (int i = 0; id && i < n; ++i)
		if (t[i].id == id) return &t[i];
	return NULL;
}

const WuiTarget *wui_target_by_name(const char *name) {
	int n = 0;
	const WuiTarget *t = wui_host_targets(&n);
	for (int i = 0; name && i < n; ++i)
		if (!strcasecmp(t[i].name, name)) return &t[i];
	return NULL;
}

enum { LINE_MAX_CHARS = 255, NDEV = 5 };

static const char *const CTL_FIELD[WUI_PC_COUNT] = {
	"a", "b", "x", "y", "l", "r", "zl", "zr", "l3", "r3", "dup", "ddown", "dleft", "dright", "plus", "minus"
};
static const char *const DEV_NAME[NDEV] = { "gamepad", "pro", "classic", "wiimote", "nunchuk" };

static void perr(char *err, size_t n, int line, const char *msg, const char *what) {
	if (err && n) snprintf(err, n, "line %d: %s%s%.60s", line, msg, what ? ": " : "", what ? what : "");
}

static void logLine(int line, const char *msg, const char *what) {
	char m[128];
	snprintf(m, sizeof m, "pad: line %d: %s '%.40s'", line, msg, what);
	wui_host_log(m);
}

static void trim(char *s) {
	char *p = s;
	while (*p && isspace((unsigned char)*p)) ++p;
	if (p != s) memmove(s, p, strlen(p) + 1);
	size_t l = strlen(s);
	while (l && isspace((unsigned char)s[l - 1])) s[--l] = 0;
}

static bool number(const char *s, long lo, long hi, long *out) {
	if (!*s) return false;
	char *end = NULL;
	errno = 0;
	long v = strtol(s, &end, 10);
	if (errno || *end || v < lo || v > hi) return false;
	*out = v;
	return true;
}

static void defaultsStick(WuiStick *s) {
	memset(s, 0, sizeof *s);
	s->threshold = 16384;
	wui_host_pad_stick_defaults(s);
	s->use = WUI_SU_OFF;
	memset(&s->axis, 0, sizeof s->axis);
	memset(s->four, 0, sizeof s->four);
}

struct Parse {
	WuiPadPreset *p;
	char *err;
	size_t errLen;
	int line;
	uint8_t dirSet[WUI_PAD_PLAYERS];
	uint8_t seen[WUI_PAD_PLAYERS];
	bool v2;
};

static void keepWord(Parse *ps, char *text, const char *word) {
	if (strlen(word) < WUI_BIND_TEXT) {
		strcpy(text, word);
		logLine(ps->line, "unknown word kept unbound", word);
		return;
	}
	ps->p->readOnly = 1;
	logLine(ps->line, "word too long to keep, preset read-only", word);
	perr(ps->err, ps->errLen, ps->line, "word too long to keep: the preset is read-only", word);
}

static bool parseBindWord(Parse *ps, WuiBind *b, const char *word, uint8_t want) {
	memset(b, 0, sizeof *b);
	if (!strcasecmp(word, "none") || !*word) return true;
	const WuiTarget *t = wui_target_by_name(word);
	if (!t) { keepWord(ps, b->text, word); return true; }
	if (t->kind != want) { perr(ps->err, ps->errLen, ps->line, "target of the wrong kind", word); return false; }
	b->target = t->id;
	return true;
}

static bool parseFour(Parse *ps, WuiBind four[4], const char *list) {
	char buf[LINE_MAX_CHARS + 1];
	snprintf(buf, sizeof buf, "%s", list);
	char *s = buf;
	for (int i = 0; i < 4; ++i) {
		char *comma = strchr(s, ',');
		if ((comma != NULL) != (i < 3)) {
			perr(ps->err, ps->errLen, ps->line, "four: takes exactly 4 targets (up, down, left, right)", NULL);
			return false;
		}
		if (comma) *comma = 0;
		trim(s);
		if (!parseBindWord(ps, &four[i], s, WUI_TK_BUTTON)) return false;
		if (comma) s = comma + 1;
	}
	return true;
}

static bool parseStickValue(Parse *ps, WuiStick *st, const char *val, char *unknown, int aliasDepth) {
	memset(&st->axis, 0, sizeof st->axis);
	memset(st->four, 0, sizeof st->four);
	st->use = WUI_SU_OFF;
	if (!strcasecmp(val, "none")) return true;
	if (!strncasecmp(val, "axis:", 5)) {
		st->use = WUI_SU_AXIS;
		return parseBindWord(ps, &st->axis, val + 5, WUI_TK_AXIS);
	}
	if (!strncasecmp(val, "four:", 5)) {
		st->use = WUI_SU_FOUR;
		return parseFour(ps, st->four, val + 5);
	}
	char exp[LINE_MAX_CHARS + 1];
	int a = aliasDepth == 0 ? wui_host_pad_alias(val, exp, sizeof exp) : 0;
	if (a > 0) return parseStickValue(ps, st, exp, unknown, 1);
	if (a < 0) { perr(ps->err, ps->errLen, ps->line, "malformed value", val); return false; }
	if (aliasDepth == 0) { keepWord(ps, unknown, val); return true; }
	perr(ps->err, ps->errLen, ps->line, "the host alias expands to a bad value", val);
	return false;
}

static int playerPrefix(char *field) {
	if (strncasecmp(field, "player", 6)) return 0;
	if (!isdigit((unsigned char)field[6]) || field[7] != '.') return 0;
	int n = field[6] - '1';
	if (n < 0 || n >= WUI_PAD_PLAYERS) return -1;
	memmove(field, field + 8, strlen(field + 8) + 1);
	return n;
}

enum { LINE_ERR, LINE_OK, LINE_UNKNOWN };

static int stickSetting(Parse *ps, WuiStick *st, const char *sub, const char *val) {
	long v;
	if (!strcasecmp(sub, "threshold")) {
		if (!number(val, 1, 32766, &v)) { perr(ps->err, ps->errLen, ps->line, "threshold: 1..32766", val); return LINE_ERR; }
		st->threshold = (uint16_t)v;
	} else if (!strcasecmp(sub, "hysteresis")) {
		if (!number(val, 0, 32765, &v)) { perr(ps->err, ps->errLen, ps->line, "hysteresis: 0..32765", val); return LINE_ERR; }
		st->hysteresis = (uint16_t)v;
	} else if (!strcasecmp(sub, "deadzone")) {
		if (!number(val, 0, 32766, &v)) { perr(ps->err, ps->errLen, ps->line, "deadzone: 0..32766", val); return LINE_ERR; }
		st->deadzone = (uint16_t)v;
	} else if (!strcasecmp(sub, "shape")) {
		if (!strcasecmp(val, "per-axis")) st->fourShape = 0;
		else if (!strcasecmp(val, "radial")) st->fourShape = 1;
		else { perr(ps->err, ps->errLen, ps->line, "shape: per-axis | radial", val); return LINE_ERR; }
	} else {
		return LINE_UNKNOWN;
	}
	ps->v2 = true;
	return LINE_OK;
}

static int parseLine(Parse *ps, int pl, char *field, char *val) {
	WuiPadPreset *p = ps->p;
	WuiPadPlayer *P = &p->player[pl];
	long v;
	if (pl == 0 && !strcasecmp(field, "name")) {
		snprintf(p->name, sizeof p->name, "%s", val);
		trim(p->name);
		return LINE_OK;
	}
	if (pl == 0 && !strcasecmp(field, "version")) {
		if (!number(val, 1, 255, &v)) { perr(ps->err, ps->errLen, ps->line, "version: a number", val); return LINE_ERR; }
		if (v > 2) {
			p->readOnly = 1;
			logLine(ps->line, "newer .pad version, preset read-only", val);
			perr(ps->err, ps->errLen, ps->line, "newer .pad version: the preset is read-only", val);
		}
		return LINE_OK;
	}
	if (pl == 0 && !strcasecmp(field, "players")) {
		if (!number(val, 1, WUI_PAD_PLAYERS, &v)) { perr(ps->err, ps->errLen, ps->line, "players: 1..4", val); return LINE_ERR; }
		p->players = (uint8_t)v;
		return LINE_OK;
	}
	for (int c = 0; c < WUI_PC_COUNT; ++c)
		if (!strcasecmp(field, CTL_FIELD[c])) {
			if (c >= WUI_PC_UP && c <= WUI_PC_RIGHT) {
				ps->dirSet[pl] |= (uint8_t)(1 << (c - WUI_PC_UP));
				P->dpadText[0] = 0;
			}
			return parseBindWord(ps, &P->ctl[c], val, WUI_TK_BUTTON) ? LINE_OK : LINE_ERR;
		}
	if (!strcasecmp(field, "dpad")) {
		WuiStick tmp;
		defaultsStick(&tmp);
		char unknown[WUI_BIND_TEXT] = "";
		if (!parseStickValue(ps, &tmp, val, unknown, 0)) return LINE_ERR;
		if (tmp.use == WUI_SU_AXIS) { perr(ps->err, ps->errLen, ps->line, "dpad takes four targets", val); return LINE_ERR; }
		for (int d = 0; d < 4; ++d)
			if (!(ps->dirSet[pl] & (1 << d))) {
				memset(&P->ctl[WUI_PC_UP + d], 0, sizeof(WuiBind));
				if (tmp.use == WUI_SU_FOUR) P->ctl[WUI_PC_UP + d] = tmp.four[d];
			}
		if (!ps->dirSet[pl]) memcpy(P->dpadText, unknown, sizeof unknown);
		return LINE_OK;
	}
	for (int s = 0; s < WUI_SS_COUNT; ++s) {
		const char *base = s ? "rstick" : "lstick";
		if (!strcasecmp(field, base)) {
			WuiStick *st = &P->stick[s];
			return parseStickValue(ps, st, val, st->axis.text, 0) ? LINE_OK : LINE_ERR;
		}
		if (!strncasecmp(field, base, 6) && field[6] == '.')
			return stickSetting(ps, &P->stick[s], field + 7, val);
	}
	if (!strcasecmp(field, "padtype")) {
		if (!number(val, 0, 255, &v)) { perr(ps->err, ps->errLen, ps->line, "padtype: 0..255", val); return LINE_ERR; }
		P->padType = (uint8_t)v;
		ps->v2 = true;
		return LINE_OK;
	}
	if (!strncasecmp(field, "source", 6) && field[6] >= '1' && field[6] <= '0' + WUI_PAD_SOURCES && !field[7]) {
		char dev[16] = { 0 };
		const char *colon = strchr(val, ':');
		if (!colon || colon - val >= (long)sizeof dev) {
			perr(ps->err, ps->errLen, ps->line, "source = device:channel|any", val);
			return LINE_ERR;
		}
		memcpy(dev, val, (size_t)(colon - val));
		trim(dev);
		char ch[16];
		snprintf(ch, sizeof ch, "%s", colon + 1);
		trim(ch);
		WuiPadSource *src = &P->source[field[6] - '1'];
		src->device = 0;
		for (int d = 0; d < NDEV; ++d) if (!strcasecmp(dev, DEV_NAME[d])) src->device = (uint8_t)(1 << d);
		if (!src->device) { perr(ps->err, ps->errLen, ps->line, "unknown device", dev); return LINE_ERR; }
		if (!strcasecmp(ch, "any")) src->channel = WUI_CH_ANY;
		else if (number(ch, 0, 254, &v)) src->channel = (uint8_t)v;
		else { perr(ps->err, ps->errLen, ps->line, "channel: any | 0..254", ch); return LINE_ERR; }
		ps->v2 = true;
		return LINE_OK;
	}
	return LINE_UNKNOWN;
}

bool wui_pad_parse(WuiPadPreset *out, const char *text, size_t len, char *err, size_t errLen) {
	memset(out, 0, sizeof *out);
	out->players = 1;
	for (int pl = 0; pl < WUI_PAD_PLAYERS; ++pl)
		for (int s = 0; s < WUI_SS_COUNT; ++s) defaultsStick(&out->player[pl].stick[s]);
	if (err && errLen) err[0] = 0;
	Parse ps;
	memset(&ps, 0, sizeof ps);
	ps.p = out;
	ps.err = err;
	ps.errLen = errLen;
	size_t i = 0;
	if (len >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF)
		i = 3;
	while (i < len && text[i]) {
		++ps.line;
		char buf[LINE_MAX_CHARS + 1];
		size_t o = 0;
		bool tooLong = false, comment = false;
		while (i < len && text[i] && text[i] != '\n' && text[i] != '\r') {
			if (text[i] == '#') comment = true;
			if (!comment) {
				if (o < LINE_MAX_CHARS) buf[o++] = text[i];
				else tooLong = true;
			}
			++i;
		}
		if (i < len && text[i] == '\r') {
			++i;
			if (i < len && text[i] == '\n') ++i;
		} else if (i < len && text[i] == '\n') {
			++i;
		}
		if (tooLong) { perr(err, errLen, ps.line, "line longer than 255 characters", NULL); return false; }
		buf[o] = 0;
		trim(buf);
		if (!buf[0]) continue;
		char *eq = strchr(buf, '=');
		if (!eq) { perr(err, errLen, ps.line, "expected field = value", NULL); return false; }
		*eq = 0;
		char *field = buf, *val = eq + 1;
		trim(field);
		trim(val);
		int pl = playerPrefix(field);
		if (pl < 0) { perr(err, errLen, ps.line, "player number out of range", field); return false; }
		int r = parseLine(&ps, pl, field, val);
		if (r == LINE_ERR) return false;
		if (r == LINE_UNKNOWN) { logLine(ps.line, "unknown field ignored", field); continue; }
		ps.seen[pl] = 1;
	}
	for (int pl = 0; pl < WUI_PAD_PLAYERS; ++pl) {
		if (ps.seen[pl] && out->players < pl + 1) out->players = (uint8_t)(pl + 1);
		for (int s = 0; s < WUI_SS_COUNT; ++s) {
			const WuiStick *st = &out->player[pl].stick[s];
			if (st->hysteresis && st->hysteresis >= st->threshold) {
				char f[40];
				snprintf(f, sizeof f, "player%d %cstick", pl + 1, s ? 'r' : 'l');
				perr(err, errLen, ps.line, "hysteresis must be below threshold", f);
				return false;
			}
		}
	}
	return true;
}

struct Out { char *buf; size_t n, o; };
static void put(Out *w, const char *field, const char *value) {
	char tmp[LINE_MAX_CHARS + 64];
	int k = snprintf(tmp, sizeof tmp, "%s = %s\n", field, value);
	if (k < 0) return;
	if (k >= (int)sizeof tmp) k = (int)sizeof tmp - 1;
	if (w->o < w->n) {
		size_t room = w->n - w->o - 1;
		size_t c = (size_t)k < room ? (size_t)k : room;
		memcpy(w->buf + w->o, tmp, c);
		w->buf[w->o + c] = 0;
	}
	w->o += (size_t)k;
}
static const char *bindWord(const WuiBind *b) {
	if (b->target) { const WuiTarget *t = wui_target_by_id(b->target); return t ? t->name : "none"; }
	return b->text[0] ? b->text : "none";
}
static bool bound(const WuiBind *b) { return b->target || b->text[0]; }
static void stickV2(const WuiStick *st, char *out, size_t n) {
	if (st->use == WUI_SU_AXIS) snprintf(out, n, "axis:%s", bindWord(&st->axis));
	else if (st->use == WUI_SU_FOUR)
		snprintf(out, n, "four:%s,%s,%s,%s", bindWord(&st->four[0]), bindWord(&st->four[1]),
		         bindWord(&st->four[2]), bindWord(&st->four[3]));
	else snprintf(out, n, "%s", st->axis.text[0] ? st->axis.text : "none");
}
static bool stickTuned(const WuiStick *s) {
	WuiStick d;
	defaultsStick(&d);
	return s->threshold != d.threshold || s->fourShape != d.fourShape || s->hysteresis != d.hysteresis ||
	       s->deadzone != d.deadzone;
}
static bool playerUsed(const WuiPadPlayer *P) {
	for (int c = 0; c < WUI_PC_COUNT; ++c) if (bound(&P->ctl[c])) return true;
	for (int s = 0; s < WUI_SS_COUNT; ++s) if (P->stick[s].use || P->stick[s].axis.text[0] || stickTuned(&P->stick[s])) return true;
	for (int k = 0; k < WUI_PAD_SOURCES; ++k) if (P->source[k].device) return true;
	return P->padType || P->dpadText[0];
}
static bool needsV2(const WuiPadPreset *p) {
	if (p->players > 2) return true;
	for (int pl = 1; pl < WUI_PAD_PLAYERS; ++pl) if (playerUsed(&p->player[pl])) return true;
	const WuiPadPlayer *P = &p->player[0];
	for (int k = 0; k < WUI_PAD_SOURCES; ++k) if (P->source[k].device) return true;
	if (bound(&P->ctl[WUI_PC_PLUS]) || bound(&P->ctl[WUI_PC_MINUS]) || P->padType) return true;
	for (int s = 0; s < WUI_SS_COUNT; ++s) if (stickTuned(&P->stick[s])) return true;
	return false;
}
static int deviceIndex(uint8_t device) {
	for (int d = 0; d < NDEV; ++d) if (device == (1 << d)) return d;
	return -1;
}

static void writePlayer(Out *w, const WuiPadPreset *p, int pl, bool v2) {
	const WuiPadPlayer *P = &p->player[pl];
	char pre[16] = "";
	if (pl) snprintf(pre, sizeof pre, "player%c.", (char)('1' + pl));
	char f[48], v[LINE_MAX_CHARS], s[LINE_MAX_CHARS];
	for (int k = 0; k < WUI_PAD_SOURCES; ++k) {
		const WuiPadSource *src = &P->source[k];
		if (!src->device) continue;
		char ch[8];
		if (src->channel == WUI_CH_ANY) snprintf(ch, sizeof ch, "any");
		else snprintf(ch, sizeof ch, "%d", src->channel);
		snprintf(s, sizeof s, "%s:%s", DEV_NAME[deviceIndex(src->device)], ch);
		snprintf(f, sizeof f, "%ssource%d", pre, k + 1);
		put(w, f, s);
	}
	if (v2 && P->padType) {
		snprintf(f, sizeof f, "%spadtype", pre);
		snprintf(s, sizeof s, "%d", P->padType);
		put(w, f, s);
	}
	for (int st = 0; st < WUI_SS_COUNT; ++st) {
		const WuiStick *k = &P->stick[st];
		const char *name = st ? "rstick" : "lstick";
		stickV2(k, v, sizeof v);
		if (!wui_host_pad_unalias(v, WUI_ALIAS_STICK, s, sizeof s)) snprintf(s, sizeof s, "%s", v);
		snprintf(f, sizeof f, "%s%s", pre, name);
		put(w, f, s);
		if (!v2) continue;
		unsigned thr = k->threshold < 1 ? 1 : k->threshold > 32766 ? 32766 : k->threshold;
		unsigned hys = k->hysteresis < thr ? k->hysteresis : thr - 1;
		unsigned dz = k->deadzone > 32766 ? 32766 : k->deadzone;
		snprintf(f, sizeof f, "%s%s.threshold", pre, name);  snprintf(s, sizeof s, "%u", thr); put(w, f, s);
		snprintf(f, sizeof f, "%s%s.hysteresis", pre, name); snprintf(s, sizeof s, "%u", hys); put(w, f, s);
		snprintf(f, sizeof f, "%s%s.deadzone", pre, name);   snprintf(s, sizeof s, "%u", dz);  put(w, f, s);
		snprintf(f, sizeof f, "%s%s.shape", pre, name);      put(w, f, k->fourShape ? "radial" : "per-axis");
	}
	WuiStick d;
	defaultsStick(&d);
	d.use = WUI_SU_FOUR;
	bool any = false;
	for (int i = 0; i < 4; ++i) { d.four[i] = P->ctl[WUI_PC_UP + i]; any |= bound(&d.four[i]); }
	snprintf(f, sizeof f, "%sdpad", pre);
	if (!any) {
		put(w, f, P->dpadText[0] ? P->dpadText : "none");
	} else {
		stickV2(&d, v, sizeof v);
		if (wui_host_pad_unalias(v, WUI_ALIAS_DPAD, s, sizeof s)) {
			put(w, f, s);
		} else {
			for (int i = 0; i < 4; ++i) {
				snprintf(f, sizeof f, "%s%s", pre, CTL_FIELD[WUI_PC_UP + i]);
				put(w, f, bindWord(&P->ctl[WUI_PC_UP + i]));
			}
		}
	}
	static const int order[] = { WUI_PC_A, WUI_PC_B, WUI_PC_X, WUI_PC_Y, WUI_PC_L, WUI_PC_R, WUI_PC_ZL, WUI_PC_ZR,
	                             WUI_PC_L3, WUI_PC_R3, WUI_PC_PLUS, WUI_PC_MINUS };
	for (unsigned i = 0; i < sizeof order / sizeof order[0]; ++i) {
		const WuiBind *b = &P->ctl[order[i]];
		if (!bound(b)) continue;
		snprintf(f, sizeof f, "%s%s", pre, CTL_FIELD[order[i]]);
		put(w, f, bindWord(b));
	}
}

int wui_pad_serialize(const WuiPadPreset *p, char *buf, size_t n) {
	if (!p || p->readOnly) return -1;
	for (int pl = 0; pl < WUI_PAD_PLAYERS; ++pl)
		for (int k = 0; k < WUI_PAD_SOURCES; ++k)
			if (p->player[pl].source[k].device && deviceIndex(p->player[pl].source[k].device) < 0) return -1;
	Out w = { buf, n, 0 };
	if (buf && n) buf[0] = 0;
	bool v2 = needsV2(p);
	int players = p->players < 1 ? 1 : p->players > (int)WUI_PAD_PLAYERS ? (int)WUI_PAD_PLAYERS : (int)p->players;
	for (int pl = players; v2 && pl < WUI_PAD_PLAYERS; ++pl)
		if (playerUsed(&p->player[pl])) players = pl + 1;
	if (v2) put(&w, "version", "2");
	put(&w, "name", p->name);
	char num[8];
	snprintf(num, sizeof num, "%d", players);
	if (players > 1) put(&w, "players", num);
	writePlayer(&w, p, 0, v2);
	for (int pl = 1; v2 && pl < players; ++pl) writePlayer(&w, p, pl, v2);
	return (int)w.o;
}

bool wui_pad_bind_allowed(const WuiPadPreset *p, int player, int slot, uint16_t target) {
	if (!p || player < 0 || player >= WUI_PAD_PLAYERS) return false;
	if (target == 0) return true;
	const WuiTarget *t = wui_target_by_id(target);
	if (!t) return false;
	if (slot >= 0 && slot < WUI_PC_COUNT) {
		uint32_t reserved = 0;
		const WuiPadPlayer *P = &p->player[player];
		bool anySource = false;
		for (int k = 0; k < WUI_PAD_SOURCES; ++k)
			if (P->source[k].device) { reserved |= wui_host_reserved_controls(P->source[k].device); anySource = true; }
		if (!anySource) reserved = wui_host_reserved_controls(WUI_DEV_GAMEPAD);
		if (reserved & (1u << slot)) return false;
		return t->kind == WUI_TK_BUTTON;
	}
	if (slot >= WUI_SLOT_STICKDIR && slot < (int)WUI_SLOT_STICKDIR + (int)WUI_SS_COUNT * 4) return t->kind == WUI_TK_BUTTON;
	if (slot >= WUI_SLOT_STICK && slot < (int)WUI_SLOT_STICK + (int)WUI_SS_COUNT) return t->kind == WUI_TK_AXIS;
	return false;
}

enum { EVAL_MAX = WUI_PC_COUNT + WUI_SS_COUNT * 4 };

static int addTarget(WuiTargetState *t, int n, uint16_t id, int16_t x, int16_t y) {
	if (!id) return n;
	for (int i = 0; i < n; ++i)
		if (t[i].target == id) {
			int64_t a = (int64_t)x * x + (int64_t)y * y, b = (int64_t)t[i].x * t[i].x + (int64_t)t[i].y * t[i].y;
			if (a > b) { t[i].x = x; t[i].y = y; }
			return n;
		}
	if (n < EVAL_MAX) { t[n].target = id; t[n].x = x; t[n].y = y; ++n; }
	return n;
}

static uint8_t fourBits(const WuiStick *st, int x, int y, uint8_t held) {
	int on = st->threshold;
	int hys = st->hysteresis < st->threshold ? st->hysteresis : (st->threshold ? st->threshold - 1 : 0);
	int off = on - hys;
	int lim[4];
	for (int d = 0; d < 4; ++d) lim[d] = (held & (1 << d)) ? off : on;
	uint8_t bits = 0;
	if (!st->fourShape) {
		if (-y > lim[0]) bits |= 1;
		if (y > lim[1]) bits |= 2;
		if (-x > lim[2]) bits |= 4;
		if (x > lim[3]) bits |= 8;
		return bits;
	}
	int64_t m2 = (int64_t)x * x + (int64_t)y * y;
	if (!m2) return 0;
	double ang = atan2(-(double)y, (double)x) * 57.29577951;
	uint8_t cand = 0;
	if (ang > 22.5 && ang < 157.5) cand |= 1;
	if (ang < -22.5 && ang > -157.5) cand |= 2;
	if (ang > 112.5 || ang < -112.5) cand |= 4;
	if (ang > -67.5 && ang < 67.5) cand |= 8;
	for (int d = 0; d < 4; ++d)
		if ((cand & (1 << d)) && m2 > (int64_t)lim[d] * lim[d]) bits |= (uint8_t)(1 << d);
	return bits;
}

static int16_t shapeAxis(const WuiStick *st, int v, double mag) {
	if (!st->deadzone) return (int16_t)v;
	double dz = st->deadzone;
	if (mag <= dz) return 0;
	double r = v * ((mag - dz) / (32767.0 - dz)) / mag * 32767.0;
	if (r > 32767) r = 32767;
	if (r < -32768) r = -32768;
	return (int16_t)r;
}

int wui_pad_eval(const WuiPadPreset *p, int player, const WuiPadInput in[WUI_PAD_SOURCES],
                 WuiPadEvalState *state, WuiTargetState *out, int max) {
	if (!p || !in || player < 0 || player >= WUI_PAD_PLAYERS) return 0;
	const WuiPadPlayer *P = &p->player[player];
	WuiTargetState t[EVAL_MAX];
	int n = 0;
	uint32_t buttons = 0;
	for (int k = 0; k < WUI_PAD_SOURCES; ++k) buttons |= in[k].buttons;
	for (int c = 0; c < WUI_PC_COUNT; ++c)
		if (buttons & (1u << c)) n = addTarget(t, n, P->ctl[c].target, 1, 0);
	for (int s = 0; s < WUI_SS_COUNT; ++s) {
		const WuiStick *st = &P->stick[s];
		if (st->use != WUI_SU_FOUR && state)
			for (int k = 0; k < WUI_PAD_SOURCES; ++k) state->fourOn[k][s] = 0;
		if (st->use == WUI_SU_FOUR) {
			uint8_t bits = 0;
			for (int k = 0; k < WUI_PAD_SOURCES; ++k) {
				uint8_t held = state ? state->fourOn[k][s] : 0;
				uint8_t b = fourBits(st, in[k].stick[s][0], in[k].stick[s][1], held);
				if (state) state->fourOn[k][s] = b;
				bits |= b;
			}
			for (int d = 0; d < 4; ++d)
				if (bits & (1 << d)) n = addTarget(t, n, st->four[d].target, 1, 0);
		} else if (st->use == WUI_SU_AXIS) {
			int bx = 0, by = 0;
			int64_t best = -1;
			for (int k = 0; k < WUI_PAD_SOURCES; ++k) {
				int64_t m = (int64_t)in[k].stick[s][0] * in[k].stick[s][0] + (int64_t)in[k].stick[s][1] * in[k].stick[s][1];
				if (m > best) { best = m; bx = in[k].stick[s][0]; by = in[k].stick[s][1]; }
			}
			double mag = sqrt((double)best);
			int16_t x = shapeAxis(st, bx, mag), y = shapeAxis(st, by, mag);
			if (x || y) n = addTarget(t, n, st->axis.target, x, y);
		}
	}
	for (int i = 0; out && i < n && i < max; ++i) out[i] = t[i];
	return n;
}
