/*
 * DCS-Depth-of-Field (LensDOF) - profundidad de campo nativa para DCS World.
 * Modulo nativo de Lua: lo carga Scripts\Hooks\LensDOF-hook.lua con require('lensdof').
 *
 * Funcionamiento:
 *  - Engancha Direct3D 11 (MinHook): Draw, OMSetRenderTargets(AndUAVs) y Present.
 *  - Reconoce la profundidad de la escena: la que DCS usa como DSV D32F+stencil a tamano de pantalla mientras dibuja en una
 *    imagen HDR (RGBA16F).
 *  - Reconoce el dibujo del tone mapping: pantalla completa (Draw de 3 o 4 vertices) que lee una imagen HDR RGBA16F en t0 y una
 *    textura 3D (la LUT de color) en t4 y escribe una imagen de 8 o 10 bits.
 *  - Justo antes de ese dibujo (guardando y devolviendo intacto el estado de Direct3D de DCS) resuelve el MSAA de la
 *    imagen HDR, calcula el enfoque (suavizado en la GPU), reduce a media resolucion, hace el bokeh y lo mezcla sobre la imagen HDR.
 *  - Shaders en lensdof.hlsl y ajustes en LensDOF.cfg, junto a la DLL. Ctrl+Mayus+F10 los recarga sin reiniciar DCS.
 *    Ctrl+Mayus+F11 cambia el modo de depuracion y Ctrl+Mayus+F12 enciende / apaga el efecto.
 *  - Registro en Logs\LensDOF.log (estado cada 10 s, con el coste en la GPU medido con consultas de tiempo).
 *  - Interruptor: si existe LensDOF.off junto a la DLL, no hace nada.
 *
 * Autor: Deliverator. MinHook (c) Tsuda Kageyu, licencia BSD de 2 clausulas.
 */
#define COBJMACROS
#define CINTERFACE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <initguid.h>
#include <d3d11_1.h>
#include <dxgi1_2.h>
#include <d3dcommon.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include <wchar.h>
#include "MinHook.h"

#define LENSDOF_VERSION "0.11.3"

/* ------------------------------------------------------------------------- */
/* Registro                                                                    */
/* ------------------------------------------------------------------------- */
static HMODULE g_self;
static wchar_t g_dir[MAX_PATH], g_logs[MAX_PATH];
static CRITICAL_SECTION g_logCs;
static CRITICAL_SECTION g_cs;	/* ajustes, perfiles y estado: los usan el hilo de Lua y el de dibujo */
static FILE *g_log;
static volatile LONG g_started;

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

#define SAFE_RELEASE(p) do { if (p) { IUnknown_Release((IUnknown *)(p)); (p) = NULL; } } while (0)

/* ------------------------------------------------------------------------- */
/* Ajustes (LensDOF.cfg)                                                       */
/* ------------------------------------------------------------------------- */
typedef struct {
	int enabled, debug, transpose, samples, focus_mode, focus_external;
	float fnumber, sensor_mm, strength, max_radius, focus_manual, focus_smooth, focus_max, focus_spread, focus_area;
	float vignette, ca_lateral, flare, flare_threshold, breathing, breath_near, breath_far;	/* efectos de lente: multiplicadores del perfil */
	int osd;					/* aviso en pantalla al cambiar de perfil, diafragma... */
	float transition;			/* s: transicion por defecto (la usa Camera6DOF al tomar foco, apertura o perfil) */
	float bokeh_lights;			/* realce de las luces pequenas en lo desenfocado */
	float focus_hold, focus_switch;	/* autofoco estable: s que se mantiene un modelo perdido / que otro tiene que ganar */
	int warn;					/* 1 = aviso en pantalla si LensDOF no consigue aplicarse (v0.11.1) */
	int history;				/* 1 = lo que tapa el primer plano se toma de los fotogramas anteriores */
	int bokeh_sprites;			/* 1 = las luces puntuales desenfocadas se salpican con su disco (aro, color, remolino) */
} Config;
static Config g_cfg;
static char g_profWant[64] = "Moderno";
static float g_extFocus;			/* enfoque externo (API de Lua: Camera6DOF), metros; 0 = ninguno */
static ULONGLONG g_extT;			/* cuando llego (caduca a los EXT_TTL ms: si Camera6DOF deja de mandarlo, vuelve el automatico) */
#define EXT_TTL 500
static float extFocusNow(void) {
	return (g_cfg.focus_external && g_extFocus > 0.0f && GetTickCount64() - g_extT < EXT_TTL) ? g_extFocus : 0.0f;
}	/* perfil pedido en LensDOF.cfg (clave profile) */

/* ------------------------------------------------------------------------- */
/* Perfiles de lente (LensDOF_perfiles.cfg): caracter del bokeh                 */
/* ------------------------------------------------------------------------- */
typedef struct {
	char name[48];
	float fopen;		/* apertura maxima (numero f mas bajo) */
	float blades;		/* laminas del diafragma (0 = circulo) */
	float rotation;		/* giro del poligono (grados) */
	float roundness;	/* 0 = poligono recto, 1 = circulo */
	float open_round;	/* 1 = a plena apertura es redondo y las laminas aparecen al cerrar */
	float squeeze;		/* anamorfico: >1 = ovalos verticales */
	float rim_front, rim_back;	/* borde brillante (pompa de jabon) delante / detras */
	float cateye;		/* ojo de gato hacia los bordes (vineteo mecanico; remolino tipo Helios) */
	float field;		/* curvatura de campo: >0 las esquinas enfocan mas lejos */
	float ca;			/* aberracion cromatica del bokeh (bordes verdes detras, magenta delante) */
	float highlight;	/* realce de las luces fuertes en el bokeh */
	float glow;			/* halo suave a plena apertura (aberracion esferica) */
	float vignette;		/* vineteo a plena apertura (0..1) */
	float ca_lat;		/* aberracion cromatica lateral (fraccion del ancho en las esquinas) */
	float streak, streak_len;	/* raya horizontal de las luces (anamorfico) y su largo (fraccion del ancho) */
	float ghosts;		/* fantasmas de las luces fuertes */
	float breathing;	/* respiracion de foco: % de aumento enfocando cerca frente a lejos (negativo = se aleja) */
	/* v0.8 */
	float swirl;		/* remolino: los discos se estrechan en la direccion radial hacia los bordes (astigmatismo) */
	float rim_width;	/* ancho del borde brillante, fraccion del radio (0.4 ancho y suave; 0.05 aro fino) */
	float core_back, core_front;	/* centro del disco mas brillante (+) o mas oscuro (-), detras / delante */
	float optics;		/* esquema optico para los fantasmas: 0 ninguno, 1 doble Gauss, 2 triplete, 3 doble Gauss + anamorfico */
	float coating;		/* tratamiento antirreflejos: 0 sin tratar, 1 una capa, 2 multicapa */
	float focal;		/* distancia focal de la lente (mm): escala del esquema */
	float veil;			/* velo: luz parasita que levanta los negros con una luz fuerte en la imagen */
	float star;			/* estrella de difraccion alrededor de la luz (puntas segun las laminas, crece al cerrar) */
	float streak_tint;	/* color de la raya: 0 azul, 1 calido */
	float obstruction;	/* catadioptrico: fraccion del radio del disco tapada por el espejo central (0 a 0.9) */
	float fixed;		/* 1 = diafragma fijo: el numero f es siempre fopen */
	/* dos fantasmas puestos a mano (los que el esquema no da): sitio (x la posicion de la luz respecto al centro; -1 = al
	   otro lado), radio (fraccion del ancho), intensidad y color (0 crema, 0,5 blanco, 1 violeta) */
	float ghost_a_pos, ghost_a_size, ghost_a_gain, ghost_a_tint, ghost_b_pos, ghost_b_size, ghost_b_gain, ghost_b_tint;
} Profile;
#define MAX_PROFILES 32
static Profile g_prof[MAX_PROFILES];
static int g_nprof, g_curProf;

static void profDefaults(Profile *p, const char *name) {
	memset(p, 0, sizeof(*p));
	snprintf(p->name, sizeof(p->name), "%s", name);
	p->fopen = 1.4f; p->blades = 9; p->roundness = 1; p->open_round = 1; p->squeeze = 1; p->streak_len = 0.3f;
	p->rim_width = 0.4f; p->coating = 2; p->focal = 50;
}

static void cfgDefaults(Config *c) {
	c->enabled = 1; c->debug = 0; c->transpose = 0; c->samples = 64; c->focus_mode = 1; c->focus_area = 0.6f; c->focus_external = 1;
	c->vignette = 1; c->ca_lateral = 1; c->flare = 1; c->flare_threshold = 16; c->breathing = 1; c->breath_near = 20; c->breath_far = 3000;
	c->fnumber = 0.0f; c->sensor_mm = 36.0f; c->strength = 1.0f; c->max_radius = 5.0f;
	c->focus_manual = 0.0f; c->focus_smooth = 0.3f; c->focus_max = 20000.0f; c->focus_spread = 0.01f;
	c->osd = 0; c->transition = 2.0f; c->bokeh_lights = 1.0f; c->focus_hold = 0.6f; c->focus_switch = 0.4f; c->bokeh_sprites = 1; c->history = 0; c->warn = 1;
}

/* un valor que no es un numero (NaN: un "nan" en el .cfg o 0/0 desde Lua) se queda en el minimo: nunca llega al shader */
static float clampf(float v, float a, float b) { return !(v == v) ? a : v < a ? a : v > b ? b : v; }
static int numOk(double v) { return v == v && v > -1.0e30 && v < 1.0e30; }

static void cfgClampFx(Config *c) {
	c->vignette = clampf(c->vignette, 0.0f, 3.0f); c->ca_lateral = clampf(c->ca_lateral, 0.0f, 5.0f);
	c->flare = clampf(c->flare, 0.0f, 5.0f); c->flare_threshold = clampf(c->flare_threshold, 0.1f, 1000.0f);
	c->breathing = clampf(c->breathing, -5.0f, 5.0f); c->breath_near = clampf(c->breath_near, 0.5f, 10000.0f);
	c->breath_far = clampf(c->breath_far, c->breath_near * 1.1f, 100000.0f);
	c->transition = clampf(c->transition, 0.0f, 30.0f); c->bokeh_lights = clampf(c->bokeh_lights, 0.0f, 5.0f);
	c->focus_hold = clampf(c->focus_hold, 0.0f, 10.0f); c->focus_switch = clampf(c->focus_switch, 0.0f, 10.0f);
	c->osd = c->osd != 0;
}

/* un numero de un .cfg: admite la coma decimal (0,6 = 0.6; el LEEME escribe asi las cantidades y antes se leia 0) */
static int numRead(const char *t, float *v) {
	char b[64]; int n = 0;
	for (; *t && n < 63; ++t) b[n++] = (*t == ',') ? '.' : *t;
	b[n] = 0;
	return sscanf(b, " %f", v) == 1;
}
/* la marca de UTF-8 (BOM) que deja algun editor al principio del archivo */
static void skipBom(char *line) {
	if ((unsigned char)line[0] == 0xEF && (unsigned char)line[1] == 0xBB && (unsigned char)line[2] == 0xBF) memmove(line, line + 3, strlen(line + 3) + 1);
}

static void cfgLoad(void) {
	Config c; cfgDefaults(&c);
	wchar_t p[MAX_PATH]; swprintf(p, MAX_PATH, L"%ls\\LensDOF.cfg", g_dir);
	FILE *f = _wfopen(p, L"r");
	if (!f) { slog("ajustes: no se encuentra LensDOF.cfg, valores de seguridad"); g_cfg = c; return; }
	char line[256];
	int first = 1;
	while (fgets(line, sizeof(line), f)) {
		if (first) { skipBom(line); first = 0; }
		char *s = strpbrk(line, ";#"); if (s) *s = 0;
		char *eq = strchr(line, '='); if (!eq) continue;
		*eq = 0;
		char key[64]; if (sscanf(line, " %63s", key) != 1) continue;
		if (!strcmp(key, "profile")) {
			char *a = eq + 1; while (*a == ' ' || *a == '\t') a++;
			char *e = a + strlen(a); while (e > a && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
			snprintf(g_profWant, sizeof(g_profWant), "%s", a);
			continue;
		}
		float v; if (!numRead(eq + 1, &v)) continue;
		if (!numOk(v)) { slog("ajustes: '%s' no es un numero valido, se ignora", key); continue; }
		if (!strcmp(key, "enabled")) c.enabled = v != 0;
		else if (!strcmp(key, "debug")) c.debug = (int)v;
		else if (!strcmp(key, "transpose")) c.transpose = v != 0;
		else if (!strcmp(key, "samples")) c.samples = (int)v;
		else if (!strcmp(key, "fnumber")) c.fnumber = v;
		else if (!strcmp(key, "sensor_mm")) c.sensor_mm = v;
		else if (!strcmp(key, "strength")) c.strength = v;
		else if (!strcmp(key, "max_radius")) c.max_radius = v;
		else if (!strcmp(key, "focus_manual")) c.focus_manual = v;
		else if (!strcmp(key, "focus_smooth")) c.focus_smooth = v;
		else if (!strcmp(key, "focus_max")) c.focus_max = v;
		else if (!strcmp(key, "focus_spread")) c.focus_spread = v;
		else if (!strcmp(key, "focus_mode")) c.focus_mode = (int)v;
		else if (!strcmp(key, "focus_area")) c.focus_area = v;
		else if (!strcmp(key, "focus_external")) c.focus_external = v != 0;
		else if (!strcmp(key, "vignette")) c.vignette = v;
		else if (!strcmp(key, "ca_lateral")) c.ca_lateral = v;
		else if (!strcmp(key, "flare")) c.flare = v;
		else if (!strcmp(key, "flare_threshold")) c.flare_threshold = v;
		else if (!strcmp(key, "breathing")) c.breathing = v;
		else if (!strcmp(key, "breath_near")) c.breath_near = v;
		else if (!strcmp(key, "breath_far")) c.breath_far = v;
		else if (!strcmp(key, "osd")) c.osd = v != 0;
		else if (!strcmp(key, "transition")) c.transition = v;
		else if (!strcmp(key, "bokeh_lights")) c.bokeh_lights = v;
		else if (!strcmp(key, "focus_hold")) c.focus_hold = v;
		else if (!strcmp(key, "focus_switch")) c.focus_switch = v;
		else if (!strcmp(key, "bokeh_sprites")) c.bokeh_sprites = v != 0;
		else if (!strcmp(key, "history")) c.history = v != 0;
		else if (!strcmp(key, "warn")) c.warn = v != 0;
		else slog("ajustes: clave desconocida '%s'", key);
	}
	fclose(f);
	c.samples = c.samples < 8 ? 8 : c.samples > 256 ? 256 : c.samples;
	c.fnumber = clampf(c.fnumber, 0.0f, 64.0f);	/* 0 = apertura maxima del perfil */
	c.sensor_mm = clampf(c.sensor_mm, 4.0f, 100.0f);
	c.strength = clampf(c.strength, 0.0f, 20.0f);
	c.max_radius = clampf(c.max_radius, 0.1f, 10.0f);
	c.focus_manual = clampf(c.focus_manual, 0.0f, 100000.0f);
	c.focus_smooth = clampf(c.focus_smooth, 0.0f, 10.0f);
	c.focus_max = clampf(c.focus_max, 10.0f, 100000.0f);
	c.focus_spread = clampf(c.focus_spread, 0.0f, 0.2f);
	c.focus_mode = c.focus_mode < 0 ? 0 : c.focus_mode > 2 ? 2 : c.focus_mode;
	c.focus_area = clampf(c.focus_area, 0.05f, 1.0f);
	cfgClampFx(&c);
	c.debug = c.debug < 0 ? 0 : c.debug > 5 ? 5 : c.debug;
	g_cfg = c;
	slog("ajustes: perfil '%s'", g_profWant);
	slog("ajustes: enabled=%d f/%.1f sensor=%.0fmm fuerza=%.2f radio=%.2f%% muestras=%d enfoque=%s%.0f modo=%d zona=%.2f suavizado=%.2fs debug=%d transpose=%d",
	     c.enabled, c.fnumber, c.sensor_mm, c.strength, c.max_radius, c.samples, c.focus_manual > 0 ? "fijo " : "auto max ",
	     c.focus_manual > 0 ? c.focus_manual : c.focus_max, c.focus_mode, c.focus_area, c.focus_smooth, c.debug, c.transpose);
	slog("ajustes: aviso=%d transicion=%.1fs luces=%.2f autofoco: mantener %.1fs, cambiar %.1fs",
	     c.osd, c.transition, c.bokeh_lights, c.focus_hold, c.focus_switch);
}

static void profClamp(Profile *p) {
	p->fopen = clampf(p->fopen, 0.7f, 32.0f);
	p->blades = clampf((float)(int)(p->blades + 0.5f), 0.0f, 20.0f); if (p->blades > 0 && p->blades < 3) p->blades = 3;
	p->roundness = clampf(p->roundness, 0.0f, 1.0f); p->open_round = clampf(p->open_round, 0.0f, 1.0f);
	p->squeeze = clampf(p->squeeze, 0.25f, 4.0f);
	p->rim_front = clampf(p->rim_front, 0.0f, 4.0f); p->rim_back = clampf(p->rim_back, 0.0f, 4.0f);
	p->cateye = clampf(p->cateye, 0.0f, 0.9f); p->field = clampf(p->field, -2.0f, 2.0f);
	p->ca = clampf(p->ca, -0.5f, 0.5f);	/* negativo = borde calido detras (tripletes); hasta la v0.11.2 se quedaba en 0 */ p->highlight = clampf(p->highlight, 0.0f, 10.0f); p->glow = clampf(p->glow, 0.0f, 1.0f);
	p->vignette = clampf(p->vignette, 0.0f, 1.0f); p->ca_lat = clampf(p->ca_lat, 0.0f, 0.02f);
	p->streak = clampf(p->streak, 0.0f, 5.0f); p->streak_len = clampf(p->streak_len, 0.02f, 1.0f);
	p->ghosts = clampf(p->ghosts, 0.0f, 5.0f); p->breathing = clampf(p->breathing, -20.0f, 20.0f);
	/* v0.8 y posteriores (los limites del configurador; antes solo se limitaban algunos al usarlos) */
	p->rotation = clampf(p->rotation, -360.0f, 360.0f);
	p->swirl = clampf(p->swirl, 0.0f, 0.9f); p->rim_width = clampf(p->rim_width, 0.02f, 1.0f);
	p->core_back = clampf(p->core_back, -1.0f, 2.0f); p->core_front = clampf(p->core_front, -1.0f, 2.0f);
	p->optics = clampf((float)(int)(p->optics + 0.5f), 0.0f, 3.0f); p->coating = clampf((float)(int)(p->coating + 0.5f), 0.0f, 2.0f);
	p->focal = clampf(p->focal, 5.0f, 2000.0f);
	p->veil = clampf(p->veil, 0.0f, 3.0f); p->star = clampf(p->star, 0.0f, 3.0f); p->streak_tint = clampf(p->streak_tint, 0.0f, 1.0f);
	p->obstruction = clampf(p->obstruction, 0.0f, 0.9f); p->fixed = p->fixed > 0.5f ? 1.0f : 0.0f;
	p->ghost_a_pos = clampf(p->ghost_a_pos, -6.0f, 6.0f); p->ghost_b_pos = clampf(p->ghost_b_pos, -6.0f, 6.0f);
	p->ghost_a_size = clampf(p->ghost_a_size, 0.0f, 1.0f); p->ghost_b_size = clampf(p->ghost_b_size, 0.0f, 1.0f);
	p->ghost_a_gain = clampf(p->ghost_a_gain, 0.0f, 5.0f); p->ghost_b_gain = clampf(p->ghost_b_gain, 0.0f, 5.0f);
	p->ghost_a_tint = clampf(p->ghost_a_tint, 0.0f, 1.0f); p->ghost_b_tint = clampf(p->ghost_b_tint, 0.0f, 1.0f);
}

/* LensDOF_perfiles.cfg: secciones [Nombre] con clave = valor */
static void profLoad(void) {
	g_nprof = 0;
	wchar_t p[MAX_PATH]; swprintf(p, MAX_PATH, L"%ls\\LensDOF_perfiles.cfg", g_dir);
	FILE *f = _wfopen(p, L"r");
	if (f) {
		char line[256];
		Profile *cur = NULL;
		int first = 1;
		while (fgets(line, sizeof(line), f)) {
			if (first) { skipBom(line); first = 0; }
			char *s = strpbrk(line, ";#"); if (s) *s = 0;
			char *b = line; while (*b == ' ' || *b == '\t') b++;
			if (*b == '[') {
				char *e = strchr(b, ']'); if (!e) continue;
				*e = 0;
				if (g_nprof >= MAX_PROFILES) { cur = NULL; slog("perfiles: mas de %d, se ignoran los demas", MAX_PROFILES); continue; }
				cur = &g_prof[g_nprof++]; profDefaults(cur, b + 1);
				continue;
			}
			char *eq = strchr(b, '='); if (!eq || !cur) continue;
			*eq = 0;
			char key[64]; float v;
			if (sscanf(b, " %63s", key) != 1 || !numRead(eq + 1, &v)) continue;
			if (!numOk(v)) { slog("perfiles: '%s' de [%s] no es un numero valido, se ignora", key, cur->name); continue; }
			if (!strcmp(key, "fopen")) cur->fopen = v;
			else if (!strcmp(key, "blades")) cur->blades = v;
			else if (!strcmp(key, "rotation")) cur->rotation = v;
			else if (!strcmp(key, "roundness")) cur->roundness = v;
			else if (!strcmp(key, "open_round")) cur->open_round = v;
			else if (!strcmp(key, "squeeze")) cur->squeeze = v;
			else if (!strcmp(key, "rim_front")) cur->rim_front = v;
			else if (!strcmp(key, "rim_back")) cur->rim_back = v;
			else if (!strcmp(key, "cateye")) cur->cateye = v;
			else if (!strcmp(key, "field")) cur->field = v;
			else if (!strcmp(key, "ca")) cur->ca = v;
			else if (!strcmp(key, "highlight")) cur->highlight = v;
			else if (!strcmp(key, "glow")) cur->glow = v;
			else if (!strcmp(key, "vignette")) cur->vignette = v;
			else if (!strcmp(key, "ca_lat")) cur->ca_lat = v;
			else if (!strcmp(key, "streak")) cur->streak = v;
			else if (!strcmp(key, "streak_len")) cur->streak_len = v;
			else if (!strcmp(key, "ghosts")) cur->ghosts = v;
			else if (!strcmp(key, "breathing")) cur->breathing = v;
			else if (!strcmp(key, "swirl")) cur->swirl = v;
			else if (!strcmp(key, "rim_width")) cur->rim_width = v;
			else if (!strcmp(key, "core_back")) cur->core_back = v;
			else if (!strcmp(key, "core_front")) cur->core_front = v;
			else if (!strcmp(key, "optics")) cur->optics = v;
			else if (!strcmp(key, "coating")) cur->coating = v;
			else if (!strcmp(key, "focal")) cur->focal = v;
			else if (!strcmp(key, "veil")) cur->veil = v;
			else if (!strcmp(key, "star")) cur->star = v;
			else if (!strcmp(key, "streak_tint")) cur->streak_tint = v;
			else if (!strcmp(key, "obstruction")) cur->obstruction = v;
			else if (!strcmp(key, "fixed")) cur->fixed = v;
			else if (!strcmp(key, "ghost_a_pos")) cur->ghost_a_pos = v;
			else if (!strcmp(key, "ghost_a_size")) cur->ghost_a_size = v;
			else if (!strcmp(key, "ghost_a_gain")) cur->ghost_a_gain = v;
			else if (!strcmp(key, "ghost_a_tint")) cur->ghost_a_tint = v;
			else if (!strcmp(key, "ghost_b_pos")) cur->ghost_b_pos = v;
			else if (!strcmp(key, "ghost_b_size")) cur->ghost_b_size = v;
			else if (!strcmp(key, "ghost_b_gain")) cur->ghost_b_gain = v;
			else if (!strcmp(key, "ghost_b_tint")) cur->ghost_b_tint = v;
			else slog("perfiles: clave desconocida '%s' en [%s]", key, cur->name);
		}
		fclose(f);
	} else slog("perfiles: no se encuentra LensDOF_perfiles.cfg");
	if (g_nprof == 0) { profDefaults(&g_prof[0], "Moderno"); g_nprof = 1; }
	for (int i = 0; i < g_nprof; ++i) profClamp(&g_prof[i]);
	g_curProf = 0;
	for (int i = 0; i < g_nprof; ++i) if (!_stricmp(g_prof[i].name, g_profWant)) g_curProf = i;
	if (_stricmp(g_prof[g_curProf].name, g_profWant)) slog("perfiles: no existe '%s', se usa '%s'", g_profWant, g_prof[g_curProf].name);
	slog("perfiles: %d leidos, perfil '%s'", g_nprof, g_prof[g_curProf].name);
}

/* ------------------------------------------------------------------------- */
/* Transiciones: ajustes que cambian poco a poco y mezcla de perfiles            */
/* ------------------------------------------------------------------------- */
static double secsNow(void) {
	static LARGE_INTEGER f; LARGE_INTEGER t;
	if (!f.QuadPart) QueryPerformanceFrequency(&f);
	QueryPerformanceCounter(&t);
	return (double)t.QuadPart / (double)f.QuadPart;
}
static float ease(float t) { t = clampf(t, 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); }

typedef struct { float *dst; float from, to, fin; double t0, dur; int lg; } Anim;
#define NANIM 16
static Anim g_anim[NANIM];
static int g_profFrom = -1;			/* perfil del que viene la mezcla (-1 = ninguna) */
static double g_blendT0, g_blendDur;

/* lleva *dst de from a to en secs (lg: en escala logaritmica); al terminar deja fin. secs <= 0: al momento */
static void animStart(float *dst, float from, float to, float fin, float secs, int lg) {
	for (int i = 0; i < NANIM; ++i) if (g_anim[i].dst == dst) g_anim[i].dst = NULL;
	if (!(secs > 0.01f) || from == to) { *dst = fin; return; }
	for (int i = 0; i < NANIM; ++i) if (!g_anim[i].dst) {
		Anim *a = &g_anim[i];
		a->dst = dst; a->from = from; a->to = to; a->fin = fin; a->t0 = secsNow(); a->dur = secs; a->lg = lg && from > 0 && to > 0;
		*dst = from;
		return;
	}
	*dst = fin;
}

static void animTick(void) {
	double now = secsNow();
	for (int i = 0; i < NANIM; ++i) {
		Anim *a = &g_anim[i];
		if (!a->dst) continue;
		float t = (float)((now - a->t0) / a->dur);
		if (t >= 1.0f) { *a->dst = a->fin; a->dst = NULL; continue; }
		float e = ease(t);
		*a->dst = a->lg ? expf(logf(a->from) + (logf(a->to) - logf(a->from)) * e) : a->from + (a->to - a->from) * e;
	}
	if (g_profFrom >= 0 && now - g_blendT0 >= g_blendDur) g_profFrom = -1;
}

static int animActive(void) {
	for (int i = 0; i < NANIM; ++i) if (g_anim[i].dst) return 1;
	return g_profFrom >= 0;
}

/* avance de la mezcla de perfiles (0 = el anterior, 1 = el actual) */
static float blendT(void) {
	if (g_profFrom < 0 || g_profFrom >= g_nprof) return 1.0f;
	return ease((float)((secsNow() - g_blendT0) / (g_blendDur > 1e-3 ? g_blendDur : 1e-3)));
}

/* numero f de una lente: el de los ajustes, nunca mas abierto que ella (0 = plena apertura) */
static float fEffOf(const Profile *p) {
	if (p->fixed > 0.5f) return p->fopen;					/* diafragma fijo (catadioptricos) */
	return g_cfg.fnumber < p->fopen ? p->fopen : g_cfg.fnumber;
}

/* numero f efectivo (durante la mezcla de perfiles, entre los de las dos lentes) */
static float fEff(void) {
	float fb = fEffOf(&g_prof[g_curProf]);
	float t = blendT();
	if (t >= 1.0f) return fb;
	float fa = fEffOf(&g_prof[g_profFrom]);
	return expf(logf(fa) + (logf(fb) - logf(fa)) * t);
}

/* parametros de una lente para el shader (cbuffer b0, floats 20-31), segun lo cerrado que este su diafragma */
static void profParamsOf(const Profile *p, float *Q) {
	float st = log2f(fEffOf(p) / p->fopen); if (st < 0) st = 0;	/* pasos cerrados */
	float sat1 = clampf(1.0f - st, 0.0f, 1.0f);
	Q[0] = p->blades;
	Q[1] = p->rotation * 0.01745329f;
	Q[2] = p->roundness + (1.0f - p->roundness) * p->open_round * sat1;
	Q[3] = p->squeeze;
	float rimK = 1.0f - 0.25f * (st > 3 ? 3 : st);
	Q[4] = p->rim_front * rimK;
	Q[5] = p->rim_back * rimK;
	Q[6] = p->cateye * clampf(1.0f - st / 2.5f, 0.0f, 1.0f);
	Q[7] = p->field;
	Q[8] = p->ca * clampf(1.0f - st / 3.0f, 0.0f, 1.0f);
	Q[9] = p->highlight;
	Q[10] = p->glow * clampf(1.0f - st / 1.5f, 0.0f, 1.0f);
	Q[11] = clampf(p->obstruction, 0.0f, 0.9f);	/* va en P[47] */
	/* v0.8 (van en P[43..46]) */
	Q[12] = clampf(p->swirl, 0.0f, 0.9f) * clampf(1.0f - st / 2.5f, 0.0f, 1.0f);
	Q[13] = clampf(p->rim_width, 0.02f, 1.0f);
	Q[14] = p->core_back * rimK;
	Q[15] = p->core_front * rimK;
}

/* durante la mezcla: todo pasa poco a poco de una lente a la otra; las laminas cambian a mitad de camino, cuando el
   diafragma es un circulo (la redondez sube a 1 en el centro de la transicion), asi el cambio no se ve */
static void profParams(float *Q) {
	profParamsOf(&g_prof[g_curProf], Q);
	float t = blendT();
	if (t >= 1.0f) return;
	float A[16]; profParamsOf(&g_prof[g_profFrom], A);
	for (int i = 1; i < 16; ++i) Q[i] = A[i] + (Q[i] - A[i]) * t;
	if (t < 0.5f) { Q[0] = A[0]; }
	Q[1] = t < 0.5f ? A[1] : g_prof[g_curProf].rotation * 0.01745329f;
	float bump = sinf(3.14159265f * t);
	if (Q[2] < bump) Q[2] = bump;
}

/* un paso entero de diafragma: dir < 0 abre (f menor), dir > 0 cierra (f mayor) */
static void apertureStep(int dir) {
	static const float stops[] = { 0.95f, 1.0f, 1.2f, 1.4f, 1.8f, 2.0f, 2.8f, 4.0f, 5.6f, 8.0f, 11.0f, 16.0f, 22.0f, 32.0f };
	int n = (int)(sizeof(stops) / sizeof(stops[0]));
	float f = fEff(), fo = g_prof[g_curProf].fopen, nf;
	if (g_prof[g_curProf].fixed > 0.5f) return;		/* diafragma fijo */
	if (dir < 0) { nf = fo; for (int i = n - 1; i >= 0; --i) if (stops[i] < f * 0.97f) { nf = stops[i]; break; } if (nf < fo) nf = fo; }
	else { nf = stops[n - 1]; for (int i = 0; i < n; ++i) if (stops[i] > f * 1.03f) { nf = stops[i]; break; } }
	animStart(&g_cfg.fnumber, nf, nf, nf, 0.0f, 0);
}

/* efectos de lente para el shader (cbuffer b0, floats 32-47): perfil x multiplicadores de LensDOF.cfg */
static void fxParamsOf(const Profile *p, float *Q) {
	float st = log2f(fEffOf(p) / p->fopen); if (st < 0) st = 0;
	memset(Q, 0, 16 * sizeof(float));
	Q[0] = clampf(p->vignette * clampf(1.0f - st / 3.0f, 0.0f, 1.0f) * g_cfg.vignette, 0.0f, 1.0f);	/* el vineteo optico baja al cerrar */
	Q[1] = p->ca_lat * g_cfg.ca_lateral;
	Q[2] = p->streak * g_cfg.flare;
	Q[3] = p->streak_len;
	Q[4] = p->ghosts * g_cfg.flare;
	Q[5] = g_cfg.flare_threshold;
	Q[6] = p->breathing * 0.01f * g_cfg.breathing;
	Q[7] = g_cfg.breath_near;
	Q[8] = g_cfg.breath_far;
	Q[9] = 1.0f;	/* separacion de la raya (primera pasada) */
}

static void fxParams(float *Q) {
	fxParamsOf(&g_prof[g_curProf], Q);
	float t = blendT();
	if (t >= 1.0f) return;
	float A[16]; fxParamsOf(&g_prof[g_profFrom], A);
	for (int i = 0; i < 9; ++i) Q[i] = A[i] + (Q[i] - A[i]) * t;
}

/* ------------------------------------------------------------------------- */
/* Fantasmas desde el esquema optico (matrices de transferencia de rayos, 2x2)  */
/* Cada fantasma = dos reflexiones en un par de superficies (Lee y Eisemann     */
/* 2013). Un rayo es (altura, angulo); la matriz del camino da donde cae en el  */
/* sensor y por donde pasa el diafragma: el fantasma es la imagen del diafragma */
/* (con su forma), recortada por la pupila de entrada.                          */
/* ------------------------------------------------------------------------- */
typedef struct { double R, d, n, ap; } Surf;	/* radio (0 = plano), espesor detras, indice detras (0 = diafragma), semidiametro */
/* doble Gauss 50 mm f/2 (familia Biotar / Planar: Helios 44, Biotar 75) */
static const Surf OPT_DG[] = { {29.475,3.76,1.67,25.2}, {84.83,0.12,1,25.2}, {19.275,4.025,1.67,23}, {40.77,3.275,1.699,23}, {12.75,5.705,1,18},
	{0,4.5,0,17.1}, {-14.495,1.18,1.603,17}, {40.77,6.065,1.658,20}, {-20.385,0.19,1,20}, {437.065,3.22,1.717,20}, {-39.73,0,1,20} };
/* triplete de Cooke 100 mm (Trioplan) */
static const Surf OPT_TR[] = { {40.1,6.0,1.617,17}, {-537.0,10.0,1,17}, {0,0.0,0,12}, {-47.0,1.0,1.6205,12}, {40.0,10.8,1,12}, {234.5,6.0,1.617,15}, {-37.9,0,1,15} };
/* doble Gauss con un adaptador anamorfico delante (dos vidrios casi planos: dan los fantasmas "de filtro") */
static const Surf OPT_AN[] = { {0,4.0,1.52,30}, {900.0,6.0,1,30}, {-700.0,3.0,1.52,28}, {0,5.0,1,28},
	{29.475,3.76,1.67,25.2}, {84.83,0.12,1,25.2}, {19.275,4.025,1.67,23}, {40.77,3.275,1.699,23}, {12.75,5.705,1,18},
	{0,4.5,0,17.1}, {-14.495,1.18,1.603,17}, {40.77,6.065,1.658,20}, {-20.385,0.19,1,20}, {437.065,3.22,1.717,20}, {-39.73,0,1,20} };
#define MAX_SURF 20
#define MAX_GHOSTS 16
typedef struct { float k, radius, clipK, clipR, col[3], strength; } Ghost;
typedef struct { double a, b, c, d; } M2;
static M2 m2mul(M2 x, M2 y) { M2 r = { x.a*y.a + x.b*y.c, x.a*y.b + x.b*y.d, x.c*y.a + x.d*y.c, x.c*y.b + x.d*y.d }; return r; }	/* x despues de y */
static M2 mT(double d) { M2 r = { 1, d, 0, 1 }; return r; }
static M2 mR(double n1, double n2, double R) { M2 r = { 1, 0, R == 0 ? 0 : (n1 - n2) / (n2 * R), n1 / n2 }; return r; }
static M2 mL(double R) { M2 r = { 1, 0, R == 0 ? 0 : 2.0 / R, 1 }; return r; }

/* reflectancia de una superficie entre los medios n0 y n1 para la longitud de onda lam (nm) */
static double reflectance(double n0, double n1, int coating, double lam, int k) {
	double r = (n0 - n1) / (n0 + n1), R0 = r * r;
	if (n0 > 1.01 && n1 > 1.01) return R0;				/* pegadas (vidrio con vidrio): sin tratamiento */
	if (coating <= 0) return R0;
	double ns = n0 > n1 ? n0 : n1;
	if (coating == 1) {
		/* una capa de MgF2 de un cuarto de onda; cada superficie afinada a un color algo distinto (tintes ambar / purpura) */
		double nc = 1.38, l0 = 470.0 + 45.0 * (double)(k % 4);
		double r1 = (1.0 - nc) / (1.0 + nc), r2 = (nc - ns) / (nc + ns), c2 = cos(3.14159265358979 * l0 / lam);
		return (r1 * r1 + r2 * r2 + 2 * r1 * r2 * c2) / (1 + r1 * r1 * r2 * r2 + 2 * r1 * r2 * c2);
	}
	/* multicapa: muy baja en el centro del espectro, sube hacia el rojo y el azul (reflejos verdes o magenta) */
	double x = (lam - (520.0 + 20.0 * (double)(k % 3))) / 150.0;
	return 0.0015 + 0.006 * x * x;
}

/* calcula los fantasmas de un perfil al numero f dado (ordenados por brillo); devuelve cuantos */
/* fantasmas del esquema optico del perfil: todos los pares de superficies; devuelve cuantos */
static int opticsGhosts(const Profile *p, float fnum, Ghost *all) {
	const Surf *S; int n;
	int opt = (int)(p->optics + 0.5f);
	if (opt == 1) { S = OPT_DG; n = (int)(sizeof(OPT_DG) / sizeof(Surf)); }
	else if (opt == 2) { S = OPT_TR; n = (int)(sizeof(OPT_TR) / sizeof(Surf)); }
	else if (opt == 3) { S = OPT_AN; n = (int)(sizeof(OPT_AN) / sizeof(Surf)); }
	else return 0;
	double n0[MAX_SURF], n1[MAX_SURF]; int stop = -1;
	double np = 1.0;
	for (int k = 0; k < n; ++k) { n0[k] = np; if (S[k].n == 0) { stop = k; n1[k] = np; } else n1[k] = S[k].n; np = n1[k]; }
	if (stop < 0) return 0;
	/* sistema entero: focal y distancia al sensor enfocando a infinito */
	M2 M = { 1, 0, 0, 1 }, Ma0 = M;
	for (int k = 0; k < n; ++k) {
		if (k == stop) Ma0 = M;
		if (k != stop) M = m2mul(mR(n0[k], n1[k], S[k].R), M);
		M = m2mul(mT(S[k].d), M);
	}
	if (fabs(M.c) < 1e-9) return 0;
	double bfd = -M.a / M.c, f = -1.0 / M.c;
	double sc = (double)(p->focal > 1 ? p->focal : 50) / f;			/* escala del esquema a la focal del perfil */
	double N = fnum > 0.5f ? fnum : 2.0;
	double ha = fabs(Ma0.a) * f / (2.0 * N);						/* radio del diafragma (mm del esquema) */
	double he = S[0].ap;
	const double W = 36.0;											/* ancho del sensor de referencia (mm) */
	static const double LAM[3] = { 640.0, 540.0, 460.0 };
	int coat = (int)(p->coating + 0.5f);
	int na = 0;
	for (int i = 0; i < n; ++i) {
		if (i == stop) continue;
		for (int j = 0; j < i; ++j) {
			if (j == stop || (j < stop && stop < i)) continue;		/* cruzaria el diafragma tres veces: casi todo se pierde */
			M2 G = { 1, 0, 0, 1 }, Ma = Ma0; int haveA = (i > stop && j > stop);
			for (int k = 0; k < i; ++k) { if (k != stop) G = m2mul(mR(n0[k], n1[k], S[k].R), G); G = m2mul(mT(S[k].d), G); }
			G = m2mul(mL(S[i].R), G);								/* refleja en i: ahora va hacia atras */
			for (int k = i - 1; k > j; --k) { G = m2mul(mT(S[k].d), G); if (k != stop) G = m2mul(mR(n1[k], n0[k], -S[k].R), G); }
			G = m2mul(mT(S[j].d), G);
			G = m2mul(mL(-S[j].R), G);								/* refleja en j: otra vez hacia delante */
			for (int k = j + 1; k < n; ++k) {
				G = m2mul(mT(S[k - 1].d), G);
				if (k == stop && !haveA) { Ma = G; haveA = 1; }
				if (k != stop) G = m2mul(mR(n0[k], n1[k], S[k].R), G);
			}
			G = m2mul(mT(bfd), G);
			if (!haveA || fabs(Ma.a) < 1e-6) continue;
			Ghost g; memset(&g, 0, sizeof(g));
			g.k = (float)((G.b - G.a * Ma.b / Ma.a) / f);
			g.radius = (float)(fabs(G.a / Ma.a) * ha * sc / W);
			g.clipK = (float)(G.b / f);
			g.clipR = (float)(fabs(G.a) * he * sc / W);
			if (g.radius < 0.003f) g.radius = 0.003f;
			double rr = g.radius < g.clipR ? g.radius : g.clipR; if (rr < 0.003) rr = 0.003;
			for (int c = 0; c < 3; ++c)
				g.col[c] = (float)(reflectance(n0[i], n1[i], coat, LAM[c], i) * reflectance(n0[j], n1[j], coat, LAM[c], j) / (0.04 * 0.04)
				                   * (0.02 * 0.02) / (rr * rr) * (g.radius < g.clipR ? 1.0 : (double)(g.clipR * g.clipR) / (double)(g.radius * g.radius)));
			g.strength = g.col[0] * 0.3f + g.col[1] * 0.6f + g.col[2] * 0.1f;
			if (fabs(g.k) > 6.0f || g.strength < 1e-9f) continue;
			all[na++] = g;
		}
	}
	return na;
}

/* fantasmas del perfil (como mucho MAX_GHOSTS): los puestos a mano y los mas brillantes del esquema */
static int ghostsOf(const Profile *p, float fnum, Ghost *out) {
	Ghost all[MAX_SURF * MAX_SURF / 2];
	int na = opticsGhosts(p, fnum, all);
	/* fantasmas a mano: ocupan los primeros sitios */
	int m = 0;
	const float *mg[2] = { &p->ghost_a_pos, &p->ghost_b_pos };
	for (int q = 0; q < 2; ++q) {
		float pos = mg[q][0], size = mg[q][1], gain = mg[q][2], tint = clampf(mg[q][3], 0.0f, 1.0f);
		if (gain <= 1.0e-4f || size <= 1.0e-4f) continue;
		static const float C0[3] = { 1.0f, 0.85f, 0.6f }, C1[3] = { 1.0f, 1.0f, 1.0f }, C2[3] = { 0.65f, 0.45f, 1.0f };
		Ghost g; g.k = pos; g.radius = clampf(size, 0.003f, 1.0f); g.clipK = pos; g.clipR = 10.0f; g.strength = gain;
		for (int c = 0; c < 3; ++c)
			g.col[c] = gain * (tint < 0.5f ? C0[c] + (C1[c] - C0[c]) * tint * 2.0f : C1[c] + (C2[c] - C1[c]) * (tint * 2.0f - 1.0f));
		out[m++] = g;
	}
	/* y los mas brillantes del esquema hasta MAX_GHOSTS */
	while (m < MAX_GHOSTS && na > 0) {
		int b = 0; for (int q = 1; q < na; ++q) if (all[q].strength > all[b].strength) b = q;
		out[m] = all[b]; all[b] = all[--na];
		/* ganancia: el sol de DCS es mucho menos brillante que el de verdad (miles de veces, no cientos de miles), asi que
		   los fantasmas se suben y su margen se comprime (la intensidad queda como la raiz de la fisica, con tope); los
		   muy grandes, que serian solo un velo de color sobre toda la imagen, se atenuan */
		float st = out[m].strength > 1e-9f ? out[m].strength : 1e-9f, rb = out[m].radius / 0.15f;
		float gk = 5.0f / sqrtf(st) / (1.0f + rb * rb);
		gk /= 1.0f + st * gk / 2.0f;
		for (int c = 0; c < 3; ++c) out[m].col[c] *= gk;
		++m;
	}
	return m;
}

/* parametros de los destellos (cbuffer b1, 136 floats): cabecera y fantasmas del perfil en uso; en una mezcla de
   perfiles, los del anterior se apagan en la primera mitad y los del nuevo se encienden en la segunda */
#define FLARE_FLOATS 136
static void flareParams(float *F) {
	memset(F, 0, FLARE_FLOATS * sizeof(float));
	const Profile *p = &g_prof[g_curProf];
	float t = blendT(), fade = 1.0f;
	if (t < 1.0f) { if (t < 0.5f) { p = &g_prof[g_profFrom]; fade = 1.0f - 2.0f * t; } else fade = 2.0f * t - 1.0f; }
	float fn = fEffOf(p);
	float st = log2f(fn / p->fopen); if (st < 0) st = 0;
	Ghost g[MAX_GHOSTS];
	int n = (p->ghosts * g_cfg.flare > 1.0e-4f) ? ghostsOf(p, fn, g) : 0;
	F[0] = (float)n;
	F[1] = clampf(p->streak_tint, 0.0f, 1.0f);
	F[2] = p->veil * g_cfg.flare * fade;
	/* la estrella sale con laminas rectas: crece al cerrar el diafragma */
	float straight = 1.0f - (p->roundness + (1.0f - p->roundness) * p->open_round * clampf(1.0f - st, 0.0f, 1.0f));
	F[3] = (p->blades >= 3.0f) ? p->star * g_cfg.flare * fade * clampf(straight + 0.15f * st, 0.0f, 1.5f) : 0.0f;
	F[4] = 0.05f * (1.0f + 0.5f * st);								/* largo de las puntas (fraccion del ancho) */
	F[5] = p->squeeze > 1.01f ? p->squeeze : 1.0f;					/* anamorfico: fantasmas alargados en horizontal */
	for (int k = 0; k < n; ++k) {
		F[8 + k * 4] = g[k].k; F[9 + k * 4] = g[k].radius; F[10 + k * 4] = g[k].clipK; F[11 + k * 4] = g[k].clipR;
		F[72 + k * 4] = g[k].col[0] * fade; F[73 + k * 4] = g[k].col[1] * fade; F[74 + k * 4] = g[k].col[2] * fade;
	}
}

/* cambia de perfil; con secs > 0, mezclando el anterior con el nuevo */
static void profileTo(int i, float secs) {
	if (i < 0 || i >= g_nprof || i == g_curProf) return;
	if (secs > 0.01f) { g_profFrom = g_curProf; g_blendT0 = secsNow(); g_blendDur = secs; } else g_profFrom = -1;
	g_curProf = i;
}

/* ----- aviso en pantalla (lo dibuja PS_Composite; solo ASCII imprimible, 64 caracteres) ----- */
static char g_osdText[65];
static double g_osdT0, g_osdDur;
static void osdText(const char *t, float secs) {
	EnterCriticalSection(&g_cs);
	int n = 0;
	for (const unsigned char *q = (const unsigned char *)t; *q && n < 64; ++q) {
		if (*q >= 0x80) {			/* UTF-8: vocales con acento y enie a su letra sin acento; lo demas, '?' */
			if (*q == 0xC3 && q[1]) {
				static const char *from = "\xa1\xa9\xad\xb3\xba\xbc\xb1\x81\x89\x8d\x93\x9a\x9c\x91", *to = "aeiouunAEIOUUN";
				const char *f = strchr(from, (char)q[1]);
				g_osdText[n++] = f ? to[f - from] : '?';
				++q;
			} else if (*q >= 0xC0) g_osdText[n++] = '?';
			continue;
		}
		g_osdText[n++] = (*q >= 32 && *q <= 126) ? (char)*q : ' ';
	}
	g_osdText[n] = 0;
	g_osdT0 = secsNow(); g_osdDur = secs > 0.2f ? secs : 0.2f;
	LeaveCriticalSection(&g_cs);
}
static void osdShow(const char *fmt, ...) {
	if (!g_cfg.osd) return;
	char b[128]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof(b), fmt, ap); va_end(ap);
	osdText(b, 2.5f);
}
/* avisos de la lente (teclas y API): perfil y numero f */
static void osdLens(void) {
	osdShow("%s  f/%.1f", g_prof[g_curProf].name, (double)fEff());
}

static void logLens(const char *why) {
	const Profile *p = &g_prof[g_curProf];
	slog("%s: perfil '%s' (%d/%d) a f/%.1f (plena apertura f/%.1f)", why, p->name, g_curProf + 1, g_nprof, fEffOf(p), p->fopen);	/* el de esta lente, no el de mitad de una mezcla */
	Ghost g[MAX_GHOSTS];
	int n = ghostsOf(p, fEffOf(p), g);
	if (n > 0) slog("  esquema optico %d, tratamiento %d: %d fantasmas; el mas brillante en %.2f x la posicion de la luz, radio %.3f del ancho",
	                (int)(p->optics + 0.5f), (int)(p->coating + 0.5f), n, g[0].k, g[0].radius);
}

/* ------------------------------------------------------------------------- */
/* Estado de Direct3D                                                          */
/* ------------------------------------------------------------------------- */
static ID3D11Device *g_dev;
static ID3D11DeviceContext *g_imm;
static UINT g_scW, g_scH;

/* profundidad de la escena (la ultima vista en este fotograma) */
static ID3D11Resource *g_depthRes;
static DXGI_FORMAT g_depthFmt;
static UINT g_depthMs;

/* recursos propios */
static ID3D11Resource *g_hdrRes;			/* imagen HDR del tone mapping (sin referencia propia: solo para comparar) */
static ID3D11RenderTargetView *g_hdrRtv;
static ID3D11Resource *g_depthSrvRes;
static ID3D11ShaderResourceView *g_depthSrv, *g_stencilSrv;
static ID3D11Texture2D *g_color; static ID3D11ShaderResourceView *g_colorSrv;
static ID3D11Texture2D *g_half; static ID3D11ShaderResourceView *g_halfSrv; static ID3D11UnorderedAccessView *g_halfUav;
static ID3D11Texture2D *g_bokeh; static ID3D11ShaderResourceView *g_bokehSrv; static ID3D11UnorderedAccessView *g_bokehUav;
static ID3D11Texture2D *g_bokeh2; static ID3D11ShaderResourceView *g_bokeh2Srv; static ID3D11UnorderedAccessView *g_bokeh2Uav;
static ID3D11Texture2D *g_near, *g_near2; static ID3D11ShaderResourceView *g_nearSrv, *g_near2Srv; static ID3D11UnorderedAccessView *g_nearUav, *g_near2Uav;	/* primer plano */
/* piramides (GenerateMips) de las capas de detras, de delante y de lo que no esta delante */
static ID3D11Texture2D *g_pyr[4]; static ID3D11ShaderResourceView *g_pyrSrv[4]; static ID3D11UnorderedAccessView *g_pyrUav[4];
static ID3D11Texture2D *g_tile[2]; static ID3D11ShaderResourceView *g_tileSrv[2]; static ID3D11UnorderedAccessView *g_tileUav[2];	/* mosaicos */
static ID3D11Texture2D *g_fl1, *g_fl2, *g_fl3; static ID3D11ShaderResourceView *g_fl1Srv, *g_fl2Srv, *g_fl3Srv; static ID3D11UnorderedAccessView *g_fl1Uav, *g_fl2Uav, *g_fl3Uav;	/* destellos */
static ID3D11Buffer *g_state; static ID3D11ShaderResourceView *g_stateSrv; static ID3D11UnorderedAccessView *g_stateUav;
static ID3D11Buffer *g_params, *g_flareCb;
static ID3D11BlendState *g_bsAdd;
/* luces salpicadas: mosaicos de 8x8 (luz elegida y posicion) y la imagen de los discos (media resolucion) */
static ID3D11Texture2D *g_sprT[2], *g_spr; static ID3D11ShaderResourceView *g_sprTSrv[2], *g_sprSrv; static ID3D11UnorderedAccessView *g_sprTUav[2]; static ID3D11RenderTargetView *g_sprRtv;
/* historial: dos juegos (anterior / actual) de A, B (color) y sus profundidades */
static ID3D11Texture2D *g_hist[2][3]; static ID3D11ShaderResourceView *g_histSrv[2][3]; static ID3D11UnorderedAccessView *g_histUav[2][3];
static int g_histCur, g_histReset = 1;
static ID3D11ComputeShader *g_csHist, *g_csHistStat;
static ID3D11ComputeShader *g_csSprPick; static ID3D11VertexShader *g_vsSpr; static ID3D11PixelShader *g_psSpr;
static ID3D11Buffer *g_stateRead;
static ID3D11SamplerState *g_samp;
static ID3D11RasterizerState *g_rs;
static ID3D11DepthStencilState *g_dss;
static ID3D11BlendState *g_bs;
static UINT g_resW, g_resH;
static DXGI_FORMAT g_resFmt;

static ID3D11ComputeShader *g_csFocus, *g_csDown, *g_csPre, *g_csTileMax, *g_csTileDilate, *g_csBokeh, *g_csFilter, *g_csBright, *g_csStreak, *g_csGBlur, *g_csSunReduce;
static ID3D11VertexShader *g_vsFull;
static ID3D11PixelShader *g_psComp;
static UINT g_shMs = 0;		/* MSAA con el que se compilaron los shaders (0 = sin compilar) */
static int g_shTranspose = -1;
static int g_shBroken;			/* error de compilacion: no se reintenta hasta recargar */

/* coste en la GPU */
#define QN 4
static ID3D11Query *g_qDis[QN], *g_qBeg[QN], *g_qEnd[QN];
static int g_qUsed[QN], g_qNext;
static double g_gpuMsSum; static int g_gpuMsN;
/* medicion por pasos (v0.10.9): marcas intermedias; un paso que no se ejecuta deja su marca sin poner */
#define QM 5
static ID3D11Query *g_qMid[QN][QM];
static int g_qMask[QN];
static double g_gpuStep[QM + 1];
/* prueba de coste (debug = 5, v0.10.12): cada 10 s cambia que parte del desenfoque se calcula y el registro dice cual */
static int g_bench;
static const char *g_benchName[4] = { "todo", "sin el fondo", "sin el primer plano", "sin fondo ni primer plano" };
static const char *g_gpuStepName[QM + 1] = { "preparacion", "capas", "desenfoque", "filtro", "destellos", "composicion" };
#define QMARK(k) do { if (useQ && g_qMid[qi][k]) { ID3D11DeviceContext_End(c, (ID3D11Asynchronous *)g_qMid[qi][k]); qmask |= 1 << (k); } } while (0)

/* contadores */
static volatile LONG g_frames, g_toneSeen, g_runs, g_skipNoDepth, g_skipNoView, g_skipErr;
/* lo mismo sin poner a cero (para el aviso de que no funciona, v0.11.1) y fotogramas con la escena 3D de DCS */
static volatile LONG g_hTone, g_hRuns, g_hNoDepth, g_hNoView, g_hErr, g_hScene;
static int g_sceneFrame;
static int g_ranThisFrame;
static int g_lutThisFrame, g_lutPrevFrame;	/* se vio el tone mapping con LUT en este fotograma / en el anterior */
static LARGE_INTEGER g_qpf, g_lastRun;
static int g_broken;	/* fallo grave: efecto apagado hasta recargar */

/* ------------------------------------------------------------------------- */
/* Compilacion de los shaders (d3dcompiler_47.dll de Windows)                   */
/* ------------------------------------------------------------------------- */
typedef HRESULT (WINAPI *PFN_D3DCompile)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO *, ID3DInclude *, LPCSTR, LPCSTR, UINT, UINT,
                                          ID3DBlob **, ID3DBlob **);
static PFN_D3DCompile p_D3DCompile;

static char *readFileW(const wchar_t *p, size_t *n) {
	FILE *f = _wfopen(p, L"rb"); if (!f) return NULL;
	fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET);
	if (l <= 0) { fclose(f); return NULL; }
	char *b = (char *)malloc((size_t)l + 1); if (!b) { fclose(f); return NULL; }
	*n = fread(b, 1, (size_t)l, f); b[*n] = 0; fclose(f);
	return b;
}

static ID3DBlob *compileOne(const char *src, size_t n, const char *entry, const char *target, UINT ms, int transpose) {
	char msS[8]; snprintf(msS, sizeof(msS), "%u", ms);
	D3D_SHADER_MACRO defs[3] = { { "MSAA_SAMPLES", msS }, { NULL, NULL }, { NULL, NULL } };
	if (transpose) { defs[1].Name = "C6_TRANSPOSE"; defs[1].Definition = "1"; }
	ID3DBlob *code = NULL, *err = NULL;
	HRESULT hr = p_D3DCompile(src, n, "lensdof.hlsl", defs, NULL, entry, target, (1 << 15) | (1 << 13) /* OPTIMIZATION_LEVEL3 | IEEE_STRICTNESS */, 0, &code, &err);
	if (err) {
		/* los avisos (p. ej. groupshared en VS/PS, que se ignora) solo se apuntan si ademas hay error */
		const char *msg = (const char *)ID3D10Blob_GetBufferPointer(err);
		if (FAILED(hr) && msg && *msg) slog("compilacion %s: %s", entry, msg);
		ID3D10Blob_Release(err);
	}
	if (FAILED(hr)) { SAFE_RELEASE(code); slog("compilacion %s: error 0x%08lx", entry, (unsigned long)hr); return NULL; }
	return code;
}

static void releaseShaders(void) {
	SAFE_RELEASE(g_csFocus); SAFE_RELEASE(g_csDown); SAFE_RELEASE(g_csPre); SAFE_RELEASE(g_csTileMax); SAFE_RELEASE(g_csTileDilate); SAFE_RELEASE(g_csBokeh); SAFE_RELEASE(g_csFilter); SAFE_RELEASE(g_csBright); SAFE_RELEASE(g_csStreak); SAFE_RELEASE(g_csGBlur); SAFE_RELEASE(g_csSunReduce); SAFE_RELEASE(g_vsFull); SAFE_RELEASE(g_psComp); SAFE_RELEASE(g_csHist); SAFE_RELEASE(g_csHistStat); SAFE_RELEASE(g_csSprPick); SAFE_RELEASE(g_vsSpr); SAFE_RELEASE(g_psSpr);
	g_shMs = 0;
}

static int buildShaders(UINT ms) {
	releaseShaders();
	if (!p_D3DCompile) {
		HMODULE h = LoadLibraryW(L"d3dcompiler_47.dll");
		if (h) p_D3DCompile = (PFN_D3DCompile)(void *)GetProcAddress(h, "D3DCompile");
		if (!p_D3DCompile) { g_shBroken = 1; slog("no se encuentra d3dcompiler_47.dll: efecto desactivado"); return 0; }
	}
	wchar_t p[MAX_PATH]; swprintf(p, MAX_PATH, L"%ls\\lensdof.hlsl", g_dir);
	size_t n = 0; char *src = readFileW(p, &n);
	if (!src) { g_shBroken = 1; slog("no se puede leer lensdof.hlsl: efecto desactivado (reinstala el mod o pulsa Ctrl+Mayus+F10)"); return 0; }
	LARGE_INTEGER t0, t1; QueryPerformanceCounter(&t0);
	ID3DBlob *b;
	int ok = 1;
	HRESULT hr;
#define MKCS(VAR, ENTRY) b = compileOne(src, n, ENTRY, "cs_5_0", ms, g_cfg.transpose); \
	if (b) { hr = ID3D11Device_CreateComputeShader(g_dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &VAR); \
	         if (FAILED(hr)) { slog("CreateComputeShader %s: 0x%08lx", ENTRY, (unsigned long)hr); ok = 0; } ID3D10Blob_Release(b); } else ok = 0;
	MKCS(g_csFocus, "CS_Focus")
	MKCS(g_csDown, "CS_Down")
	MKCS(g_csPre, "CS_Pre")
	MKCS(g_csTileMax, "CS_TileMax")
	MKCS(g_csTileDilate, "CS_TileDilate")
	MKCS(g_csBokeh, "CS_Bokeh")
	MKCS(g_csFilter, "CS_Filter")
	MKCS(g_csSprPick, "CS_SprPick")
	MKCS(g_csHist, "CS_Hist")
	MKCS(g_csHistStat, "CS_HistStat")
	MKCS(g_csBright, "CS_Bright")
	MKCS(g_csStreak, "CS_Streak")
	MKCS(g_csGBlur, "CS_GBlur")
	MKCS(g_csSunReduce, "CS_SunReduce")
#undef MKCS
	b = compileOne(src, n, "VS_Full", "vs_5_0", ms, g_cfg.transpose);
	if (b) { hr = ID3D11Device_CreateVertexShader(g_dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &g_vsFull);
	         if (FAILED(hr)) ok = 0;
	         ID3D10Blob_Release(b); } else ok = 0;
	b = compileOne(src, n, "PS_Composite", "ps_5_0", ms, g_cfg.transpose);
	if (b) { hr = ID3D11Device_CreatePixelShader(g_dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &g_psComp);
	         if (FAILED(hr)) ok = 0;
	         ID3D10Blob_Release(b); } else ok = 0;
	b = compileOne(src, n, "VS_Spr", "vs_5_0", ms, g_cfg.transpose);
	if (b) { hr = ID3D11Device_CreateVertexShader(g_dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &g_vsSpr);
	         if (FAILED(hr)) ok = 0;
	         ID3D10Blob_Release(b); } else ok = 0;
	b = compileOne(src, n, "PS_Spr", "ps_5_0", ms, g_cfg.transpose);
	if (b) { hr = ID3D11Device_CreatePixelShader(g_dev, ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(b), NULL, &g_psSpr);
	         if (FAILED(hr)) ok = 0;
	         ID3D10Blob_Release(b); } else ok = 0;
	free(src);
	QueryPerformanceCounter(&t1);
	if (!ok) { releaseShaders(); g_shBroken = 1; slog("shaders con errores: efecto desactivado (corrige lensdof.hlsl y pulsa Ctrl+Mayus+F10)"); return 0; }
	g_shMs = ms; g_shTranspose = g_cfg.transpose; g_shBroken = 0;
	slog("shaders compilados (MSAA %u%s) en %.0f ms", ms, g_cfg.transpose ? ", traspuestos" : "",
	     (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)g_qpf.QuadPart);
	return 1;
}

/* ------------------------------------------------------------------------- */
/* Recursos propios                                                            */
/* ------------------------------------------------------------------------- */
static void releaseSized(void) {
	SAFE_RELEASE(g_colorSrv); SAFE_RELEASE(g_color);
	SAFE_RELEASE(g_halfSrv); SAFE_RELEASE(g_halfUav); SAFE_RELEASE(g_half);
	SAFE_RELEASE(g_bokehSrv); SAFE_RELEASE(g_bokehUav); SAFE_RELEASE(g_bokeh);
	SAFE_RELEASE(g_bokeh2Srv); SAFE_RELEASE(g_bokeh2Uav); SAFE_RELEASE(g_bokeh2);
	SAFE_RELEASE(g_nearSrv); SAFE_RELEASE(g_nearUav); SAFE_RELEASE(g_near); SAFE_RELEASE(g_near2Srv); SAFE_RELEASE(g_near2Uav); SAFE_RELEASE(g_near2);
	for (int i = 0; i < 2; i++) { SAFE_RELEASE(g_sprTSrv[i]); SAFE_RELEASE(g_sprTUav[i]); SAFE_RELEASE(g_sprT[i]); }
	SAFE_RELEASE(g_sprSrv); SAFE_RELEASE(g_sprRtv); SAFE_RELEASE(g_spr);
	for (int i = 0; i < 2; i++) for (int j = 0; j < 3; j++) { SAFE_RELEASE(g_histSrv[i][j]); SAFE_RELEASE(g_histUav[i][j]); SAFE_RELEASE(g_hist[i][j]); }
	for (int i = 0; i < 4; i++) { SAFE_RELEASE(g_pyrSrv[i]); SAFE_RELEASE(g_pyrUav[i]); SAFE_RELEASE(g_pyr[i]); }
	for (int i = 0; i < 2; i++) { SAFE_RELEASE(g_tileSrv[i]); SAFE_RELEASE(g_tileUav[i]); SAFE_RELEASE(g_tile[i]); }
	SAFE_RELEASE(g_fl1Srv); SAFE_RELEASE(g_fl1Uav); SAFE_RELEASE(g_fl1); SAFE_RELEASE(g_fl2Srv); SAFE_RELEASE(g_fl2Uav); SAFE_RELEASE(g_fl2); SAFE_RELEASE(g_fl3Srv); SAFE_RELEASE(g_fl3Uav); SAFE_RELEASE(g_fl3);
	g_resW = g_resH = 0;
}

static ID3D11Texture2D *mkTex(UINT w, UINT h, DXGI_FORMAT f, UINT bind) {
	D3D11_TEXTURE2D_DESC d; memset(&d, 0, sizeof(d));
	d.Width = w; d.Height = h; d.MipLevels = 1; d.ArraySize = 1; d.Format = f;
	d.SampleDesc.Count = 1; d.Usage = D3D11_USAGE_DEFAULT; d.BindFlags = bind;
	ID3D11Texture2D *t = NULL;
	HRESULT hr = ID3D11Device_CreateTexture2D(g_dev, &d, NULL, &t);
	if (FAILED(hr)) { slog("CreateTexture2D %ux%u: 0x%08lx", w, h, (unsigned long)hr); return NULL; }
	return t;
}

/* textura de media resolucion con todos sus niveles de detalle (GenerateMips); la UAV es la del nivel 0 */
static int mkPyr(UINT w, UINT h, ID3D11Texture2D **t, ID3D11ShaderResourceView **srv, ID3D11UnorderedAccessView **uav) {
	D3D11_TEXTURE2D_DESC d; memset(&d, 0, sizeof(d));
	d.Width = w; d.Height = h; d.MipLevels = 0; d.ArraySize = 1; d.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
	d.SampleDesc.Count = 1; d.Usage = D3D11_USAGE_DEFAULT;
	d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_RENDER_TARGET;
	d.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
	HRESULT hr = ID3D11Device_CreateTexture2D(g_dev, &d, NULL, t);
	if (FAILED(hr)) { slog("CreateTexture2D (piramide) %ux%u: 0x%08lx", w, h, (unsigned long)hr); return 0; }
	D3D11_UNORDERED_ACCESS_VIEW_DESC u; memset(&u, 0, sizeof(u));
	u.Format = DXGI_FORMAT_R16G16B16A16_FLOAT; u.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D; u.Texture2D.MipSlice = 0;
	if (FAILED(ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)*t, NULL, srv))) return 0;
	if (FAILED(ID3D11Device_CreateUnorderedAccessView(g_dev, (ID3D11Resource *)*t, &u, uav))) return 0;
	return 1;
}

static int buildSized(UINT w, UINT h, DXGI_FORMAT hdrFmt) {
	releaseSized();
	UINT hw = (w + 1) / 2, hh = (h + 1) / 2;
	(void)hdrFmt;
	g_color = mkTex(w, h, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE);
	g_half = mkTex(hw, hh, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
	g_bokeh = mkTex(hw, hh, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
	g_bokeh2 = mkTex(hw, hh, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
	g_fl1 = mkTex(hw, hh, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
	g_fl2 = mkTex(hw, hh, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
	g_fl3 = mkTex(hw, hh, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
	if (!g_color || !g_half || !g_bokeh || !g_bokeh2 || !g_fl1 || !g_fl2 || !g_fl3) { releaseSized(); return 0; }
	HRESULT hr = S_OK;
	hr |= ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)g_color, NULL, &g_colorSrv);
	hr |= ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)g_half, NULL, &g_halfSrv);
	hr |= ID3D11Device_CreateUnorderedAccessView(g_dev, (ID3D11Resource *)g_half, NULL, &g_halfUav);
	hr |= ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)g_bokeh, NULL, &g_bokehSrv);
	hr |= ID3D11Device_CreateUnorderedAccessView(g_dev, (ID3D11Resource *)g_bokeh, NULL, &g_bokehUav);
	hr |= ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)g_bokeh2, NULL, &g_bokeh2Srv);
	hr |= ID3D11Device_CreateUnorderedAccessView(g_dev, (ID3D11Resource *)g_bokeh2, NULL, &g_bokeh2Uav);
	hr |= ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)g_fl1, NULL, &g_fl1Srv);
	hr |= ID3D11Device_CreateUnorderedAccessView(g_dev, (ID3D11Resource *)g_fl1, NULL, &g_fl1Uav);
	hr |= ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)g_fl2, NULL, &g_fl2Srv);
	hr |= ID3D11Device_CreateUnorderedAccessView(g_dev, (ID3D11Resource *)g_fl2, NULL, &g_fl2Uav);
	hr |= ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)g_fl3, NULL, &g_fl3Srv);
	hr |= ID3D11Device_CreateUnorderedAccessView(g_dev, (ID3D11Resource *)g_fl3, NULL, &g_fl3Uav);
	if (FAILED(hr)) { slog("vistas de los recursos propios: error"); releaseSized(); return 0; }
	g_near = mkTex(hw, hh, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
	g_near2 = mkTex(hw, hh, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
	UINT tw = (hw + 15) / 16, th = (hh + 15) / 16;
	g_tile[0] = mkTex(tw, th, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
	g_tile[1] = mkTex(tw, th, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
	if (!g_near || !g_near2 || !g_tile[0] || !g_tile[1]) { releaseSized(); return 0; }
	hr |= ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)g_near, NULL, &g_nearSrv);
	hr |= ID3D11Device_CreateUnorderedAccessView(g_dev, (ID3D11Resource *)g_near, NULL, &g_nearUav);
	hr |= ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)g_near2, NULL, &g_near2Srv);
	hr |= ID3D11Device_CreateUnorderedAccessView(g_dev, (ID3D11Resource *)g_near2, NULL, &g_near2Uav);
	for (int i = 0; i < 2; i++) {
		hr |= ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)g_tile[i], NULL, &g_tileSrv[i]);
		hr |= ID3D11Device_CreateUnorderedAccessView(g_dev, (ID3D11Resource *)g_tile[i], NULL, &g_tileUav[i]);
	}
	if (FAILED(hr)) { slog("vistas de los recursos propios: error"); releaseSized(); return 0; }
	for (int i = 0; i < 4; i++) if (!mkPyr(hw, hh, &g_pyr[i], &g_pyrSrv[i], &g_pyrUav[i])) { slog("piramides: error"); releaseSized(); return 0; }
	{	/* luces salpicadas */
		UINT sw = (hw + 7) / 8, sh = (hh + 7) / 8;
		HRESULT h2 = S_OK;
		for (int i = 0; i < 2; i++) {
			g_sprT[i] = mkTex(sw, sh, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
			if (!g_sprT[i]) { releaseSized(); return 0; }
			h2 |= ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)g_sprT[i], NULL, &g_sprTSrv[i]);
			h2 |= ID3D11Device_CreateUnorderedAccessView(g_dev, (ID3D11Resource *)g_sprT[i], NULL, &g_sprTUav[i]);
		}
		g_spr = mkTex(hw, hh, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
		if (!g_spr) { releaseSized(); return 0; }
		h2 |= ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)g_spr, NULL, &g_sprSrv);
		h2 |= ID3D11Device_CreateRenderTargetView(g_dev, (ID3D11Resource *)g_spr, NULL, &g_sprRtv);
		if (FAILED(h2)) { slog("luces salpicadas: error al crear los recursos"); releaseSized(); return 0; }
	}
	{	/* historial */
		HRESULT h3 = S_OK;
		for (int i = 0; i < 2; i++) for (int j = 0; j < 3; j++) {
			g_hist[i][j] = mkTex(hw, hh, j < 2 ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R32G32_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
			if (!g_hist[i][j]) { releaseSized(); return 0; }
			h3 |= ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)g_hist[i][j], NULL, &g_histSrv[i][j]);
			h3 |= ID3D11Device_CreateUnorderedAccessView(g_dev, (ID3D11Resource *)g_hist[i][j], NULL, &g_histUav[i][j]);
		}
		if (FAILED(h3)) { slog("historial: error al crear los recursos"); releaseSized(); return 0; }
		g_histReset = 1;
	}
	g_resW = w; g_resH = h; g_resFmt = hdrFmt;
	slog("recursos propios: %ux%u (media %ux%u), formato HDR %d", w, h, hw, hh, (int)hdrFmt);
	return 1;
}

static int g_fixedOk;
static int buildFixed1(void);
static int buildFixed(void) {
	if (g_fixedOk) return 1;
	if (g_params) return 0;		/* ya se intento y algo fallo: no se repite a medias */
	g_fixedOk = buildFixed1();
	if (!g_fixedOk) slog("recursos fijos: error al crearlos; efecto desactivado");
	return g_fixedOk;
}
static int buildFixed1(void) {
	D3D11_BUFFER_DESC bd; memset(&bd, 0, sizeof(bd));
	bd.ByteWidth = 272; bd.Usage = D3D11_USAGE_DEFAULT; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	if (FAILED(ID3D11Device_CreateBuffer(g_dev, &bd, NULL, &g_params))) return 0;
	bd.ByteWidth = FLARE_FLOATS * 4;
	if (FAILED(ID3D11Device_CreateBuffer(g_dev, &bd, NULL, &g_flareCb))) return 0;
	float zero[32] = {0};
	memset(&bd, 0, sizeof(bd));
	bd.ByteWidth = 128; bd.Usage = D3D11_USAGE_DEFAULT;
	bd.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
	/* bufer tipado R32_FLOAT (32 valores): leer un UAV tipado en D3D11 solo esta garantizado con formatos de 32 bits de un canal */
	D3D11_SUBRESOURCE_DATA sd = { zero, 0, 0 };
	if (FAILED(ID3D11Device_CreateBuffer(g_dev, &bd, &sd, &g_state))) return 0;
	D3D11_SHADER_RESOURCE_VIEW_DESC svd; memset(&svd, 0, sizeof(svd));
	svd.Format = DXGI_FORMAT_R32_FLOAT; svd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER; svd.Buffer.FirstElement = 0; svd.Buffer.NumElements = 32;
	if (FAILED(ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)g_state, &svd, &g_stateSrv))) return 0;
	D3D11_UNORDERED_ACCESS_VIEW_DESC uvd; memset(&uvd, 0, sizeof(uvd));
	uvd.Format = DXGI_FORMAT_R32_FLOAT; uvd.ViewDimension = D3D11_UAV_DIMENSION_BUFFER; uvd.Buffer.FirstElement = 0; uvd.Buffer.NumElements = 32;
	if (FAILED(ID3D11Device_CreateUnorderedAccessView(g_dev, (ID3D11Resource *)g_state, &uvd, &g_stateUav))) return 0;
	D3D11_SAMPLER_DESC sm; memset(&sm, 0, sizeof(sm));
	sm.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; sm.AddressU = sm.AddressV = sm.AddressW = D3D11_TEXTURE_ADDRESS_MIRROR;
	sm.MaxLOD = D3D11_FLOAT32_MAX; sm.ComparisonFunc = D3D11_COMPARISON_NEVER;
	if (FAILED(ID3D11Device_CreateSamplerState(g_dev, &sm, &g_samp))) return 0;
	D3D11_RASTERIZER_DESC rd; memset(&rd, 0, sizeof(rd));
	rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE; rd.DepthClipEnable = TRUE;
	if (FAILED(ID3D11Device_CreateRasterizerState(g_dev, &rd, &g_rs))) return 0;
	D3D11_DEPTH_STENCIL_DESC dd; memset(&dd, 0, sizeof(dd));
	dd.DepthEnable = FALSE; dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO; dd.DepthFunc = D3D11_COMPARISON_ALWAYS;
	if (FAILED(ID3D11Device_CreateDepthStencilState(g_dev, &dd, &g_dss))) return 0;
	D3D11_BLEND_DESC bl; memset(&bl, 0, sizeof(bl));
	bl.RenderTarget[0].BlendEnable = FALSE; bl.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
	if (FAILED(ID3D11Device_CreateBlendState(g_dev, &bl, &g_bs))) return 0;
	bl.RenderTarget[0].BlendEnable = TRUE;		/* suma (luces salpicadas) */
	bl.RenderTarget[0].SrcBlend = bl.RenderTarget[0].DestBlend = bl.RenderTarget[0].SrcBlendAlpha = bl.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
	bl.RenderTarget[0].BlendOp = bl.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
	if (FAILED(ID3D11Device_CreateBlendState(g_dev, &bl, &g_bsAdd))) return 0;
	for (int i = 0; i < QN; i++) {
		D3D11_QUERY_DESC q = { D3D11_QUERY_TIMESTAMP_DISJOINT, 0 };
		ID3D11Device_CreateQuery(g_dev, &q, &g_qDis[i]);
		q.Query = D3D11_QUERY_TIMESTAMP;
		ID3D11Device_CreateQuery(g_dev, &q, &g_qBeg[i]);
		ID3D11Device_CreateQuery(g_dev, &q, &g_qEnd[i]);
		for (int k = 0; k < QM; k++) ID3D11Device_CreateQuery(g_dev, &q, &g_qMid[i][k]);
	}
	memset(&bd, 0, sizeof(bd));
	bd.ByteWidth = 128; bd.Usage = D3D11_USAGE_STAGING; bd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	if (FAILED(ID3D11Device_CreateBuffer(g_dev, &bd, NULL, &g_stateRead))) g_stateRead = NULL;
	return 1;
}

/* vista de lectura de la profundidad de la escena */
static int buildDepthSrv(void) {
	if (g_depthSrv && g_depthSrvRes == g_depthRes) return 1;
	SAFE_RELEASE(g_depthSrv); SAFE_RELEASE(g_stencilSrv); SAFE_RELEASE(g_depthSrvRes);
	D3D11_SHADER_RESOURCE_VIEW_DESC v; memset(&v, 0, sizeof(v));
	switch (g_depthFmt) {
	case DXGI_FORMAT_R32G8X24_TYPELESS: case DXGI_FORMAT_D32_FLOAT_S8X24_UINT: v.Format = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS; break;
	case DXGI_FORMAT_R32_TYPELESS: case DXGI_FORMAT_D32_FLOAT: v.Format = DXGI_FORMAT_R32_FLOAT; break;
	case DXGI_FORMAT_R24G8_TYPELESS: case DXGI_FORMAT_D24_UNORM_S8_UINT: v.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS; break;
	default: slog("profundidad con formato %d no admitido", (int)g_depthFmt); return 0;
	}
	if (g_depthMs > 1) v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DMS;
	else { v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D; v.Texture2D.MipLevels = 1; }
	HRESULT hr = ID3D11Device_CreateShaderResourceView(g_dev, g_depthRes, &v, &g_depthSrv);
	if (FAILED(hr)) { slog("vista de la profundidad: 0x%08lx", (unsigned long)hr); return 0; }
	/* stencil (tipo de superficie: modelos) en la misma textura, si la tiene */
	SAFE_RELEASE(g_stencilSrv);
	DXGI_FORMAT sf = DXGI_FORMAT_UNKNOWN;
	if (g_depthFmt == DXGI_FORMAT_R32G8X24_TYPELESS || g_depthFmt == DXGI_FORMAT_D32_FLOAT_S8X24_UINT) sf = DXGI_FORMAT_X32_TYPELESS_G8X24_UINT;
	else if (g_depthFmt == DXGI_FORMAT_R24G8_TYPELESS || g_depthFmt == DXGI_FORMAT_D24_UNORM_S8_UINT) sf = DXGI_FORMAT_X24_TYPELESS_G8_UINT;
	if (sf != DXGI_FORMAT_UNKNOWN) {
		v.Format = sf;
		if (FAILED(ID3D11Device_CreateShaderResourceView(g_dev, g_depthRes, &v, &g_stencilSrv))) { g_stencilSrv = NULL; slog("sin vista del stencil: enfoque al centro"); }
	}
	g_depthSrvRes = g_depthRes; ID3D11Resource_AddRef(g_depthSrvRes);
	slog("profundidad: recurso %p formato %d MSAA %u, stencil %s", (void *)g_depthRes, (int)g_depthFmt, g_depthMs, g_stencilSrv ? "si" : "no");
	return 1;
}

static int buildHdrRtv(ID3D11Resource *hdr, DXGI_FORMAT fmt, UINT ms) {
	if (g_hdrRtv && g_hdrRes == hdr) return 1;
	SAFE_RELEASE(g_hdrRtv);
	D3D11_RENDER_TARGET_VIEW_DESC v; memset(&v, 0, sizeof(v));
	v.Format = fmt;
	v.ViewDimension = ms > 1 ? D3D11_RTV_DIMENSION_TEXTURE2DMS : D3D11_RTV_DIMENSION_TEXTURE2D;
	HRESULT hr = ID3D11Device_CreateRenderTargetView(g_dev, hdr, &v, &g_hdrRtv);
	if (FAILED(hr)) { slog("vista de escritura de la imagen HDR: 0x%08lx", (unsigned long)hr); g_hdrRes = NULL; return 0; }
	g_hdrRes = hdr;
	return 1;
}

/* ------------------------------------------------------------------------- */
/* Descripcion de texturas                                                     */
/* ------------------------------------------------------------------------- */
static int texDesc(ID3D11Resource *r, D3D11_TEXTURE2D_DESC *d) {
	if (!r) return 0;
	D3D11_RESOURCE_DIMENSION dim; ID3D11Resource_GetType(r, &dim);
	if (dim != D3D11_RESOURCE_DIMENSION_TEXTURE2D) return 0;
	ID3D11Texture2D_GetDesc((ID3D11Texture2D *)r, d);
	return 1;
}

static int isHdrFmt(DXGI_FORMAT f) { return f == DXGI_FORMAT_R16G16B16A16_FLOAT || f == DXGI_FORMAT_R16G16B16A16_TYPELESS; }
static int isLdrFmt(DXGI_FORMAT f) {
	return f == DXGI_FORMAT_R8G8B8A8_UNORM || f == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || f == DXGI_FORMAT_B8G8R8A8_UNORM ||
	       f == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB || f == DXGI_FORMAT_R10G10B10A2_UNORM || f == DXGI_FORMAT_R8G8B8A8_TYPELESS;
}
static int isDepthFmt(DXGI_FORMAT f) {
	return f == DXGI_FORMAT_R32G8X24_TYPELESS || f == DXGI_FORMAT_D32_FLOAT_S8X24_UINT || f == DXGI_FORMAT_R32_TYPELESS ||
	       f == DXGI_FORMAT_D32_FLOAT;
}

/* ------------------------------------------------------------------------- */
/* Deteccion de la profundidad de la escena (OMSetRenderTargets)               */
/* ------------------------------------------------------------------------- */
#define VC 256
static void *g_vcKey[VC]; static signed char g_vcVal[VC]; static int g_vcNext;
static int viewVerdict(void *v, int (*check)(void *)) {
	for (int i = 0; i < VC; i++) if (g_vcKey[i] == v) return g_vcVal[i];
	int r = check(v);
	g_vcKey[g_vcNext] = v; g_vcVal[g_vcNext] = (signed char)r; g_vcNext = (g_vcNext + 1) % VC;
	return r;
}
static int chkRtv(void *v) {	/* 1 = imagen HDR a tamano de pantalla */
	ID3D11Resource *r = NULL; ID3D11RenderTargetView_GetResource((ID3D11RenderTargetView *)v, &r);
	D3D11_TEXTURE2D_DESC d; int ok = texDesc(r, &d) && isHdrFmt(d.Format) && d.Width == g_scW && d.Height == g_scH;
	SAFE_RELEASE(r);
	return ok;
}
static int chkDsv(void *v) {	/* 1 = profundidad D32F a tamano de pantalla */
	ID3D11Resource *r = NULL; ID3D11DepthStencilView_GetResource((ID3D11DepthStencilView *)v, &r);
	D3D11_TEXTURE2D_DESC d; int ok = texDesc(r, &d) && isDepthFmt(d.Format) && d.Width == g_scW && d.Height == g_scH;
	SAFE_RELEASE(r);
	return ok;
}

static void onSetTargets(ID3D11DeviceContext *c, UINT n, ID3D11RenderTargetView *const *rtv, ID3D11DepthStencilView *dsv) {
	if (c != g_imm || !dsv || n < 1 || !rtv || !rtv[0] || !g_scW) return;
	if (!viewVerdict(dsv, chkDsv) || !viewVerdict(rtv[0], chkRtv)) return;
	g_sceneFrame = 1;		/* DCS esta dibujando la escena 3D en este fotograma */
	ID3D11Resource *r = NULL; ID3D11DepthStencilView_GetResource(dsv, &r);
	if (!r) return;
	if (r != g_depthRes) {
		D3D11_TEXTURE2D_DESC d;
		if (texDesc(r, &d)) {
			SAFE_RELEASE(g_depthRes);
			g_depthRes = r; ID3D11Resource_AddRef(r);
			g_depthFmt = d.Format; g_depthMs = d.SampleDesc.Count;
		}
	}
	ID3D11Resource_Release(r);
}

/* ------------------------------------------------------------------------- */
/* Estado de DCS: se guarda todo lo que LensDOF toca y se devuelve igual        */
/* ------------------------------------------------------------------------- */
#define SB_CI 256
#define SB_SRV 19	/* ranuras de texturas que usa LensDOF (t0-t18) */
#define SB_UAV 8	/* ranuras UAV (u0-u7) */
typedef struct {
	ID3D11ComputeShader *cs; ID3D11ClassInstance *csCi[SB_CI]; UINT csN;
	ID3D11ShaderResourceView *csSrv[SB_SRV]; ID3D11UnorderedAccessView *csUav[SB_UAV]; ID3D11Buffer *csCb[8];
	ID3D11PixelShader *ps; ID3D11ClassInstance *psCi[SB_CI]; UINT psN;
	ID3D11ShaderResourceView *psSrv[SB_SRV]; ID3D11SamplerState *psSamp[1], *csSamp[1]; ID3D11Buffer *psCb[8];
	ID3D11VertexShader *vs; ID3D11ClassInstance *vsCi[SB_CI]; UINT vsN;
	ID3D11ShaderResourceView *vsSrv[2]; ID3D11Buffer *vsCb[2];	/* VS: t12-t13 y b0-b1 (luces salpicadas) */
	ID3D11GeometryShader *gs; ID3D11ClassInstance *gsCi[SB_CI]; UINT gsN;
	ID3D11HullShader *hs; ID3D11ClassInstance *hsCi[SB_CI]; UINT hsN;
	ID3D11DomainShader *ds; ID3D11ClassInstance *dsCi[SB_CI]; UINT dsN;
	ID3D11InputLayout *il; D3D11_PRIMITIVE_TOPOLOGY topo;
	ID3D11RasterizerState *rs; D3D11_VIEWPORT vp[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]; UINT vpN;
	ID3D11RenderTargetView *rtv[8]; ID3D11DepthStencilView *dsv;
	ID3D11DepthStencilState *dss; UINT stencilRef;
	ID3D11BlendState *bs; FLOAT bf[4]; UINT sampleMask;
} StateBlock;
static StateBlock g_sb;

static void relArr(void **a, UINT n) { for (UINT i = 0; i < n; i++) if (a[i]) { IUnknown_Release((IUnknown *)a[i]); a[i] = NULL; } }

static void stateSave(ID3D11DeviceContext *c, StateBlock *b) {
	memset(b, 0, sizeof(*b));
	b->csN = SB_CI; ID3D11DeviceContext_CSGetShader(c, &b->cs, b->csCi, &b->csN);
	ID3D11DeviceContext_CSGetShaderResources(c, 0, SB_SRV, b->csSrv);
	ID3D11DeviceContext_CSGetUnorderedAccessViews(c, 0, SB_UAV, b->csUav);
	ID3D11DeviceContext_CSGetConstantBuffers(c, 0, 8, b->csCb);
	b->psN = SB_CI; ID3D11DeviceContext_PSGetShader(c, &b->ps, b->psCi, &b->psN);
	ID3D11DeviceContext_PSGetShaderResources(c, 0, SB_SRV, b->psSrv);
	ID3D11DeviceContext_PSGetSamplers(c, 0, 1, b->psSamp);
	ID3D11DeviceContext_CSGetSamplers(c, 0, 1, b->csSamp);
	ID3D11DeviceContext_PSGetConstantBuffers(c, 0, 8, b->psCb);
	b->vsN = SB_CI; ID3D11DeviceContext_VSGetShader(c, &b->vs, b->vsCi, &b->vsN);
	ID3D11DeviceContext_VSGetShaderResources(c, 12, 2, b->vsSrv);
	ID3D11DeviceContext_VSGetConstantBuffers(c, 0, 2, b->vsCb);
	b->gsN = SB_CI; ID3D11DeviceContext_GSGetShader(c, &b->gs, b->gsCi, &b->gsN);
	b->hsN = SB_CI; ID3D11DeviceContext_HSGetShader(c, &b->hs, b->hsCi, &b->hsN);
	b->dsN = SB_CI; ID3D11DeviceContext_DSGetShader(c, &b->ds, b->dsCi, &b->dsN);
	ID3D11DeviceContext_IAGetInputLayout(c, &b->il);
	ID3D11DeviceContext_IAGetPrimitiveTopology(c, &b->topo);
	ID3D11DeviceContext_RSGetState(c, &b->rs);
	b->vpN = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE; ID3D11DeviceContext_RSGetViewports(c, &b->vpN, b->vp);
	ID3D11DeviceContext_OMGetRenderTargets(c, 8, b->rtv, &b->dsv);
	ID3D11DeviceContext_OMGetDepthStencilState(c, &b->dss, &b->stencilRef);
	ID3D11DeviceContext_OMGetBlendState(c, &b->bs, b->bf, &b->sampleMask);
}

static void stateRestore(ID3D11DeviceContext *c, StateBlock *b) {
	UINT keep[SB_UAV] = { (UINT)-1, (UINT)-1, (UINT)-1, (UINT)-1, (UINT)-1, (UINT)-1, (UINT)-1, (UINT)-1 };
	/* primero los destinos de DCS: asi la imagen HDR deja de ser destino antes de volver a ser textura de lectura */
	ID3D11DeviceContext_OMSetRenderTargets(c, 8, b->rtv, b->dsv);
	ID3D11DeviceContext_OMSetDepthStencilState(c, b->dss, b->stencilRef);
	ID3D11DeviceContext_OMSetBlendState(c, b->bs, b->bf, b->sampleMask);
	ID3D11DeviceContext_RSSetState(c, b->rs);
	ID3D11DeviceContext_RSSetViewports(c, b->vpN, b->vp);
	ID3D11DeviceContext_IASetInputLayout(c, b->il);
	ID3D11DeviceContext_IASetPrimitiveTopology(c, b->topo);
	ID3D11DeviceContext_VSSetShader(c, b->vs, b->vsCi, b->vsN);
	ID3D11DeviceContext_VSSetShaderResources(c, 12, 2, b->vsSrv);
	ID3D11DeviceContext_VSSetConstantBuffers(c, 0, 2, b->vsCb);
	ID3D11DeviceContext_GSSetShader(c, b->gs, b->gsCi, b->gsN);
	ID3D11DeviceContext_HSSetShader(c, b->hs, b->hsCi, b->hsN);
	ID3D11DeviceContext_DSSetShader(c, b->ds, b->dsCi, b->dsN);
	ID3D11DeviceContext_PSSetShader(c, b->ps, b->psCi, b->psN);
	ID3D11DeviceContext_PSSetShaderResources(c, 0, SB_SRV, b->psSrv);
	ID3D11DeviceContext_PSSetSamplers(c, 0, 1, b->psSamp);
	ID3D11DeviceContext_CSSetSamplers(c, 0, 1, b->csSamp);
	ID3D11DeviceContext_PSSetConstantBuffers(c, 0, 8, b->psCb);
	ID3D11DeviceContext_CSSetShader(c, b->cs, b->csCi, b->csN);
	ID3D11DeviceContext_CSSetShaderResources(c, 0, SB_SRV, b->csSrv);
	ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, SB_UAV, b->csUav, keep);
	ID3D11DeviceContext_CSSetConstantBuffers(c, 0, 8, b->csCb);
	/* soltar las referencias que dieron los Get */
	if (b->cs) ID3D11ComputeShader_Release(b->cs);
	if (b->ps) ID3D11PixelShader_Release(b->ps);
	if (b->vs) ID3D11VertexShader_Release(b->vs);
	if (b->gs) ID3D11GeometryShader_Release(b->gs);
	if (b->hs) ID3D11HullShader_Release(b->hs);
	if (b->ds) ID3D11DomainShader_Release(b->ds);
	relArr((void **)b->csCi, b->csN); relArr((void **)b->psCi, b->psN); relArr((void **)b->vsCi, b->vsN);
	relArr((void **)b->gsCi, b->gsN); relArr((void **)b->hsCi, b->hsN); relArr((void **)b->dsCi, b->dsN);
	relArr((void **)b->vsSrv, 2); relArr((void **)b->vsCb, 2);
	relArr((void **)b->csSrv, SB_SRV); relArr((void **)b->csUav, SB_UAV); relArr((void **)b->csCb, 8);
	relArr((void **)b->psSrv, SB_SRV); relArr((void **)b->psSamp, 1); relArr((void **)b->csSamp, 1); relArr((void **)b->psCb, 8);
	relArr((void **)b->rtv, 8);
	if (b->dsv) ID3D11DepthStencilView_Release(b->dsv);
	if (b->il) ID3D11InputLayout_Release(b->il);
	if (b->rs) ID3D11RasterizerState_Release(b->rs);
	if (b->dss) ID3D11DepthStencilState_Release(b->dss);
	if (b->bs) ID3D11BlendState_Release(b->bs);
	memset(b, 0, sizeof(*b));
}

/* lectura (sin esperar) del estado de la GPU para el registro */
static int g_readPending;
/* Punto del centro (v0.11.0): al pedirlo (Ctrl+Mayus+F6 o LensDOF.pick()) se lee el estado en la aplicacion siguiente, y
   cuando llega se apunta la distancia de lo que hay en el centro de la imagen (uState[29]) y sube g_pickSeq. Quien sigue
   el punto es Camera6DOF, que mira LensDOF.picked(). g_relSeq: Ctrl+Mayus+F5 (soltar el punto) */
static int g_pickReq;			/* 0 nada, 1 pedido, 2 lectura en camino */
static int g_pickSeq, g_relSeq;
static float g_pickDist;
static float g_lastState[32];
static int g_haveState;
static ULONGLONG g_lastRunTick;	/* ultima vez que se aplico el efecto */

static void readbackPoll(void) {
	if (!g_readPending || !g_stateRead) return;
	D3D11_MAPPED_SUBRESOURCE m;
	HRESULT hr = ID3D11DeviceContext_Map(g_imm, (ID3D11Resource *)g_stateRead, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &m);
	if (hr == S_OK) {
		memcpy(g_lastState, m.pData, sizeof(g_lastState)); ID3D11DeviceContext_Unmap(g_imm, (ID3D11Resource *)g_stateRead, 0); g_readPending = 0; g_haveState = 1;
		if (g_pickReq == 2) {
			g_pickReq = 0; g_pickDist = g_lastState[29]; g_pickSeq++;
			slog("punto del centro: %.2f m", g_pickDist);
		}
	}
}

/* ------------------------------------------------------------------------- */
/* El paso de LensDOF                                                          */
/* ------------------------------------------------------------------------- */
static void runLens(ID3D11DeviceContext *c, ID3D11ShaderResourceView *hdrSrv) {
	ID3D11Resource *hdr = NULL; ID3D11ShaderResourceView_GetResource(hdrSrv, &hdr);
	D3D11_TEXTURE2D_DESC hd;
	if (!texDesc(hdr, &hd)) { SAFE_RELEASE(hdr); return; }
	if (!g_depthRes) { InterlockedIncrement(&g_skipNoDepth); InterlockedIncrement(&g_hNoDepth); SAFE_RELEASE(hdr); return; }
	D3D11_TEXTURE2D_DESC dd; texDesc(g_depthRes, &dd);
	if (dd.Width != hd.Width || dd.Height != hd.Height || dd.SampleDesc.Count != hd.SampleDesc.Count) {
		InterlockedIncrement(&g_skipNoDepth); InterlockedIncrement(&g_hNoDepth); SAFE_RELEASE(hdr); return;
	}
	/* datos de la vista de DCS (cPerView, b7): los que DCS tenga puestos ahora */
	ID3D11Buffer *view = NULL;
	ID3D11DeviceContext_PSGetConstantBuffers(c, 7, 1, &view);
	if (!view) ID3D11DeviceContext_VSGetConstantBuffers(c, 7, 1, &view);
	if (!view) ID3D11DeviceContext_CSGetConstantBuffers(c, 7, 1, &view);
	if (view) { D3D11_BUFFER_DESC bd; ID3D11Buffer_GetDesc(view, &bd); if (bd.ByteWidth < 1616) SAFE_RELEASE(view); }
	if (!view) { InterlockedIncrement(&g_skipNoView); InterlockedIncrement(&g_hNoView); SAFE_RELEASE(hdr); return; }

	/* si algo no se pudo crear (sin memoria de video, formato raro...), no se reintenta en cada fotograma: cada 2 s */
	static ULONGLONG retryAt;
	ULONGLONG tick = GetTickCount64();
	if (tick < retryAt) { InterlockedIncrement(&g_skipErr); InterlockedIncrement(&g_hErr); SAFE_RELEASE(view); SAFE_RELEASE(hdr); return; }
	UINT ms = hd.SampleDesc.Count;
	int ok = buildFixed();
	if (ok && (g_shMs != ms || g_shTranspose != g_cfg.transpose)) ok = !g_shBroken && buildShaders(ms);
	if (ok && (g_resW != hd.Width || g_resH != hd.Height || g_resFmt != hd.Format)) ok = buildSized(hd.Width, hd.Height, hd.Format);
	if (ok) ok = buildDepthSrv();
	if (ok) { D3D11_SHADER_RESOURCE_VIEW_DESC sv; ID3D11ShaderResourceView_GetDesc(hdrSrv, &sv);
	          ok = buildHdrRtv(hdr, isHdrFmt(sv.Format) && sv.Format != DXGI_FORMAT_R16G16B16A16_TYPELESS ? sv.Format : DXGI_FORMAT_R16G16B16A16_FLOAT, ms); }
	if (!ok) { retryAt = tick + 2000; InterlockedIncrement(&g_skipErr); InterlockedIncrement(&g_hErr); SAFE_RELEASE(view); SAFE_RELEASE(hdr); return; }

	/* parametros */
	LARGE_INTEGER now; QueryPerformanceCounter(&now);
	float dt = g_lastRun.QuadPart ? (float)((double)(now.QuadPart - g_lastRun.QuadPart) / (double)g_qpf.QuadPart) : 0.0f;
	if (dt > 0.5f) dt = 0.5f;
	g_lastRun = now;
	EnterCriticalSection(&g_cs);
	animTick();
	float P[68] = {
		(float)hd.Width, (float)hd.Height, (float)((hd.Width + 1) / 2), (float)((hd.Height + 1) / 2),
		fEff(), g_cfg.sensor_mm, g_cfg.strength, g_cfg.max_radius * 0.01f,
		g_cfg.focus_manual, g_cfg.focus_smooth, dt, g_cfg.debug == 5 ? (g_bench ? 4.0f + (float)g_bench : 0.0f) : (float)g_cfg.debug,
		(float)g_cfg.samples, g_cfg.focus_max, g_cfg.focus_spread, (float)g_cfg.focus_mode,
		g_cfg.focus_area, extFocusNow(), g_cfg.focus_hold, g_cfg.focus_switch };
	float Q[16];
	profParams(Q);
	memcpy(P + 20, Q, 12 * sizeof(float));
	P[31] = g_cfg.bokeh_lights;
	fxParams(P + 32);
	memcpy(P + 43, Q + 12, 4 * sizeof(float));
	P[47] = Q[11];									/* espejo central (rosquilla) */		/* remolino, ancho del borde, centro detras / delante */
	float F[FLARE_FLOATS];
	flareParams(F);
	int sprites = g_cfg.bokeh_sprites && g_cfg.bokeh_lights > 1.0e-3f && g_csSprPick && g_vsSpr && g_psSpr;
	F[6] = sprites ? 1.0f : 0.0f;
	int hist = g_cfg.history && g_csHist && g_csHistStat;
	F[7] = hist ? 1.0f : 0.0f;
	if (!hist) g_histReset = 1;
	{	/* aviso en pantalla: entra en 0,15 s y se va en los ultimos 0,4 s */
		double age = secsNow() - g_osdT0;
		size_t n = strlen(g_osdText);
		if (g_cfg.osd && n && age >= 0 && age < g_osdDur) {
			float a = (float)(age / 0.15); if (a > 1) a = 1;
			float b = (float)((g_osdDur - age) / 0.4); if (b < a) a = b;
			P[48] = a; P[49] = (float)n;
			P[50] = (float)(int)(hd.Height / 540.0f + 0.5f); if (P[50] < 1) P[50] = 1;
			char t[64]; memset(t, 0, sizeof(t)); memcpy(t, g_osdText, n);
			memcpy(P + 52, t, 64);
		}
	}
	LeaveCriticalSection(&g_cs);

	/* medicion del coste en la GPU */
	int qi = g_qNext; int useQ = g_qDis[qi] && g_qBeg[qi] && g_qEnd[qi] && !g_qUsed[qi];
	int qmask = 0;
	if (useQ) { ID3D11DeviceContext_Begin(c, (ID3D11Asynchronous *)g_qDis[qi]); ID3D11DeviceContext_End(c, (ID3D11Asynchronous *)g_qBeg[qi]); }

	/* se guarda el estado de DCS; se devuelve intacto al final */
	stateSave(c, &g_sb);
	ID3D11DeviceContext_GSSetShader(c, NULL, NULL, 0);
	ID3D11DeviceContext_HSSetShader(c, NULL, NULL, 0);
	ID3D11DeviceContext_DSSetShader(c, NULL, NULL, 0);

	ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource *)g_params, 0, NULL, P, 0, 0);
	if (ms > 1) ID3D11DeviceContext_ResolveSubresource(c, (ID3D11Resource *)g_color, 0, hdr, 0, DXGI_FORMAT_R16G16B16A16_FLOAT);
	else ID3D11DeviceContext_CopyResource(c, (ID3D11Resource *)g_color, hdr);

	ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource *)g_flareCb, 0, NULL, F, 0, 0);
	ID3D11Buffer *cbs[8] = { g_params, g_flareCb, NULL, NULL, NULL, NULL, NULL, view };
	ID3D11DeviceContext_CSSetConstantBuffers(c, 0, 8, cbs);
	ID3D11DeviceContext_PSSetConstantBuffers(c, 0, 8, cbs);
	ID3D11ShaderResourceView *nullS[SB_SRV] = { NULL };
	ID3D11DeviceContext_CSSetSamplers(c, 0, 1, &g_samp);
	ID3D11UnorderedAccessView *nullU[SB_UAV] = { NULL };
	UINT hw = (hd.Width + 1) / 2, hh = (hd.Height + 1) / 2;

	/* 1. enfoque */
	{
		ID3D11ShaderResourceView *s[6] = { g_colorSrv, g_depthSrv, NULL, NULL, NULL, g_stencilSrv };
		ID3D11DeviceContext_CSSetShaderResources(c, 0, 6, s);
		ID3D11UnorderedAccessView *u[1] = { g_stateUav };
		ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 1, u, NULL);
		ID3D11DeviceContext_CSSetShader(c, g_csFocus, NULL, 0);
		ID3D11DeviceContext_Dispatch(c, 1, 1, 1);
		ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, SB_UAV, nullU, NULL);
	}
	/* 2. media resolucion */
	{
		ID3D11ShaderResourceView *s[4] = { g_colorSrv, g_depthSrv, NULL, g_stateSrv };
		ID3D11DeviceContext_CSSetShaderResources(c, 0, 4, s);
		ID3D11UnorderedAccessView *u[2] = { NULL, g_halfUav };
		ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 2, u, NULL);
		ID3D11DeviceContext_CSSetShader(c, g_csDown, NULL, 0);
		ID3D11DeviceContext_Dispatch(c, (hw + 7) / 8, (hh + 7) / 8, 1);
		ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, SB_UAV, nullU, NULL);
	}
	/* 2h. historial: lo que no estaba delante en el fotograma anterior, recolocado en este (g_hist[anterior] ->
	   g_hist[actual]); despues lo leen CS_Pre y CS_Bokeh */
	if (hist) {
		int prev = g_histCur, cur = prev ^ 1;
		if (g_histReset) {
			float z4[4] = { 0, 0, 0, 0 };
			for (int j = 0; j < 3; j++) ID3D11DeviceContext_ClearUnorderedAccessViewFloat(c, g_histUav[prev][j], z4);
			g_histReset = 0;
		}
		ID3D11ShaderResourceView *s[4] = { NULL, g_depthSrv, g_halfSrv, g_stateSrv };
		ID3D11DeviceContext_CSSetShaderResources(c, 0, 4, s);
		ID3D11DeviceContext_CSSetShaderResources(c, 16, 3, g_histSrv[prev]);
		ID3D11UnorderedAccessView *u[8] = { NULL, NULL, g_histUav[cur][0], g_histUav[cur][1], NULL, NULL, NULL, g_histUav[cur][2] };
		ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 8, u, NULL);
		ID3D11DeviceContext_CSSetShader(c, g_csHist, NULL, 0);
		ID3D11DeviceContext_Dispatch(c, (hw + 7) / 8, (hh + 7) / 8, 1);
		ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, SB_UAV, nullU, NULL);
		ID3D11DeviceContext_CSSetShaderResources(c, 16, 3, g_histSrv[cur]);
		ID3D11DeviceContext_CSSetShaderResources(c, 3, 1, nullS);
		ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 1, &g_stateUav, NULL);
		ID3D11DeviceContext_CSSetShader(c, g_csHistStat, NULL, 0);
		ID3D11DeviceContext_Dispatch(c, 1, 1, 1);
		ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, SB_UAV, nullU, NULL);
		ID3D11DeviceContext_CSSetShaderResources(c, 0, SB_SRV, nullS);
		g_histCur = cur;
	}
	/* 2a. luces salpicadas: la luz puntual mas destacada de cada mosaico de 8x8 y un disco por cada una (se suman en
	   g_spr, media resolucion) */
	if (sprites) {
		UINT sw = (hw + 7) / 8, sh = (hh + 7) / 8;
		ID3D11ShaderResourceView *s[4] = { g_colorSrv, g_depthSrv, g_halfSrv, g_stateSrv };
		ID3D11DeviceContext_CSSetShaderResources(c, 0, 4, s);
		ID3D11UnorderedAccessView *u[4] = { NULL, NULL, g_sprTUav[0], g_sprTUav[1] };
		ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 4, u, NULL);
		ID3D11DeviceContext_CSSetShader(c, g_csSprPick, NULL, 0);
		ID3D11DeviceContext_Dispatch(c, sw, sh, 1);
		ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, SB_UAV, nullU, NULL);
		ID3D11DeviceContext_CSSetShaderResources(c, 0, SB_SRV, nullS);
		float zero4[4] = { 0, 0, 0, 0 };
		ID3D11DeviceContext_ClearRenderTargetView(c, g_sprRtv, zero4);
		ID3D11DeviceContext_OMSetRenderTargets(c, 1, &g_sprRtv, NULL);
		D3D11_VIEWPORT vp = { 0.0f, 0.0f, (float)hw, (float)hh, 0.0f, 1.0f };
		ID3D11DeviceContext_RSSetViewports(c, 1, &vp);
		ID3D11DeviceContext_RSSetState(c, g_rs);
		ID3D11DeviceContext_OMSetDepthStencilState(c, g_dss, 0);
		float bf[4] = { 0, 0, 0, 0 };
		ID3D11DeviceContext_OMSetBlendState(c, g_bsAdd, bf, 0xFFFFFFFF);
		ID3D11DeviceContext_IASetInputLayout(c, NULL);
		ID3D11DeviceContext_IASetPrimitiveTopology(c, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
		ID3D11DeviceContext_VSSetShader(c, g_vsSpr, NULL, 0);
		ID3D11DeviceContext_VSSetConstantBuffers(c, 0, 2, cbs);
		ID3D11DeviceContext_VSSetShaderResources(c, 12, 2, g_sprTSrv);
		ID3D11DeviceContext_PSSetShader(c, g_psSpr, NULL, 0);
		ID3D11ShaderResourceView *ps[4] = { NULL, NULL, g_halfSrv, g_stateSrv };
		ID3D11DeviceContext_PSSetShaderResources(c, 0, 4, ps);
		ID3D11DeviceContext_DrawInstanced(c, 4, sw * sh, 0, 0);
		ID3D11ShaderResourceView *n2[2] = { NULL, NULL };
		ID3D11DeviceContext_VSSetShaderResources(c, 12, 2, n2);
		ID3D11DeviceContext_PSSetShaderResources(c, 0, SB_SRV, nullS);
		ID3D11DeviceContext_OMSetRenderTargets(c, 0, NULL, NULL);
	}
	QMARK(0);
	/* 2b. capas premultiplicadas (nivel 0 de las piramides) y sus niveles de detalle */
	{
		ID3D11ShaderResourceView *s[4] = { g_colorSrv, g_depthSrv, g_halfSrv, g_stateSrv };
		ID3D11DeviceContext_CSSetShaderResources(c, 0, 4, s);
		ID3D11DeviceContext_CSSetShaderResources(c, 13, 1, &g_sprTSrv[1]);
		if (hist) ID3D11DeviceContext_CSSetShaderResources(c, 16, 3, g_histSrv[g_histCur]);
		ID3D11UnorderedAccessView *u[7] = { NULL, NULL, g_pyrUav[0], g_pyrUav[1], g_pyrUav[2], NULL, g_pyrUav[3] };
		ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 7, u, NULL);
		ID3D11DeviceContext_CSSetShader(c, g_csPre, NULL, 0);
		ID3D11DeviceContext_Dispatch(c, (hw + 7) / 8, (hh + 7) / 8, 1);
		ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, SB_UAV, nullU, NULL);
		for (int i = 0; i < 4; i++) ID3D11DeviceContext_GenerateMips(c, g_pyrSrv[i]);
	}
	/* 2c. mosaicos del primer plano: maximo (g_tile[0]) y lo que llega desde los vecinos (g_tile[1]) */
	{
		UINT tw = (hw + 15) / 16, th = (hh + 15) / 16;
		ID3D11UnorderedAccessView *u[6] = { NULL, NULL, NULL, NULL, NULL, g_tileUav[0] };
		ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 6, u, NULL);
		ID3D11DeviceContext_CSSetShader(c, g_csTileMax, NULL, 0);
		ID3D11DeviceContext_Dispatch(c, tw, th, 1);
		ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, SB_UAV, nullU, NULL);
		ID3D11DeviceContext_CSSetShaderResources(c, 11, 1, &g_tileSrv[0]);
		u[5] = g_tileUav[1];
		ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 6, u, NULL);
		ID3D11DeviceContext_CSSetShader(c, g_csTileDilate, NULL, 0);
		ID3D11DeviceContext_Dispatch(c, (tw + 7) / 8, (th + 7) / 8, 1);
		ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, SB_UAV, nullU, NULL);
		ID3D11DeviceContext_CSSetShaderResources(c, 11, 1, nullS);
	}
	QMARK(1);
	/* 3. desenfoque en dos capas (fondo en g_bokeh, primer plano en g_near) */
	{
		ID3D11ShaderResourceView *s[12] = { g_colorSrv, g_depthSrv, g_halfSrv, g_stateSrv, NULL, NULL, NULL, NULL,
		                                    g_pyrSrv[0], g_pyrSrv[1], g_pyrSrv[2], g_tileSrv[1] };
		ID3D11DeviceContext_CSSetShaderResources(c, 0, 12, s);
		ID3D11DeviceContext_CSSetShaderResources(c, 15, 1, &g_pyrSrv[3]);
		if (hist) ID3D11DeviceContext_CSSetShaderResources(c, 16, 3, g_histSrv[g_histCur]);
		ID3D11UnorderedAccessView *u[4] = { NULL, NULL, g_bokehUav, g_nearUav };
		ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 4, u, NULL);
		ID3D11DeviceContext_CSSetShader(c, g_csBokeh, NULL, 0);
		ID3D11DeviceContext_Dispatch(c, (hw + 7) / 8, (hh + 7) / 8, 1);
		ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, SB_UAV, nullU, NULL);
		ID3D11DeviceContext_CSSetShaderResources(c, 0, SB_SRV, nullS);
	}
	QMARK(2);
	/* 3b. filtro de las dos capas (g_bokeh -> g_bokeh2, g_near -> g_near2) */
	{
		ID3D11ShaderResourceView *s[7] = { g_colorSrv, g_depthSrv, g_halfSrv, g_stateSrv, g_bokehSrv, NULL, g_nearSrv };
		ID3D11DeviceContext_CSSetShaderResources(c, 0, 7, s);
		ID3D11UnorderedAccessView *u[4] = { NULL, NULL, g_bokeh2Uav, g_near2Uav };
		ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 4, u, NULL);
		ID3D11DeviceContext_CSSetShader(c, g_csFilter, NULL, 0);
		ID3D11DeviceContext_Dispatch(c, (hw + 7) / 8, (hh + 7) / 8, 1);
		ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, SB_UAV, nullU, NULL);
		ID3D11DeviceContext_CSSetShaderResources(c, 0, SB_SRV, nullS);
		ID3D11DeviceContext_CSSetShader(c, NULL, NULL, 0);
	}
	QMARK(3);
	/* 3c. destellos (ver los pasos abajo) */
	int flareOn = P[36] > 1.0e-4f || F[2] > 1.0e-4f || F[3] > 1.0e-4f;	/* fantasmas, velo o estrella: hace falta la luz dominante */
	if (P[34] > 1.0e-4f || flareOn) {
		ID3D11ShaderResourceView *s[8] = { g_colorSrv, g_depthSrv, g_halfSrv, g_stateSrv, NULL, NULL, NULL, NULL };
		ID3D11DeviceContext_CSSetShaderResources(c, 0, 8, s);
		/* pasos: {sombreador, origen (t7), destino, separacion, direccion / suavizado vertical}
		   entorno: imagen difuminada g_half -> g_fl1 -> g_fl2 (sigma 16 px); luces: g_fl3 (CS_Bright con g_fl2 en t7);
		   raya: g_fl3 -> g_fl1 -> g_fl3 -> g_fl1. Los fantasmas no usan imagen: CS_SunReduce (abajo) */
		int gh = flareOn, sk = P[34] > 1.0e-4f;
		struct { ID3D11ComputeShader *cs; ID3D11ShaderResourceView *src; ID3D11UnorderedAccessView *dst; float step, dir; int on; } st[6] = {
			{ g_csGBlur, g_halfSrv, g_fl1Uav, 4.0f, 0.0f, 1 },
			{ g_csGBlur, g_fl1Srv, g_fl2Uav, 4.0f, 1.0f, 1 },
			{ g_csBright, g_fl2Srv, g_fl3Uav, 1.0f, 0.0f, 1 },
			{ g_csStreak, g_fl3Srv, g_fl1Uav, 1.0f, 0.0f, sk },
			{ g_csStreak, g_fl1Srv, g_fl3Uav, 9.0f, 0.0f, sk },
			{ g_csStreak, g_fl3Srv, g_fl1Uav, 81.0f, 1.0f, sk } };
		for (int k = 0; k < 6; ++k) {
			if (!st[k].on) continue;
			P[41] = st[k].step < 1.0f ? 1.0f : st[k].step; P[42] = st[k].dir;
			ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource *)g_params, 0, NULL, P, 0, 0);
			ID3D11DeviceContext_CSSetShader(c, st[k].cs, NULL, 0);
			ID3D11DeviceContext_CSSetShaderResources(c, 7, 1, &st[k].src);
			ID3D11UnorderedAccessView *u2[3] = { NULL, NULL, st[k].dst };
			ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 3, u2, NULL);
			ID3D11DeviceContext_Dispatch(c, (hw + 7) / 8, (hh + 7) / 8, 1);
			ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, SB_UAV, nullU, NULL);
			ID3D11DeviceContext_CSSetShaderResources(c, 7, 1, nullS);
			if (k == 2 && gh) {
				/* fantasmas: posicion, energia y color de la luz dominante (suma de g_fl3), en el estado (u0) */
				ID3D11DeviceContext_CSSetShaderResources(c, 7, 1, &g_fl3Srv);
				ID3D11DeviceContext_CSSetShaderResources(c, 3, 1, nullS);
				ID3D11UnorderedAccessView *u3[1] = { g_stateUav };
				ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 1, u3, NULL);
				ID3D11DeviceContext_CSSetShader(c, g_csSunReduce, NULL, 0);
				ID3D11DeviceContext_Dispatch(c, 1, 1, 1);
				ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, SB_UAV, nullU, NULL);
				ID3D11DeviceContext_CSSetShaderResources(c, 3, 1, &g_stateSrv);
				ID3D11DeviceContext_CSSetShaderResources(c, 7, 1, nullS);
			}
		}
		ID3D11DeviceContext_CSSetShaderResources(c, 0, SB_SRV, nullS);
		ID3D11DeviceContext_CSSetShader(c, NULL, NULL, 0);
	}
	QMARK(4);
	/* 4. composicion sobre la imagen HDR de DCS (la depuracion 3 la salta) */
	if (g_cfg.debug != 3) {
		ID3D11DeviceContext_OMSetRenderTargets(c, 1, &g_hdrRtv, NULL);
		D3D11_VIEWPORT vp = { 0.0f, 0.0f, (float)hd.Width, (float)hd.Height, 0.0f, 1.0f };
		ID3D11DeviceContext_RSSetViewports(c, 1, &vp);
		ID3D11DeviceContext_RSSetState(c, g_rs);
		ID3D11DeviceContext_OMSetDepthStencilState(c, g_dss, 0);
		float bf[4] = { 0, 0, 0, 0 };
		ID3D11DeviceContext_OMSetBlendState(c, g_bs, bf, 0xFFFFFFFF);
		ID3D11DeviceContext_IASetInputLayout(c, NULL);
		ID3D11DeviceContext_IASetPrimitiveTopology(c, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ID3D11DeviceContext_VSSetShader(c, g_vsFull, NULL, 0);
		ID3D11DeviceContext_PSSetShader(c, g_psComp, NULL, 0);
		ID3D11ShaderResourceView *s[8] = { g_colorSrv, g_depthSrv, g_halfSrv, g_stateSrv, g_bokeh2Srv, g_stencilSrv, g_near2Srv, g_fl1Srv };
		ID3D11DeviceContext_PSSetShaderResources(c, 0, 8, s);
		ID3D11DeviceContext_PSSetShaderResources(c, 14, 1, &g_sprSrv);
		ID3D11DeviceContext_PSSetSamplers(c, 0, 1, &g_samp);
		ID3D11DeviceContext_Draw(c, 3, 0);
		ID3D11DeviceContext_PSSetShaderResources(c, 0, SB_SRV, nullS);
		ID3D11DeviceContext_OMSetRenderTargets(c, 0, NULL, NULL);
	}

	/* estado para el registro (cada 60 aplicaciones) */
	if (g_stateRead && !g_readPending && ((g_runs % 10) == 0 || g_pickReq == 1)) {
		ID3D11DeviceContext_CopyResource(c, (ID3D11Resource *)g_stateRead, (ID3D11Resource *)g_state);
		g_readPending = 1;
		if (g_pickReq == 1) g_pickReq = 2;		/* esta lectura es posterior a la peticion */
	}
	stateRestore(c, &g_sb);

	if (useQ) {
		ID3D11DeviceContext_End(c, (ID3D11Asynchronous *)g_qEnd[qi]);
		ID3D11DeviceContext_End(c, (ID3D11Asynchronous *)g_qDis[qi]);
		g_qMask[qi] = qmask; g_qUsed[qi] = 1; g_qNext = (qi + 1) % QN;
	}
	InterlockedIncrement(&g_runs); InterlockedIncrement(&g_hRuns);
	g_lastRunTick = GetTickCount64();
	SAFE_RELEASE(view);
	SAFE_RELEASE(hdr);
}

/* lee sin esperar las mediciones ya terminadas */
static void pollQueries(void) {
	for (int i = 0; i < QN; i++) {
		if (!g_qUsed[i]) continue;
		D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj; UINT64 a, b;
		if (ID3D11DeviceContext_GetData(g_imm, (ID3D11Asynchronous *)g_qDis[i], &dj, sizeof(dj), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) continue;
		if (ID3D11DeviceContext_GetData(g_imm, (ID3D11Asynchronous *)g_qBeg[i], &a, sizeof(a), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) continue;
		if (ID3D11DeviceContext_GetData(g_imm, (ID3D11Asynchronous *)g_qEnd[i], &b, sizeof(b), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) continue;
		UINT64 m[QM]; int listo = 1;
		for (int k = 0; k < QM; k++)
			if ((g_qMask[i] >> k) & 1)
				if (ID3D11DeviceContext_GetData(g_imm, (ID3D11Asynchronous *)g_qMid[i][k], &m[k], sizeof(UINT64), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) listo = 0;
		if (!listo) continue;
		g_qUsed[i] = 0;
		if (!dj.Disjoint && dj.Frequency && b > a) {
			double f = 1000.0 / (double)dj.Frequency;
			g_gpuMsSum += (double)(b - a) * f; g_gpuMsN++;
			UINT64 prev = a;		/* el tiempo hasta cada marca es del paso anterior a ella; sin marca, se suma al siguiente */
			for (int k = 0; k < QM; k++)
				if (((g_qMask[i] >> k) & 1) && m[k] >= prev) { g_gpuStep[k] += (double)(m[k] - prev) * f; prev = m[k]; }
			if (b >= prev) g_gpuStep[QM] += (double)(b - prev) * f;
		}
	}
}

/* ------------------------------------------------------------------------- */
/* Deteccion del tone mapping (en cada Draw de pantalla completa)              */
/* ------------------------------------------------------------------------- */
/* Candidatos que no se aceptaron como tone mapping (para el registro cuando no se encuentra): hasta 3 distintos */
static int g_hdrSlot = -1, g_lutSlot = -1;
static char g_cand[3][320];
static int g_candN;

static void noteCandidate(ID3D11ShaderResourceView **srv, int n, const D3D11_TEXTURE2D_DESC *rd) {
	char d[320]; int k = snprintf(d, sizeof(d), "RT %d %ux%u;", (int)rd->Format, rd->Width, rd->Height);
	for (int i = 0; i < n && k < (int)sizeof(d) - 40; ++i) {
		if (!srv[i]) continue;
		ID3D11Resource *r = NULL; ID3D11ShaderResourceView_GetResource(srv[i], &r);
		D3D11_RESOURCE_DIMENSION dim = D3D11_RESOURCE_DIMENSION_UNKNOWN; if (r) ID3D11Resource_GetType(r, &dim);
		D3D11_TEXTURE2D_DESC td;
		if (dim == D3D11_RESOURCE_DIMENSION_TEXTURE2D && texDesc(r, &td))
			k += snprintf(d + k, sizeof(d) - k, " t%d=%d %ux%u ms%u;", i, (int)td.Format, td.Width, td.Height, td.SampleDesc.Count);
		else k += snprintf(d + k, sizeof(d) - k, " t%d=dim%d;", i, (int)dim);
		SAFE_RELEASE(r);
	}
	for (int i = 0; i < g_candN; ++i) if (!strcmp(g_cand[i], d)) return;
	if (g_candN < 3) snprintf(g_cand[g_candN++], sizeof(g_cand[0]), "%s", d);
}

/* Tone mapping de DCS: Draw de pantalla completa cuyo PS lee una Texture3D (la LUT de color) y una imagen HDR
   (RGBA16F, con o sin MSAA) del mismo tamano que el destino, que es LDR. Se buscan en t0-t7 (antes solo t0 y t4).
   Con "Color Grading" desactivado en DCS no hay LUT: entonces vale el dibujo que, ademas de la imagen HDR, lee el
   bloom (otra textura HDR de 1/4 del tamano), siempre que en el fotograma anterior no se viera el de la LUT. */
static void maybeTonemap(ID3D11DeviceContext *c) {
	if (g_ranThisFrame || !g_cfg.enabled || g_broken) return;
	ID3D11RenderTargetView *rt = NULL;
	ID3D11DeviceContext_OMGetRenderTargets(c, 1, &rt, NULL);
	if (!rt) return;
	D3D11_TEXTURE2D_DESC rd; ID3D11Resource *rr = NULL; ID3D11RenderTargetView_GetResource(rt, &rr);
	int rtOk = texDesc(rr, &rd);
	SAFE_RELEASE(rr); SAFE_RELEASE(rt);
	if (!rtOk || rd.SampleDesc.Count > 1) return;
	ID3D11ShaderResourceView *srv[8] = { 0 };
	ID3D11DeviceContext_PSGetShaderResources(c, 0, 8, srv);
	int lut = -1, hdr = -1, bloom = -1;
	for (int i = 0; i < 8; ++i) {
		if (!srv[i]) continue;
		ID3D11Resource *r = NULL; ID3D11ShaderResourceView_GetResource(srv[i], &r);
		D3D11_RESOURCE_DIMENSION dim = D3D11_RESOURCE_DIMENSION_UNKNOWN; if (r) ID3D11Resource_GetType(r, &dim);
		if (dim == D3D11_RESOURCE_DIMENSION_TEXTURE3D) { if (lut < 0) lut = i; }
		else {
			D3D11_TEXTURE2D_DESC hd; D3D11_SHADER_RESOURCE_VIEW_DESC sv; ID3D11ShaderResourceView_GetDesc(srv[i], &sv);
			if (texDesc(r, &hd) && isHdrFmt(hd.Format)) {
				if (hdr < 0 && hd.Width == rd.Width && hd.Height == rd.Height &&
				    (sv.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2D || sv.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2DMS))
					hdr = i;
				else if (bloom < 0 && hd.SampleDesc.Count == 1 && hd.Width == (rd.Width + 3) / 4 && hd.Height == (rd.Height + 3) / 4)
					bloom = i;
			}
		}
		SAFE_RELEASE(r);
	}
	if (hdr >= 0 && lut < 0 && bloom > hdr && !g_lutPrevFrame && !g_lutThisFrame) lut = 100 + bloom;	/* sin LUT */
	if (lut >= 0 && hdr >= 0 && isLdrFmt(rd.Format)) {
		InterlockedIncrement(&g_toneSeen); InterlockedIncrement(&g_hTone);
		g_ranThisFrame = 1;
		if (lut < 100) g_lutThisFrame = 1;
		if (g_hdrSlot != hdr || g_lutSlot != lut) {
			g_hdrSlot = hdr; g_lutSlot = lut;
			if (lut < 100) slog("tone mapping: HDR en t%d, LUT en t%d, destino formato %d", hdr, lut, (int)rd.Format);
			else slog("tone mapping: HDR en t%d, sin LUT (Color Grading desactivado; bloom en t%d), destino formato %d", hdr, lut - 100, (int)rd.Format);
		}
		if (g_cfg.debug != 4) runLens(c, srv[hdr]);
	} else if (g_scW && rd.Width == g_scW && rd.Height == g_scH) {
		noteCandidate(srv, 8, &rd);
	}
	for (int i = 0; i < 8; ++i) SAFE_RELEASE(srv[i]);
}

/* ------------------------------------------------------------------------- */
/* Ganchos                                                                     */
/* ------------------------------------------------------------------------- */
typedef void (STDMETHODCALLTYPE *PFN_Draw)(ID3D11DeviceContext *, UINT, UINT);
typedef void (STDMETHODCALLTYPE *PFN_OMSetRT)(ID3D11DeviceContext *, UINT, ID3D11RenderTargetView *const *, ID3D11DepthStencilView *);
typedef void (STDMETHODCALLTYPE *PFN_OMSetRTUAV)(ID3D11DeviceContext *, UINT, ID3D11RenderTargetView *const *, ID3D11DepthStencilView *,
                                                 UINT, UINT, ID3D11UnorderedAccessView *const *, const UINT *);
typedef HRESULT (STDMETHODCALLTYPE *PFN_Present)(IDXGISwapChain *, UINT, UINT);
typedef HRESULT (STDMETHODCALLTYPE *PFN_Present1)(IDXGISwapChain1 *, UINT, UINT, const DXGI_PRESENT_PARAMETERS *);
static PFN_Draw o_Draw; static PFN_OMSetRT o_OMSetRT; static PFN_OMSetRTUAV o_OMSetRTUAV;
static PFN_Present o_Present; static PFN_Present1 o_Present1;
static volatile LONG g_inside;	/* nuestros propios dibujos no se vuelven a analizar */

static void STDMETHODCALLTYPE h_Draw(ID3D11DeviceContext *c, UINT n, UINT s) {
	if (c == g_imm && (n == 3 || n == 4) && s == 0 && !g_inside) {
		g_inside = 1;
		EnterCriticalSection(&g_cs);
		maybeTonemap(c);
		LeaveCriticalSection(&g_cs);
		g_inside = 0;
	}
	o_Draw(c, n, s);
}
static void STDMETHODCALLTYPE h_OMSetRT(ID3D11DeviceContext *c, UINT n, ID3D11RenderTargetView *const *r, ID3D11DepthStencilView *d) {
	if (!g_inside) onSetTargets(c, n, r, d);
	o_OMSetRT(c, n, r, d);
}
static void STDMETHODCALLTYPE h_OMSetRTUAV(ID3D11DeviceContext *c, UINT n, ID3D11RenderTargetView *const *r, ID3D11DepthStencilView *d,
                                          UINT us, UINT un, ID3D11UnorderedAccessView *const *u, const UINT *ic) {
	if (!g_inside && n != D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL) onSetTargets(c, n, r, d);
	o_OMSetRTUAV(c, n, r, d, us, un, u, ic);
}

static int g_keys[8];
static int g_fg;	/* 1 = la ventana activa es de este proceso (se mira una vez por fotograma) */
static int keyEdge(int i, int vk) {
	int down = g_fg && (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_SHIFT) & 0x8000) && (GetAsyncKeyState(vk) & 0x8000);
	int e = down && !g_keys[i]; g_keys[i] = down; return e;
}
static ULONGLONG g_lastStat;
static LONG g_lastFrames;

static void firstPresent(IDXGISwapChain *sc) {
	if (FAILED(IDXGISwapChain_GetDevice(sc, &IID_ID3D11Device, (void **)&g_dev)) || !g_dev) { slog("Present sin dispositivo D3D11"); return; }
	ID3D11Device_GetImmediateContext(g_dev, &g_imm);

	DXGI_SWAP_CHAIN_DESC sd; memset(&sd, 0, sizeof(sd)); IDXGISwapChain_GetDesc(sc, &sd);
	g_scW = sd.BufferDesc.Width; g_scH = sd.BufferDesc.Height;
	slog("dispositivo %p, contexto %p, nivel 0x%x, pantalla %ux%u", (void *)g_dev, (void *)g_imm,
	     (unsigned)ID3D11Device_GetFeatureLevel(g_dev), g_scW, g_scH);
}

/* ------------------------------------------------------------------------- */
/* Aviso de que no funciona (v0.11.1)                                           */
/* ------------------------------------------------------------------------- */
/* LensDOF depende de reconocer el tone mapping de DCS y de sus datos de la vista: una actualizacion de DCS puede
   dejarlo sin efecto, y hasta ahora solo lo decia el registro. Cada 2 s se mira si DCS dibuja la escena 3D y LensDOF
   no llega a aplicarse; a los 6 s seguidos sale un aviso en pantalla durante 15 s (una vez por episodio). No puede
   salir por el camino normal (PS_Composite), que es justo lo que no funciona: se dibuja al presentar, sobre la
   imagen final, con un texto hecho con GDI y dos shaders minimos que van aqui dentro (no dependen de lensdof.hlsl). */
static ULONGLONG HEALTH_MS = 2000;	/* las pruebas lo acortan (LENSDOF_PRUEBA_SALUD) */
#define HEALTH_BAD 3
#define HEALTH_SHOW_MS 15000
static const char *HEALTH_WHY[5] = { "", "no reconoce el dibujo de DCS (tone mapping)", "no encuentra la profundidad de la escena",
	"no encuentra los datos de la vista", "error en los shaders (lensdof.hlsl)" };
static const wchar_t *HEALTH_TXT[5] = { L"", L"no reconoce el dibujo de DCS", L"no encuentra la profundidad de la escena",
	L"no encuentra los datos de la vista", L"error en sus shaders" };
static ULONGLONG g_hT, g_hShowUntil;
static LONG g_hPrev[6];
static int g_hWhy, g_hCount, g_hShown, g_hTextWhy = -1, g_hGfxBroken;
static ID3D11VertexShader *g_hVs; static ID3D11PixelShader *g_hPs; static ID3D11BlendState *g_hBlend;
static ID3D11ShaderResourceView *g_hSrv; static UINT g_hTexW, g_hTexH;
static const char HEALTH_HLSL[] =
	"Texture2D t : register(t0);\n"
	"float4 VS(uint id : SV_VertexID, out float2 uv : TEXCOORD0) : SV_Position {\n"
	"  uv = float2((id << 1) & 2, id & 2); return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); }\n"
	"float4 PS(float4 p : SV_Position, float2 uv : TEXCOORD0) : SV_Target {\n"
	"  uint w, h; t.GetDimensions(w, h);\n"
	"  float c = t.Load(int3(min(uv * float2(w, h), float2(w - 1, h - 1)), 0)).g;\n"
	"  return float4(lerp(float3(0.75, 0.10, 0.05), float3(1, 1, 1), c), 0.85); }\n";

/* textura con el texto del aviso (dos lineas, blanco sobre negro; el shader pone el fondo) */
static int healthText(int why) {
	if (g_hTextWhy == why && g_hSrv) return 1;
	SAFE_RELEASE(g_hSrv); g_hTextWhy = -1;
	wchar_t l1[160], l2[160];
	swprintf(l1, 160, L"LensDOF no est\u00e1 funcionando: %ls", HEALTH_TXT[why]);
	swprintf(l2, 160, L"%ls Detalles en Saved Games\\DCS\\Logs\\LensDOF.log", why == 4 ? L"Reinstala el mod." : L"Puede que DCS se haya actualizado.");
	int fh = (int)(g_scH * 0.024f); if (fh < 14) fh = 14;
	HDC dc = CreateCompatibleDC(NULL);
	if (!dc) return 0;
	HFONT f = CreateFontW(fh, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
	HGDIOBJ of = f ? SelectObject(dc, f) : NULL;
	SIZE s1 = { 0, 0 }, s2 = { 0, 0 };
	GetTextExtentPoint32W(dc, l1, (int)wcslen(l1), &s1); GetTextExtentPoint32W(dc, l2, (int)wcslen(l2), &s2);
	int pad = fh / 2, w = (s1.cx > s2.cx ? s1.cx : s2.cx) + 2 * pad, h = s1.cy + s2.cy + 2 * pad + fh / 4;
	if (w < 16 || h < 16 || w > 8192 || h > 2048) { if (of) SelectObject(dc, of); if (f) DeleteObject(f); DeleteDC(dc); return 0; }
	BITMAPINFO bi; memset(&bi, 0, sizeof(bi));
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
	bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
	void *bits = NULL; HBITMAP bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
	int ok = 0;
	if (bm && bits) {
		HGDIOBJ ob = SelectObject(dc, bm);
		memset(bits, 0, (size_t)w * h * 4);
		SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(255, 255, 255));
		TextOutW(dc, pad, pad, l1, (int)wcslen(l1));
		TextOutW(dc, pad, pad + s1.cy + fh / 4, l2, (int)wcslen(l2));
		GdiFlush();
		D3D11_TEXTURE2D_DESC td; memset(&td, 0, sizeof(td));
		td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1; td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_IMMUTABLE; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		D3D11_SUBRESOURCE_DATA sd = { bits, (UINT)w * 4, 0 };
		ID3D11Texture2D *tx = NULL;
		if (SUCCEEDED(ID3D11Device_CreateTexture2D(g_dev, &td, &sd, &tx)) && tx) {
			if (SUCCEEDED(ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)tx, NULL, &g_hSrv)) && g_hSrv) {
				g_hTexW = w; g_hTexH = h; g_hTextWhy = why; ok = 1;
			}
			ID3D11Texture2D_Release(tx);
		}
		SelectObject(dc, ob);
	}
	if (bm) DeleteObject(bm);
	if (of) SelectObject(dc, of);
	if (f) DeleteObject(f);
	DeleteDC(dc);
	return ok;
}

static int healthGfx(void) {
	if (g_hVs && g_hPs && g_hBlend) return 1;
	if (g_hGfxBroken) return 0;
	g_hGfxBroken = 1;		/* un solo intento: si falla, queda el registro */
	if (!p_D3DCompile) {
		HMODULE h = LoadLibraryW(L"d3dcompiler_47.dll");
		if (h) p_D3DCompile = (PFN_D3DCompile)(void *)GetProcAddress(h, "D3DCompile");
		if (!p_D3DCompile) return 0;
	}
	ID3DBlob *bv = NULL, *bp = NULL, *e = NULL;
	if (FAILED(p_D3DCompile(HEALTH_HLSL, sizeof(HEALTH_HLSL) - 1, "aviso", NULL, NULL, "VS", "vs_5_0", 0, 0, &bv, &e))) { SAFE_RELEASE(e); return 0; }
	SAFE_RELEASE(e);
	if (FAILED(p_D3DCompile(HEALTH_HLSL, sizeof(HEALTH_HLSL) - 1, "aviso", NULL, NULL, "PS", "ps_5_0", 0, 0, &bp, &e))) { SAFE_RELEASE(e); SAFE_RELEASE(bv); return 0; }
	SAFE_RELEASE(e);
	ID3D11Device_CreateVertexShader(g_dev, ID3D10Blob_GetBufferPointer(bv), ID3D10Blob_GetBufferSize(bv), NULL, &g_hVs);
	ID3D11Device_CreatePixelShader(g_dev, ID3D10Blob_GetBufferPointer(bp), ID3D10Blob_GetBufferSize(bp), NULL, &g_hPs);
	ID3D10Blob_Release(bv); ID3D10Blob_Release(bp);
	D3D11_BLEND_DESC bd; memset(&bd, 0, sizeof(bd));
	bd.RenderTarget[0].BlendEnable = TRUE;
	bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA; bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA; bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
	bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE; bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE; bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_MAX;
	bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
	ID3D11Device_CreateBlendState(g_dev, &bd, &g_hBlend);
	if (!(g_hVs && g_hPs && g_hBlend)) return 0;
	g_hGfxBroken = 0;
	return 1;
}

/* dibuja el aviso sobre la imagen que se va a presentar; deja el estado de D3D como estaba */
static void healthDraw(IDXGISwapChain *sc) {
	static int told;
	if (!g_dev || !g_imm || !g_scW) return;
	if (!healthGfx() || !healthText(g_hWhy)) {
		if (!told) { told = 1; slog("el aviso en pantalla no se puede dibujar (shaders %d, texto %d)", g_hVs && g_hPs && g_hBlend, g_hSrv != NULL); }
		return;
	}
	ID3D11Texture2D *bb = NULL;
	if (FAILED(IDXGISwapChain_GetBuffer(sc, 0, &IID_ID3D11Texture2D, (void **)&bb)) || !bb) return;
	ID3D11RenderTargetView *rtv = NULL;
	if (FAILED(ID3D11Device_CreateRenderTargetView(g_dev, (ID3D11Resource *)bb, NULL, &rtv)) || !rtv) { ID3D11Texture2D_Release(bb); return; }
	ID3D11DeviceContext *c = g_imm;
	stateSave(c, &g_sb);
	float w = (float)g_hTexW, h = (float)g_hTexH;
	if (w > (float)g_scW) { h *= (float)g_scW / w; w = (float)g_scW; }
	D3D11_VIEWPORT vp = { floorf(((float)g_scW - w) * 0.5f), floorf((float)g_scH * 0.06f), w, h, 0.0f, 1.0f };
	FLOAT bf[4] = { 0, 0, 0, 0 };
	ID3D11DeviceContext_OMSetRenderTargets(c, 1, &rtv, NULL);
	ID3D11DeviceContext_OMSetBlendState(c, g_hBlend, bf, 0xffffffff);
	ID3D11DeviceContext_OMSetDepthStencilState(c, NULL, 0);
	ID3D11DeviceContext_RSSetState(c, NULL);
	ID3D11DeviceContext_RSSetViewports(c, 1, &vp);
	ID3D11DeviceContext_IASetInputLayout(c, NULL);
	ID3D11DeviceContext_IASetPrimitiveTopology(c, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	ID3D11DeviceContext_VSSetShader(c, g_hVs, NULL, 0);
	ID3D11DeviceContext_GSSetShader(c, NULL, NULL, 0);
	ID3D11DeviceContext_HSSetShader(c, NULL, NULL, 0);
	ID3D11DeviceContext_DSSetShader(c, NULL, NULL, 0);
	ID3D11DeviceContext_PSSetShader(c, g_hPs, NULL, 0);
	ID3D11DeviceContext_PSSetShaderResources(c, 0, 1, &g_hSrv);
	ID3D11DeviceContext_Draw(c, 3, 0);
	stateRestore(c, &g_sb);
	ID3D11RenderTargetView_Release(rtv); ID3D11Texture2D_Release(bb);
}

/* cada HEALTH_MS: DCS dibuja la escena y LensDOF no se aplica? */
static void healthTick(ULONGLONG now) {
	if (g_sceneFrame) { InterlockedIncrement(&g_hScene); g_sceneFrame = 0; }
	if (!g_hT) g_hT = now;
	if (now - g_hT < HEALTH_MS) return;
	g_hT = now;
	LONG cur[6] = { g_hScene, g_hTone, g_hRuns, g_hNoDepth, g_hNoView, g_hErr }, d[6];
	for (int i = 0; i < 6; i++) { d[i] = cur[i] - g_hPrev[i]; g_hPrev[i] = cur[i]; }
	int why = 0;
	LONG need = (LONG)(HEALTH_MS / 100);		/* fotogramas con escena para contar: 20 en 2 s */
	if (g_cfg.enabled && g_cfg.debug != 4) {
		if (g_shBroken || g_broken) { if (d[0] >= need) why = 4; }
		else if (d[1] == 0) { if (d[0] >= need) why = 1; }			/* hay escena y no se ve el tone mapping */
		else if (d[2] == 0) why = (d[5] > 0) ? 4 : (d[4] > 0) ? 3 : (d[3] > 0) ? 2 : 0;
	}
	if (!why) { g_hWhy = 0; g_hCount = 0; g_hShown = 0; return; }
	if (why != g_hWhy) { g_hWhy = why; g_hCount = 0; g_hShown = 0; }
	if (++g_hCount >= HEALTH_BAD && !g_hShown) {
		g_hShown = 1;
		g_hShowUntil = now + HEALTH_SHOW_MS;
		slog("AVISO: LensDOF no esta funcionando: %s. %s; aviso en pantalla durante %d s%s", HEALTH_WHY[why],
		     why == 4 ? "Reinstala el mod" : "Puede que DCS se haya actualizado", HEALTH_SHOW_MS / 1000, g_cfg.warn ? "" : " (apagado: warn = 0)");
	}
}

static void onPresent(IDXGISwapChain *sc) {
	if (!g_dev) firstPresent(sc);
	else {
		DXGI_SWAP_CHAIN_DESC sd; memset(&sd, 0, sizeof(sd));
		if (SUCCEEDED(IDXGISwapChain_GetDesc(sc, &sd)) && (sd.BufferDesc.Width != g_scW || sd.BufferDesc.Height != g_scH)) {
			g_scW = sd.BufferDesc.Width; g_scH = sd.BufferDesc.Height;
			memset(g_vcKey, 0, sizeof(g_vcKey));
			slog("pantalla %ux%u", g_scW, g_scH);
		}
	}
	LONG nf = InterlockedIncrement(&g_frames);
	/* los veredictos de las vistas se olvidan cada segundo: van por direccion de memoria, y si DCS libera una vista y
	   crea otra en la misma direccion (al cambiar opciones graficas o de mision) el veredicto viejo no vale */
	{ static ULONGLONG vcT; ULONGLONG t = GetTickCount64(); if (t - vcT >= 1000) { vcT = t; memset(g_vcKey, 0, sizeof(g_vcKey)); } }
	g_ranThisFrame = 0;
	g_lutPrevFrame = g_lutThisFrame; g_lutThisFrame = 0;
	if (g_imm) { pollQueries(); readbackPoll(); }

	{	/* las teclas, solo con este DCS en primer plano: GetAsyncKeyState las ve aunque se pulsen en otro programa
		   (o en la otra instancia de DCS) */
		HWND fw = GetForegroundWindow(); DWORD pid = 0;
		if (fw) GetWindowThreadProcessId(fw, &pid);
		g_fg = pid == GetCurrentProcessId();
	}
	if (keyEdge(0, VK_F10)) {
		slog("Ctrl+Mayus+F10: recargar ajustes y shaders");
		EnterCriticalSection(&g_cs); cfgLoad(); profLoad(); memset(g_anim, 0, sizeof(g_anim)); g_profFrom = -1; logLens("lente"); LeaveCriticalSection(&g_cs);
		releaseShaders(); g_shBroken = 0; g_broken = 0;
		g_hWhy = 0; g_hCount = 0; g_hShown = 0;		/* y el aviso de que no funciona empieza de nuevo */
	}
	if (keyEdge(1, VK_F11)) {
		static const char *names[5] = { "normal", "mapa de desenfoque", "solo copia de la imagen", "solo calculo (sin escribir)", "solo deteccion" };
		g_cfg.debug = (g_cfg.debug + 1) % 5;
		slog("Ctrl+Mayus+F11: depuracion %d (%s)", g_cfg.debug, names[g_cfg.debug]);
	}
	if (keyEdge(3, VK_F9)) {
		EnterCriticalSection(&g_cs);
		profileTo((g_curProf + 1) % g_nprof, 0.0f);
		logLens("Ctrl+Mayus+F9"); osdLens();
		LeaveCriticalSection(&g_cs);
	}
	if (keyEdge(4, VK_F7)) { EnterCriticalSection(&g_cs); apertureStep(-1); logLens("Ctrl+Mayus+F7"); osdLens(); LeaveCriticalSection(&g_cs); }
	if (keyEdge(5, VK_F8)) { EnterCriticalSection(&g_cs); apertureStep(1); logLens("Ctrl+Mayus+F8"); osdLens(); LeaveCriticalSection(&g_cs); }
	if (keyEdge(6, VK_F6)) { EnterCriticalSection(&g_cs); if (!g_pickReq) g_pickReq = 1; LeaveCriticalSection(&g_cs); slog("Ctrl+Mayus+F6: enfocar el punto del centro"); }
	if (keyEdge(7, VK_F5)) { EnterCriticalSection(&g_cs); g_relSeq++; LeaveCriticalSection(&g_cs); slog("Ctrl+Mayus+F5: soltar el punto"); }
	if (keyEdge(2, VK_F12)) { g_cfg.enabled = !g_cfg.enabled; slog("Ctrl+Mayus+F12: efecto %s", g_cfg.enabled ? "encendido" : "apagado"); }

	ULONGLONG now = GetTickCount64();
	healthTick(now);
	if (g_hWhy && g_hShown && g_cfg.warn && now < g_hShowUntil) { g_inside = 1; healthDraw(sc); g_inside = 0; }	/* su dibujo no se analiza */
	if (!g_lastStat) g_lastStat = now;
	if (now - g_lastStat >= 10000) {
		LONG f = nf - g_lastFrames; if (f <= 0) f = 1;
		double s = (double)(now - g_lastStat) / 1000.0;
		LONG seen = InterlockedExchange(&g_toneSeen, 0);
		slog("estado %.0fs: %.1f fps | tone mapping visto %ld, LensDOF aplicado %ld | sin profundidad %ld, sin datos de vista %ld, errores %ld | GPU %.3f ms/fotograma (%d medidas) | %s",
		     s, f / s, (long)seen, (long)InterlockedExchange(&g_runs, 0),
		     (long)InterlockedExchange(&g_skipNoDepth, 0), (long)InterlockedExchange(&g_skipNoView, 0), (long)InterlockedExchange(&g_skipErr, 0),
		     g_gpuMsN ? g_gpuMsSum / g_gpuMsN : 0.0, g_gpuMsN, g_cfg.enabled ? "encendido" : "apagado");
		if (g_gpuMsN) {
			char t[256]; int n = 0;
			for (int k = 0; k <= QM; k++) n += snprintf(t + n, sizeof(t) - n, "%s%s %.3f", k ? ", " : "", g_gpuStepName[k], g_gpuStep[k] / g_gpuMsN);
			slog("  GPU por pasos (ms): %s", t);
			if (g_cfg.debug == 5) slog("  prueba de coste: esos 10 s, %s", g_benchName[g_bench]);
		}
		g_bench = (g_cfg.debug == 5) ? (g_bench + 1) % 4 : 0;
		if (seen == 0 && g_cfg.enabled)
			for (int i = 0; i < g_candN; ++i) slog("  sin tone mapping; dibujo de pantalla completa visto: %s", g_cand[i]);
		g_candN = 0;
		if (g_haveState) {
			static const char *orig[4] = { "centro", "modelo", "externo", "fijo" };
			int o = (int)(g_lastState[10] + 0.5f); if (o < 0 || o > 3) o = 0;
			slog("  enfoque %.1f m (buscado %.1f m en %s, punto %.0f,%.0f), k %.4f, radio de muestreo %.2f px, distancias %.1f-%.1f m, FOV %.2f grados%s",
			     g_lastState[0], g_lastState[1], orig[o], g_lastState[8], g_lastState[9], g_lastState[2], g_lastState[3],
			     g_lastState[4], g_lastState[5], g_lastState[6] * 57.29578f, g_lastState[7] > 0.5f ? "" : " (sin calcular)");
			if (g_cfg.history && g_lastState[26] >= 1.0f)
				slog("  historial: %.0f %% de lo que tapa el primer plano visto antes; la imagen se movio %.1f px desde el fotograma anterior",
				     100.0f * g_lastState[27] / g_lastState[26], g_lastState[28]);
			else if (g_cfg.history)
				slog("  historial: nada delante del enfoque; la imagen se movio %.1f px desde el fotograma anterior", g_lastState[28]);
		}
		g_gpuMsSum = 0; g_gpuMsN = 0; memset(g_gpuStep, 0, sizeof(g_gpuStep));
		g_lastStat = now; g_lastFrames = nf;
	}
}

static HRESULT STDMETHODCALLTYPE h_Present(IDXGISwapChain *sc, UINT si, UINT fl) {
	if (!(fl & DXGI_PRESENT_TEST)) { EnterCriticalSection(&g_cs); onPresent(sc); LeaveCriticalSection(&g_cs); }
	return o_Present(sc, si, fl);
}
static HRESULT STDMETHODCALLTYPE h_Present1(IDXGISwapChain1 *sc, UINT si, UINT fl, const DXGI_PRESENT_PARAMETERS *pp) {
	if (!(fl & DXGI_PRESENT_TEST)) { EnterCriticalSection(&g_cs); onPresent((IDXGISwapChain *)sc); LeaveCriticalSection(&g_cs); }
	return o_Present1(sc, si, fl, pp);
}

static int hookAt(void *target, void *detour, void **orig, const char *name) {
	MH_STATUS s = MH_CreateHook(target, detour, orig);
	if (s != MH_OK) { slog("gancho %s: error MinHook %d", name, (int)s); return 0; }
	return 1;
}

static void install(void) {
	slog("LensDOF %s: instalando ganchos (proceso %lu)", LENSDOF_VERSION, (unsigned long)GetCurrentProcessId());
	HWND w = CreateWindowExW(0, L"STATIC", L"LensDOF", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, NULL, NULL, NULL, NULL);
	if (!w) { slog("ventana de prueba: error %lu", (unsigned long)GetLastError()); return; }
	DXGI_SWAP_CHAIN_DESC sd; memset(&sd, 0, sizeof(sd));
	sd.BufferCount = 1; sd.BufferDesc.Width = 64; sd.BufferDesc.Height = 64;
	sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	sd.OutputWindow = w; sd.SampleDesc.Count = 1; sd.Windowed = TRUE; sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
	ID3D11Device *dev = NULL; ID3D11DeviceContext *ctx = NULL; IDXGISwapChain *sc = NULL;
	D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0, got;
	HRESULT hr = D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &fl, 1, D3D11_SDK_VERSION, &sd, &sc, &dev, &got, &ctx);
	if (FAILED(hr)) { slog("dispositivo de prueba: 0x%08lx", (unsigned long)hr); DestroyWindow(w); return; }
	MH_STATUS ms = MH_Initialize();
	if (ms == MH_OK || ms == MH_ERROR_ALREADY_INITIALIZED) {
		int ok = 1;
		ok &= hookAt((void *)ctx->lpVtbl->Draw, (void *)h_Draw, (void **)&o_Draw, "Draw");
		ok &= hookAt((void *)ctx->lpVtbl->OMSetRenderTargets, (void *)h_OMSetRT, (void **)&o_OMSetRT, "OMSetRenderTargets");
		ok &= hookAt((void *)ctx->lpVtbl->OMSetRenderTargetsAndUnorderedAccessViews, (void *)h_OMSetRTUAV, (void **)&o_OMSetRTUAV, "OMSetRenderTargetsAndUAVs");
		ok &= hookAt((void *)sc->lpVtbl->Present, (void *)h_Present, (void **)&o_Present, "Present");
		IDXGISwapChain1 *sc1 = NULL;
		if (SUCCEEDED(IDXGISwapChain_QueryInterface(sc, &IID_IDXGISwapChain1, (void **)&sc1)) && sc1) {
			ok &= hookAt((void *)sc1->lpVtbl->Present1, (void *)h_Present1, (void **)&o_Present1, "Present1");
			IDXGISwapChain1_Release(sc1);
		}
		ms = MH_EnableHook(MH_ALL_HOOKS);
		slog("ganchos %s (MinHook %d)", ok ? "puestos" : "puestos con errores", (int)ms);
	} else slog("MinHook: error %d", (int)ms);
	ID3D11DeviceContext_Release(ctx); IDXGISwapChain_Release(sc); ID3D11Device_Release(dev);
	DestroyWindow(w);
}

/* ------------------------------------------------------------------------- */
/* Entrada desde Lua y DllMain                                                 */
/* ------------------------------------------------------------------------- */
static void initPaths(void) {
	GetModuleFileNameW(g_self, g_dir, MAX_PATH);
	wchar_t *s = wcsrchr(g_dir, L'\\'); if (s) *s = 0;
	wcscpy(g_logs, g_dir);
	for (int i = 0; i < 2; i++) { s = wcsrchr(g_logs, L'\\'); if (s) *s = 0; }
	wcscat(g_logs, L"\\Logs");
}

/* ------------------------------------------------------------------------- */
/* API de Lua (tabla global LensDOF en el entorno de los hooks de DCS)          */
/* Las funciones del Lua de DCS (5.1) se buscan en el modulo que llama a          */
/* luaopen_lensdof (lua.dll); sin ellas el efecto funciona igual, sin la API.     */
/* ------------------------------------------------------------------------- */
typedef struct lua_State lua_State;
typedef int (*lua_CFunction)(lua_State *);
#define LUA_GLOBALSINDEX (-10002)
#define LUA_TNIL 0
#define LUA_TBOOLEAN 1
#define LUA_TNUMBER 3
#define LUA_TSTRING 4
static struct {
	void (*pushcclosure)(lua_State *, lua_CFunction, int);
	void (*setfield)(lua_State *, int, const char *);
	void (*createtable)(lua_State *, int, int);
	void (*pushnumber)(lua_State *, double);
	void (*pushstring)(lua_State *, const char *);
	void (*pushboolean)(lua_State *, int);
	void (*pushnil)(lua_State *);
	void (*pushvalue)(lua_State *, int);
	double (*tonumber)(lua_State *, int);
	const char *(*tolstring)(lua_State *, int, size_t *);
	int (*toboolean)(lua_State *, int);
	int (*type)(lua_State *, int);
	int (*gettop)(lua_State *);
	void (*rawseti)(lua_State *, int, int);
} LA;

static int luaResolve(HMODULE m) {
	if (!m) return 0;
#define R(f, n) { FARPROC fp = GetProcAddress(m, n); if (!fp) { memset(&LA, 0, sizeof(LA)); return 0; } memcpy(&LA.f, &fp, sizeof(fp)); }
	R(pushcclosure, "lua_pushcclosure") R(setfield, "lua_setfield") R(createtable, "lua_createtable")
	R(pushnumber, "lua_pushnumber") R(pushstring, "lua_pushstring") R(pushboolean, "lua_pushboolean")
	R(pushnil, "lua_pushnil") R(pushvalue, "lua_pushvalue") R(tonumber, "lua_tonumber") R(tolstring, "lua_tolstring")
	R(toboolean, "lua_toboolean") R(type, "lua_type") R(gettop, "lua_gettop") R(rawseti, "lua_rawseti")
#undef R
	return 1;
}

static const char *argStr(lua_State *L, int i) {
	return LA.type(L, i) == LUA_TSTRING ? LA.tolstring(L, i, NULL) : NULL;
}
static void tnum(lua_State *L, const char *k, double v) { LA.pushnumber(L, v); LA.setfield(L, -2, k); }
static void tstr(lua_State *L, const char *k, const char *v) { LA.pushstring(L, v); LA.setfield(L, -2, k); }
static void tbool(lua_State *L, const char *k, int v) { LA.pushboolean(L, v); LA.setfield(L, -2, k); }

/* LensDOF.focus(metros): enfoque externo (Camera6DOF). 0 o nil = automatico. Caduca a los 0,5 s: hay que repetirlo. */
static int l_focus(lua_State *L) {
	double d = LA.type(L, 1) == LUA_TNUMBER ? LA.tonumber(L, 1) : 0.0;
	if (!(d > 0.0) || d > 1.0e6) d = 0.0;
	EnterCriticalSection(&g_cs);
	g_extFocus = (float)d; g_extT = GetTickCount64();
	LeaveCriticalSection(&g_cs);
	return 0;
}

static int profFind(const char *a) {
	if (!a) return -1;
	if (!strcmp(a, "+1") || !strcmp(a, "next")) return (g_curProf + 1) % g_nprof;
	if (!strcmp(a, "-1") || !strcmp(a, "prev")) return (g_curProf + g_nprof - 1) % g_nprof;
	for (int i = 0; i < g_nprof; ++i) if (!_stricmp(g_prof[i].name, a)) return i;
	return -1;
}

/* un ajuste en vivo; los numeros reales pueden cambiar poco a poco (secs > 0). Devuelve 0 si no lo conoce. Con g_cs. */
static int setKey(const char *k, double v, float secs) {
	Config *c = &g_cfg;
	float f = (float)v;
	if (!strcmp(k, "enabled")) c->enabled = v != 0;
	else if (!strcmp(k, "debug")) c->debug = v < 0 ? 0 : v > 5 ? 5 : (int)v;
	else if (!strcmp(k, "transpose")) c->transpose = v != 0;
	else if (!strcmp(k, "fnumber")) {
		float t = clampf(f, 0.0f, 64.0f), fo = g_prof[g_curProf].fopen;
		animStart(&c->fnumber, fEff(), t < fo ? fo : t, t, secs, 1);
	}
	else if (!strcmp(k, "sensor_mm")) animStart(&c->sensor_mm, c->sensor_mm, clampf(f, 4.0f, 100.0f), clampf(f, 4.0f, 100.0f), secs, 0);
	else if (!strcmp(k, "strength")) animStart(&c->strength, c->strength, clampf(f, 0.0f, 20.0f), clampf(f, 0.0f, 20.0f), secs, 0);
	else if (!strcmp(k, "max_radius")) animStart(&c->max_radius, c->max_radius, clampf(f, 0.1f, 10.0f), clampf(f, 0.1f, 10.0f), secs, 0);
	else if (!strcmp(k, "samples")) c->samples = v < 8 ? 8 : v > 256 ? 256 : (int)v;
	else if (!strcmp(k, "focus_mode")) c->focus_mode = v < 0 ? 0 : v > 2 ? 2 : (int)v;
	else if (!strcmp(k, "focus_area")) c->focus_area = clampf(f, 0.05f, 1.0f);
	else if (!strcmp(k, "focus_manual")) c->focus_manual = clampf(f, 0.0f, 100000.0f);
	else if (!strcmp(k, "focus_smooth")) c->focus_smooth = clampf(f, 0.0f, 10.0f);
	else if (!strcmp(k, "focus_max")) c->focus_max = clampf(f, 10.0f, 100000.0f);
	else if (!strcmp(k, "focus_spread")) c->focus_spread = clampf(f, 0.0f, 0.2f);
	else if (!strcmp(k, "focus_external")) c->focus_external = v != 0;
	else if (!strcmp(k, "focus_hold")) c->focus_hold = clampf(f, 0.0f, 10.0f);
	else if (!strcmp(k, "focus_switch")) c->focus_switch = clampf(f, 0.0f, 10.0f);
	else if (!strcmp(k, "vignette")) animStart(&c->vignette, c->vignette, clampf(f, 0.0f, 3.0f), clampf(f, 0.0f, 3.0f), secs, 0);
	else if (!strcmp(k, "ca_lateral")) animStart(&c->ca_lateral, c->ca_lateral, clampf(f, 0.0f, 5.0f), clampf(f, 0.0f, 5.0f), secs, 0);
	else if (!strcmp(k, "flare")) animStart(&c->flare, c->flare, clampf(f, 0.0f, 5.0f), clampf(f, 0.0f, 5.0f), secs, 0);
	else if (!strcmp(k, "flare_threshold")) c->flare_threshold = f;
	else if (!strcmp(k, "breathing")) animStart(&c->breathing, c->breathing, clampf(f, -5.0f, 5.0f), clampf(f, -5.0f, 5.0f), secs, 0);
	else if (!strcmp(k, "breath_near")) c->breath_near = f;
	else if (!strcmp(k, "breath_far")) c->breath_far = f;
	else if (!strcmp(k, "bokeh_lights")) animStart(&c->bokeh_lights, c->bokeh_lights, clampf(f, 0.0f, 5.0f), clampf(f, 0.0f, 5.0f), secs, 0);
	else if (!strcmp(k, "osd")) c->osd = v != 0;
	else if (!strcmp(k, "bokeh_sprites")) c->bokeh_sprites = v != 0;
	else if (!strcmp(k, "history")) c->history = v != 0;
	else if (!strcmp(k, "warn")) c->warn = v != 0;
	else if (!strcmp(k, "transition")) c->transition = clampf(f, 0.0f, 30.0f);
	else return 0;
	cfgClampFx(c);
	return 1;
}

/* LensDOF.set(nombre, valor [, segundos]): cambia un ajuste en vivo (con segundos, los numeros cambian poco a poco).
   "profile" admite el nombre del perfil. Devuelve true si conoce el ajuste. */
static int l_set(lua_State *L) {
	const char *k = argStr(L, 1);
	if (!k) { LA.pushboolean(L, 0); return 1; }
	float secs = LA.type(L, 3) == LUA_TNUMBER ? (float)LA.tonumber(L, 3) : 0.0f;
	if (!numOk(secs)) secs = 0.0f;
	int known;
	double v = 0;
	EnterCriticalSection(&g_cs);
	if (!strcmp(k, "profile")) {
		int i = profFind(argStr(L, 2));
		if (i < 0 && LA.type(L, 2) == LUA_TNUMBER) i = (int)LA.tonumber(L, 2) - 1;
		known = i >= 0 && i < g_nprof;
		if (known) { profileTo(i, secs); logLens("Lua"); }
	} else {
		v = LA.type(L, 2) == LUA_TBOOLEAN ? (LA.toboolean(L, 2) ? 1.0 : 0.0) : LA.tonumber(L, 2);
		known = numOk(v) && setKey(k, v, secs);		/* un NaN o un infinito no se aceptan */
	}
	LeaveCriticalSection(&g_cs);
	if (known) slog("Lua: %s = %g%s", k, v, secs > 0.01f ? " (con transicion)" : ""); else slog("Lua: ajuste desconocido '%s'", k);
	LA.pushboolean(L, known);
	return 1;
}

/* LensDOF.osd(texto [, segundos]): aviso en pantalla (si osd = 1). Devuelve true si se muestra. */
static int l_osd(lua_State *L) {
	const char *t = argStr(L, 1);
	float secs = LA.type(L, 2) == LUA_TNUMBER ? (float)LA.tonumber(L, 2) : 2.5f;
	if (!t || !g_cfg.osd) { LA.pushboolean(L, 0); return 1; }
	osdText(t, secs);
	LA.pushboolean(L, 1);
	return 1;
}

/* LensDOF.pick(): pide la distancia de lo que hay en el centro de la imagen (como Ctrl+Mayus+F6); devuelve si el efecto
   esta en marcha (si no, no llegara). LensDOF.picked(): n. de puntos leidos, distancia del ultimo (m, a lo largo del eje
   de la camara) y n. de veces que se ha pedido soltar (Ctrl+Mayus+F5) */
static int l_pick(lua_State *L) {
	EnterCriticalSection(&g_cs);
	if (!g_pickReq) g_pickReq = 1;
	LeaveCriticalSection(&g_cs);
	LA.pushboolean(L, (GetTickCount64() - g_lastRunTick) < 1000);
	return 1;
}
static int l_picked(lua_State *L) {
	EnterCriticalSection(&g_cs);
	int seq = g_pickSeq, rel = g_relSeq; float d = g_pickDist;
	LeaveCriticalSection(&g_cs);
	LA.pushnumber(L, seq); LA.pushnumber(L, d); LA.pushnumber(L, rel);
	return 3;
}

/* LensDOF.profile([nombre | numero | "+1" | "-1"]): elige perfil; devuelve el nombre del perfil en uso */
static int l_profile(lua_State *L) {
	char name[48];
	EnterCriticalSection(&g_cs);
	int t = LA.type(L, 1);
	float secs = LA.type(L, 2) == LUA_TNUMBER ? (float)LA.tonumber(L, 2) : 0.0f;
	int i = -1;
	if (t == LUA_TNUMBER) i = (int)LA.tonumber(L, 1) - 1;
	else if (t == LUA_TSTRING) i = profFind(LA.tolstring(L, 1, NULL));
	int changed = i >= 0 && i < g_nprof && i != g_curProf;
	if (changed) profileTo(i, secs);
	snprintf(name, sizeof(name), "%s", g_prof[g_curProf].name);
	if (changed) { logLens("Lua"); osdLens(); }
	LeaveCriticalSection(&g_cs);
	LA.pushstring(L, name);
	return 1;
}

/* LensDOF.profiles(): lista de nombres */
static int l_profiles(lua_State *L) {
	EnterCriticalSection(&g_cs);
	int n = g_nprof;
	char names[MAX_PROFILES][48];
	for (int i = 0; i < n; ++i) memcpy(names[i], g_prof[i].name, 48);
	LeaveCriticalSection(&g_cs);
	LA.createtable(L, n, 0);
	for (int i = 0; i < n; ++i) { LA.pushstring(L, names[i]); LA.rawseti(L, -2, i + 1); }
	return 1;
}

/* LensDOF.aperture(+1 | -1): cierra / abre un paso; devuelve el numero f */
static int l_aperture(lua_State *L) {
	double d = LA.tonumber(L, 1);
	EnterCriticalSection(&g_cs);
	if (d != 0) { apertureStep(d > 0 ? 1 : -1); logLens("Lua"); osdLens(); }
	float f = fEff();
	LeaveCriticalSection(&g_cs);
	LA.pushnumber(L, f);
	return 1;
}

/* LensDOF.info(): estado (enfoque segun la GPU, con hasta ~10 fotogramas de retraso) */
static int l_info(lua_State *L) {
	static const char *orig[4] = { "centro", "modelo", "externo", "fijo" };
	EnterCriticalSection(&g_cs);
	animTick();
	int anim = animActive();
	Config c = g_cfg;
	char prof[48]; snprintf(prof, sizeof(prof), "%s", g_prof[g_curProf].name);
	float f = fEff(), fo = g_prof[g_curProf].fopen, ext = extFocusNow();
	float st[32]; memcpy(st, g_lastState, sizeof(st));
	int have = g_haveState, pi = g_curProf + 1, pn = g_nprof;
	LeaveCriticalSection(&g_cs);
	int o = (int)(st[10] + 0.5f); if (o < 0 || o > 3) o = 0;
	LA.createtable(L, 0, 16);
	tstr(L, "version", LENSDOF_VERSION);
	tbool(L, "enabled", c.enabled);
	tnum(L, "debug", c.debug);
	tstr(L, "profile", prof);
	tnum(L, "profile_i", pi); tnum(L, "profile_n", pn);
	tnum(L, "fnumber", f); tnum(L, "fopen", fo);
	tnum(L, "focus_mode", c.focus_mode);
	tbool(L, "focus_external", c.focus_external);
	tnum(L, "strength", c.strength); tnum(L, "max_radius", c.max_radius); tnum(L, "samples", c.samples);
	tnum(L, "sensor_mm", c.sensor_mm); tnum(L, "focus_area", c.focus_area); tnum(L, "focus_manual", c.focus_manual);
	tnum(L, "focus_smooth", c.focus_smooth); tnum(L, "focus_hold", c.focus_hold); tnum(L, "focus_switch", c.focus_switch);
	tnum(L, "vignette", c.vignette); tnum(L, "ca_lateral", c.ca_lateral); tnum(L, "flare", c.flare);
	tnum(L, "breathing", c.breathing); tnum(L, "bokeh_lights", c.bokeh_lights);
	tbool(L, "osd", c.osd); tbool(L, "bokeh_sprites", c.bokeh_sprites); tbool(L, "history", c.history); tbool(L, "warn", c.warn); tnum(L, "transition", c.transition); tbool(L, "transitioning", anim);
	tnum(L, "external", ext);
	if (have) {
		tnum(L, "focus", st[0]); tnum(L, "target", st[1]); tstr(L, "source", orig[o]);
		tnum(L, "fov", st[6] * 57.29578f); tnum(L, "near", st[4]); tnum(L, "far", st[5]);
		tnum(L, "center", st[29]);
	}
	tbool(L, "running", (GetTickCount64() - g_lastRunTick) < 1000);
	return 1;
}

static int luaRegister(lua_State *L, HMODULE m) {
	if (!luaResolve(m)) { slog("API de Lua: no se encuentran las funciones de Lua; sin tabla LensDOF"); return 0; }
	LA.createtable(L, 0, 8);
	LA.pushcclosure(L, l_focus, 0); LA.setfield(L, -2, "focus");
	LA.pushcclosure(L, l_set, 0); LA.setfield(L, -2, "set");
	LA.pushcclosure(L, l_profile, 0); LA.setfield(L, -2, "profile");
	LA.pushcclosure(L, l_profiles, 0); LA.setfield(L, -2, "profiles");
	LA.pushcclosure(L, l_aperture, 0); LA.setfield(L, -2, "aperture");
	LA.pushcclosure(L, l_info, 0); LA.setfield(L, -2, "info");
	LA.pushcclosure(L, l_osd, 0); LA.setfield(L, -2, "osd");
	LA.pushcclosure(L, l_pick, 0); LA.setfield(L, -2, "pick");
	LA.pushcclosure(L, l_picked, 0); LA.setfield(L, -2, "picked");
	LA.pushstring(L, LENSDOF_VERSION); LA.setfield(L, -2, "version");
	LA.pushvalue(L, -1); LA.setfield(L, LUA_GLOBALSINDEX, "LensDOF");	/* global LensDOF; la tabla queda para require */
	slog("API de Lua: tabla global LensDOF");
	return 1;
}

__declspec(dllexport) int luaopen_lensdof(lua_State *L) {
	HMODULE lm = NULL;
	GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
	                   (LPCWSTR)__builtin_return_address(0), &lm);
	if (InterlockedExchange(&g_started, 1)) return (L && luaRegister(L, lm)) ? 1 : 0;	/* otro estado de Lua: solo la API */
	initPaths();
	QueryPerformanceFrequency(&g_qpf);
	wchar_t p[MAX_PATH];
	swprintf(p, MAX_PATH, L"%ls\\LensDOF.off", g_dir);
	if (GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES) return 0;
	swprintf(p, MAX_PATH, L"%ls\\LensDOF.log", g_logs);
	g_log = _wfopen(p, L"w");
	cfgLoad();
	profLoad();
	logLens("lente");
	{	/* solo pruebas (dev/wine): un aviso en pantalla desde el arranque */
		char t[80];
		if (GetEnvironmentVariableA("LENSDOF_PRUEBA_AVISO", t, sizeof(t)) > 0) osdText(t, 600.0f);
		if (GetEnvironmentVariableA("LENSDOF_PRUEBA_SALUD", t, sizeof(t)) > 0 && atoi(t) > 0) HEALTH_MS = (ULONGLONG)atoi(t);
		if (GetEnvironmentVariableA("LENSDOF_PRUEBA_PUNTO", t, sizeof(t)) > 0) g_pickReq = 1;	/* pruebas: pide el punto del centro al arrancar */
	}
	install();
	return (L && luaRegister(L, lm)) ? 1 : 0;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID x) {
	(void)x;
	if (r == DLL_PROCESS_ATTACH) { g_self = h; DisableThreadLibraryCalls(h); InitializeCriticalSection(&g_logCs); InitializeCriticalSection(&g_cs); }
	return TRUE;
}
