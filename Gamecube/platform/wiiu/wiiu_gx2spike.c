/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <SDL.h>
#include "wiiu_paths.h"
#include <SDL_system.h>
#include <malloc.h>
#include <string.h>

#include <gfd.h>
#include <gx2/context.h>
#include <gx2/draw.h>
#include <gx2/mem.h>
#include <gx2/registers.h>
#include <gx2/sampler.h>
#include <gx2/shaders.h>
#include <gx2/state.h>
#include <gx2/surface.h>
#include <gx2/texture.h>
#include <gx2/utils.h>
#include <gx2r/buffer.h>
#include <gx2r/surface.h>
#include <coreinit/memdefaultheap.h>
#include <coreinit/time.h>
#include <coreinit/core.h>
#include <gx2/event.h>
#include <gx2/display.h>

extern void wiiu_gx2gpu_park_rt1(void); extern void wiiu_gx2gpu_unpark_rt1(void);
#define SPK_DRAWEX(...) do { wiiu_gx2gpu_park_rt1(); GX2DrawEx(__VA_ARGS__); wiiu_gx2gpu_unpark_rt1(); } while (0)
#include "../../shaders/psx_menu.inc"
#include "../../shaders/psx_p16.inc"

extern void SysPrintf(const char *fmt, ...);
extern int wiiu_menu_active(void);
extern unsigned wiiu_menu_seq(void);
extern void wiiu_menu_design_size(int *tw, int *th);
extern void wiiu_menu_render_rgba(uint32_t *pix, int pitch);
extern void wiiu_menu_layout(int dw, int dh, int cw, int ch,
			     int *rx, int *ry, int *rw, int *rh);
extern void wiiu_menu_pad_design_size(int *tw, int *th);
extern void wiiu_menu_pad_render_rgba(uint32_t *pix, int pitch);
extern int wiiu_scanout_squelch;
extern int wiiu_fps_enabled(void);
extern int wiiu_fps_value(void);
extern int wiiu_rt_value(void);
extern int wiiu_gfps_value(void);
extern void wiiu_fps_render(uint32_t *pix, int pitch, int rows, int fps,
			    int rt, int gfps);

typedef struct __attribute__((packed)) {
	float x, y;
	float u, v;
} SpikeVertex;

static GX2Texture s_vram_tex;

static GX2VertexShader *load_vs(uint32_t idx, const void *gsh)
{
	uint32_t hs = GFDGetVertexShaderHeaderSize(idx, gsh);
	uint32_t ps = GFDGetVertexShaderProgramSize(idx, gsh);
	if (!hs || !ps) return NULL;

	GX2VertexShader *s = memalign(0x40, hs);
	if (!s) return NULL;

	s->gx2rBuffer.flags = GX2R_RESOURCE_BIND_SHADER_PROGRAM |
	                      GX2R_RESOURCE_USAGE_CPU_READ |
	                      GX2R_RESOURCE_USAGE_CPU_WRITE |
	                      GX2R_RESOURCE_USAGE_GPU_READ;
	s->gx2rBuffer.elemSize = ps;
	s->gx2rBuffer.elemCount = 1;
	s->gx2rBuffer.buffer = NULL;
	if (!GX2RCreateBuffer(&s->gx2rBuffer)) { free(s); return NULL; }

	void *prog = GX2RLockBufferEx(&s->gx2rBuffer, GX2R_RESOURCE_BIND_NONE);
	if (!GFDGetVertexShader(s, prog, idx, gsh)) {
		GX2RUnlockBufferEx(&s->gx2rBuffer, GX2R_RESOURCE_BIND_NONE);
		GX2RDestroyBufferEx(&s->gx2rBuffer, GX2R_RESOURCE_BIND_NONE);
		free(s);
		return NULL;
	}
	GX2RUnlockBufferEx(&s->gx2rBuffer, GX2R_RESOURCE_BIND_NONE);
	GX2Invalidate(GX2_INVALIDATE_MODE_CPU_SHADER, s->program, s->size);
	return s;
}

static GX2PixelShader *load_ps(uint32_t idx, const void *gsh)
{
	uint32_t hs = GFDGetPixelShaderHeaderSize(idx, gsh);
	uint32_t ps = GFDGetPixelShaderProgramSize(idx, gsh);
	if (!hs || !ps) return NULL;

	GX2PixelShader *s = memalign(0x40, hs);
	if (!s) return NULL;

	s->gx2rBuffer.flags = GX2R_RESOURCE_BIND_SHADER_PROGRAM |
	                      GX2R_RESOURCE_USAGE_CPU_READ |
	                      GX2R_RESOURCE_USAGE_CPU_WRITE |
	                      GX2R_RESOURCE_USAGE_GPU_READ;
	s->gx2rBuffer.elemSize = ps;
	s->gx2rBuffer.elemCount = 1;
	s->gx2rBuffer.buffer = NULL;
	if (!GX2RCreateBuffer(&s->gx2rBuffer)) { free(s); return NULL; }

	void *prog = GX2RLockBufferEx(&s->gx2rBuffer, GX2R_RESOURCE_BIND_NONE);
	if (!GFDGetPixelShader(s, prog, idx, gsh)) {
		GX2RUnlockBufferEx(&s->gx2rBuffer, GX2R_RESOURCE_BIND_NONE);
		GX2RDestroyBufferEx(&s->gx2rBuffer, GX2R_RESOURCE_BIND_NONE);
		free(s);
		return NULL;
	}
	GX2RUnlockBufferEx(&s->gx2rBuffer, GX2R_RESOURCE_BIND_NONE);
	GX2Invalidate(GX2_INVALIDATE_MODE_CPU_SHADER, s->program, s->size);
	return s;
}

static int fetch_attr_loc(const GX2VertexShader *vs, const char *name)
{
	for (uint32_t i = 0; i < vs->attribVarCount; i++)
		if (!strcmp(vs->attribVars[i].name, name))
			return (int)vs->attribVars[i].location;
	return -1;
}
void wiiu_gx2spike_flip(SDL_Renderer *rend)
{
}

static GX2VertexShader *m_vs;
static GX2PixelShader *m_ps;
static GX2FetchShader m_fetch;
static void *m_fetch_prog;
static GX2Texture m_tex;
static GX2Sampler m_samp;
static void *m_vb;
static int m_ready = -1;
static int m_tex_w, m_tex_h;
static unsigned m_seq_seen;
static GX2Texture g_tex;
static void *g_vb;
static int g_tex_w, g_tex_h;
static GX2Texture g_tex16;
static int g_tex16_w, g_tex16_h;

static int menu_quad_init(void)
{
	m_vs = load_vs(0, psx_menu_gsh);
	m_ps = load_ps(0, psx_menu_gsh);
	if (!m_vs || !m_ps) {
		SysPrintf("[gx2menu] shader load failed vs=%p ps=%p\n",
			m_vs, m_ps);
		return -1;
	}

	GX2AttribStream at[2];
	int l0 = fetch_attr_loc(m_vs, "a_pos");
	int l1 = fetch_attr_loc(m_vs, "a_vcoord");
	if (l0 < 0) l0 = 0;
	if (l1 < 0) l1 = 1;
	at[0] = (GX2AttribStream){ (uint32_t)l0, 0, offsetof(SpikeVertex, x),
		GX2_ATTRIB_FORMAT_FLOAT_32_32, GX2_ATTRIB_INDEX_PER_VERTEX, 0,
		GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_Y, GX2_SQ_SEL_0, GX2_SQ_SEL_1),
		GX2_ENDIAN_SWAP_DEFAULT };
	at[1] = (GX2AttribStream){ (uint32_t)l1, 0, offsetof(SpikeVertex, u),
		GX2_ATTRIB_FORMAT_FLOAT_32_32, GX2_ATTRIB_INDEX_PER_VERTEX, 0,
		GX2_SEL_MASK(GX2_SQ_SEL_X, GX2_SQ_SEL_Y, GX2_SQ_SEL_0, GX2_SQ_SEL_1),
		GX2_ENDIAN_SWAP_DEFAULT };
	uint32_t fsize = GX2CalcFetchShaderSizeEx(2,
		GX2_FETCH_SHADER_TESSELLATION_NONE,
		GX2_TESSELLATION_MODE_DISCRETE);
	m_fetch_prog = memalign(GX2_SHADER_PROGRAM_ALIGNMENT, fsize);
	if (!m_fetch_prog) return -1;
	GX2InitFetchShaderEx(&m_fetch, m_fetch_prog, 2, at,
		GX2_FETCH_SHADER_TESSELLATION_NONE,
		GX2_TESSELLATION_MODE_DISCRETE);
	GX2Invalidate(GX2_INVALIDATE_MODE_CPU_SHADER, m_fetch_prog, fsize);

	m_vb = MEMAllocFromDefaultHeapEx(6 * sizeof(SpikeVertex),
		GX2_VERTEX_BUFFER_ALIGNMENT);
	if (!m_vb) return -1;
	GX2InitSampler(&m_samp, GX2_TEX_CLAMP_MODE_CLAMP,
		GX2_TEX_XY_FILTER_MODE_LINEAR);

	SysPrintf("[gx2menu] init ok\n");
	m_ready = 1;
	return 0;
}

static int tex_alloc_fmt(GX2Texture *t, int w, int h, GX2SurfaceFormat fmt)
{
	if (t->surface.image) {
		GX2DrawDone();
		GX2RDestroySurfaceEx(&t->surface, 0);
	}
	memset(t, 0, sizeof *t);
	t->surface.width = w;
	t->surface.height = h;
	t->surface.format = fmt;
	t->surface.depth = 1;
	t->surface.dim = GX2_SURFACE_DIM_TEXTURE_2D;
	t->surface.tileMode = GX2_TILE_MODE_LINEAR_ALIGNED;
	t->surface.mipLevels = 1;
	t->surface.aa = GX2_AA_MODE1X;
	t->surface.use = GX2_SURFACE_USE_TEXTURE;
	t->viewNumMips = 1;
	t->viewNumSlices = 1;
	t->compMap = GX2_COMP_MAP(GX2_SQ_SEL_R, GX2_SQ_SEL_G,
		GX2_SQ_SEL_B, GX2_SQ_SEL_A);
	GX2CalcSurfaceSizeAndAlignment(&t->surface);
	GX2InitTextureRegs(t);
	if (!GX2RCreateSurface(&t->surface,
		GX2R_RESOURCE_BIND_TEXTURE |
		GX2R_RESOURCE_USAGE_CPU_WRITE |
		GX2R_RESOURCE_USAGE_CPU_READ |
		GX2R_RESOURCE_USAGE_GPU_READ)) {
		SysPrintf("[gx2menu] tex alloc fail %ux%u\n", w, h);
		return -1;
	}
	return 0;
}

static int tex_alloc(GX2Texture *t, int w, int h)
{
	return tex_alloc_fmt(t, w, h, GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8);
}

static int menu_tex_alloc(int w, int h)
{
	if (tex_alloc(&m_tex, w, h)) return -1;
	m_tex_w = w;
	m_tex_h = h;
	return 0;
}

static void menu_quad_draw(GX2ColorBuffer *wcb, GX2Texture *tex, void *vb,
	float x0, float x1, float yt, float yb)
{
	float cw = (float)wcb->surface.width;
	float ch = (float)wcb->surface.height;
	SpikeVertex q[6] = {
		{ x0, yt, 0.f, 0.f },
		{ x1, yt, 1.f, 0.f },
		{ x1, yb, 1.f, 1.f },
		{ x0, yt, 0.f, 0.f },
		{ x1, yb, 1.f, 1.f },
		{ x0, yb, 0.f, 1.f },
	};
	memcpy(vb, q, sizeof q);
	GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER,
		vb, sizeof q);

	GX2SetColorBuffer(wcb, GX2_RENDER_TARGET_0);
	GX2SetViewport(0.0f, 0.0f, cw, ch, 0.0f, 1.0f);
	GX2SetScissor(0, 0, wcb->surface.width, wcb->surface.height);
	GX2SetColorControl(GX2_LOGIC_OP_COPY, 0xff, GX2_FALSE, GX2_TRUE);
	GX2SetDepthOnlyControl(GX2_FALSE, GX2_FALSE, GX2_COMPARE_FUNC_ALWAYS);
	GX2SetAlphaTest(GX2_FALSE, GX2_COMPARE_FUNC_ALWAYS, 0.0f);
	GX2SetBlendControl(GX2_RENDER_TARGET_0,
		GX2_BLEND_MODE_SRC_ALPHA, GX2_BLEND_MODE_INV_SRC_ALPHA,
		GX2_BLEND_COMBINE_MODE_ADD, GX2_FALSE,
		GX2_BLEND_MODE_SRC_ALPHA, GX2_BLEND_MODE_INV_SRC_ALPHA,
		GX2_BLEND_COMBINE_MODE_ADD);

	GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_REGISTER);
	GX2SetFetchShader(&m_fetch);
	GX2SetVertexShader(m_vs);
	GX2SetPixelShader(m_ps);
	GX2SetAttribBuffer(0, sizeof q, sizeof(SpikeVertex), vb);
	GX2SetPixelTexture(tex, 0);
	GX2SetPixelSampler(&m_samp, 0);
	SPK_DRAWEX(GX2_PRIMITIVE_MODE_TRIANGLES, 6, 0, 1);
}

static GX2Texture p_tex;
static void *p_vb;
static int p_seq_valid;
static unsigned p_seq_seen;
static GX2ColorBuffer p_cb;
static int p_save_ok;
static int p_pending;

static void pad_free_save(void)
{
	if (p_cb.surface.image) {
		GX2DrawDone();
		GX2RDestroySurfaceEx(&p_cb.surface, 0);
	}
	memset(&p_cb, 0, sizeof p_cb);
	p_save_ok = 0;
}

static int pad_save_alloc(const GX2Surface *like)
{
	if (p_save_ok && p_cb.surface.width == like->width &&
	    p_cb.surface.height == like->height &&
	    p_cb.surface.format == like->format &&
	    p_cb.surface.tileMode == like->tileMode)
		return 0;
	pad_free_save();
	p_cb.surface = *like;
	p_cb.surface.image = NULL;
	p_cb.surface.mipmaps = NULL;
	p_cb.surface.imageSize = p_cb.surface.mipmapSize = 0;
	p_cb.surface.use = GX2_SURFACE_USE_TEXTURE | GX2_SURFACE_USE_COLOR_BUFFER;
	GX2CalcSurfaceSizeAndAlignment(&p_cb.surface);
	if (!GX2RCreateSurface(&p_cb.surface,
		GX2R_RESOURCE_BIND_TEXTURE | GX2R_RESOURCE_BIND_COLOR_BUFFER |
		GX2R_RESOURCE_USAGE_GPU_WRITE | GX2R_RESOURCE_USAGE_GPU_READ)) {
		SysPrintf("[gx2menu] pad save alloc fail %ux%u\n",
			like->width, like->height);
		memset(&p_cb, 0, sizeof p_cb);
		return -1;
	}
	p_cb.viewMip = 0;
	p_cb.viewFirstSlice = 0;
	p_cb.viewNumSlices = 1;
	GX2InitColorBufferRegs(&p_cb);
	p_save_ok = 1;
	return 0;
}

static int pad_prepare(GX2ColorBuffer *wcb)
{
	if (wiiu_scanout_squelch) return 0;
	if (wcb->surface.aa != GX2_AA_MODE1X) return 0;
	if (wcb->surface.format != GX2_SURFACE_FORMAT_UNORM_R8_G8_B8_A8)
		return 0;
	int pw, ph;
	wiiu_menu_pad_design_size(&pw, &ph);
	if (pw <= 0 || ph <= 0) return 0;
	if (!p_tex.surface.image || (int)p_tex.surface.width != pw ||
	    (int)p_tex.surface.height != ph) {
		if (tex_alloc(&p_tex, pw, ph)) return 0;
		p_seq_valid = 0;
	}
	if (!p_vb) {
		p_vb = MEMAllocFromDefaultHeapEx(6 * sizeof(SpikeVertex),
			GX2_VERTEX_BUFFER_ALIGNMENT);
		if (!p_vb) return 0;
	}
	if (pad_save_alloc(&wcb->surface)) return 0;

	unsigned seq = wiiu_menu_seq();
	extern int wiiu_menu_screen(void);
	if (wiiu_menu_screen() == 1) { p_seq_valid = 0; return 1; }
	if (!p_seq_valid || seq != p_seq_seen) {
		uint32_t *tmp = malloc((size_t)pw * ph * 4);
		if (!tmp) return 0;
		wiiu_menu_pad_render_rgba(tmp, pw);
		uint8_t *dst = (uint8_t *)p_tex.surface.image;
		for (int y = 0; y < ph; y++)
			memcpy(dst + (size_t)y * p_tex.surface.pitch * 4,
				(const uint8_t *)tmp + (size_t)y * pw * 4,
				(size_t)pw * 4);
		free(tmp);
		GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE,
			p_tex.surface.image, p_tex.surface.imageSize);
		p_seq_seen = seq;
		p_seq_valid = 1;
	}
	return 1;
}

int wiiu_gx2menu_flip(SDL_Renderer *rend, int dw, int dh)
{
	if (!wiiu_menu_active())
		return 0;
	GX2ColorBuffer *wcb =
		(GX2ColorBuffer *)SDL_WiiUGetWindowColorBuffer(rend);
	if (!wcb) return 0;
	if (m_ready < 0 && menu_quad_init()) m_ready = 0;
	if (!m_ready) return 0;

	int tw, th;
	wiiu_menu_design_size(&tw, &th);
	if (tw <= 0 || th <= 0) return 0;
	if (tw != m_tex_w || th != m_tex_h)
		if (menu_tex_alloc(tw, th)) return 0;

	extern int wiiu_menu_screen(void);
	unsigned seq = wiiu_menu_seq();
	static int m_seq_valid, m_last_pad;
	int pad_ok_hint = wiiu_menu_screen() == 2 && m_last_pad;
	if (pad_ok_hint) m_seq_valid = 0;
	else if (!m_seq_valid || seq != m_seq_seen) {
		m_seq_valid = 1;
		uint32_t *tmp = malloc((size_t)tw * th * 4);
		if (tmp) {
			wiiu_menu_render_rgba(tmp, tw);
			uint8_t *dst = (uint8_t *)m_tex.surface.image;
			const uint8_t *src = (const uint8_t *)tmp;
			for (int y = 0; y < th; y++)
				memcpy(dst + (size_t)y * m_tex.surface.pitch * 4,
					src + (size_t)y * tw * 4, (size_t)tw * 4);
			free(tmp);
			GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE,
				m_tex.surface.image, m_tex.surface.imageSize);
		}
		m_seq_seen = seq;
	}

	int pad = pad_prepare(wcb);
	if (!pad && pad_ok_hint) { m_last_pad = 0; return 0; }
	m_last_pad = pad;
	if (pad) {
		static int pad_logged;
		if (!pad_logged) {
			pad_logged = 1;
		}
	}
	extern void *SDL_WiiUGetContextState(SDL_Renderer *);
	extern int wiiu_menu_screen(void);
	int scr = wiiu_menu_screen();
	if (pad) {
		GX2Invalidate(GX2_INVALIDATE_MODE_COLOR_BUFFER,
			wcb->surface.image, wcb->surface.imageSize);
		GX2CopySurface(&wcb->surface, 0, 0, &p_cb.surface, 0, 0);
		void *sc = SDL_WiiUGetContextState(rend);
		if (sc) GX2SetContextState((GX2ContextState *)sc);
		if (scr != 1) menu_quad_draw(&p_cb, &p_tex, p_vb, -1.f, 1.f, 1.f, -1.f);
	}
	if (scr == 2 && pad) { p_pending = pad; return 1; }

	int rx, ry, rw, rh;
	wiiu_menu_layout(dw, dh, (int)wcb->surface.width,
		(int)wcb->surface.height, &rx, &ry, &rw, &rh);
	float cw = (float)wcb->surface.width;
	float ch = (float)wcb->surface.height;
	menu_quad_draw(wcb, &m_tex, m_vb,
		rx / cw * 2.f - 1.f, (rx + rw) / cw * 2.f - 1.f,
		1.f - ry / ch * 2.f, 1.f - (ry + rh) / ch * 2.f);
	p_pending = pad;
	return 1;
}

void wiiu_gx2menu_commit(SDL_Renderer *rend)
{
	if (!p_pending) return;
	p_pending = 0;
	GX2ColorBuffer *wcb =
		(GX2ColorBuffer *)SDL_WiiUGetWindowColorBuffer(rend);
	if (!wcb || !p_save_ok || wiiu_scanout_squelch) return;
	GX2CopyColorBufferToScanBuffer(&p_cb, GX2_SCAN_TARGET_DRC);
	GX2CopyColorBufferToScanBuffer(wcb, GX2_SCAN_TARGET_TV);
	extern void *SDL_WiiUGetContextState(SDL_Renderer *);
	void *sc = SDL_WiiUGetContextState(rend);
	if (sc) GX2SetContextState((GX2ContextState *)sc);
	wiiu_scanout_squelch = 2;
}

#define FPS_TEX_W 160
#define FPS_TEX_H 28
#define FPS_SCALE 3
static GX2Texture f_tex;
static void *f_vb;
static int f_last_val = -1;

#define OSDF_TEX_W 8
#define OSDF_TEX_H 11
static GX2Texture o_tex;
static void *o_vb;
static GX2Sampler o_samp;
static uint8_t o_last[OSDF_TEX_H];
static int o_have;

void wiiu_osdf_draw(SDL_Renderer *rend, const uint8_t *rows, int x, int y, int cell)
{
	GX2ColorBuffer *wcb =
		(GX2ColorBuffer *)SDL_WiiUGetWindowColorBuffer(rend);
	if (!wcb) return;
	if (m_ready < 0 && menu_quad_init()) m_ready = 0;
	if (!m_ready) return;
	if (!o_tex.surface.image) {
		if (tex_alloc(&o_tex, OSDF_TEX_W, OSDF_TEX_H)) return;
		GX2InitSampler(&o_samp, GX2_TEX_CLAMP_MODE_CLAMP,
			GX2_TEX_XY_FILTER_MODE_POINT);
		o_have = 0;
	}
	if (!o_vb) {
		o_vb = MEMAllocFromDefaultHeapEx(6 * sizeof(SpikeVertex),
			GX2_VERTEX_BUFFER_ALIGNMENT);
		if (!o_vb) return;
	}
	if (!o_have || memcmp(o_last, rows, OSDF_TEX_H)) {
		uint8_t *dst = (uint8_t *)o_tex.surface.image;
		for (int r = 0; r < OSDF_TEX_H; r++) {
			uint32_t *p = (uint32_t *)(dst + (size_t)r * o_tex.surface.pitch * 4);
			for (int c = 0; c < OSDF_TEX_W; c++)
				p[c] = ((rows[r] >> (7 - c)) & 1) ? 0xffffffffu : 0x000000ffu;
		}
		GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE,
			o_tex.surface.image, o_tex.surface.imageSize);
		memcpy(o_last, rows, OSDF_TEX_H);
		o_have = 1;
	}
	float cw = (float)wcb->surface.width, ch = (float)wcb->surface.height;
	float x0 = x / cw * 2.f - 1.f, x1 = (x + OSDF_TEX_W * cell) / cw * 2.f - 1.f;
	float yt = 1.f - y / ch * 2.f, yb = 1.f - (y + OSDF_TEX_H * cell) / ch * 2.f;
	SpikeVertex q[6] = {
		{ x0, yt, 0.f, 0.f }, { x1, yt, 1.f, 0.f }, { x1, yb, 1.f, 1.f },
		{ x0, yt, 0.f, 0.f }, { x1, yb, 1.f, 1.f }, { x0, yb, 0.f, 1.f },
	};
	memcpy(o_vb, q, sizeof q);
	GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER, o_vb, sizeof q);

	GX2SetColorBuffer(wcb, GX2_RENDER_TARGET_0);
	GX2SetViewport(0.0f, 0.0f, cw, ch, 0.0f, 1.0f);
	GX2SetScissor(0, 0, wcb->surface.width, wcb->surface.height);
	GX2SetColorControl(GX2_LOGIC_OP_COPY, 0xff, GX2_FALSE, GX2_TRUE);
	GX2SetDepthOnlyControl(GX2_FALSE, GX2_FALSE, GX2_COMPARE_FUNC_ALWAYS);
	GX2SetAlphaTest(GX2_FALSE, GX2_COMPARE_FUNC_ALWAYS, 0.0f);
	GX2SetBlendControl(GX2_RENDER_TARGET_0,
		GX2_BLEND_MODE_SRC_ALPHA, GX2_BLEND_MODE_INV_SRC_ALPHA,
		GX2_BLEND_COMBINE_MODE_ADD, GX2_FALSE,
		GX2_BLEND_MODE_SRC_ALPHA, GX2_BLEND_MODE_INV_SRC_ALPHA,
		GX2_BLEND_COMBINE_MODE_ADD);
	GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_REGISTER);
	GX2SetFetchShader(&m_fetch);
	GX2SetVertexShader(m_vs);
	GX2SetPixelShader(m_ps);
	GX2SetAttribBuffer(0, sizeof q, sizeof(SpikeVertex), o_vb);
	GX2SetPixelTexture(&o_tex, 0);
	GX2SetPixelSampler(&o_samp, 0);
	SPK_DRAWEX(GX2_PRIMITIVE_MODE_TRIANGLES, 6, 0, 1);
}
void wiiu_gx2spike_reacquire(void)
{
	memset(&m_tex, 0, sizeof m_tex);
	memset(&f_tex, 0, sizeof f_tex);
	memset(&g_tex, 0, sizeof g_tex);
	memset(&g_tex16, 0, sizeof g_tex16);
	g_tex16_w = g_tex16_h = 0;
	memset(&s_vram_tex, 0, sizeof s_vram_tex);
	m_tex_w = m_tex_h = 0;
	g_tex_w = g_tex_h = 0;
	f_last_val = -1;
	m_ready = -1;
	m_seq_seen = ~0u;
	GX2DrawDone();
	if (p_tex.surface.image) GX2RDestroySurfaceEx(&p_tex.surface, 0);
	if (p_cb.surface.image)  GX2RDestroySurfaceEx(&p_cb.surface, 0);
	memset(&p_tex, 0, sizeof p_tex);
	memset(&p_cb, 0, sizeof p_cb);
	p_pending = 0;
	p_save_ok = 0;
	p_seq_valid = 0;
}

static int game_prep(SDL_Renderer *rend, int w, int h, GX2ColorBuffer **wcbp)
{
	if (w <= 0 || h <= 0) return 0;
	GX2ColorBuffer *wcb =
		(GX2ColorBuffer *)SDL_WiiUGetWindowColorBuffer(rend);
	if (!wcb) return 0;
	if (m_ready < 0 && menu_quad_init()) m_ready = 0;
	if (!m_ready) return 0;
	if (w != g_tex_w || h != g_tex_h) {
		if (tex_alloc(&g_tex, w, h)) return 0;
		g_tex_w = w; g_tex_h = h;
	}
	if (!g_vb) {
		g_vb = MEMAllocFromDefaultHeapEx(6 * sizeof(SpikeVertex),
			GX2_VERTEX_BUFFER_ALIGNMENT);
		if (!g_vb) return 0;
	}
	*wcbp = wcb;
	return 1;
}

void *wiiu_gx2game_tex(SDL_Renderer *rend, int *pitch_bytes, int *h_out)
{
	GX2ColorBuffer *wcb;
	if (!game_prep(rend, g_tex_w, g_tex_h, &wcb)) return NULL;
	if (pitch_bytes) *pitch_bytes = (int)g_tex.surface.pitch * 4;
	if (h_out) *h_out = g_tex_h;
	return g_tex.surface.image;
}

void wiiu_gx2game_texinv(SDL_Renderer *rend)
{
	(void)rend;
	GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE,
		g_tex.surface.image, g_tex.surface.imageSize);
}

uint8_t *wiiu_gx2game_begin(SDL_Renderer *rend, int w, int h, int *pitch_bytes)
{
	GX2ColorBuffer *wcb;
	if (!game_prep(rend, w, h, &wcb)) return NULL;
	*pitch_bytes = (int)g_tex.surface.pitch * 4;
	return (uint8_t *)g_tex.surface.image;
}

static int game_quad_draw_ps(SDL_Renderer *rend, GX2Texture *tex,
			     GX2PixelShader *ps, float umax, int w, int h,
			     int drx, int dry, int drw, int drh);
static int game_quad_draw(SDL_Renderer *rend, GX2Texture *tex, int w, int h,
			  int drx, int dry, int drw, int drh)
{
	return game_quad_draw_ps(rend, tex, NULL, 1.f, w, h, drx, dry, drw, drh);
}
static int game_quad_draw_ps(SDL_Renderer *rend, GX2Texture *tex,
			     GX2PixelShader *ps, float umax, int w, int h,
			     int drx, int dry, int drw, int drh)
{
	GX2ColorBuffer *wcb;
	if (drw <= 0 || drh <= 0 || !game_prep(rend, w, h, &wcb)) return 0;
	if (!ps)
		GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE,
			tex->surface.image, tex->surface.imageSize);

	float cw = (float)wcb->surface.width, ch = (float)wcb->surface.height;
	float x0 = drx / cw * 2.f - 1.f, x1 = (drx + drw) / cw * 2.f - 1.f;
	float yt = 1.f - dry / ch * 2.f, yb = 1.f - (dry + drh) / ch * 2.f;
	SpikeVertex q[6] = {
		{ x0, yt, 0.f, 0.f },
		{ x1, yt, umax, 0.f },
		{ x1, yb, umax, 1.f },
		{ x0, yt, 0.f, 0.f },
		{ x1, yb, umax, 1.f },
		{ x0, yb, 0.f, 1.f },
	};
	memcpy(g_vb, q, sizeof q);
	GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER,
		g_vb, sizeof q);

	GX2SetColorBuffer(wcb, GX2_RENDER_TARGET_0);
	GX2SetViewport(0.0f, 0.0f, cw, ch, 0.0f, 1.0f);
	GX2SetScissor(0, 0, wcb->surface.width, wcb->surface.height);
	GX2SetColorControl(GX2_LOGIC_OP_COPY, 0xff, GX2_FALSE, GX2_TRUE);
	GX2SetDepthOnlyControl(GX2_FALSE, GX2_FALSE, GX2_COMPARE_FUNC_ALWAYS);
	GX2SetAlphaTest(GX2_FALSE, GX2_COMPARE_FUNC_ALWAYS, 0.0f);
	GX2SetBlendControl(GX2_RENDER_TARGET_0,
		GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_ZERO,
		GX2_BLEND_COMBINE_MODE_ADD, GX2_FALSE,
		GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_ZERO,
		GX2_BLEND_COMBINE_MODE_ADD);

	GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_REGISTER);
	GX2SetFetchShader(&m_fetch);
	GX2SetVertexShader(m_vs);
	GX2SetPixelShader(ps ? ps : m_ps);
	GX2SetAttribBuffer(0, sizeof q, sizeof(SpikeVertex), g_vb);
	GX2SetPixelTexture(tex, 0);
	GX2SetPixelSampler(&m_samp, 0);
	SPK_DRAWEX(GX2_PRIMITIVE_MODE_TRIANGLES, 6, 0, 1);
	return 1;
}

int wiiu_gx2game_draw(SDL_Renderer *rend, int w, int h,
		      int drx, int dry, int drw, int drh)
{
	return game_quad_draw(rend, &g_tex, w, h, drx, dry, drw, drh);
}

uint8_t *wiiu_gx2game_begin16(SDL_Renderer *rend, int w, int h,
			      int *pitch_bytes)
{
	GX2ColorBuffer *wcb;
	if (!game_prep(rend, w, h, &wcb)) return NULL;
	int tw = w <= 1024 ? 1024 : w;
	if (tw != g_tex16_w || h != g_tex16_h) {
		if (tex_alloc_fmt(&g_tex16, tw, h, GX2_SURFACE_FORMAT_UINT_R16))
			return NULL;
		g_tex16_w = tw; g_tex16_h = h;
	}
	*pitch_bytes = (int)g_tex16.surface.pitch * 2;
	return (uint8_t *)g_tex16.surface.image;
}

void wiiu_gx2game_tex16inv(SDL_Renderer *rend)
{
	(void)rend;
	GX2Invalidate(OSGetCodegenCore() != 0 ? GX2_INVALIDATE_MODE_TEXTURE
					      : GX2_INVALIDATE_MODE_CPU_TEXTURE,
		g_tex16.surface.image, g_tex16.surface.imageSize);
}

static GX2PixelShader *p16_ps;
static int p16_ready = -1;
int wiiu_gx2game_draw16(SDL_Renderer *rend, int w, int h,
			int drx, int dry, int drw, int drh)
{
	if (p16_ready < 0) {
		p16_ps = load_ps(0, psx_p16_gsh);
		p16_ready = p16_ps ? 1 : 0;
	}
	if (!p16_ready) return 0;
	return game_quad_draw_ps(rend, &g_tex16, p16_ps,
		(float)w / (float)g_tex16_w, w, h, drx, dry, drw, drh);
}

int wiiu_gx2game_flip(SDL_Renderer *rend, const void *rgba, int w, int h,
		      int drx, int dry, int drw, int drh)
{
	int pitch;
	uint8_t *dst = wiiu_gx2game_begin(rend, w, h, &pitch);
	if (!rgba || !dst) return 0;
	const uint8_t *src = (const uint8_t *)rgba;
	for (int y = 0; y < h; y++)
		memcpy(dst + (size_t)y * pitch, src + (size_t)y * w * 4,
		       (size_t)w * 4);
	return wiiu_gx2game_draw(rend, w, h, drx, dry, drw, drh);
}

int wiiu_gx2fb_flip_cb(GX2ColorBuffer *wcb, GX2Texture *tex,
		      float sx, float sy, float sw, float sh,
		      float drx, float dry, float drw, float drh)
{
	if (!wcb || !tex || !tex->surface.image || drw <= 0 || drh <= 0)
		return 0;
	if (m_ready < 0 && menu_quad_init()) m_ready = 0;
	if (!m_ready) return 0;
	static void *p_vb;
	if (!p_vb) {
		p_vb = MEMAllocFromDefaultHeapEx(6 * sizeof(SpikeVertex),
			GX2_VERTEX_BUFFER_ALIGNMENT);
		if (!p_vb) return 0;
	}

	float cw = (float)wcb->surface.width, ch = (float)wcb->surface.height;
	float x0 = drx / cw * 2.f - 1.f, x1 = (drx + drw) / cw * 2.f - 1.f;
	float yt = 1.f - dry / ch * 2.f, yb = 1.f - (dry + drh) / ch * 2.f;
	float tw = (float)tex->surface.width, th = (float)tex->surface.height;
	float isx0 = 0.5f, isx1 = 0.5f;
	float isy0 = 0.5f, isy1 = 0.5f;
	float u0 = (sx + isx0) / tw, u1 = (sx + sw - isx1) / tw;
	float v0 = (sy + isy0) / th, v1 = (sy + sh - isy1) / th;
	SpikeVertex q[6] = {
		{ x0, yt, u0, v0 }, { x1, yt, u1, v0 }, { x1, yb, u1, v1 },
		{ x0, yt, u0, v0 }, { x1, yb, u1, v1 }, { x0, yb, u0, v1 },
	};
	memcpy(p_vb, q, sizeof q);
	GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER,
		p_vb, sizeof q);

	GX2SetColorBuffer(wcb, GX2_RENDER_TARGET_0);
	GX2SetViewport(0.0f, 0.0f, cw, ch, 0.0f, 1.0f);
	GX2SetScissor(0, 0, wcb->surface.width, wcb->surface.height);
	GX2SetColorControl(GX2_LOGIC_OP_COPY, 0xff, GX2_FALSE, GX2_TRUE);
	GX2SetDepthOnlyControl(GX2_FALSE, GX2_FALSE, GX2_COMPARE_FUNC_ALWAYS);
	GX2SetAlphaTest(GX2_FALSE, GX2_COMPARE_FUNC_ALWAYS, 0.0f);
	GX2SetBlendControl(GX2_RENDER_TARGET_0,
		GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_ZERO,
		GX2_BLEND_COMBINE_MODE_ADD, GX2_FALSE,
		GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_ZERO,
		GX2_BLEND_COMBINE_MODE_ADD);

	GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_REGISTER);
	GX2SetFetchShader(&m_fetch);
	GX2SetVertexShader(m_vs);
	GX2SetPixelShader(m_ps);
	GX2SetAttribBuffer(0, sizeof q, sizeof(SpikeVertex), p_vb);
	GX2SetPixelTexture(tex, 0);
	GX2SetPixelSampler(&m_samp, 0);
	{ extern void wiiu_gx2_ctx_drain(void);
	  wiiu_gx2_ctx_drain(); }
	SPK_DRAWEX(GX2_PRIMITIVE_MODE_TRIANGLES, 6, 0, 1);
	return 1;
}


int wiiu_fps_flip(SDL_Renderer *rend, int dw, int dh)
{
	if (!wiiu_fps_enabled())
		return 0;
	GX2ColorBuffer *wcb =
		(GX2ColorBuffer *)SDL_WiiUGetWindowColorBuffer(rend);
	if (!wcb) return 0;
	if (m_ready < 0 && menu_quad_init()) m_ready = 0;
	if (!m_ready) return 0;

	if (!f_tex.surface.image)
		if (tex_alloc(&f_tex, FPS_TEX_W, FPS_TEX_H)) return 0;
	if (!f_vb) {
		f_vb = MEMAllocFromDefaultHeapEx(6 * sizeof(SpikeVertex),
			GX2_VERTEX_BUFFER_ALIGNMENT);
		if (!f_vb) return 0;
	}
	int fps = wiiu_fps_value();
	int rt = wiiu_rt_value();
	int gfps = wiiu_gfps_value();
	static int f_last_rt = -1, f_last_gfps = -1;
	if (fps != f_last_val || rt != f_last_rt || gfps != f_last_gfps) {
		static uint32_t tmp[FPS_TEX_W * FPS_TEX_H];
		memset(tmp, 0, sizeof tmp);
		wiiu_fps_render(tmp, FPS_TEX_W, FPS_TEX_H, fps, rt, gfps);
		uint8_t *dst = (uint8_t *)f_tex.surface.image;
		const uint8_t *src = (const uint8_t *)tmp;
		for (int y = 0; y < FPS_TEX_H; y++)
			memcpy(dst + (size_t)y * f_tex.surface.pitch * 4,
				src + (size_t)y * FPS_TEX_W * 4,
				FPS_TEX_W * 4);
		GX2Invalidate(GX2_INVALIDATE_MODE_CPU_TEXTURE,
			f_tex.surface.image, f_tex.surface.imageSize);
		f_last_val = fps;
		f_last_rt = rt;
		f_last_gfps = gfps;
	}

	float cw = (float)wcb->surface.width, ch = (float)wcb->surface.height;
	float scf = cw / dw;
	if (ch / dh < scf) scf = ch / dh;
	int vx = (int)((cw - dw * scf) / 2) + 8;
	int vy = (int)((ch - dh * scf) / 2) + 8;
	const int fw = FPS_TEX_W * FPS_SCALE, fh = FPS_TEX_H * FPS_SCALE;
	float x0 = vx / cw * 2.f - 1.f, x1 = (vx + fw) / cw * 2.f - 1.f;
	float yt = 1.f - vy / ch * 2.f, yb = 1.f - (vy + fh) / ch * 2.f;
	SpikeVertex q[6] = {
		{ x0, yt, 0.f, 0.f }, { x1, yt, 1.f, 0.f }, { x1, yb, 1.f, 1.f },
		{ x0, yt, 0.f, 0.f }, { x1, yb, 1.f, 1.f }, { x0, yb, 0.f, 1.f },
	};
	memcpy(f_vb, q, sizeof q);
	GX2Invalidate(GX2_INVALIDATE_MODE_CPU_ATTRIBUTE_BUFFER,
		f_vb, sizeof q);

	GX2SetColorBuffer(wcb, GX2_RENDER_TARGET_0);
	GX2SetViewport(0.0f, 0.0f, cw, ch, 0.0f, 1.0f);
	GX2SetScissor(0, 0, wcb->surface.width, wcb->surface.height);
	GX2SetColorControl(GX2_LOGIC_OP_COPY, 0xff, GX2_FALSE, GX2_TRUE);
	GX2SetDepthOnlyControl(GX2_FALSE, GX2_FALSE, GX2_COMPARE_FUNC_ALWAYS);
	GX2SetAlphaTest(GX2_FALSE, GX2_COMPARE_FUNC_ALWAYS, 0.0f);
	GX2SetBlendControl(GX2_RENDER_TARGET_0,
		GX2_BLEND_MODE_SRC_ALPHA, GX2_BLEND_MODE_INV_SRC_ALPHA,
		GX2_BLEND_COMBINE_MODE_ADD, GX2_FALSE,
		GX2_BLEND_MODE_SRC_ALPHA, GX2_BLEND_MODE_INV_SRC_ALPHA,
		GX2_BLEND_COMBINE_MODE_ADD);
	GX2SetShaderMode(GX2_SHADER_MODE_UNIFORM_REGISTER);
	GX2SetFetchShader(&m_fetch);
	GX2SetVertexShader(m_vs);
	GX2SetPixelShader(m_ps);
	GX2SetAttribBuffer(0, sizeof q, sizeof(SpikeVertex), f_vb);
	GX2SetPixelTexture(&f_tex, 0);
	GX2SetPixelSampler(&m_samp, 0);
	SPK_DRAWEX(GX2_PRIMITIVE_MODE_TRIANGLES, 6, 0, 1);
	return 1;
}
