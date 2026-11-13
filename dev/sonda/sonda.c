/*
 * LensDOF - sonda de la fase 0 (no cambia la imagen: solo registra).
 * Modulo nativo de Lua para DCS World: lo carga Scripts\Hooks\LensDOF-sonda-hook.lua con require('lensdof_sonda').
 *
 * Que hace:
 *  - Engancha Direct3D 11 (MinHook) con las direcciones sacadas de un dispositivo de prueba propio.
 *  - Identifica los pixel/compute shaders que DCS crea a partir de ahora por los nombres de sus recursos (bloque RDEF):
 *    el paso del desenfoque de movimiento usa ComposedTex + VelocityAvg.
 *  - Cada 10 s escribe un resumen en Logs\LensDOF_sonda.log (dibujos por fotograma en el contexto principal y en los
 *    diferidos, cuantas veces se dibuja el paso del desenfoque de movimiento y en que contexto, listas de ordenes...).
 *  - Captura completa de un fotograma (cada dibujo con su shader, destinos y texturas) en Logs\LensDOF_sonda_captura_N.log:
 *    automatica unos segundos despues de ver por primera vez el desenfoque de movimiento, y con Ctrl+Mayus+F9.
 *  - Interruptor: si existe el archivo LensDOF_sonda.off junto a la DLL, no hace nada.
 *
 * Autor: Deliverator. MinHook (c) Tsuda Kageyu, licencia BSD de 2 clausulas.
 */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#define CINTERFACE
#include <windows.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>
#include "MinHook.h"

#define SONDA_VERSION "0.2.0"

/* ------------------------------------------------------------------------- */
/* Estado global                                                               */
/* ------------------------------------------------------------------------- */
static HMODULE g_self;
static wchar_t g_dir[MAX_PATH];		/* carpeta de la DLL */
static wchar_t g_logs[MAX_PATH];	/* carpeta Logs de Saved Games */
static CRITICAL_SECTION g_logCs;
static FILE *g_log;
static volatile LONG g_started;

static ID3D11DeviceContext *volatile g_imm;	/* contexto principal de DCS (se conoce en el primer Present) */

/* ------------------------------------------------------------------------- */
/* Registro                                                                    */
/* ------------------------------------------------------------------------- */
static void slog(const char *fmt, ...) {
	if (!g_log) return;
	SYSTEMTIME st; GetLocalTime(&st);
	va_list ap; va_start(ap, fmt);
	EnterCriticalSection(&g_logCs);
	fprintf(g_log, "%02d:%02d:%02d.%03d ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
	vfprintf(g_log, fmt, ap);
	fputc('\n', g_log);
	fflush(g_log);
	LeaveCriticalSection(&g_logCs);
	va_end(ap);
}

/* ------------------------------------------------------------------------- */
/* Tabla de shaders: puntero -> etiqueta y nombres de recursos                  */
/* ------------------------------------------------------------------------- */
#define TAG_MB		1	/* ComposedTex + VelocityAvg: paso principal del desenfoque de movimiento */
#define TAG_MBAUX	2	/* VelocityAvg o MotionVectors sin ComposedTex: pasos auxiliares */
#define TAG_TONE	4	/* bloomTexture: tone mapping */
#define TAG_DOF		8	/* Source + DepthMap sin ComposedTex: DOF.fx de DCS */
#define TAG_DEPTH	16	/* usa DepthMap */
#define TAG_COMP	32	/* usa ComposedTex */

typedef struct {
	void *key;
	char kind;		/* 'P' pixel, 'C' compute */
	int tag;
	uint32_t hash;
	char names[200];
	char chunks[64];	/* bloques del DXBC: RDEF ISGN OSGN SHEX STAT... */
} ShaderInfo;

#define SH_CAP 32768
static ShaderInfo g_sh[SH_CAP];
static SRWLOCK g_shLock = SRWLOCK_INIT;
static volatile LONG g_shCount, g_shTagged[6];

static uint32_t hashPtr(void *p) {
	uintptr_t v = (uintptr_t)p;
	v ^= v >> 17; v *= 0xed5ad4bbu; v ^= v >> 11;
	return (uint32_t)v;
}

static ShaderInfo *shFind(void *key) {
	if (!key) return NULL;
	uint32_t h = hashPtr(key) & (SH_CAP - 1);
	for (int i = 0; i < 64; i++) {
		ShaderInfo *s = &g_sh[(h + i) & (SH_CAP - 1)];
		if (s->key == key) return s;
		if (!s->key) return NULL;
	}
	return NULL;
}

static int shTag(void *key) {
	int t = 0;
	AcquireSRWLockShared(&g_shLock);
	ShaderInfo *s = shFind(key);
	if (s) t = s->tag;
	ReleaseSRWLockShared(&g_shLock);
	return t;
}

static void shDesc(void *key, char *out, size_t n) {
	AcquireSRWLockShared(&g_shLock);
	ShaderInfo *s = shFind(key);
	if (s) snprintf(out, n, "%c%08x[t%d %s]", s->kind, s->hash, s->tag, s->names[0] ? s->names : "sin-nombres");
	else if (key) snprintf(out, n, "?%p", key);
	else snprintf(out, n, "-");
	ReleaseSRWLockShared(&g_shLock);
}

static int hasStr(const uint8_t *b, size_t n, const char *s) {
	size_t m = strlen(s);
	if (m == 0 || n < m) return 0;
	for (size_t i = 0; i + m <= n; i++)
		if (b[i] == (uint8_t)s[0] && memcmp(b + i, s, m) == 0) return 1;
	return 0;
}

static uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }

/* Nombres de los recursos enlazados (bloque RDEF del bytecode DXBC): "t3:DepthMap s0:... b1:..." */
static void rdefNames(const uint8_t *bc, size_t n, char *out, size_t on) {
	out[0] = 0;
	if (!bc || n < 36 || memcmp(bc, "DXBC", 4) != 0) return;
	uint32_t cnt = rd32(bc + 28);
	if (cnt > 64 || 32 + 4 * (size_t)cnt > n) return;
	for (uint32_t i = 0; i < cnt; i++) {
		uint32_t off = rd32(bc + 32 + 4 * i);
		if ((size_t)off + 8 > n || memcmp(bc + off, "RDEF", 4) != 0) continue;
		uint32_t sz = rd32(bc + off + 4);
		const uint8_t *d = bc + off + 8;
		if ((size_t)off + 8 + sz > n || sz < 16) return;
		uint32_t nb = rd32(d + 8), bo = rd32(d + 12);
		size_t len = 0;
		for (uint32_t j = 0; j < nb && j < 64; j++) {
			size_t e = (size_t)bo + 32 * (size_t)j;
			if (e + 32 > sz) break;
			uint32_t no = rd32(d + e), ty = rd32(d + e + 4), bp = rd32(d + e + 20);
			if (no >= sz) continue;
			const char *nm = (const char *)(d + no);
			size_t ml = strnlen(nm, sz - no);
			char c = ty == 0 ? 'b' : ty == 3 ? 's' : (ty >= 4 && ty != 7) ? 'u' : 't';
			int w = snprintf(out + len, on - len, "%s%c%u:%.*s", len ? " " : "", c, bp, (int)(ml > 40 ? 40 : ml), nm);
			if (w < 0 || len + (size_t)w >= on) break;
			len += (size_t)w;
		}
		return;
	}
}

static void dxbcChunks(const uint8_t *bc, size_t n, char *out, size_t on) {
	out[0] = 0;
	if (!bc || n < 32 || memcmp(bc, "DXBC", 4) != 0) { snprintf(out, on, "noDXBC"); return; }
	uint32_t cnt = rd32(bc + 28);
	size_t len = 0;
	for (uint32_t i = 0; i < cnt && i < 16; i++) {
		if (32 + 4 * (size_t)i + 4 > n) break;
		uint32_t off = rd32(bc + 32 + 4 * i);
		if ((size_t)off + 8 > n) break;
		int w = snprintf(out + len, on - len, "%s%.4s", len ? " " : "", (const char *)(bc + off));
		if (w < 0 || len + (size_t)w >= on) break;
		len += (size_t)w;
	}
}

static volatile LONG g_shWithRdef, g_shLogged;

static void shAdd(void *key, char kind, const void *bc, SIZE_T n) {
	if (!key || !bc) return;
	const uint8_t *b = (const uint8_t *)bc;
	int tag = 0;
	int comp = hasStr(b, n, "ComposedTex"), velo = hasStr(b, n, "VelocityAvg"), mv = hasStr(b, n, "MotionVectors");
	int depth = hasStr(b, n, "DepthMap");
	if (comp && velo) tag |= TAG_MB;
	else if (velo || mv) tag |= TAG_MBAUX;
	if (hasStr(b, n, "bloomTexture")) tag |= TAG_TONE;
	if (hasStr(b, n, "bokehAmount")) tag |= TAG_DOF;
	if (depth) tag |= TAG_DEPTH;
	if (comp) tag |= TAG_COMP;
	uint32_t h = 2166136261u;
	for (SIZE_T i = 0; i < n; i++) { h ^= b[i]; h *= 16777619u; }

	AcquireSRWLockExclusive(&g_shLock);
	uint32_t s0 = hashPtr(key) & (SH_CAP - 1);
	ShaderInfo *slot = NULL;
	for (int i = 0; i < 64; i++) {
		ShaderInfo *s = &g_sh[(s0 + i) & (SH_CAP - 1)];
		if (s->key == key || !s->key) { slot = s; break; }
	}
	if (slot) {
		slot->key = key; slot->kind = kind; slot->tag = tag; slot->hash = h;
		rdefNames(b, n, slot->names, sizeof(slot->names));
		dxbcChunks(b, n, slot->chunks, sizeof(slot->chunks));
		if (slot->names[0]) InterlockedIncrement(&g_shWithRdef);
	}
	ReleaseSRWLockExclusive(&g_shLock);
	LONG nsh = InterlockedIncrement(&g_shCount);
	if (slot && (nsh <= 20 || nsh % 250 == 0) && InterlockedIncrement(&g_shLogged) <= 60)
		slog("shader %c n%ld hash %08x tam %lu bloques [%s] recursos [%s]", kind, (long)nsh, h, (unsigned long)n, slot->chunks, slot->names);
	for (int i = 0; i < 6; i++) if (tag & (1 << i)) InterlockedIncrement(&g_shTagged[i]);
	if (tag & (TAG_MB | TAG_MBAUX | TAG_TONE | TAG_DOF)) {
		char d[300]; shDesc(key, d, sizeof(d));
		slog("shader %c creado: %s", kind, d);
	}
}

/* ------------------------------------------------------------------------- */
/* Contextos: principal y diferidos                                            */
/* ------------------------------------------------------------------------- */
#define MAX_CTX 64
static void *volatile g_ctxKey[MAX_CTX];
static volatile LONG g_ctxPs[MAX_CTX];	/* etiqueta del pixel shader puesto en cada contexto */
static volatile LONG g_ctxN;

static int ctxIdx(ID3D11DeviceContext *c) {
	LONG n = g_ctxN;
	for (LONG i = 0; i < n; i++) if (g_ctxKey[i] == c) return (int)i;
	EnterCriticalSection(&g_logCs);
	n = g_ctxN;
	for (LONG i = 0; i < n; i++) if (g_ctxKey[i] == c) { LeaveCriticalSection(&g_logCs); return (int)i; }
	int r = -1;
	if (n < MAX_CTX) { g_ctxKey[n] = c; MemoryBarrier(); InterlockedIncrement(&g_ctxN); r = (int)n; }
	LeaveCriticalSection(&g_logCs);
	return r;
}

static char ctxKind(ID3D11DeviceContext *c) { return (g_imm && c == g_imm) ? 'I' : 'D'; }

/* ------------------------------------------------------------------------- */
/* Estadisticas (siempre activas, baratas)                                     */
/* ------------------------------------------------------------------------- */
static volatile LONG st_drawsI, st_drawsD, st_mbI, st_mbD, st_mbauxI, st_mbauxD, st_toneI, st_toneD, st_dofI, st_dofD;
static volatile LONG st_exec, st_finish, st_dispatch, st_presents, st_deferredCreated;
static volatile LONG g_mbSeen;
static volatile LONG g_frameDraws;	/* dibujos en el contexto principal en el fotograma actual */

/* ------------------------------------------------------------------------- */
/* Captura de un fotograma                                                     */
/* ------------------------------------------------------------------------- */
static volatile LONG g_cap;		/* 1 = capturando */
static FILE *g_capF;
static LONG g_capN;
static volatile LONG g_capSeq;

static const char *fmtName(DXGI_FORMAT f) {
	switch (f) {
	case DXGI_FORMAT_R16G16B16A16_FLOAT: return "RGBA16F";
	case DXGI_FORMAT_R11G11B10_FLOAT: return "R11G11B10F";
	case DXGI_FORMAT_R8G8B8A8_UNORM: return "RGBA8";
	case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return "RGBA8_SRGB";
	case DXGI_FORMAT_B8G8R8A8_UNORM: return "BGRA8";
	case DXGI_FORMAT_R10G10B10A2_UNORM: return "RGB10A2";
	case DXGI_FORMAT_R32_FLOAT: return "R32F";
	case DXGI_FORMAT_R16G16_FLOAT: return "RG16F";
	case DXGI_FORMAT_R16_FLOAT: return "R16F";
	case DXGI_FORMAT_D32_FLOAT: return "D32F";
	case DXGI_FORMAT_D24_UNORM_S8_UINT: return "D24S8";
	case DXGI_FORMAT_D32_FLOAT_S8X24_UINT: return "D32FS8";
	case DXGI_FORMAT_R32_TYPELESS: return "R32_TL";
	case DXGI_FORMAT_R24G8_TYPELESS: return "R24G8_TL";
	case DXGI_FORMAT_R32G8X24_TYPELESS: return "R32G8X24_TL";
	case DXGI_FORMAT_R24_UNORM_X8_TYPELESS: return "R24_X8";
	case DXGI_FORMAT_X24_TYPELESS_G8_UINT: return "X24_G8";
	case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS: return "R32F_X8X24";
	case DXGI_FORMAT_X32_TYPELESS_G8X24_UINT: return "X32_G8X24";
	case DXGI_FORMAT_R16G16B16A16_TYPELESS: return "RGBA16_TL";
	case DXGI_FORMAT_R8G8B8A8_TYPELESS: return "RGBA8_TL";
	default: return NULL;
	}
}

static void resDesc(ID3D11Resource *r, DXGI_FORMAT viewFmt, char *out, size_t n) {
	out[0] = 0;
	if (!r) { snprintf(out, n, "null"); return; }
	D3D11_RESOURCE_DIMENSION dim;
	ID3D11Resource_GetType(r, &dim);
	char vf[24]; const char *vn = fmtName(viewFmt);
	if (vn) snprintf(vf, sizeof(vf), "%s", vn); else snprintf(vf, sizeof(vf), "f%d", (int)viewFmt);
	if (dim == D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
		ID3D11Texture2D *t = NULL;
		if (SUCCEEDED(ID3D11Resource_QueryInterface(r, &IID_ID3D11Texture2D, (void **)&t)) && t) {
			D3D11_TEXTURE2D_DESC d; ID3D11Texture2D_GetDesc(t, &d);
			const char *tn = fmtName(d.Format);
			char tf[24]; if (tn) snprintf(tf, sizeof(tf), "%s", tn); else snprintf(tf, sizeof(tf), "f%d", (int)d.Format);
			snprintf(out, n, "#%05x %ux%u %s/%s ms%u mip%u arr%u", (unsigned)(((uintptr_t)r >> 4) & 0xFFFFF),
			         d.Width, d.Height, tf, vf, d.SampleDesc.Count, d.MipLevels, d.ArraySize);
			ID3D11Texture2D_Release(t);
			return;
		}
	}
	snprintf(out, n, "#%05x dim%d %s", (unsigned)(((uintptr_t)r >> 4) & 0xFFFFF), (int)dim, vf);
}

static void capLine(const char *fmt, ...) {
	if (!g_capF) return;
	va_list ap; va_start(ap, fmt);
	EnterCriticalSection(&g_logCs);
	if (g_capF) {
		fprintf(g_capF, "%06ld t%05lu ", (long)InterlockedIncrement(&g_capSeq), (unsigned long)(GetCurrentThreadId() & 0xFFFFF));
		vfprintf(g_capF, fmt, ap);
		fputc('\n', g_capF);
	}
	LeaveCriticalSection(&g_logCs);
	va_end(ap);
}

static void capDraw(ID3D11DeviceContext *c, const char *op, UINT a, UINT b, UINT d) {
	char ctx[8]; snprintf(ctx, sizeof(ctx), "%c%d", ctxKind(c), ctxIdx(c));
	char buf[3000]; size_t len = 0;
	char tmp[320];
	ID3D11PixelShader *ps = NULL; UINT nci = 0;
	ID3D11DeviceContext_PSGetShader(c, &ps, NULL, &nci);
	shDesc(ps, tmp, sizeof(tmp));
	if (ps) ID3D11PixelShader_Release(ps);
	len += (size_t)snprintf(buf + len, sizeof(buf) - len, "%s %s(%u,%u,%u) ps=%s", ctx, op, a, b, d, tmp);

	ID3D11RenderTargetView *rt[8] = {0}; ID3D11DepthStencilView *ds = NULL;
	ID3D11DeviceContext_OMGetRenderTargets(c, 8, rt, &ds);
	for (int i = 0; i < 8; i++) if (rt[i]) {
		ID3D11Resource *r = NULL; D3D11_RENDER_TARGET_VIEW_DESC vd;
		ID3D11RenderTargetView_GetDesc(rt[i], &vd);
		ID3D11RenderTargetView_GetResource(rt[i], &r);
		resDesc(r, vd.Format, tmp, sizeof(tmp));
		if (r) ID3D11Resource_Release(r);
		ID3D11RenderTargetView_Release(rt[i]);
		if (len < sizeof(buf)) len += (size_t)snprintf(buf + len, sizeof(buf) - len, " rt%d=[%s]", i, tmp);
	}
	if (ds) {
		ID3D11Resource *r = NULL; D3D11_DEPTH_STENCIL_VIEW_DESC vd;
		ID3D11DepthStencilView_GetDesc(ds, &vd);
		ID3D11DepthStencilView_GetResource(ds, &r);
		resDesc(r, vd.Format, tmp, sizeof(tmp));
		if (r) ID3D11Resource_Release(r);
		ID3D11DepthStencilView_Release(ds);
		if (len < sizeof(buf)) len += (size_t)snprintf(buf + len, sizeof(buf) - len, " ds=[%s]", tmp);
	}
	ID3D11ShaderResourceView *sv[16] = {0};
	ID3D11DeviceContext_PSGetShaderResources(c, 0, 16, sv);
	for (int i = 0; i < 16; i++) if (sv[i]) {
		ID3D11Resource *r = NULL; D3D11_SHADER_RESOURCE_VIEW_DESC vd;
		ID3D11ShaderResourceView_GetDesc(sv[i], &vd);
		ID3D11ShaderResourceView_GetResource(sv[i], &r);
		resDesc(r, vd.Format, tmp, sizeof(tmp));
		if (r) ID3D11Resource_Release(r);
		ID3D11ShaderResourceView_Release(sv[i]);
		if (len < sizeof(buf)) len += (size_t)snprintf(buf + len, sizeof(buf) - len, " t%d=[%s]", i, tmp);
	}
	D3D11_VIEWPORT vp[1]; UINT nvp = 1;
	ID3D11DeviceContext_RSGetViewports(c, &nvp, vp);
	if (nvp && len < sizeof(buf))
		len += (size_t)snprintf(buf + len, sizeof(buf) - len, " vp=%.0fx%.0f+%.0f+%.0f", vp[0].Width, vp[0].Height, vp[0].TopLeftX, vp[0].TopLeftY);
	capLine("%s", buf);
}

static void capDispatch(ID3D11DeviceContext *c, UINT x, UINT y, UINT z) {
	char buf[3000]; size_t len = 0;
	char tmp[320];
	ID3D11ComputeShader *cs = NULL; UINT nci = 0;
	ID3D11DeviceContext_CSGetShader(c, &cs, NULL, &nci);
	shDesc(cs, tmp, sizeof(tmp));
	if (cs) ID3D11ComputeShader_Release(cs);
	len += (size_t)snprintf(buf + len, sizeof(buf) - len, "%c%d Dispatch(%u,%u,%u) cs=%s", ctxKind(c), ctxIdx(c), x, y, z, tmp);
	ID3D11ShaderResourceView *sv[16] = {0};
	ID3D11DeviceContext_CSGetShaderResources(c, 0, 16, sv);
	for (int i = 0; i < 16; i++) if (sv[i]) {
		ID3D11Resource *r = NULL; D3D11_SHADER_RESOURCE_VIEW_DESC vd;
		ID3D11ShaderResourceView_GetDesc(sv[i], &vd);
		ID3D11ShaderResourceView_GetResource(sv[i], &r);
		resDesc(r, vd.Format, tmp, sizeof(tmp));
		if (r) ID3D11Resource_Release(r);
		ID3D11ShaderResourceView_Release(sv[i]);
		if (len < sizeof(buf)) len += (size_t)snprintf(buf + len, sizeof(buf) - len, " t%d=[%s]", i, tmp);
	}
	ID3D11UnorderedAccessView *uv[8] = {0};
	ID3D11DeviceContext_CSGetUnorderedAccessViews(c, 0, 8, uv);
	for (int i = 0; i < 8; i++) if (uv[i]) {
		ID3D11Resource *r = NULL; D3D11_UNORDERED_ACCESS_VIEW_DESC vd;
		ID3D11UnorderedAccessView_GetDesc(uv[i], &vd);
		ID3D11UnorderedAccessView_GetResource(uv[i], &r);
		resDesc(r, vd.Format, tmp, sizeof(tmp));
		if (r) ID3D11Resource_Release(r);
		ID3D11UnorderedAccessView_Release(uv[i]);
		if (len < sizeof(buf)) len += (size_t)snprintf(buf + len, sizeof(buf) - len, " u%d=[%s]", i, tmp);
	}
	capLine("%s", buf);
}

/* ------------------------------------------------------------------------- */
/* Ganchos de contexto (dos copias: principal y diferido, si las direcciones difieren) */
/* ------------------------------------------------------------------------- */
static void onDraw(ID3D11DeviceContext *c, const char *op, UINT a, UINT b, UINT d) {
	int i = ctxIdx(c);
	int t = (i >= 0) ? (int)g_ctxPs[i] : 0;
	int imm = (g_imm && c == g_imm);
	if (imm) { InterlockedIncrement(&st_drawsI); InterlockedIncrement(&g_frameDraws); } else InterlockedIncrement(&st_drawsD);
	if (t & TAG_MB) { InterlockedIncrement(imm ? &st_mbI : &st_mbD); if (!g_mbSeen) InterlockedExchange(&g_mbSeen, 1); }
	if (t & TAG_MBAUX) InterlockedIncrement(imm ? &st_mbauxI : &st_mbauxD);
	if (t & TAG_TONE) InterlockedIncrement(imm ? &st_toneI : &st_toneD);
	if (t & TAG_DOF) InterlockedIncrement(imm ? &st_dofI : &st_dofD);
	if (g_cap) capDraw(c, op, a, b, d);
}

static void onPS(ID3D11DeviceContext *c, ID3D11PixelShader *ps) {
	int i = ctxIdx(c);
	if (i >= 0) g_ctxPs[i] = shTag(ps);
}

#define HOOK2(NAME, PARAMS, CALLARGS, PRE) \
	typedef void (STDMETHODCALLTYPE *PFN_##NAME) PARAMS; \
	static PFN_##NAME o_##NAME##0, o_##NAME##1; \
	static void STDMETHODCALLTYPE h_##NAME##0 PARAMS { PRE; o_##NAME##0 CALLARGS; } \
	static void STDMETHODCALLTYPE h_##NAME##1 PARAMS { PRE; o_##NAME##1 CALLARGS; }

HOOK2(Draw, (ID3D11DeviceContext *c, UINT n, UINT s), (c, n, s), onDraw(c, "Draw", n, s, 0))
HOOK2(DrawIndexed, (ID3D11DeviceContext *c, UINT n, UINT s, INT bv), (c, n, s, bv), onDraw(c, "DrawIndexed", n, s, 0))
HOOK2(DrawInstanced, (ID3D11DeviceContext *c, UINT n, UINT k, UINT s, UINT si), (c, n, k, s, si), onDraw(c, "DrawInstanced", n, k, s))
HOOK2(DrawIndexedInstanced, (ID3D11DeviceContext *c, UINT n, UINT k, UINT s, INT bv, UINT si), (c, n, k, s, bv, si), onDraw(c, "DrawIndexedInstanced", n, k, s))
HOOK2(PSSetShader, (ID3D11DeviceContext *c, ID3D11PixelShader *ps, ID3D11ClassInstance *const *ci, UINT nci), (c, ps, ci, nci), onPS(c, ps))
HOOK2(Dispatch, (ID3D11DeviceContext *c, UINT x, UINT y, UINT z), (c, x, y, z),
      (InterlockedIncrement(&st_dispatch), g_cap ? capDispatch(c, x, y, z) : (void)0))
HOOK2(ExecuteCommandList, (ID3D11DeviceContext *c, ID3D11CommandList *cl, BOOL rs), (c, cl, rs),
      (InterlockedIncrement(&st_exec), g_cap ? capLine("%c%d ExecuteCommandList restore=%d", ctxKind(c), ctxIdx(c), (int)rs) : (void)0))

typedef HRESULT (STDMETHODCALLTYPE *PFN_FinishCommandList)(ID3D11DeviceContext *, BOOL, ID3D11CommandList **);
static PFN_FinishCommandList o_FinishCommandList;
static HRESULT STDMETHODCALLTYPE h_FinishCommandList(ID3D11DeviceContext *c, BOOL rs, ID3D11CommandList **cl) {
	InterlockedIncrement(&st_finish);
	if (g_cap) capLine("%c%d FinishCommandList", ctxKind(c), ctxIdx(c));
	return o_FinishCommandList(c, rs, cl);
}

/* ------------------------------------------------------------------------- */
/* Ganchos de dispositivo                                                      */
/* ------------------------------------------------------------------------- */
typedef HRESULT (STDMETHODCALLTYPE *PFN_CreatePS)(ID3D11Device *, const void *, SIZE_T, ID3D11ClassLinkage *, ID3D11PixelShader **);
typedef HRESULT (STDMETHODCALLTYPE *PFN_CreateCS)(ID3D11Device *, const void *, SIZE_T, ID3D11ClassLinkage *, ID3D11ComputeShader **);
typedef HRESULT (STDMETHODCALLTYPE *PFN_CreateDef)(ID3D11Device *, UINT, ID3D11DeviceContext **);
static PFN_CreatePS o_CreatePS; static PFN_CreateCS o_CreateCS; static PFN_CreateDef o_CreateDef;

static HRESULT STDMETHODCALLTYPE h_CreatePS(ID3D11Device *d, const void *bc, SIZE_T n, ID3D11ClassLinkage *cl, ID3D11PixelShader **out) {
	HRESULT hr = o_CreatePS(d, bc, n, cl, out);
	if (SUCCEEDED(hr) && out && *out) shAdd(*out, 'P', bc, n);
	return hr;
}
static HRESULT STDMETHODCALLTYPE h_CreateCS(ID3D11Device *d, const void *bc, SIZE_T n, ID3D11ClassLinkage *cl, ID3D11ComputeShader **out) {
	HRESULT hr = o_CreateCS(d, bc, n, cl, out);
	if (SUCCEEDED(hr) && out && *out) shAdd(*out, 'C', bc, n);
	return hr;
}
static HRESULT STDMETHODCALLTYPE h_CreateDef(ID3D11Device *d, UINT f, ID3D11DeviceContext **out) {
	HRESULT hr = o_CreateDef(d, f, out);
	InterlockedIncrement(&st_deferredCreated);
	slog("CreateDeferredContext hr=0x%08lx", (unsigned long)hr);
	return hr;
}

/* ------------------------------------------------------------------------- */
/* Present: contexto principal, estadisticas, capturas                         */
/* ------------------------------------------------------------------------- */
typedef HRESULT (STDMETHODCALLTYPE *PFN_Present)(IDXGISwapChain *, UINT, UINT);
typedef HRESULT (STDMETHODCALLTYPE *PFN_Present1)(IDXGISwapChain1 *, UINT, UINT, const DXGI_PRESENT_PARAMETERS *);
static PFN_Present o_Present; static PFN_Present1 o_Present1;
static ULONGLONG g_lastStat;
static LONG g_lastPresents;
static int g_keyDown;
static LONG g_autoAt = -1;
static int g_autoDone;

static void firstPresent(IDXGISwapChain *sc) {
	ID3D11Device *dev = NULL;
	if (FAILED(IDXGISwapChain_GetDevice(sc, &IID_ID3D11Device, (void **)&dev)) || !dev) {
		slog("Present: la cadena de presentacion no es de un dispositivo D3D11");
		return;
	}
	ID3D11DeviceContext *imm = NULL;
	ID3D11Device_GetImmediateContext(dev, &imm);
	g_imm = imm;
	if (imm) ID3D11DeviceContext_Release(imm);	/* el contexto vive lo que el dispositivo */
	DXGI_SWAP_CHAIN_DESC sd; memset(&sd, 0, sizeof(sd));
	IDXGISwapChain_GetDesc(sc, &sd);
	slog("Present visto: dispositivo %p, contexto principal %p, nivel 0x%x, flags 0x%x", (void *)dev, (void *)imm,
	     (unsigned)ID3D11Device_GetFeatureLevel(dev), (unsigned)ID3D11Device_GetCreationFlags(dev));
	slog("Cadena: %ux%u formato %d buffers %u efecto %d ms%u ventana %d", sd.BufferDesc.Width, sd.BufferDesc.Height,
	     (int)sd.BufferDesc.Format, sd.BufferCount, (int)sd.SwapEffect, sd.SampleDesc.Count, (int)sd.Windowed);
	ID3D11Device_Release(dev);
}

static void capOpen(const char *why) {
	wchar_t p[MAX_PATH];
	EnterCriticalSection(&g_logCs);
	if (!g_capF) {
		g_capN++;
		swprintf(p, MAX_PATH, L"%ls\\LensDOF_sonda_captura_%ld.log", g_logs, (long)g_capN);
		g_capF = _wfopen(p, L"w");
		if (g_capF) {
			setvbuf(g_capF, NULL, _IOFBF, 1 << 20);
			fprintf(g_capF, "LensDOF sonda %s - captura %ld (%s)\n", SONDA_VERSION, (long)g_capN, why);
			fprintf(g_capF, "seq hilo contexto(I=principal D=diferido) orden ps=Shash[tetiqueta recursos] rt=destinos ds=profundidad t=texturas vp=viewport\n");
			fprintf(g_capF, "etiquetas: 1 desenfoque mov. principal, 2 auxiliar, 4 tonemap, 8 DOF de DCS, 16 usa DepthMap, 32 usa ComposedTex\n");
			g_capSeq = 0;
		}
	}
	LeaveCriticalSection(&g_logCs);
	if (g_capF) { InterlockedExchange(&g_cap, 1); slog("captura %ld empezada (%s)", (long)g_capN, why); }
}

static void capClose(void) {
	InterlockedExchange(&g_cap, 0);
	EnterCriticalSection(&g_logCs);
	if (g_capF) { fclose(g_capF); g_capF = NULL; }
	LeaveCriticalSection(&g_logCs);
	slog("captura %ld terminada (%ld lineas)", (long)g_capN, (long)g_capSeq);
}

static void onPresent(IDXGISwapChain *sc) {
	LONG np = InterlockedIncrement(&st_presents);
	if (!g_imm) firstPresent(sc);

	/* una captura dura de un Present al siguiente */
	if (g_cap) capClose();

	int key = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_SHIFT) & 0x8000) && (GetAsyncKeyState(VK_F9) & 0x8000);
	if (key && !g_keyDown) { slog("tecla Ctrl+Mayus+F9 detectada"); if (!g_cap) capOpen("Ctrl+Mayus+F9"); }
	g_keyDown = key;
	/* captura automatica: tras 600 fotogramas seguidos de escena 3D (mas de 500 dibujos), y otra a los 3000 */
	LONG fd = InterlockedExchange(&g_frameDraws, 0);
	static LONG run3d;
	run3d = (fd > 500) ? run3d + 1 : 0;
	if ((run3d == 600 || run3d == 3000) && !g_cap) capOpen(run3d == 600 ? "automatica 1" : "automatica 2");
	if (g_mbSeen && !g_autoDone) {
		if (g_autoAt < 0) g_autoAt = np + 600;
		else if (np >= g_autoAt) { g_autoDone = 1; if (!g_cap) capOpen("automatica (desenfoque de movimiento)"); }
	}

	ULONGLONG now = GetTickCount64();
	if (!g_lastStat) g_lastStat = now;
	if (now - g_lastStat >= 10000) {
		LONG f = np - g_lastPresents; if (f <= 0) f = 1;
		double s = (double)(now - g_lastStat) / 1000.0;
		slog("resumen %.1fs: %.1f fps | dibujos/fotograma principal %.0f diferidos %.0f | desenf.mov. principal %.2f/%.2f (I/D) aux %.2f/%.2f | tonemap %.2f/%.2f | DOF %.2f/%.2f | dispatch %.1f | listas exec %.1f fin %.1f | contextos %ld | shaders vistos %ld (mb %ld aux %ld tone %ld dof %ld)",
		     s, f / s,
		     (double)InterlockedExchange(&st_drawsI, 0) / f, (double)InterlockedExchange(&st_drawsD, 0) / f,
		     (double)InterlockedExchange(&st_mbI, 0) / f, (double)InterlockedExchange(&st_mbD, 0) / f,
		     (double)InterlockedExchange(&st_mbauxI, 0) / f, (double)InterlockedExchange(&st_mbauxD, 0) / f,
		     (double)InterlockedExchange(&st_toneI, 0) / f, (double)InterlockedExchange(&st_toneD, 0) / f,
		     (double)InterlockedExchange(&st_dofI, 0) / f, (double)InterlockedExchange(&st_dofD, 0) / f,
		     (double)InterlockedExchange(&st_dispatch, 0) / f,
		     (double)InterlockedExchange(&st_exec, 0) / f, (double)InterlockedExchange(&st_finish, 0) / f,
		     (long)g_ctxN, (long)g_shCount, (long)g_shTagged[0], (long)g_shTagged[1], (long)g_shTagged[2], (long)g_shTagged[3]);
		slog("  shaders con nombres de recursos (RDEF): %ld de %ld", (long)g_shWithRdef, (long)g_shCount);
		g_lastStat = now;
		g_lastPresents = np;
	}
}

static HRESULT STDMETHODCALLTYPE h_Present(IDXGISwapChain *sc, UINT si, UINT fl) {
	if (!(fl & DXGI_PRESENT_TEST)) onPresent(sc);
	return o_Present(sc, si, fl);
}
static HRESULT STDMETHODCALLTYPE h_Present1(IDXGISwapChain1 *sc, UINT si, UINT fl, const DXGI_PRESENT_PARAMETERS *pp) {
	if (!(fl & DXGI_PRESENT_TEST)) onPresent((IDXGISwapChain *)sc);
	return o_Present1(sc, si, fl, pp);
}

/* ------------------------------------------------------------------------- */
/* Instalacion de los ganchos                                                  */
/* ------------------------------------------------------------------------- */
static int hookAt(void *target, void *detour, void **orig, const char *name) {
	MH_STATUS s = MH_CreateHook(target, detour, orig);
	if (s != MH_OK) { slog("gancho %s en %p: error MinHook %d", name, target, (int)s); return 0; }
	return 1;
}

#define HOOK_CTX(NAME) do { \
		void *a0 = (void *)imm->lpVtbl->NAME, *a1 = (void *)def->lpVtbl->NAME; \
		ok &= hookAt(a0, (void *)h_##NAME##0, (void **)&o_##NAME##0, #NAME " principal"); \
		if (a1 != a0) { ok &= hookAt(a1, (void *)h_##NAME##1, (void **)&o_##NAME##1, #NAME " diferido"); nsep++; } \
	} while (0)

static void install(void) {
	slog("LensDOF sonda %s: instalando ganchos (proceso %lu)", SONDA_VERSION, (unsigned long)GetCurrentProcessId());
	HWND w = CreateWindowExW(0, L"STATIC", L"LensDOF_sonda", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, NULL, NULL, NULL, NULL);
	if (!w) { slog("no se pudo crear la ventana de prueba (%lu)", (unsigned long)GetLastError()); return; }
	DXGI_SWAP_CHAIN_DESC sd; memset(&sd, 0, sizeof(sd));
	sd.BufferCount = 1; sd.BufferDesc.Width = 64; sd.BufferDesc.Height = 64;
	sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	sd.OutputWindow = w; sd.SampleDesc.Count = 1; sd.Windowed = TRUE; sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
	ID3D11Device *dev = NULL; ID3D11DeviceContext *imm = NULL; IDXGISwapChain *sc = NULL;
	D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0, got;
	HRESULT hr = D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &fl, 1, D3D11_SDK_VERSION, &sd, &sc, &dev, &got, &imm);
	if (FAILED(hr)) { slog("dispositivo de prueba: error 0x%08lx", (unsigned long)hr); DestroyWindow(w); return; }
	ID3D11DeviceContext *def = NULL;
	hr = ID3D11Device_CreateDeferredContext(dev, 0, &def);
	if (FAILED(hr) || !def) { slog("contexto diferido de prueba: error 0x%08lx", (unsigned long)hr); def = imm; ID3D11DeviceContext_AddRef(imm); }

	MH_STATUS ms = MH_Initialize();
	if (ms != MH_OK && ms != MH_ERROR_ALREADY_INITIALIZED) { slog("MinHook: error %d", (int)ms); goto out; }
	int ok = 1, nsep = 0;
	HOOK_CTX(Draw);
	HOOK_CTX(DrawIndexed);
	HOOK_CTX(DrawInstanced);
	HOOK_CTX(DrawIndexedInstanced);
	HOOK_CTX(PSSetShader);
	HOOK_CTX(Dispatch);
	HOOK_CTX(ExecuteCommandList);
	if (def != imm) ok &= hookAt((void *)def->lpVtbl->FinishCommandList, (void *)h_FinishCommandList, (void **)&o_FinishCommandList, "FinishCommandList");
	ok &= hookAt((void *)dev->lpVtbl->CreatePixelShader, (void *)h_CreatePS, (void **)&o_CreatePS, "CreatePixelShader");
	ok &= hookAt((void *)dev->lpVtbl->CreateComputeShader, (void *)h_CreateCS, (void **)&o_CreateCS, "CreateComputeShader");
	ok &= hookAt((void *)dev->lpVtbl->CreateDeferredContext, (void *)h_CreateDef, (void **)&o_CreateDef, "CreateDeferredContext");
	ok &= hookAt((void *)sc->lpVtbl->Present, (void *)h_Present, (void **)&o_Present, "Present");
	IDXGISwapChain1 *sc1 = NULL;
	if (SUCCEEDED(IDXGISwapChain_QueryInterface(sc, &IID_IDXGISwapChain1, (void **)&sc1)) && sc1) {
		ok &= hookAt((void *)sc1->lpVtbl->Present1, (void *)h_Present1, (void **)&o_Present1, "Present1");
		IDXGISwapChain1_Release(sc1);
	}
	ms = MH_EnableHook(MH_ALL_HOOKS);
	slog("ganchos %s (MinHook %d); funciones del contexto diferido distintas del principal: %d", ok ? "puestos" : "puestos con errores", (int)ms, nsep);
out:
	if (def) ID3D11DeviceContext_Release(def);
	ID3D11DeviceContext_Release(imm);
	IDXGISwapChain_Release(sc);
	ID3D11Device_Release(dev);
	DestroyWindow(w);
}

/* ------------------------------------------------------------------------- */
/* Entrada desde Lua y DllMain                                                 */
/* ------------------------------------------------------------------------- */
static void initPaths(void) {
	GetModuleFileNameW(g_self, g_dir, MAX_PATH);
	wchar_t *s = wcsrchr(g_dir, L'\\'); if (s) *s = 0;
	/* <Saved Games>\Scripts\LensDOF -> <Saved Games>\Logs */
	wcscpy(g_logs, g_dir);
	for (int i = 0; i < 2; i++) { s = wcsrchr(g_logs, L'\\'); if (s) *s = 0; }
	wcscat(g_logs, L"\\Logs");
}

__declspec(dllexport) int luaopen_lensdof_sonda(void *L) {
	(void)L;
	if (InterlockedExchange(&g_started, 1)) return 0;
	initPaths();
	wchar_t p[MAX_PATH];
	swprintf(p, MAX_PATH, L"%ls\\LensDOF_sonda.off", g_dir);
	if (GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES) return 0;
	swprintf(p, MAX_PATH, L"%ls\\LensDOF_sonda.log", g_logs);
	g_log = _wfopen(p, L"w");
	install();
	return 0;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID x) {
	(void)x;
	if (r == DLL_PROCESS_ATTACH) {
		g_self = h;
		DisableThreadLibraryCalls(h);
		InitializeCriticalSection(&g_logCs);
	}
	return TRUE;
}
