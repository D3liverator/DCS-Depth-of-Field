// ===========================================================================
// DCS-Depth-of-Field (LensDOF) - shaders de la profundidad de campo
// Autor: Deliverator
// La DLL compila este archivo al arrancar DCS y al pulsar Ctrl+Mayus+F10 (sin reiniciar DCS).
// Si hay un error de compilacion, el efecto se desactiva y el error queda en Logs\LensDOF.log.
// Comentarios en ASCII (sin acentos) a proposito.
//
// Pasos (los lanza la DLL justo antes del tone mapping de DCS, sobre la imagen HDR):
//   CS_Focus     un grupo de 16x12 hilos: punto de enfoque (stencil: modelos), suavizado, rango de distancias
//   CS_Down      media resolucion: color medio y desenfoque (CoC con signo) de cada bloque de 2x2
//   CS_Pre       media resolucion: capas de detras, de delante y de lo que no esta delante (la DLL hace sus piramides)
//   CS_TileMax   mosaicos de 16x16: radio maximo del primer plano;  CS_TileDilate: el que llega desde los vecinos
//   CS_Bokeh     media resolucion: desenfoque por recogida en dos capas (fondo y primer plano) con la forma del
//                perfil de lente; el primer plano se extiende por encima de lo enfocado
//   CS_Filter    media resolucion: 3x3 sobre las dos capas
//   CS_SprPick   mosaicos de 8x8: la luz puntual mas destacada de cada uno (para salpicarla con su disco)
//   VS_Spr/PS_Spr media resolucion: un disco por luz, con la forma y el reparto de luz del perfil (aro, color, remolino)
//   CS_Bright    media resolucion: luces fuertes (para los destellos)
//   CS_Streak    media resolucion: raya horizontal de las luces (dos pasadas)
//   CS_GBlur     media resolucion: imagen difuminada (entorno de las luces), horizontal y vertical
//   CS_SunReduce un grupo: posicion del sol (gSunDirV), brillo y color de su luz (fantasmas)
//   PS_Composite resolucion completa: ampliacion de las dos capas y mezcla con la imagen nitida; respiracion de foco,
//                aberracion cromatica lateral, vineteo y destellos
// Definiciones que pone la DLL: MSAA_SAMPLES (1, 2, 4, 8) y, si C6_TRANSPOSE, matrices traspuestas.
// ===========================================================================

#ifndef MSAA_SAMPLES
#define MSAA_SAMPLES 1
#endif

// ----- Datos de la vista de DCS (copia exacta de cPerView de Bazar\shaders\common\context.hlsl) ------
#define MAX_SHADOWMAP_COUNT 10
cbuffer cPerView : register(b7)
{
	float4x4 gLocal, gLocalInv;
	float4x4 gView, gViewInv;
	float4x4 gProj, gProjInv;
	float4x4 gViewProj, gViewProjInv;
	float4x4 gPrevFrameTransform;
	float4x4 gPrevFrameViewProj;
	float4x4 gCloudShadowsProj;
	float4x4 gTerrainShadowMatrix;
	float4x4 gTerrainMaskMatrix;
	float4x4 gSecondaryShadowmapMatrix[MAX_SHADOWMAP_COUNT];
	float4x4 gClipCockpit;
	float3	 gSunDirV;		float gModelClipLevel;
	float3	 gOrigin;		float gCameraHeightAbs;
	float3	 gCameraPos;	float gFogCameraHeightNorm;
	float3	 gMoonDirV;		float gPrevFrameTimeDelta;
	float4	 gNearFarFovZoom; // near, far, fov (rad, horizontal), fov/60grad
};

// ----- Parametros (los pone la DLL desde LensDOF.cfg y la API de Lua) ---------------------------------
cbuffer LensParams : register(b0)
{
	float2 pSize;			// resolucion completa (px)
	float2 pHalf;			// media resolucion (px)
	float  pFNumber;		// numero f
	float  pSensorMM;		// ancho del sensor (mm)
	float  pStrength;		// multiplicador artistico
	float  pMaxRadius;		// radio maximo, fraccion del ancho de la imagen
	float  pFocusManual;	// enfoque fijo en metros (0 = automatico)
	float  pFocusTau;		// suavizado del enfoque (s)
	float  pDt;				// tiempo desde el fotograma anterior (s)
	float  pDebug;			// 0 normal, 1 mapa, 2 solo copia, 3 sin escribir, 4 solo deteccion; prueba de coste: 5 sin fondo, 6 sin primer plano, 7 sin ninguno
	float  pSamples;		// muestras del bokeh
	float  pFocusMax;		// enfoque maximo (m)
	float  pFocusSpread;	// separacion de los 5 puntos del centro (fraccion del alto)
	float  pFocusMode;		// 0 centro, 1 modelo mas proximo al centro, 2 modelo mas cercano a la camara
	float  pFocusArea;		// alto de la zona donde se buscan modelos (fraccion del alto de la imagen)
	float  pFocusExt;		// enfoque externo en metros (API de Lua); 0 = no hay
	float  pFocusHold;		// s: si el modelo enfocado se pierde, se mantiene su distancia este tiempo
	float  pFocusSwitch;	// s: otro modelo tiene que ganar este tiempo seguido para quitarle el enfoque
	// perfil de lente (LensDOF_perfiles.cfg), ya ajustado por la DLL a lo cerrado que este el diafragma
	float  lBlades;			// laminas (0 = circulo)
	float  lRotation;		// giro del poligono (rad)
	float  lRound;			// 0 poligono recto, 1 circulo
	float  lSqueeze;		// anamorfico (>1 ovalos verticales)
	float  lRimFront;		// borde brillante delante
	float  lRimBack;		// borde brillante detras (pompa de jabon)
	float  lCatEye;			// ojo de gato hacia los bordes
	float  lField;			// curvatura de campo
	float  lCA;				// aberracion cromatica del bokeh
	float  lHighlight;		// realce de luces fuertes
	float  lGlow;			// halo a plena apertura
	float  lLights;			// realce de las luces pequenas en lo desenfocado (bokeh_lights)
	// efectos de lente sobre toda la imagen (perfil x multiplicador de LensDOF.cfg)
	float  eVignette;		// vineteo: oscurecimiento de las esquinas (0..1)
	float  eCALat;			// aberracion cromatica lateral: separacion de rojo y azul en las esquinas (fraccion del ancho)
	float  eStreak;			// raya horizontal de las luces fuertes (anamorfico)
	float  eStreakLen;		// largo de la raya (fraccion del ancho)
	float  eGhosts;			// fantasmas (reflejos internos) de las luces fuertes
	float  eFlareThr;		// luminancia HDR desde la que una luz da destellos
	float  eBreath;			// respiracion de foco: aumento (fraccion) con el enfoque cerca frente a infinito
	float  eBreathNear;		// m: enfoque "cerca" de la respiracion
	float  eBreathFar;		// m: enfoque "lejos" (sin respiracion)
	float  eStreakStep;		// separacion de las tomas de la raya en esta pasada (la pone la DLL: 1 y luego mas)
	float  eBlurDir;		// CS_GBlur: 0 horizontal, 1 vertical (la pone la DLL)
	float  lSwirl;			// remolino: discos estrechados en la direccion radial hacia los bordes
	float  lRimWidth;		// ancho del borde brillante (fraccion del radio)
	float  lCoreBack;		// centro del disco mas brillante (+) u oscuro (-), detras del enfoque
	float  lCoreFront;		// lo mismo delante
	float  lObstruct;		// catadioptrico: fraccion del radio tapada por el espejo central (discos en rosquilla)
	// aviso en pantalla (la DLL; texto ASCII de hasta 64 caracteres, 4 por uint)
	float  oAlpha;			// 0 = sin aviso
	float  oLen;			// caracteres
	float  oScale;			// px por pixel de la fuente (8x16)
	float  oPad;
	uint4  oText[4];
};

// ----- Destellos calculados por la DLL desde el esquema optico del perfil (fantasmas) y luces salpicadas ---------
#define MAX_GHOSTS 16
cbuffer FlareParams : register(b1)
{
	float  fGhosts;			// numero de fantasmas
	float  fStreakTint;		// color de la raya: 0 azul, 1 calido
	float  fVeil;			// velo (luz parasita)
	float  fStar;			// estrella de difraccion
	float  fStarLen;		// largo de sus puntas (fraccion del ancho)
	float  fGhostSqueeze;	// anamorfico: fantasmas alargados en horizontal
	float  fSprites;		// 1 = las luces puntuales se salpican con su disco (CS_SprPick + PS_Spr)
	float  fHistory;		// 1 = lo que tapa el primer plano se toma de los fotogramas anteriores (CS_Hist)
	float4 gA[MAX_GHOSTS];	// k (centro = k x posicion de la luz respecto al centro), radio, k del recorte, radio del recorte
	float4 gB[MAX_GHOSTS];	// color e intensidad
};

// Estado que se conserva entre fotogramas (en la GPU):
//   [0] = (enfoque suavizado m, enfoque buscado m, k, radio de muestreo px completos)
//   [1] = (distancia minima, distancia maxima, fov rad, 1 si es valido)
//   [2] = (punto de enfoque x, y en px, origen: 0 centro / 1 modelo / 2 externo / 3 fijo, luminancia media de la imagen)
//   [3] = (sol o luz dominante x, y en uv, energia relativa 0..1, 1 si es valido)    (CS_SunReduce; fantasmas)
//   [4] = (color de esa luz, normalizado a luminancia 1; 1 si la posicion es la del sol de DCS)
//   [5] = (modelo enfocado: x, y en px, distancia, 1 si lo hay)                                     (autofoco estable)
//   [6] = (s que lleva ganando otro modelo, s que lleva perdido el enfocado, 0, 0)
// (bufer tipado R32_FLOAT de 32 valores: la lectura de un UAV tipado solo esta garantizada en D3D11 con R32)
RWBuffer<float> uState : register(u0);
Buffer<float>   sState : register(t3);
float4 stateAt(uint i) { return float4(sState[i * 4], sState[i * 4 + 1], sState[i * 4 + 2], sState[i * 4 + 3]); }
void stateSet(uint i, float4 v) { uState[i * 4] = v.x; uState[i * 4 + 1] = v.y; uState[i * 4 + 2] = v.z; uState[i * 4 + 3] = v.w; }

Texture2D<float4> tColor : register(t0);	// imagen HDR resuelta (resolucion completa)
#if MSAA_SAMPLES > 1
Texture2DMS<float, MSAA_SAMPLES> tDepth : register(t1);
Texture2DMS<uint2, MSAA_SAMPLES> tStencil : register(t5);
float loadDepth(int2 p) { return tDepth.Load(p, 0); }
uint loadStencil(int2 p) { return tStencil.Load(p, 0).g; }
#else
Texture2D<float> tDepth : register(t1);
Texture2D<uint2> tStencil : register(t5);
float loadDepth(int2 p) { return tDepth.Load(int3(p, 0)); }
uint loadStencil(int2 p) { return tStencil.Load(int3(p, 0)).g; }
#endif
Texture2D<float4> tHalf  : register(t2);	// media resolucion: rgb color, a = CoC con signo (px completos)
Texture2D<float4> tBokeh : register(t4);	// media resolucion: fondo desenfocado, premultiplicado (rgb * a, a = valido)
Texture2D<float4> tNear  : register(t6);	// media resolucion: primer plano desenfocado, premultiplicado (a = cobertura)
Texture2D<float4> tFlare : register(t7);	// media resolucion: raya de las luces fuertes (CS_Bright + CS_Streak)
// piramides (niveles de detalle, GenerateMips) de media resolucion, premultiplicadas (rgb * w, w):
Texture2D<float4> tFarP  : register(t8);	// lo de detras del enfoque
Texture2D<float4> tNearP : register(t9);	// lo de delante del enfoque
Texture2D<float4> tBackP : register(t10);	// todo lo que no esta delante (para reconstruir lo que tapa el primer plano)
Texture2D<float>  tTile  : register(t11);	// mosaicos: radio del primer plano que llega a cada uno (px de media resolucion)
Texture2D<float4> tSprA  : register(t12);	// mosaicos de 8x8: luz elegida (rgb energia, a = CoC con signo en px de media resolucion)
Texture2D<float4> tSprB  : register(t13);	// mosaicos de 8x8: su posicion (x, y en px de media resolucion), z = 1 si hay luz
Texture2D<float4> tBackP2 : register(t15);	// lo mismo para lo muy desenfocado: todo lo que no esta muy delante
Texture2D<float4> tSpr   : register(t14);	// media resolucion: las luces salpicadas (se suman a la imagen)
SamplerState sLinear : register(s0);

RWTexture2D<float4> uHalf  : register(u1);
RWTexture2D<float4> uBokeh : register(u2);
RWTexture2D<float4> uNear  : register(u3);
RWTexture2D<float4> uBack  : register(u4);
RWTexture2D<float>  uTile  : register(u5);
RWTexture2D<float4> uBack2 : register(u6);
// historial (v0.10): lo ultimo que se vio en cada sitio que no estaba delante, recolocado cada fotograma con
// gPrevFrameTransform. A = lo que no esta delante (CoC > -1 px); B = lo que no esta muy delante (CoC > -8 px)
Texture2D<float4> tHistA : register(t16);	// rgb, a = vigencia (1 recien visto; baja con el tiempo)
Texture2D<float4> tHistB : register(t17);
Texture2D<float2> tHistD : register(t18);	// profundidad de A (r) y de B (g)
RWTexture2D<float2> uHistD : register(u7);

// tipo de superficie en el stencil de DCS (common/stencil.hlsl): bits 3-5; 1 = modelo
#define STENCIL_COMPOSITION_MASK  (7 << 3)
#define STENCIL_COMPOSITION_MODEL (1 << 3)

float lumOf(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }
float smooth01(float a, float b, float x) { float t = saturate((x - a) / (b - a)); return t * t * (3.0 - 2.0 * t); }

// ----- Distancias y lente ------------------------------------------------------------------------------
float distOf(float depth)
{
#ifdef C6_TRANSPOSE
	float4 q = mul(gProjInv, float4(0, 0, depth, 1));
#else
	float4 q = mul(float4(0, 0, depth, 1), gProjInv);
#endif
	float d = q.z / q.w;
	if (!(d > 0.0)) d = 1.0e6;
	return clamp(d, 0.05, 1.0e6);
}

int2 clampPx(int2 p) { return clamp(p, int2(0, 0), int2(pSize) - 1); }
float distAt(int2 p) { return distOf(loadDepth(clampPx(p))); }
bool isModelAt(int2 p) { return (loadStencil(clampPx(p)) & STENCIL_COMPOSITION_MASK) == STENCIL_COMPOSITION_MODEL; }

// CoC con signo en px de resolucion completa: negativo delante del enfoque, positivo detras.
// Crece con la distancia, asi que comparar CoC con signo es comparar distancias.
float cocOf(float d, float S, float k, float maxR)
{
	return clamp(k * (d - S) / d, -maxR, maxR);
}

float maxRadiusPx() { return max(1.0, pMaxRadius * pSize.x); }

// posicion en la imagen: (0,0) centro, longitud 1 en las esquinas
float2 screenPos(float2 px)
{
	float2 v = (px / pSize) * 2.0 - 1.0;
	v.x *= pSize.x / pSize.y;
	return v / length(float2(pSize.x / pSize.y, 1.0));
}

// curvatura de campo: el plano enfocado se curva hacia las esquinas
float focusAt(float S, float2 px)
{
	float2 sp = screenPos(px);
	return S * max(0.05, 1.0 + lField * dot(sp, sp));
}

float cocAt(float d, float2 px, float S, float k, float maxR)
{
	return cocOf(d, focusAt(S, px), k, maxR);
}

// Diafragma: radio relativo del poligono de lBlades lados (curvados segun lRound) en la direccion ed (unitaria)
float irisR(float2 ed)
{
	if (lBlades < 3.0) return 1.0;
	float seg = 6.2831853 / lBlades;
	float th = atan2(ed.y, ed.x) - lRotation;
	float m = th - seg * floor(th / seg) - seg * 0.5;
	float poly = cos(seg * 0.5) / cos(m);
	return lerp(poly, 1.0, lRound);
}

// Forma del bokeh: radio relativo (0..1] del disco de una luz en la direccion dir (vector unitario, del centro del
// disco hacia afuera), para una luz en la posicion sp de la imagen. Todas las formas caben en el circulo unidad.
float shapeR(float2 dir, float2 sp)
{
	// anamorfico: ovalo (estrecho en x si lSqueeze > 1)
	float2 e = float2(dir.x * lSqueeze, dir.y);
	float le = length(e);
	float2 ed = e / le;
	float r = irisR(ed);
	r = r / max(le, 1.0);
	float rho = length(sp);
	// remolino (astigmatismo): hacia los bordes el disco se estrecha en la direccion radial y queda alargado en la
	// tangencial; los discos giran alrededor del centro de la imagen
	if (lSwirl > 0.0 && rho > 1.0e-4) {
		float2 u = sp / rho;
		float m = 1.0 - lSwirl * smooth01(0.08, 0.5, rho);
		float dr = dot(dir, u) / m;
		float dt = dir.x * u.y - dir.y * u.x;
		r = min(r, 1.0 / sqrt(dr * dr + dt * dt));
	}
	// ojo de gato: interseccion con un segundo disco desplazado hacia el centro de la imagen
	if (lCatEye > 0.0) {
		float2 c2 = -sp * lCatEye;
		float b = dot(dir, c2);
		float q = b * b - dot(c2, c2) + 1.0;
		float t = b + sqrt(max(q, 0.0));
		r = min(r, max(t, 0.0));
	}
	return r;
}

// Area (relativa) del disco del primer plano de radio rn con su forma (ojo de gato, remolino, laminas) para la luz en
// sp, con el reparto de la recogida (radio lineal, peso 2t, borde suave de 1 px): la integral en el radio esta hecha a
// mano y solo se recorren 12 direcciones (v0.10.13: antes se sumaba en cada muestra, shapeR incluido, tambien en las
// que no eran de delante, y era casi todo el coste del desenfoque: 1,6 de 1,9 ms en el registro del usuario)
float nearArea(float rn, float2 sp)
{
	float rg = rn + 1.0;
	float acc = 0.0;
	[unroll] for (int i = 0; i < 12; ++i) {
		float a = ((float)i + 0.5) * 0.52359878;
		float sh = shapeR(float2(cos(a), sin(a)), sp);
		float b = rn * sh / rg;				// hasta aqui cuenta entero
		float e = (rn * sh + 1.0) / rg;		// aqui llega a cero
		acc += b * b + rg * (e * (e * e - b * b) - 0.66666667 * (e * e * e - b * b * b));
	}
	return acc / 12.0;
}

// Espejos (lObstruct > 0): el ojo de gato recorta la rosquilla sin deformarla, y hacia los bordes de la imagen queda
// una media luna (v0.10.8). Devuelve por cuanto hay que multiplicar el radio relativo x = r / (R * shapeR) para que
// el aro y el hueco se midan en el disco sin recortar
float ringK(float2 dir, float2 sp)
{
	if (lObstruct <= 0.0 || lCatEye <= 0.0) return 1.0;
	float2 c2 = -sp * lCatEye;
	float b = dot(dir, c2);
	float t = max(b + sqrt(max(b * b - dot(c2, c2) + 1.0, 0.0)), 0.0);
	return min(t, 1.0);
}

// Aberracion cromatica del bokeh: cuanto mayor (o menor) es el disco de cada color. lCA > 0: borde verde detras del
// enfoque y magenta delante (lentes corregidas); lCA < 0: borde calido (rojo y amarillo) detras y azulado delante
// (tripletes y lentes sencillas, como el Trioplan)
float3 caScale(bool back)
{
	float3 v = (lCA >= 0.0) ? float3(-1.0, 1.0, -1.0) : float3(1.0, 0.25, -1.0);
	return 1.0 + abs(lCA) * (back ? v : -v);
}

// Reparto de la luz dentro del disco (x = radio relativo, 0 centro, 1 borde): borde brillante de ancho wd (rim > 0;
// rim < 0 = borde blando que se apaga) y centro mas brillante u oscuro (core). Lo que mas distingue a una lente.
float discW(float x, float rim, float core, float wd)
{
	float e = smooth01(1.0 - wd, 1.0, x);
	float w = (rim >= 0.0) ? 1.0 + rim * 2.0 * e : 1.0 + rim * smooth01(1.0 - max(wd, 0.5), 1.0, x);
	float hole = (lObstruct > 0.0) ? lerp(0.02, 1.0, smooth01(lObstruct - 0.06, lObstruct + 0.06, x)) : 1.0;
	return max(w + core * (1.0 - x * x), 0.02) * hole;
}

// ----- CS_Focus: punto de enfoque y rango (un grupo de 16x12 hilos) ---------------------------------------
#define FGX 16
#define FGY 12
groupshared uint gsKey;
groupshared uint gsDmin, gsDmax;
groupshared uint gsWinX, gsWinY, gsWinD;
groupshared uint gsIncKey, gsIncX, gsIncY, gsIncD;	// el modelo que ya estaba enfocado (o el mas parecido)
groupshared float gsLum[FGX * FGY];

[numthreads(FGX, FGY, 1)]
void CS_Focus(uint3 gt : SV_GroupThreadID, uint gi : SV_GroupIndex)
{
	if (gi == 0) {
		gsKey = 0xFFFFFFFF;
		gsDmin = asuint(1.0e9);
		gsDmax = 0;
		gsWinX = 0; gsWinY = 0; gsWinD = asuint(0.0);
		gsIncKey = 0xFFFFFFFF; gsIncX = 0; gsIncY = 0; gsIncD = asuint(0.0);
	}
	GroupMemoryBarrierWithGroupSync();

	// rango de distancias de toda la imagen: un punto por hilo
	float2 uvR = (float2(gt.xy) + 0.5) / float2(FGX, FGY);
	float dr = min(distAt(int2(uvR * pSize)), 60000.0);
	InterlockedMin(gsDmin, asuint(dr));
	InterlockedMax(gsDmax, asuint(dr));
	// luminancia de la imagen (media geometrica): el umbral de los destellos va en proporcion a ella
	gsLum[gi] = log(max(lumOf(tColor.Load(int3(int2(uvR * pSize), 0)).rgb), 1.0e-4));

	// busqueda de modelos (aviones...) en la zona central: 4 puntos por hilo
	int2 c = int2(pSize * 0.5);
	float hs = max(pFocusArea, 0.02) * 0.5 * pSize.y;
	uint best = 0xFFFFFFFF;
	int2 bestP = c;
	float bestD = 0.0;
	// autofoco estable: se busca tambien el modelo que ya estaba enfocado (cerca de su punto y a una distancia parecida)
	float4 prevM = float4(uState[20], uState[21], uState[22], uState[23]);
	float incR = 0.08 * pSize.y;
	uint inc = 0xFFFFFFFF;
	int2 incP = c;
	float incD = 0.0;
	if (pFocusMode > 0.5) {
		[unroll] for (uint j = 0; j < 4; ++j) {
			float2 sub = float2(j & 1, j >> 1) * 0.5 + 0.25;
			float2 t = (float2(gt.xy) + sub) / float2(FGX, FGY) * 2.0 - 1.0;	// -1..1
			int2 p = c + int2(t * hs * float2((float)FGX / FGY, 1.0));
			if (isModelAt(p)) {
				float dq = distAt(p);
				uint key;
				if (pFocusMode < 1.5)
					key = (min((uint)(length(t) * 2048.0), 4095u) << 20) | min((uint)(dq * 0.1), 1048575u);	// proximo al centro
				else
					key = asuint(dq);																			// mas cercano
				if (key < best) { best = key; bestP = p; bestD = dq; }
				float dpx = length(float2(p) - prevM.xy);
				if (prevM.w > 0.5 && prevM.z > 0.0 && dpx < incR && abs(log(dq / prevM.z)) < 0.3) {
					uint ik = (min((uint)dpx, 4095u) << 20) | min((uint)(dq * 0.1), 1048575u);
					if (ik < inc) { inc = ik; incP = p; incD = dq; }
				}
			}
		}
		InterlockedMin(gsKey, best);
		InterlockedMin(gsIncKey, inc);
	}
	GroupMemoryBarrierWithGroupSync();
	if (best != 0xFFFFFFFF && best == gsKey) {
		gsWinX = (uint)bestP.x; gsWinY = (uint)bestP.y; gsWinD = asuint(bestD);
	}
	if (inc != 0xFFFFFFFF && inc == gsIncKey) {
		gsIncX = (uint)incP.x; gsIncY = (uint)incP.y; gsIncD = asuint(incD);
	}
	GroupMemoryBarrierWithGroupSync();
	if (gi != 0) return;

	// enfoque buscado: externo > fijo > modelo > centro (lo mas cercano de 5 puntos)
	int s = max(1, (int)(pFocusSpread * pSize.y));
	float dc = distAt(c);
	dc = min(dc, distAt(c + int2( s, 0)));
	dc = min(dc, distAt(c + int2(-s, 0)));
	dc = min(dc, distAt(c + int2(0,  s)));
	dc = min(dc, distAt(c + int2(0, -s)));
	float target = dc;
	float2 fp = float2(c);
	float origin = 0.0;
	// autofoco estable: el modelo enfocado sigue mientras se vea; otro se lo quita solo si gana pFocusSwitch s
	// seguidos; si se pierde (tapado por el humo u otro avion), se mantiene su distancia pFocusHold s
	float chT = uState[24], holdT = uState[25];
	float2 mP = float2(c);
	float mD = 0.0;
	bool useM = false;
	if (pFocusMode > 0.5) {
		bool haveB = gsKey != 0xFFFFFFFF, haveI = gsIncKey != 0xFFFFFFFF;
		float2 bP = float2(gsWinX, gsWinY), iP = float2(gsIncX, gsIncY);
		float bD = asfloat(gsWinD), iD = asfloat(gsIncD);
		if (haveI) {
			holdT = 0.0;
			bool same = haveB && length(bP - iP) < incR && abs(log(bD / max(iD, 1.0e-3))) < 0.3;
			if (!haveB || same) { chT = 0.0; mP = same ? bP : iP; mD = same ? bD : iD; }
			else {
				chT += pDt;
				if (chT >= pFocusSwitch) { chT = 0.0; mP = bP; mD = bD; } else { mP = iP; mD = iD; }
			}
			useM = true;
		} else if (prevM.w > 0.5 && holdT < pFocusHold) {
			holdT += pDt; chT = 0.0; mP = prevM.xy; mD = prevM.z; useM = true;
		} else if (haveB) {
			holdT = 0.0; chT = 0.0; mP = bP; mD = bD; useM = true;
		}
	}
	uState[20] = useM ? mP.x : prevM.x; uState[21] = useM ? mP.y : prevM.y;
	uState[22] = useM ? mD : prevM.z; uState[23] = useM ? 1.0 : 0.0;
	uState[24] = chT; uState[25] = holdT;
	if (useM) { target = mD; fp = mP; origin = 1.0; }
	if (pFocusManual > 0.0) { target = pFocusManual; fp = float2(c); origin = 3.0; }
	if (pFocusExt > 0.0) { target = pFocusExt; fp = float2(c); origin = 2.0; }
	target = clamp(target, 0.1, pFocusMax);

	// suavizado en escala logaritmica (igual de suave de 50 a 100 m que de 500 a 1000 m)
	float prev = uState[0];
	float S = target;
	if (prev > 0.0 && prev < 1.0e7 && uState[7] > 0.5) {
		float a = 1.0 - exp(-pDt / max(pFocusTau, 1.0e-3));
		S = exp(lerp(log(prev), log(target), saturate(a)));
	}

	float dmin = asfloat(gsDmin), dmax = asfloat(gsDmax);
	float fov = clamp(gNearFarFovZoom.z, 1.0e-4, 3.0);
	float fm = (pSensorMM * 0.0005) / tan(fov * 0.5);	// focal equivalente (m)
	float A = fm / max(pFNumber, 0.5);					// diametro de apertura (m)
	float Sl = max(S, fm * 2.0);
	float cocInf = A * fm / (Sl - fm);					// diametro en el sensor con d infinita (m)
	float k = 0.5 * cocInf * (pSize.x / (pSensorMM * 0.001)) * pStrength;
	float maxR = maxRadiusPx();
	float rk = min(maxR, max(abs(cocOf(dmin, Sl, k, maxR)), abs(cocOf(dmax, Sl, k, maxR))));

	stateSet(0, float4(Sl, target, k, rk));
	stateSet(1, float4(dmin, dmax, fov, 1.0));
	float lsum = 0.0;
	for (uint li = 0; li < FGX * FGY; ++li) lsum += gsLum[li];
	float lavg = exp(lsum / (float)(FGX * FGY));
	float lprev = uState[11];
	if (lprev > 0.0 && lprev < 1.0e6) lavg = exp(lerp(log(lprev), log(lavg), saturate(1.0 - exp(-pDt / 0.5))));	// adaptacion de 0,5 s
	stateSet(2, float4(fp, origin, lavg));
}

// ----- CS_Down: media resolucion --------------------------------------------------------------------------
[numthreads(8, 8, 1)]
void CS_Down(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= (uint2)pHalf)) return;
	float4 st = stateAt(0);
	float maxR = maxRadiusPx();
	int2 p0 = int2(id.xy) * 2;
	float3 col = 0;
	float cmin = 1.0e9;
	[unroll] for (int j = 0; j < 4; ++j) {
		int2 p = min(p0 + int2(j & 1, j >> 1), int2(pSize) - 1);
		col += tColor.Load(int3(p, 0)).rgb;
		// el CoC del bloque es el de lo mas cercano (lo de delante manda en los bordes)
		cmin = min(cmin, cocAt(distAt(p), float2(p) + 0.5, st.x, st.z, maxR));
	}
	uHalf[id.xy] = float4(col * 0.25, cmin);
}

// ----- Desenfoque en dos capas ----------------------------------------------------------------------------------
// Detras del enfoque (fondo) y delante (primer plano) se desenfocan por separado, a media resolucion:
//   - el fondo recoge, en su propio radio, solo lo que esta detras del enfoque (sin halos de lo enfocado);
//   - el primer plano recoge en el radio de lo de delante que llega a su mosaico, y su cobertura (alfa) se extiende
//     por encima de lo enfocado y del fondo, como en una lente real;
//   - detras de un borde desenfocado de delante se ve lo que tapa: se reconstruye con la media de lo que no esta
//     delante alrededor (tBackP).
// Las muestras se toman de piramides (niveles de detalle) al nivel de la separacion entre muestras: con discos grandes
// no salen rayas ni grano, y sin ruido la imagen es estable de un fotograma a otro.
#define TILE 16


// realce de las luces fuertes (pesan mas en el bokeh)
float highW(float3 c)
{
	return 1.0 + lHighlight * saturate(log2(1.0 + lumOf(c)) - 1.0);
}

// muestras de la recogida segun el radio (px de media resolucion): mas cuanto mayor es el disco
int samplesFor(float rad)
{
	int n0 = clamp((int)pSamples, 8, 256);
	// (v0.10.6: crecia demasiado despacio; con desenfoques grandes, a f/1.4, quedaban pocas muestras y se veia a bloques)
	// un disco pequeno no necesita mas muestras que puntos tiene (v0.10.11: antes, `samples` como poco aunque midiera 1 px)
	int nmin = min(n0, 8 + (int)(6.2831853 * (rad + 1.0) * (rad + 1.0)));
	return clamp((int)((float)n0 * max(1.0, rad / 10.0)), nmin, min(256, 4 * n0));
}

// muestras del fondo: crecen mas despacio (v0.10.10). El fondo suele llenar la imagen y era casi todo el coste (registro
// del usuario: 1,2-1,8 ms de 2); los bloques de la v0.10.6 eran del primer plano, que mezcla desenfoques distintos
int samplesFar(float rad)
{
	int n0 = clamp((int)pSamples, 8, 256);
	int nmin = min(n0, 8 + (int)(4.7123890 * rad * rad));
	return clamp((int)((float)n0 * max(1.0, rad / 24.0)), nmin, min(256, 3 * n0));
}

// nivel de detalle: el de la separacion entre muestras (cada muestra resume la zona que le toca)
float lodFor(float rad, int n)
{
	return log2(max(rad * 1.7724539 / sqrt((float)n), 1.0));
}

#define NEAR_LOW 12.0		// CoC (px de media resolucion) desde el que el primer plano se calcula en 1 de cada 4 puntos

float2 mirrorHalf(float2 q)
{
	float2 m = pHalf - 1.0;
	q = abs(q);
	return m - abs(m - q);
}

// luz puntual: cuanto destaca un punto sobre el anillo de 3 px que lo rodea y sobre la media de la imagen (0..1)
float pointness(int2 p, float3 c, out float3 ringC)
{
	int2 lim = int2(pHalf) - 1;
	ringC = 0;
	[unroll] for (int k = 0; k < 8; ++k) {
		float a = (float)k * 0.785398;
		ringC += tHalf.Load(int3(clamp(p + int2(round(float2(cos(a), sin(a)) * 3.0)), int2(0, 0), lim), 0)).rgb;
	}
	ringC *= 0.125;
	float ring = lumOf(ringC);
	float l = lumOf(c);
	return saturate((l / max(ring, 1.0e-4) - 3.0) / 6.0) * saturate(log2(1.0 + l / max(stateAt(2).w, 1.0e-4)) - 1.0);
}

// ----- CS_SprPick: en cada mosaico de 8x8, la luz puntual desenfocada que mas destaca -----------------------------
#define SPT 8
groupshared float gsS[SPT * SPT];
groupshared uint gsSi[SPT * SPT];
[numthreads(SPT, SPT, 1)]
void CS_SprPick(uint3 gid : SV_GroupID, uint3 gt : SV_GroupThreadID, uint gi : SV_GroupIndex)
{
	int2 p = int2(gid.xy) * SPT + int2(gt.xy);
	float sc = 0.0;
	if (all(p < int2(pHalf))) {
		float4 c = tHalf.Load(int3(p, 0));
		float3 rc;
		if (abs(c.a) * 0.5 >= 2.0) sc = pointness(p, c.rgb, rc) * lumOf(c.rgb);
	}
	gsS[gi] = sc; gsSi[gi] = gi;
	GroupMemoryBarrierWithGroupSync();
	[unroll] for (uint k = SPT * SPT / 2; k > 0; k >>= 1) {
		if (gi < k && gsS[gi + k] > gsS[gi]) { gsS[gi] = gsS[gi + k]; gsSi[gi] = gsSi[gi + k]; }
		GroupMemoryBarrierWithGroupSync();
	}
	if (gi != 0) return;
	float4 A = 0, B = 0;
	if (gsS[0] > 0.0) {
		int2 q = int2(gid.xy) * SPT + int2(gsSi[0] % SPT, gsSi[0] / SPT);
		float4 c = tHalf.Load(int3(q, 0));
		float3 rc;
		float g = pointness(q, c.rgb, rc);
		if (g > 0.04) {
			// la energia de ese punto por encima de su entorno, reforzada con bokeh_lights
			// (la luz puede ocupar varios px: se suma lo que destaca en 3x3)
			float3 e = 0;
			int2 lim = int2(pHalf) - 1;
			[unroll] for (int dy = -1; dy <= 1; ++dy)
				[unroll] for (int dx = -1; dx <= 1; ++dx) {
					float4 n = tHalf.Load(int3(clamp(q + int2(dx, dy), int2(0, 0), lim), 0));
					if (abs(n.a - c.a) < 0.5 * abs(c.a)) e += max(n.rgb - rc, 0.0);
				}
			A = float4(e * (1.0 + lLights * 3.0 * g), c.a * 0.5);
			B = float4(q, 1.0, g);
		}
	}
	uBokeh[gid.xy] = A;
	uNear[gid.xy] = B;
}

// ----- VS_Spr / PS_Spr: un disco por luz (instancias: una por mosaico), a media resolucion y sumando ---------------
struct SprOut {
	float4 pos : SV_Position;
	nointerpolation float4 cr : TEXCOORD0;		// centro (px de media resolucion), radio, CoC con signo
	nointerpolation float3 e  : TEXCOORD1;		// energia
};

SprOut VS_Spr(uint vid : SV_VertexID, uint iid : SV_InstanceID)
{
	SprOut o;
	int tw = (int(pHalf.x) + SPT - 1) / SPT;
	int2 t = int2(iid % tw, iid / tw);
	float4 A = tSprA.Load(int3(t, 0));
	float4 B = tSprB.Load(int3(t, 0));
	float R = min(abs(A.a), maxRadiusPx() * 0.5);
	o.cr = float4(B.xy + 0.5, R, A.a);
	o.e = A.rgb;
	float2 c = float2((vid & 1) ? 1.0 : -1.0, (vid & 2) ? 1.0 : -1.0);
	float2 px = B.xy + 0.5 + c * (R * (1.0 + abs(lCA)) + 2.0);
	o.pos = float4(px / pHalf * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
	if (B.z < 0.5 || R < 1.0) o.pos = float4(-4.0, -4.0, 0.0, 1.0);	// sin luz en este mosaico: fuera de la imagen
	return o;
}

float4 PS_Spr(SprOut i) : SV_Target0
{
	float2 dv = i.pos.xy - i.cr.xy;
	float r = length(dv);
	float R = i.cr.z;
	float2 dir = (r > 1.0e-4) ? dv / r : float2(1.0, 0.0);
	float2 sp = screenPos(i.cr.xy * 2.0);
	float Rs = R * shapeR(dir, sp);
	bool back = i.cr.w > 0.0;
	// aberracion cromatica: detras el borde verde es mayor; delante, el rojo y el azul
	float3 Rc = Rs * caScale(back);
	float3 cov = saturate(Rc - r + 1.0);
	if (cov.r + cov.g + cov.b <= 0.0) discard;
	float rim = back ? lRimBack : lRimFront, core = back ? lCoreBack : lCoreFront;
	float wd = max(lRimWidth, 1.5 / max(R, 1.0));			// el aro, de 1,5 px como poco
	float3 x = saturate(r / max(Rc, 1.0e-3)) * ringK(dir, sp);
	float3 w = cov * float3(discW(x.r, rim, core, wd), discW(x.g, rim, core, wd), discW(x.b, rim, core, wd));
	// la energia se reparte en el disco (su area por la media del reparto)
	float mw = (1.0 + max(rim, 0.0) * 2.0 * lRimWidth * (1.0 - 0.5 * lRimWidth) + 0.5 * core) * (1.0 - lObstruct * lObstruct);
	float3 v = i.e * w / (3.14159265 * R * R * max(mw, 0.1));
	// lo que esta delante de la luz la tapa: una luz del fondo no se ve sobre lo enfocado ni sobre el primer plano
	if (back) {
		float cd = tHalf.Load(int3(i.pos.xy, 0)).a * 0.5;
		v *= smooth01(0.25 * i.cr.w, 0.6 * i.cr.w, cd);
	}
	return float4(v, 1.0);
}

// ----- Historial: lo que hay detras del primer plano, visto en fotogramas anteriores -----------------------------
float4 prevClipOf(float2 ndc, float z)
{
#ifdef C6_TRANSPOSE
	return mul(gPrevFrameTransform, float4(ndc, z, 1));
#else
	return mul(float4(ndc, z, 1), gPrevFrameTransform);
#endif
}

float4 histColAt(int2 q, int layer)
{
	if (layer == 0) return tHistA.Load(int3(q, 0));
	return tHistB.Load(int3(q, 0));
}

// Busca en el historial del fotograma anterior lo que hay ahora detras del punto p (media resolucion), que esta a dc
// metros: supone una profundidad, mira donde estaba ese punto en el fotograma anterior y corrige con la que hay alli.
bool histFind(int2 p, float dc, int layer, out float4 col, out float zOut)
{
	col = 0; zOut = 0;
	int2 lim = int2(pHalf) - 1;
	float2 ndc = float2((p.x + 0.5) / pHalf.x * 2.0 - 1.0, 1.0 - (p.y + 0.5) / pHalf.y * 2.0);
	static const int2 DIR[8] = { int2(1, 0), int2(-1, 0), int2(0, 1), int2(0, -1), int2(1, 1), int2(-1, 1), int2(1, -1), int2(-1, -1) };
	float z = 0.0;
	bool have = false;
	[loop] for (int k = 0; k < 17; ++k) {
		if (have) break;
		int r = (k == 0) ? 0 : ((k <= 8) ? 6 : 18);
		int2 q = clamp(p + DIR[(k + 7) % 8] * r, int2(0, 0), lim);
		if (histColAt(q, layer).a > 0.05) {
			float hz = tHistD.Load(int3(q, 0))[layer];
			if (distOf(hz) > dc * 1.05) { z = hz; have = true; }
		}
	}
	if (!have) return false;
	bool ok = true;
	float4 hc = 0;
	float hz2 = 0.0, pz = 0.0;
	[unroll] for (int it = 0; it < 3; ++it) {
		if (ok) {
			float4 pc = prevClipOf(ndc, z);
			if (!(abs(pc.w) > 1.0e-9)) ok = false;
			else {
				float3 pn = pc.xyz / pc.w;
				float2 quv = float2(pn.x * 0.5 + 0.5, 0.5 - pn.y * 0.5);
				if (!(quv.x >= 0.0 && quv.x < 1.0 && quv.y >= 0.0 && quv.y < 1.0)) ok = false;
				else {
					int2 qi = min(int2(quv * pHalf), lim);
					hc = histColAt(qi, layer);
					hz2 = tHistD.Load(int3(qi, 0))[layer];
					pz = pn.z;
					if (hc.a <= 0.05) ok = false;
					else if (it < 2) z += hz2 - pz;
				}
			}
		}
	}
	if (!ok) return false;
	float dh = distOf(hz2);
	if (abs(dh - distOf(pz)) > 0.03 * dh) return false;		// lo que habia alli no es lo que buscamos
	if (!(distOf(z) > dc * 1.05)) return false;				// no esta detras
	col = hc; zOut = z;
	return true;
}

[numthreads(8, 8, 1)]
void CS_Hist(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= (uint2)pHalf)) return;
	int2 p = int2(id.xy);
	float4 c = tHalf.Load(int3(p, 0));
	float s = c.a * 0.5;
	// profundidad del bloque: la mas lejana (lo que se guarda es fondo) y la distancia mas cercana (lo que tapa)
	float zf = 0.0, df = -1.0, dn = 1.0e9;
	[unroll] for (int j = 0; j < 4; ++j) {
		float z = loadDepth(clampPx(p * 2 + int2(j & 1, j >> 1)));
		float d = distOf(z);
		if (d > df) { df = d; zf = z; }
		dn = min(dn, d);
	}
	float fade = exp(-pDt / 6.0);
	float4 oA = 0, oB = 0, h;
	float2 oD = 0;
	float z1;
	if (s > -1.0) { oA = float4(c.rgb, 1.0); oD.x = zf; }
	else if (histFind(p, dn, 0, h, z1)) { oA = float4(h.rgb, h.a * fade); oD.x = z1; }
	if (s > -8.0) { oB = float4(c.rgb, 1.0); oD.y = zf; }
	else if (histFind(p, dn, 1, h, z1)) { oB = float4(h.rgb, h.a * fade); oD.y = z1; }
	uBokeh[id.xy] = oA;
	uNear[id.xy] = oB;
	uHistD[id.xy] = oD;
}

// cuanto de lo tapado tiene historial (para el registro): uState[26] puntos de delante, [27] con historial, [28] px que
// se ha movido el centro de la imagen desde el fotograma anterior
[numthreads(1, 1, 1)]
void CS_HistStat(uint3 id : SV_DispatchThreadID)
{
	float n = 0.0, v = 0.0;
	[loop] for (int gy = 0; gy < 27; ++gy) {
		[loop] for (int gx = 0; gx < 48; ++gx) {
			int2 p = int2((float2(gx, gy) + 0.5) / float2(48.0, 27.0) * pHalf);
			if (tHalf.Load(int3(p, 0)).a * 0.5 < -1.0) {
				n += 1.0;
				if (tHistA.Load(int3(p, 0)).a > 0.05) v += 1.0;
			}
		}
	}
	float4 pc = prevClipOf(float2(0.0, 0.0), loadDepth(clampPx(int2(pSize) / 2)));
	float mv = (abs(pc.w) > 1.0e-9) ? length(pc.xy / pc.w * 0.5 * pSize) : -1.0;
	uState[26] = n; uState[27] = v; uState[28] = mv;
}

// ----- CS_Pre: las capas premultiplicadas (nivel 0 de las piramides; la DLL hace luego GenerateMips) ----------
[numthreads(8, 8, 1)]
void CS_Pre(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= (uint2)pHalf)) return;
	float4 c = tHalf.Load(int3(id.xy, 0));
	float s = c.a * 0.5;						// CoC con signo, px de media resolucion
	if (lLights > 1.0e-3 && abs(s) >= 0.5) {
		// mas bokeh en las luces: un punto mucho mas claro que lo que lo rodea (reflejo del sol en el metal, luces de
		// navegacion) se refuerza en lo desenfocado, para que de un disco como en una foto
		float3 ringC;
		float g = pointness(int2(id.xy), c.rgb, ringC);
		bool picked = false;
		if (fSprites > 0.5) {
			// esta luz (ella o su vecina de al lado) se salpica aparte con su disco (PS_Spr): aqui se quita
			int2 lim = int2(pHalf) - 1;
			[unroll] for (int k = 0; k < 4; ++k) {
				int2 q = clamp(int2(id.xy) + int2((k & 1) ? 1 : -1, (k & 2) ? 1 : -1), int2(0, 0), lim);
				float4 pk = tSprB.Load(int3(q / SPT, 0));
				if (pk.z > 0.5 && all(abs(int2(pk.xy) - int2(id.xy)) <= 1)) picked = true;
			}
		}
		if (picked) c.rgb = min(c.rgb, ringC);
		else c.rgb *= 1.0 + lLights * 3.0 * g;
	}
	float h = highW(c.rgb);
	float wf = smooth01(0.25, 1.0, s) * h;
	float wn = smooth01(0.25, 1.0, -s) * h;
	// lo que tapa el primer plano: todo lo que no esta claramente delante (lo que esta apenas delante del enfoque
	// tambien se ve detras del borde borroso de algo muy cercano)
	float wb = 1.0 - smooth01(1.0, 3.0, -s);
	uBokeh[id.xy] = float4(c.rgb * wf, wf);
	uNear[id.xy] = float4(c.rgb * wn, wn);
	// y para lo muy desenfocado (franja de mas de 12 px): detras se ve tambien lo que esta delante pero bastante menos
	float wb2 = 1.0 - smooth01(8.0, 12.0, -s);
	float4 bk = float4(c.rgb * wb, wb), bk2 = float4(c.rgb * wb2, wb2);
	if (fHistory > 0.5 && wb2 < 1.0) {
		// donde este punto tapa, lo que se vio alli en fotogramas anteriores (si sigue siendo "lo de detras")
		float2 hz = tHistD.Load(int3(id.xy, 0));
		float2 fp = float2(id.xy) * 2.0 + 1.0;
		float4 st = stateAt(0);
		float maxR = maxRadiusPx();
		float4 hA = tHistA.Load(int3(id.xy, 0));
		if (wb < 1.0 && hA.a > 0.05) {
			float sh = cocAt(distOf(hz.x), fp, st.x, st.z, maxR) * 0.5;
			float w = (1.0 - wb) * (1.0 - smooth01(1.0, 3.0, -sh)) * smooth01(0.05, 0.3, hA.a);
			bk += float4(hA.rgb * w, w);
		}
		float4 hB = tHistB.Load(int3(id.xy, 0));
		if (hB.a > 0.05) {
			float sh = cocAt(distOf(hz.y), fp, st.x, st.z, maxR) * 0.5;
			float w = (1.0 - wb2) * (1.0 - smooth01(8.0, 12.0, -sh)) * smooth01(0.05, 0.3, hB.a);
			bk2 += float4(hB.rgb * w, w);
		}
	}
	uBack[id.xy] = bk;
	uBack2[id.xy] = bk2;
}

// ----- CS_TileMax: radio maximo del primer plano en cada mosaico de TILE x TILE ----------------------------------
groupshared float gsT[TILE * TILE];
[numthreads(TILE, TILE, 1)]
void CS_TileMax(uint3 gid : SV_GroupID, uint3 gt : SV_GroupThreadID, uint gi : SV_GroupIndex)
{
	int2 p = int2(gid.xy) * TILE + int2(gt.xy);
	float v = 0.0;
	if (all(p < int2(pHalf))) v = max(0.0, -tHalf.Load(int3(p, 0)).a * 0.5);
	gsT[gi] = v;
	GroupMemoryBarrierWithGroupSync();
	[unroll] for (uint k = TILE * TILE / 2; k > 0; k >>= 1) {
		if (gi < k) gsT[gi] = max(gsT[gi], gsT[gi + k]);
		GroupMemoryBarrierWithGroupSync();
	}
	if (gi == 0) uTile[gid.xy] = gsT[0];
}

// ----- CS_TileDilate: el radio de lo de delante que llega a cada mosaico desde los de alrededor ---------------------
[numthreads(8, 8, 1)]
void CS_TileDilate(uint3 id : SV_DispatchThreadID)
{
	int2 tn = (int2(pHalf) + TILE - 1) / TILE;
	if (any(int2(id.xy) >= tn)) return;
	int kk = min((int)ceil(maxRadiusPx() * 0.5 / (float)TILE), 16);
	float m = 0.0;
	[loop] for (int dy = -kk; dy <= kk; ++dy) {
		[loop] for (int dx = -kk; dx <= kk; ++dx) {
			int2 q = int2(id.xy) + int2(dx, dy);
			if (any(q < 0) || any(q >= tn)) continue;
			float v = tTile.Load(int3(q, 0));
			float gap = length(float2(max(abs(dx) - 1, 0), max(abs(dy) - 1, 0))) * (float)TILE;
			if (v > gap) m = max(m, v);
		}
	}
	uTile[id.xy] = m;
}

// ----- CS_Bokeh: recogida de las dos capas ------------------------------------------------------------------------
[numthreads(8, 8, 1)]
void CS_Bokeh(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= (uint2)pHalf)) return;
	float4 ctr = tHalf.Load(int3(id.xy, 0));
	float s = ctr.a * 0.5;					// CoC con signo, px de media resolucion
	float rn = tTile.Load(int3(id.xy / TILE, 0));	// radio del primer plano que llega aqui
	float2 sp = screenPos((float2(id.xy) + 0.5) * 2.0);
	float2 inv = 1.0 / pHalf;
	float2 uv0 = (float2(id.xy) + 0.5) * inv;
	int2 lim = int2(pHalf) - 1;
	float caMax = 1.0 + abs(lCA);			// el canal de color cuyo disco es mayor
	if (stateAt(0).w < 1.0) { uBokeh[id.xy] = 0; uNear[id.xy] = 0; return; }

	// fondo: radio propio
	float4 far = 0;
	float c0 = (s >= 0.5) ? s : 0.0;
	if (c0 >= 0.5) {
		int nf = samplesFar(c0);
		float Lf = lodFor(c0, nf);
		float4 F0 = tFarP.Load(int3(id.xy, 0));
		// el centro representa 1 px y cada muestra pi*c0^2/n px (si no, la luz queda como un punto en el centro del disco)
		float w0 = (float)nf / (3.14159265 * c0 * c0 * max(c0 * c0, 0.25));
		if (lObstruct > 0.0) w0 *= lerp(1.0, 0.02, saturate(c0 - 0.5));	// rosquilla: el propio punto no entra en su disco
		// la recogida no puede dibujar un aro mas fino que la separacion entre muestras: se ensancha con la misma energia
		float wdg = max(lRimWidth, 1.7724539 / sqrt((float)nf));
		float wsc = (lRimBack > 0.0) ? lRimWidth / wdg : 1.0;
		float3 accC = F0.rgb * w0;
		float3 accW = F0.a * w0;
		int nfl = (pDebug > 4.5 && (pDebug < 5.5 || pDebug > 6.5)) ? 0 : nf;		// prueba de coste
		[loop] for (int i = 0; i < nfl; ++i) {
			float fk = (float)i + 0.5;
			float r = c0 * sqrt(fk / (float)nf);
			float a = fk * 2.39996323;
			float2 dir = float2(cos(a), sin(a));
			float2 fq = mirrorHalf(float2(id.xy) + dir * r);	// en los bordes, espejo
			float cqs = tHalf.Load(int3(clamp(int2(round(fq)), int2(0, 0), lim), 0)).a * 0.5;
			float ce = min(max(cqs, 0.0), c0);			// lo de detras no se desenfoca por encima
			if (ce * caMax + 1.0 <= r) continue;		// su disco no llega hasta aqui: no aporta nada (v0.10.14)
			float4 F = tFarP.SampleLevel(sLinear, (fq + 0.5) * inv, Lf);
			float R = ce * shapeR(-dir, sp);			// forma del disco de la luz q vista desde aqui
			float rimw = discW(saturate(r / max(R, 1.0e-3)) * ringK(-dir, sp), lRimBack * wsc, lCoreBack, wdg);
			// aberracion cromatica: detras, el borde verde es mayor
			float3 g = saturate(R * caScale(true) - r + 1.0) * (rimw / max(ce * ce, 0.25));
			accC += F.rgb * g;
			accW += F.a * g;
		}
		if (accW.g > 1.0e-4 * w0) far = float4(accC / max(accW, 1.0e-9), 1.0);
	} else if (s < -0.25) {
		// delante: lo que tapa, rellenado desde "lo que no esta delante" de alrededor. Se baja por la piramide desde el
		// nivel del desenfoque de este punto (no el de su mosaico) hasta el mas fino, quedandose en cada sitio con el
		// nivel mas fino que tiene datos y pasando de uno a otro poco a poco (sin saltos ni bloques): junto al borde de
		// lo de delante, o detras de algo fino como un cable, es el fondo de al lado, casi nitido; mas adentro, cada
		// vez mas difuso
		int lmax = (int)ceil(log2(max(-s, 1.0))) + 1;
		int l0 = 0;
		if (fHistory > 0.5) {
			// lo de detras tomado del historial se ve con su propio desenfoque
			int layer = (s <= -12.0) ? 1 : 0;
			if (histColAt(int2(id.xy), layer).a > 0.3) {
				float4 st0 = stateAt(0);
				float sh = cocAt(distOf(tHistD.Load(int3(id.xy, 0))[layer]), float2(id.xy) * 2.0 + 1.0, st0.x, st0.z, maxRadiusPx()) * 0.5;
				l0 = min((int)floor(log2(max(abs(sh), 1.0))), lmax);
			}
		}
		float3 fc = 0;
		float fa = 0.0;
		[loop] for (int l = lmax; l >= l0; --l) {
			float4 B;
			if (s <= -12.0) B = tBackP2.SampleLevel(sLinear, uv0, (float)l);
			else B = tBackP.SampleLevel(sLinear, uv0, (float)l);
			float3 bc = B.rgb / max(B.a, 1.0e-4);
			if (l == lmax) { fc = bc; fa = saturate(B.a * 4.0); }
			else {
				float w = smooth01(0.3, 0.9, B.a);
				fc = (fa > 1.0e-4) ? lerp(fc, bc, w) : bc;
				fa = lerp(fa, 1.0, w);
			}
		}
		far = float4(fc, fa);
	}
	uBokeh[id.xy] = float4(far.rgb * far.a, far.a);

	// primer plano: radio de lo de delante que llega a este mosaico
	float4 nr = 0;
	// Donde el propio punto esta muy desenfocado por delante, su capa es tan suave que basta calcularla en uno de cada
	// cuatro puntos; los demas se marcan (alfa -1) y CS_Filter los saca de sus vecinos (v0.10.15: en el registro del
	// usuario el primer plano era 1,3 de 1,5 ms con toda la imagen delante del enfoque, y la mitad en un tele normal)
	if (rn >= NEAR_LOW && s <= -NEAR_LOW && ((id.x | id.y) & 1) != 0) {
		uNear[id.xy] = float4(0.0, 0.0, 0.0, -1.0);
		return;
	}
	if (rn >= 0.5) {
		int nn = samplesFor(rn);
		// tres franjas de desenfoque (poco, medio, mucho = cada vez mas cerca de la camara): lo mas desenfocado tapa a lo
		// que lo esta menos (el borde borroso de alguien muy cerca se extiende sobre lo que esta apenas delante del enfoque)
		float3 nC[3], nW[3], nG[3];
		float nB[3];
		[unroll] for (int b0 = 0; b0 < 3; ++b0) { nC[b0] = 0; nW[b0] = 0; nG[b0] = 0; nB[b0] = 0; }
		float wdn = max(lRimWidth, 1.7724539 / sqrt((float)nn));
		float wsn = (lRimFront > 0.0) ? lRimWidth / wdn : 1.0;
		float nA = 0.0;
		float rg = rn + 1.0;				// el borde suave de los discos llega 1 px mas alla de su radio
		int nnl = (pDebug > 5.5) ? 0 : nn;						// prueba de coste
		[loop] for (int i = 0; i < nnl; ++i) {
			// radio lineal (no uniforme en area): mas muestras cerca del centro, porque en el radio de un mosaico se
			// mezclan cosas muy desenfocadas con otras que lo estan poco (discos pequenos, que solo llegan de cerca).
			// Cada muestra representa un area dA (x pi rg^2 / nn) y se toma al nivel de detalle de su separacion
			float fk = (float)i + 0.5;
			float tr = fk / (float)nn;
			float r = rg * tr;
			float dA = 2.0 * tr;
			float a = fk * 2.39996323;
			float2 dir = float2(cos(a), sin(a));
			float2 fq = mirrorHalf(float2(id.xy) + dir * r);
			float cqs = tHalf.Load(int3(clamp(int2(round(fq)), int2(0, 0), lim), 0)).a * 0.5;
			if (cqs >= -0.25) continue;				// no es de delante: nada mas que hacer con esta muestra
			float cq = -cqs;
			if (cq * caMax + 1.0 <= r) continue;		// su disco no llega hasta aqui: no aporta nada (v0.10.14)
			float sh = shapeR(-dir, sp);
			float4 N = tNearP.SampleLevel(sLinear, (fq + 0.5) * inv, log2(max(rg * sqrt(6.2831853 * tr / (float)nn), 1.0)));
			float R = cq * sh;
			float rimw = discW(saturate(r / max(R, 1.0e-3)) * ringK(-dir, sp), lRimFront * wsn, lCoreFront, wdn);
			// aberracion cromatica: delante, el borde rojo y azul son mayores
			float3 cov = saturate(R * caScale(false) - r + 1.0);
			float3 g = cov * (rimw * dA / max(cq * cq, 0.25));
			// de una franja a otra se pasa poco a poco (sin escalones donde el desenfoque cruza 3 o 12 px)
			float3 bw;
			bw.x = 1.0 - smooth01(2.0, 4.0, cq);
			bw.z = smooth01(9.0, 15.0, cq);
			bw.y = 1.0 - bw.x - bw.z;
			// cobertura: cada muestra representa pi*rn^2/n px y la luz de q se reparte en pi*cq^2 px
			// (lo que apenas esta delante del enfoque entra poco a poco, como en su capa: sin saltos entre mosaicos)
			float ca1 = cov.g * smooth01(0.25, 1.0, cq) * dA * rg * rg / ((float)nn * max(cq * cq, 0.25));
			[unroll] for (int b = 0; b < 3; ++b) {
				nC[b] += N.rgb * g * bw[b];
				nW[b] += N.a * g * bw[b];
				nG[b] += N.rgb * g.g * bw[b];
				nB[b] += ca1 * bw[b];
			}
			nA += ca1;
		}
		// la cobertura no depende de la forma del disco: algo grande delante tapa del todo aunque el disco este recortado
		float sn = max(nearArea(rn, sp), 0.05);		// area del disco con su forma
		float al = saturate(nA / sn);
		// color: de la franja menos desenfocada a la mas, cada una sobre las anteriores; la cobertura es la del total
		float4 acc = 0;
		[unroll] for (int k = 0; k < 3; ++k) {
			if (nW[k].g <= 1.0e-9) continue;
			float3 ncol = nC[k] / max(nW[k], 1.0e-9);
			float3 ncg = nG[k] / max(nW[k].g, 1.0e-9);
			ncol = float3(nW[k].r > 1.0e-6 * nW[k].g ? ncol.r : ncg.r, ncol.g, nW[k].b > 1.0e-6 * nW[k].g ? ncol.b : ncg.b);
			float ak = saturate(nB[k] / sn);
			acc = acc * (1.0 - ak) + float4(ncol * ak, ak);
		}
		if (acc.a > 1.0e-6) nr = float4(acc.rgb / acc.a * al, al);
	}
	uNear[id.xy] = nr;
}

// ----- CS_Filter: quita lo que queda de grano (3x3 de tienda sobre las dos capas premultiplicadas) ----------------
[numthreads(8, 8, 1)]
void CS_Filter(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= (uint2)pHalf)) return;
	int2 lim = int2(pHalf) - 1;
	float4 accF = 0, accN = 0;
	float wN = 0.0;
	[unroll] for (int y = -1; y <= 1; ++y) {
		[unroll] for (int x = -1; x <= 1; ++x) {
			int2 q = clamp(int2(id.xy) + int2(x, y), int2(0, 0), lim);
			float w = ((x == 0 ? 2.0 : 1.0) * (y == 0 ? 2.0 : 1.0)) / 16.0;
			accF += tBokeh.Load(int3(q, 0)) * w;
			float4 N = tNear.Load(int3(q, 0));
			if (N.a > -0.5) { accN += N * w; wN += w; }		// los marcados (sin calcular) no cuentan: salen de los demas
		}
	}
	uBokeh[id.xy] = accF;
	uNear[id.xy] = accN / max(wN, 1.0e-6);
}

// ----- Destellos: luces fuertes, raya horizontal y fantasmas ---------------------------------------------------
// Solo dan destellos las luces pequenas y mucho mas brillantes que la imagen: lo que pasa de eFlareThr veces su
// luminancia media Y destaca sobre su entorno (la imagen difuminada, sigma 16 px de media resolucion, en t7). El sol y
// sus reflejos pequenos si; el cielo junto al sol, las nubes o un reflejo grande en la cabina, no.
float3 brightOf(float3 c, float around)
{
	float thr = eFlareThr * max(stateAt(2).w, 1.0e-3);
	float l = lumOf(c);
	float e = max(l - 4.0 * around, 0.0);			// lo que destaca sobre el entorno (bordes y esquinas de lo grande, no)
	float k = saturate((e - thr) / thr);			// rodilla suave hasta 2 veces el umbral
	return c * (e / max(l, 1.0e-4)) * k * k / (1.0 + e / (thr * 50.0));	// las luces enormes no se comen la imagen
}

[numthreads(8, 8, 1)]
void CS_Bright(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= (uint2)pHalf)) return;
	float around = lumOf(tFlare.Load(int3(id.xy, 0)).rgb);
	uBokeh[id.xy] = float4(brightOf(tHalf.Load(int3(id.xy, 0)).rgb, around), 1.0);
}

// raya: tres pasadas de 17 tomas con separacion eStreakStep (1, 9 y 81 px): cubre hasta 720 px sin huecos. Caida
// exponencial con el largo eStreakLen. En la ultima pasada (eBlurDir = 1) se suaviza un poco en vertical.
[numthreads(8, 8, 1)]
void CS_Streak(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= (uint2)pHalf)) return;
	float stepPx = max(eStreakStep, 1.0);
	float len = max(eStreakLen * pHalf.x, 2.0);
	int2 lim = int2(pHalf) - 1;
	float3 acc = 0;
	float wsum = 0;
	[unroll] for (int k = -8; k <= 8; ++k) {
		float dx = (float)k * stepPx;
		// tienda de semiancho 9 tomas: con la pasada siguiente (9 veces mas separada) suma constante, sin ondas
		float w = (1.0 - abs((float)k) / 9.0) * exp(-abs(dx) / (len * 0.35));
		int qx = clamp((int)id.x + (int)dx, 0, lim.x);
		float3 c = tFlare.Load(int3(qx, id.y, 0)).rgb;
		if (eBlurDir > 0.5) {	// ultima pasada: suavizado vertical (1 4 6 4 1)
			c = c * 0.375
			  + (tFlare.Load(int3(qx, max((int)id.y - 1, 0), 0)).rgb + tFlare.Load(int3(qx, min((int)id.y + 1, lim.y), 0)).rgb) * 0.25
			  + (tFlare.Load(int3(qx, max((int)id.y - 2, 0), 0)).rgb + tFlare.Load(int3(qx, min((int)id.y + 2, lim.y), 0)).rgb) * 0.0625;
		}
		acc += c * w;
		wsum += w;
	}
	uBokeh[id.xy] = float4(acc / wsum, 1.0);
}

// difuminado gaussiano de 17 tomas separadas eStreakStep px (sigma = 4 x separacion) en la direccion eBlurDir
[numthreads(8, 8, 1)]
void CS_GBlur(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= (uint2)pHalf)) return;
	int2 d = (eBlurDir > 0.5) ? int2(0, 1) : int2(1, 0);
	int st = max((int)eStreakStep, 1);
	int2 lim = int2(pHalf) - 1;
	float3 acc = 0;
	float wsum = 0;
	[unroll] for (int k = -8; k <= 8; ++k) {
		float w = exp(-(float)(k * k) / 32.0);
		acc += tFlare.Load(int3(clamp(int2(id.xy) + d * k * st, int2(0, 0), lim), 0)).rgb * w;
		wsum += w;
	}
	uBokeh[id.xy] = float4(acc / wsum, 1.0);
}

// Fantasmas: su posicion es la del sol en la pantalla, que se calcula con la direccion del sol que da DCS (gSunDirV,
// en ejes de la camara, z hacia delante; la misma que usan sus propios fantasmas, PostEffects\lensGhosts.hlsl). Asi
// se mueven suaves y sin saltos con la camara. Su brillo es la luz fuerte que se ve alrededor del sol (si lo tapa
// una helice o el avion, se apagan). Si DCS no da la direccion del sol, se usa el centro de las luces fuertes.
#define SR 16
groupshared float4 gsA[SR * SR];	// suma de luminancia, x, y, luminancia cerca del sol
groupshared float4 gsC[SR * SR];	// suma de color (cerca del sol o de la luz que se sigue)
groupshared float4 gsM[SR * SR];	// sin sol: luz mas fuerte de la imagen (luminancia, x, y) y la mas fuerte de la zona

// posicion del sol en uv; w = 1 si la direccion es valida y el sol esta delante de la camara
float4 sunScreen()
{
	float3 d = gSunDirV;
	if (dot(d, d) < 0.25 || d.z <= 0.02) return float4(0.5, 0.5, 0.0, 0.0);
#ifdef C6_TRANSPOSE
	float4 cp = mul(gProj, float4(d, 0.0));
#else
	float4 cp = mul(float4(d, 0.0), gProj);
#endif
	if (!(cp.w > 1.0e-4)) return float4(0.5, 0.5, 0.0, 0.0);
	float2 ndc = cp.xy / cp.w;
	return float4(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5, d.z, 1.0);
}

[numthreads(SR, SR, 1)]
void CS_SunReduce(uint3 gt : SV_GroupThreadID, uint gi : SV_GroupIndex)
{
	float4 sun = sunScreen();
	float rad = 0.06 * pHalf.x;						// zona del sol: 6 % del ancho
	// sin sol se sigue UNA luz (la del fotograma anterior), no el centro de todas: con dos aviones el centro caia
	// en la pista vacia y se paseaba de uno a otro (v0.10.5, video del usuario)
	float2 sunPx = ((sun.w > 0.5) ? sun.xy : float2(uState[12], uState[13])) * pHalf;
	float4 a = 0;
	float4 cc = 0;
	float4 mm = 0;
	for (uint y = gt.y; y < (uint)pHalf.y; y += SR) {
		for (uint x = gt.x; x < (uint)pHalf.x; x += SR) {
			float3 c = tFlare.Load(int3(x, y, 0)).rgb;
			float l = lumOf(c);
			float2 p = float2(x, y) + 0.5;
			float near = (length(p - sunPx) < rad) ? 1.0 : 0.0;
			a += float4(l, l * p.x, l * p.y, 1.0) * near;
			cc.rgb += c * near;
			if (l > mm.x) mm.xyz = float3(l, p);
			mm.w = max(mm.w, l * near);
		}
	}
	gsA[gi] = a; gsC[gi] = cc; gsM[gi] = mm;
	GroupMemoryBarrierWithGroupSync();
	[unroll] for (uint s2 = SR * SR / 2; s2 > 0; s2 >>= 1) {
		if (gi < s2) {
			gsA[gi] += gsA[gi + s2]; gsC[gi] += gsC[gi + s2];
			float4 m2 = gsM[gi + s2];
			float4 m1 = gsM[gi];
			if (m2.x > m1.x) m1.xyz = m2.xyz;
			m1.w = max(m1.w, m2.w);
			gsM[gi] = m1;
		}
		GroupMemoryBarrierWithGroupSync();
	}
	if (gi != 0) return;
	float4 t = gsA[0];
	float thr = eFlareThr * max(stateAt(2).w, 1.0e-3);
	float2 pos;
	float e;
	float smoothT;
	if (sun.w > 0.5) {
		pos = sun.xy;									// exacta: sigue a la camara sin retraso ni saltos
		e = t.x;
		smoothT = 0.12;
	} else {
		float4 m = gsM[0];
		float2 pp = float2(uState[12], uState[13]);
		bool had = uState[15] > 0.5;
		e = t.x;
		smoothT = 0.25;
		if (had && m.w > 0.0 && m.w >= 0.5 * m.x) {
			// la luz seguida sigue ahi y no hay otra el doble de fuerte: va con ella
			pos = lerp(pp, t.yz / max(t.x, 1.0e-6) / pHalf, saturate(1.0 - exp(-pDt / 0.08)));
		} else if (m.x > 0.0) {
			// otra luz: salta a ella de golpe y su brillo sube desde cero (nunca cruza la imagen)
			pos = m.yz / pHalf;
			e = 0.0;
			if (had) { stateSet(3, float4(pos, 0.0, 1.0)); stateSet(4, float4(uState[16], uState[17], uState[18], 0.0)); return; }
		} else {
			pos = had ? pp : float2(0.5, 0.5);			// no hay luces: se apaga donde estaba
		}
	}
	float q = saturate(e / (thr * 200.0));			// el sol entero: 1; un reflejo pequeno: casi 0
	float3 col = gsC[0].rgb / max(lumOf(gsC[0].rgb), 1.0e-6);
	float ak = saturate(1.0 - exp(-pDt / smoothT));
	if (uState[15] > 0.5) {
		q = lerp(uState[14], q, ak);				// el brillo cambia suave (helices que tapan el sol)
		if (lumOf(gsC[0].rgb) < 1.0e-6) col = float3(uState[16], uState[17], uState[18]);
		else col = lerp(float3(uState[16], uState[17], uState[18]), col, ak);
	}
	stateSet(3, float4(pos, q, 1.0));
	stateSet(4, float4(clamp(col, 0.0, 4.0), sun.w));
}

// ----- Composicion a resolucion completa -------------------------------------------------------------------
struct VSOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; };

VSOut VS_Full(uint vid : SV_VertexID)
{
	VSOut o;
	float2 uv = float2((vid << 1) & 2, vid & 2);
	o.uv = uv;
	o.pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
	return o;
}

// desenfoque en un punto de la imagen (uv); con uv en el centro de un pixel es la imagen tal cual en lo enfocado.
// t = cuanto se ha cambiado (0 = nada: lo enfocado sin primer plano encima)
float3 dofAt(float2 uv, float4 st, float maxR, out float t)
{
	int2 p = clamp(int2(uv * pSize), int2(0, 0), int2(pSize) - 1);
	float cs = cocAt(distAt(p), float2(p) + 0.5, st.x, st.z, maxR);
	float3 sharp = tColor.SampleLevel(sLinear, uv, 0).rgb;
	t = 0.0;
	if (st.w < 0.5) return sharp;
	// fondo (detras del enfoque) o, delante, lo que tapa el borde desenfocado del primer plano
	float4 fb = tBokeh.SampleLevel(sLinear, uv, 0);
	float3 farC = fb.rgb / max(fb.a, 1.0e-4);
	float tf = saturate(abs(cs) - 0.5) * saturate(fb.a * 4.0);
	float4 nb = tNear.SampleLevel(sLinear, uv, 0);
	float3 o;
	if (cs < 0.0) {
		// delante del enfoque: debajo del primer plano va lo que tapa; donde no se sabe que hay, el propio primer plano
		// desenfocado (nunca la imagen nitida de lo de delante: se veria su silueta dura a traves de su borde borroso)
		float3 own = (nb.a > 1.0e-3) ? nb.rgb / nb.a : sharp;
		o = lerp(sharp, lerp(own, farC, saturate(fb.a * 4.0)), saturate(-cs - 0.5));
	} else {
		// lo casi enfocado (por detras) no tiene fondo propio en la capa (CoC de su bloque < 0,5 px de media resolucion):
		// lo que hay ahi, al filtrar y ampliar la capa, es el fondo desenfocado de al lado, que se meteria como una
		// banda clara por dentro de su borde
		float shalf = tHalf.Load(int3(clamp(p / 2, int2(0, 0), int2(pHalf) - 1), 0)).a * 0.5;
		// (solo para este punto si el mismo esta casi enfocado: el fondo lejano que comparte bloque con el borde sigue
		// desenfocado; y si en el bloque hay algo de delante, como antes)
		if (shalf >= 0.0) tf *= lerp(saturate((shalf - 0.5) * 8.0), 1.0, saturate((cs - 1.5) / 1.5));
		o = lerp(sharp, farC, tf);
	}
	// primer plano (premultiplicado): se extiende por encima de todo
	float a = saturate(nb.a);
	o = lerp(o, nb.rgb / max(nb.a, 1.0e-4), a);
	t = max(tf, a);
	float g = lGlow;
	if (g > 0.001) {
		// halo (glow): mezcla suave con la imagen a media resolucion, sobre todo de las luces, solo en lo enfocado
		float2 hp = 1.5 / pHalf;
		float3 soft = tHalf.SampleLevel(sLinear, uv + float2( hp.x,  hp.y), 0).rgb
		            + tHalf.SampleLevel(sLinear, uv + float2(-hp.x,  hp.y), 0).rgb
		            + tHalf.SampleLevel(sLinear, uv + float2( hp.x, -hp.y), 0).rgb
		            + tHalf.SampleLevel(sLinear, uv + float2(-hp.x, -hp.y), 0).rgb;
		soft *= 0.25;
		float hk = saturate(log2(1.0 + lumOf(soft)) * 0.5);
		o = lerp(o, max(o, soft), g * (0.35 + 0.65 * hk) * (1.0 - saturate(t)));
	}
	return o;
}

// respiracion de foco: aumento de la imagen segun la distancia enfocada (escala logaritmica entre cerca y lejos)
float breathScale(float S)
{
	if (abs(eBreath) < 1.0e-5) return 1.0;
	float n = max(eBreathNear, 0.1), f = max(eBreathFar, n * 1.01);
	float g = saturate(log(f / max(S, 0.1)) / log(f / n));
	return 1.0 + eBreath * g;
}

// Destellos de la luz dominante (el sol): fantasmas, estrella de difraccion y velo.
// Fantasmas: cada uno es la imagen del diafragma (con su forma) que deja un par de reflexiones dentro de la lente. La
// DLL los calcula desde el esquema optico del perfil: centro = k x posicion de la luz, radio, color (tratamiento
// antirreflejos) y el recorte por la pupila de entrada, que los "muerde" cuando la luz esta lejos del centro.
float3 flareAt(float2 uv)
{
	float4 s3 = stateAt(3);
	if (s3.w < 0.5 || s3.z < 1.0e-3) return 0;
	float3 src = stateAt(4).rgb;
	float aspect = pSize.x / pSize.y;
	float2 L = s3.xy - 0.5;								// la luz respecto al centro (uv)
	float3 acc = 0;
	int n = (int)min(fGhosts, (float)MAX_GHOSTS);
	[loop] for (int k = 0; k < n; ++k) {
		float4 g = gA[k];
		float2 dv = (uv - (0.5 + L * g.x)) * float2(1.0 / fGhostSqueeze, 1.0 / aspect);	// en fracciones del ancho
		float r = length(dv);
		float R = g.y;
		if (r > R * 1.6 + 0.002) continue;
		float2 dc = (uv - (0.5 + L * g.z)) * float2(1.0 / fGhostSqueeze, 1.0 / aspect);
		float big = saturate((R - 0.08) / 0.3);			// los fantasmas grandes son manchas blandas, sin borde
		float cs = 0.03 + 0.4 * big;
		float clip = 1.0 - smoothstep(g.w * (1.0 - cs), g.w * (1.0 + cs) + 0.001, length(dc));
		if (clip <= 0.0) continue;
		float2 dir = (r > 1.0e-6) ? dv / r : float2(1.0, 0.0);
		float Rs = R * irisR(dir);
		float soft = (0.04 + 0.5 * big) * Rs + 0.0007;
		float3 Rc = Rs * float3(1.015, 1.0, 0.985);			// borde con un poco de color
		float3 v = 1.0 - smoothstep(Rc - soft, Rc + soft, r);
		v *= 0.8 + 0.2 * smoothstep(0.6 * Rs, Rs, r);		// borde algo mas brillante que el centro
		acc += v * gB[k].rgb * clip;
	}
	acc *= eGhosts;
	float2 ds = (uv - s3.xy) * float2(1.0, 1.0 / aspect);
	float rs = length(ds);
	// estrella de difraccion: una punta perpendicular a cada lado recto del diafragma (y su opuesta)
	if (fStar > 1.0e-4 && lBlades >= 3.0) {
		float seg = 6.2831853 / lBlades;
		float th = atan2(ds.y, ds.x) - lRotation - seg * 0.5;
		float hs = 0.5 * seg * ((frac(lBlades * 0.5) > 0.25) ? 0.5 : 1.0);	// laminas impares: el doble de puntas
		float d = th - 2.0 * hs * round(th / (2.0 * hs));
		float perp = rs * abs(sin(d));
		float spike = exp(-perp * perp / (0.0012 * 0.0012 + 0.0004 * rs)) / (1.0 + pow(rs / fStarLen, 2.0)) * exp(-rs / (8.0 * fStarLen));
		acc += spike * fStar * 0.6;
	}
	// velo: resplandor ancho alrededor de la luz y un poco de luz parasita en toda la imagen
	if (fVeil > 1.0e-4) acc += fVeil * (0.5 / (1.0 + pow(rs / 0.10, 2.0)) + 0.035);
	return acc * src * s3.z * max(stateAt(2).w, 1.0e-3) * 3.0;
}

// ----- Aviso en pantalla (OSD): texto abajo en el centro, sobre una caja oscura --------------------------------------
// FUENTE-INICIO (generado por dev/native/fuente.py: no editar a mano)
// mapa de bits 8x16 de DejaVu Sans Mono Bold, caracteres 32-126; 4 filas de 8 bits por componente
static const uint4 FONT[95] = {
	uint4(0x00000000, 0x00000000, 0x00000000, 0x00000000), uint4(0x18000000, 0x18181818, 0x18180018, 0x00000000), uint4(0x26000000, 0x00262626, 0x00000000, 0x00000000),
	uint4(0x00000000, 0x24fe6848, 0x12167f34, 0x00000000), uint4(0x08080000, 0x3c0e1e3c, 0x3c7e6878, 0x00000808), uint4(0x0e000000, 0x184e0b0b, 0x70d0d072, 0x00000000),
	uint4(0x1c000000, 0xde0c0c26, 0xfc7673f3, 0x00000000), uint4(0x18000000, 0x00181818, 0x00000000, 0x00000000), uint4(0x18183000, 0x0c0c0818, 0x18181808, 0x00000030),
	uint4(0x18080c00, 0x10101818, 0x08181818, 0x0000000c), uint4(0x18000000, 0x5a3c3c5a, 0x00000018, 0x00000000), uint4(0x00000000, 0x7f181818, 0x1818187f, 0x00000000),
	uint4(0x00000000, 0x00000000, 0x18180000, 0x00000c18), uint4(0x00000000, 0x3c000000, 0x0000003c, 0x00000000), uint4(0x00000000, 0x00000000, 0x18180000, 0x00000000),
	uint4(0x60000000, 0x10303020, 0x040c0818, 0x00000206), uint4(0x3c000000, 0x7e7e6666, 0x3c666666, 0x00000000), uint4(0x1e000000, 0x18181818, 0x7e181818, 0x00000000),
	uint4(0x3c000000, 0x30706032, 0x7e060c18, 0x00000000), uint4(0x3c000000, 0x603c6062, 0x3c626060, 0x00000000), uint4(0x30000000, 0x32363c38, 0x3030307e, 0x00000000),
	uint4(0x3e000000, 0x723e0606, 0x3c726060, 0x00000000), uint4(0x3c000000, 0x663e0606, 0x3c666666, 0x00000000), uint4(0x7e000000, 0x38303060, 0x0c0c1818, 0x00000000),
	uint4(0x3c000000, 0x663c6666, 0x3c666666, 0x00000000), uint4(0x3c000000, 0x76666676, 0x1c32607c, 0x00000000), uint4(0x00000000, 0x00181800, 0x18180000, 0x00000000),
	uint4(0x00000000, 0x00181800, 0x18180000, 0x00000c18), uint4(0x00000000, 0x1e784000, 0x40781e07, 0x00000000), uint4(0x00000000, 0x7f7f0000, 0x007f7f00, 0x00000000),
	uint4(0x00000000, 0x780e0200, 0x020e7860, 0x00000000), uint4(0x3c000000, 0x18306060, 0x18180018, 0x00000000), uint4(0x3c000000, 0x4d4b7a46, 0x7a4b4d4d, 0x00007846),
	uint4(0x18000000, 0x26343c3c, 0xc362667e, 0x00000000), uint4(0x3e000000, 0x3e666666, 0x3e666666, 0x00000000), uint4(0x38000000, 0x0606064c, 0x384c0606, 0x00000000),
	uint4(0x3e000000, 0x66666676, 0x3e766666, 0x00000000), uint4(0x7e000000, 0x7e060606, 0x7e060606, 0x00000000), uint4(0x7e000000, 0x7e060606, 0x06060606, 0x00000000),
	uint4(0x38000000, 0x7606064e, 0x7c6c6666, 0x00000000), uint4(0x66000000, 0x7e666666, 0x66666666, 0x00000000), uint4(0x7e000000, 0x18181818, 0x7e181818, 0x00000000),
	uint4(0x3c000000, 0x30303030, 0x3e323030, 0x00000000), uint4(0x66000000, 0x1e1e3e36, 0xe6663636, 0x00000000), uint4(0x06000000, 0x06060606, 0x7e060606, 0x00000000),
	uint4(0x67000000, 0x5b7f7f67, 0x4343435b, 0x00000000), uint4(0x66000000, 0x7a6e6e66, 0x62727272, 0x00000000), uint4(0x3c000000, 0x66666666, 0x3c666666, 0x00000000),
	uint4(0x3e000000, 0x66666666, 0x0606063e, 0x00000000), uint4(0x3c000000, 0x66666666, 0x3c666666, 0x00002070), uint4(0x3e000000, 0x66666666, 0xe666363e, 0x00000000),
	uint4(0x3c000000, 0x3c0e0646, 0x3c626070, 0x00000000), uint4(0x7e000000, 0x18181818, 0x18181818, 0x00000000), uint4(0x66000000, 0x66666666, 0x3c666666, 0x00000000),
	uint4(0x63000000, 0x26666666, 0x1c3c3c3c, 0x00000000), uint4(0xc3000000, 0x5a5bdbc3, 0x6666767e, 0x00000000), uint4(0x67000000, 0x183c3c66, 0x63663c3c, 0x00000000),
	uint4(0xe3000000, 0x1c3c7666, 0x18181818, 0x00000000), uint4(0x7e000000, 0x18387060, 0x7e060e1c, 0x00000000), uint4(0x08083800, 0x08080808, 0x08080808, 0x00000038),
	uint4(0x02000000, 0x080c0406, 0x30301018, 0x00006020), uint4(0x18181c00, 0x18181818, 0x18181818, 0x0000001c), uint4(0x18000000, 0x0062363c, 0x00000000, 0x00000000),
	uint4(0x00000000, 0x00000000, 0x00000000, 0x00ff0000), uint4(0x080c0000, 0x00000000, 0x00000000, 0x00000000), uint4(0x00000000, 0x60623c00, 0x7e66667e, 0x00000000),
	uint4(0x06060600, 0x66663e06, 0x3e666666, 0x00000000), uint4(0x00000000, 0x064c3800, 0x384c0606, 0x00000000), uint4(0x60606000, 0x66767c60, 0x7c766666, 0x00000000),
	uint4(0x00000000, 0x66663c00, 0x3c46067e, 0x00000000), uint4(0x18187000, 0x18187e18, 0x18181818, 0x00000000), uint4(0x00000000, 0x66767c00, 0x7c766666, 0x003c6260),
	uint4(0x06060600, 0x66663e06, 0x66666666, 0x00000000), uint4(0x00181800, 0x18181e00, 0x7e181818, 0x00000000), uint4(0x00181800, 0x18181c00, 0x18181818, 0x001e1818),
	uint4(0x06060600, 0x1e366606, 0x6666361e, 0x00000000), uint4(0x0c0c0e00, 0x0c0c0c0c, 0x78180c0c, 0x00000000), uint4(0x00000000, 0x5b5b7f00, 0x5b5b5b5b, 0x00000000),
	uint4(0x00000000, 0x66663e00, 0x66666666, 0x00000000), uint4(0x00000000, 0x66663c00, 0x3c666666, 0x00000000), uint4(0x00000000, 0x66663e00, 0x3e666666, 0x00060606),
	uint4(0x00000000, 0x66767c00, 0x7c766666, 0x00606060), uint4(0x00000000, 0x0c1c7c00, 0x0c0c0c0c, 0x00000000), uint4(0x00000000, 0x0e263c00, 0x3c62703c, 0x00000000),
	uint4(0x0c000000, 0x0c0c7e0c, 0x78180c0c, 0x00000000), uint4(0x00000000, 0x66666600, 0x7c766666, 0x00000000), uint4(0x00000000, 0x66666600, 0x183c3c34, 0x00000000),
	uint4(0x00000000, 0x5bc3c300, 0x66767e5a, 0x00000000), uint4(0x00000000, 0x3c3c6600, 0x66363c18, 0x00000000), uint4(0x00000000, 0x66666600, 0x183c3c3c, 0x000e1c18),
	uint4(0x00000000, 0x38707e00, 0x7e0e0c18, 0x00000000), uint4(0x18187000, 0x0e181818, 0x18181818, 0x00000070), uint4(0x18181800, 0x18181818, 0x18181818, 0x00001818),
	uint4(0x18180e00, 0x70181818, 0x18181818, 0x0000000e), uint4(0x00000000, 0x0e000000, 0x00000070, 0x00000000)
};
// FUENTE-FIN

// devuelve 1 en los pixeles de las letras; box = 1 en la caja del aviso
float osdAt(float2 px, out float box)
{
	box = 0.0;
	if (oAlpha < 0.001 || oLen < 0.5) return 0.0;
	float sc = max(oScale, 1.0);
	float cw = 8.0 * sc, ch = 16.0 * sc, pad = 6.0 * sc;
	float w = oLen * cw;
	float2 q = px - float2(floor((pSize.x - w) * 0.5), floor(pSize.y * 0.86));
	if (q.x < -pad || q.y < -pad || q.x >= w + pad || q.y >= ch + pad) return 0.0;
	box = 1.0;
	if (q.x < 0.0 || q.y < 0.0 || q.x >= w || q.y >= ch) return 0.0;
	uint ci = (uint)(q.x / cw);
	uint gx = (uint)((q.x - (float)ci * cw) / sc);
	uint gy = (uint)(q.y / sc);
	uint4 tw = oText[min(ci >> 4, 3u)];
	uint j = (ci >> 2) & 3u;
	uint word = (j == 0u) ? tw.x : (j == 1u) ? tw.y : (j == 2u) ? tw.z : tw.w;
	uint code = (word >> ((ci & 3u) * 8u)) & 255u;
	if (code < 33u || code > 126u) return 0.0;
	uint4 g = FONT[code - 32u];
	uint k = gy >> 2;
	uint row = (k == 0u) ? g.x : (k == 1u) ? g.y : (k == 2u) ? g.z : g.w;
	return (float)((row >> ((gy & 3u) * 8u + gx)) & 1u);
}

// el aviso sobre la imagen HDR: blanco y caja oscura en proporcion a la luminancia media (el tone mapping los deja
// legibles con cualquier luz)
float3 withOsd(float3 o, float text, float box)
{
	if (box < 0.5) return o;
	float lv = max(stateAt(2).w, 1.0e-3);
	o = lerp(o, min(o, lv * 0.15), 0.65 * oAlpha);
	return lerp(o, lv * 10.0, text * oAlpha);
}

float4 PS_Composite(VSOut i) : SV_Target0
{
	int2 p = int2(i.pos.xy);
	float4 st = stateAt(0);
	float maxR = maxRadiusPx();
	if (pDebug > 1.5 && pDebug < 2.5) return float4(tColor.Load(int3(p, 0)).rgb, 1.0);	// depuracion 2: solo copia

	if (pDebug > 0.5 && pDebug < 1.5) {
		// mapa: rojo = delante del enfoque, azul = detras, verde = modelos (aviones...), cruz = centro,
		// cuadro = punto de enfoque (verde si es un modelo, amarillo externo, blanco centro o fijo)
		float t;
		float3 col = dofAt(i.uv, st, maxR, t);
		float cs = cocAt(distAt(p), i.pos.xy, st.x, st.z, maxR);
		if (any(isnan(col)) || any(isinf(col))) col = float3(4.0, 0.0, 4.0);	// NaN en magenta
		float m = saturate(abs(cs) / maxR * 4.0);
		float3 tint = (cs < 0.0) ? float3(2.0, 0.35, 0.35) : float3(0.35, 0.6, 2.0);
		col *= lerp(float3(1, 1, 1), tint, m);
		if (isModelAt(p)) col *= float3(0.8, 1.3, 0.8);
		float2 dc = abs(i.pos.xy - pSize * 0.5);
		if (((dc.x < 1.0 && dc.y < 14.0) || (dc.y < 1.0 && dc.x < 14.0)) && max(dc.x, dc.y) > 3.0)
			col = float3(8.0, 8.0, 8.0);
		float4 s2 = stateAt(2);
		float2 df = abs(i.pos.xy - (s2.xy + 0.5));
		float dmax = max(df.x, df.y);
		if (dmax > 8.0 && dmax < 11.0)
			col = (s2.z > 0.5 && s2.z < 1.5) ? float3(1.0, 10.0, 1.0) : (s2.z > 1.5 && s2.z < 2.5) ? float3(10.0, 10.0, 1.0) : float3(8.0, 8.0, 8.0);
		return float4(col, 1.0);
	}

	float3 sharp = tColor.Load(int3(p, 0)).rgb;
	float obox;
	float otext = osdAt(i.pos.xy, obox);
	bool whole = abs(eBreath) > 1.0e-5 || eCALat > 1.0e-6 || eVignette > 1.0e-4 || eStreak > 1.0e-4 || eGhosts > 1.0e-4
	          || fVeil > 1.0e-4 || fStar > 1.0e-4;
	float3 spr = (fSprites > 0.5) ? tSpr.SampleLevel(sLinear, i.uv, 0).rgb : float3(0, 0, 0);
	float3 o;
	if (!whole) {
		// solo profundidad de campo: lo enfocado no se escribe (conserva intactas las muestras MSAA de DCS)
		float t;
		o = dofAt(i.uv, st, maxR, t);
		if (!(t > 0.002) && !(lGlow > 0.001 && st.w > 0.5) && obox < 0.5 && !(spr.r + spr.g + spr.b > 0.0)) discard;
		o += spr;
	} else {
		// efectos sobre toda la imagen: se escribe todo
		float2 c = float2(0.5, 0.5);
		float2 uv = c + (i.uv - c) / breathScale(st.x);
		float2 sp = screenPos(uv * pSize);
		float r2 = dot(sp, sp);
		float t;
		if (eCALat > 1.0e-6) {
			float2 uvR = c + (uv - c) * (1.0 + eCALat * r2);
			float2 uvB = c + (uv - c) * (1.0 - eCALat * r2);
			o = float3(dofAt(uvR, st, maxR, t).r, dofAt(uv, st, maxR, t).g, dofAt(uvB, st, maxR, t).b);
		} else {
			o = dofAt(uv, st, maxR, t);
		}
		if (fSprites > 0.5) o += tSpr.SampleLevel(sLinear, uv, 0).rgb;
		if (eStreak > 1.0e-4) o += tFlare.SampleLevel(sLinear, uv, 0).rgb * eStreak * lerp(float3(0.45, 0.65, 1.0), float3(1.0, 0.82, 0.58), fStreakTint) * 3.0;
		if (eGhosts > 1.0e-4 || fVeil > 1.0e-4 || fStar > 1.0e-4) o += flareAt(uv);
		// vineteo: caida natural (cos^4) que se nota mas cerca de las esquinas
		if (eVignette > 1.0e-4) o *= lerp(1.0, pow(saturate(1.0 - 0.55 * r2), 2.0), saturate(eVignette));
	}
	if (any(isnan(o)) || any(isinf(o))) o = sharp;	// nunca dejar pasar un NaN al tone mapping
	return float4(withOsd(o, otext, obox), 1.0);
}
