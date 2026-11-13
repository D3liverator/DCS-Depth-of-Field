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
//   CS_Pre       media resolucion: reparte cada punto en el hueco entre muestras (sin grano ni puntos en los discos)
//   CS_Bokeh     media resolucion: desenfoque por recogida con la forma del perfil de lente (lo de detras no tapa lo
//                de delante)
//   CS_Filter    media resolucion: quita grano del bokeh (3x3 que respeta la profundidad)
//   CS_Bright    media resolucion: luces fuertes (para los destellos)
//   CS_Streak    media resolucion: raya horizontal de las luces (dos pasadas)
//   CS_GBlur     media resolucion: imagen difuminada (entorno de las luces), horizontal y vertical
//   CS_SunReduce un grupo: posicion del sol (gSunDirV), brillo y color de su luz (fantasmas)
//   PS_Composite resolucion completa: ampliacion bilateral y mezcla con la imagen nitida; respiracion de foco,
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
	float  pDebug;			// 0 normal, 1 mapa, 2 solo copia, 3 sin escribir, 4 solo deteccion
	float  pSamples;		// muestras del bokeh
	float  pFocusMax;		// enfoque maximo (m)
	float  pFocusSpread;	// separacion de los 5 puntos del centro (fraccion del alto)
	float  pFocusMode;		// 0 centro, 1 modelo mas proximo al centro, 2 modelo mas cercano a la camara
	float  pFocusArea;		// alto de la zona donde se buscan modelos (fraccion del alto de la imagen)
	float  pFocusExt;		// enfoque externo en metros (API de Lua); 0 = no hay
	float  pPad1, pPad2;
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
	float  lPad;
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
	float  ePad2, ePad3, ePad4, ePad5, ePad6;
};

// Estado que se conserva entre fotogramas (en la GPU):
//   [0] = (enfoque suavizado m, enfoque buscado m, k, radio de muestreo px completos)
//   [1] = (distancia minima, distancia maxima, fov rad, 1 si es valido)
//   [2] = (punto de enfoque x, y en px, origen: 0 centro / 1 modelo / 2 externo / 3 fijo, luminancia media de la imagen)
//   [3] = (sol o luz dominante x, y en uv, energia relativa 0..1, 1 si es valido)    (CS_SunReduce; fantasmas)
//   [4] = (color de esa luz, normalizado a luminancia 1; 1 si la posicion es la del sol de DCS)
// (bufer tipado R32_FLOAT de 20 valores: la lectura de un UAV tipado solo esta garantizada en D3D11 con R32)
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
Texture2D<float4> tBokeh : register(t4);	// media resolucion: rgb bokeh, a = cobertura de lo de delante
Texture2D<float4> tPre   : register(t6);	// media resolucion: color prefiltrado para la recogida
Texture2D<float4> tFlare : register(t7);	// media resolucion: raya de las luces fuertes (CS_Bright + CS_Streak)
SamplerState sLinear : register(s0);

RWTexture2D<float4> uHalf  : register(u1);
RWTexture2D<float4> uBokeh : register(u2);

// tipo de superficie en el stencil de DCS (common/stencil.hlsl): bits 3-5; 1 = modelo
#define STENCIL_COMPOSITION_MASK  (7 << 3)
#define STENCIL_COMPOSITION_MODEL (1 << 3)

float lumOf(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }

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

// Forma del bokeh: radio relativo (0..1] del disco de una luz en la direccion dir (vector unitario, del centro del
// disco hacia afuera), para una luz en la posicion sp de la imagen. Todas las formas caben en el circulo unidad.
float shapeR(float2 dir, float2 sp)
{
	// anamorfico: ovalo (estrecho en x si lSqueeze > 1)
	float2 e = float2(dir.x * lSqueeze, dir.y);
	float le = length(e);
	float2 ed = e / le;
	float r = 1.0;
	// diafragma: poligono de lBlades lados con los lados curvados segun lRound
	if (lBlades >= 3.0) {
		float seg = 6.2831853 / lBlades;
		float th = atan2(ed.y, ed.x) - lRotation;
		float m = th - seg * floor(th / seg) - seg * 0.5;
		float poly = cos(seg * 0.5) / cos(m);
		r = lerp(poly, 1.0, lRound);
	}
	r = r / max(le, 1.0);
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

// ----- CS_Focus: punto de enfoque y rango (un grupo de 16x12 hilos) ---------------------------------------
#define FGX 16
#define FGY 12
groupshared uint gsKey;
groupshared uint gsDmin, gsDmax;
groupshared uint gsWinX, gsWinY, gsWinD;
groupshared float gsLum[FGX * FGY];

[numthreads(FGX, FGY, 1)]
void CS_Focus(uint3 gt : SV_GroupThreadID, uint gi : SV_GroupIndex)
{
	if (gi == 0) {
		gsKey = 0xFFFFFFFF;
		gsDmin = asuint(1.0e9);
		gsDmax = 0;
		gsWinX = 0; gsWinY = 0; gsWinD = asuint(0.0);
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
			}
		}
		InterlockedMin(gsKey, best);
	}
	GroupMemoryBarrierWithGroupSync();
	if (best != 0xFFFFFFFF && best == gsKey) {
		gsWinX = (uint)bestP.x; gsWinY = (uint)bestP.y; gsWinD = asuint(bestD);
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
	if (gsKey != 0xFFFFFFFF) { target = asfloat(gsWinD); fp = float2(gsWinX, gsWinY); origin = 1.0; }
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

// ----- CS_Bokeh: desenfoque a media resolucion -------------------------------------------------------------
float noiseOf(float2 p)
{
	return frac(52.9829189 * frac(dot(p, float2(0.06711056, 0.00583715))));
}

// ----- CS_Pre: prefiltro (5x5 con pesos de tienda, separacion segun el hueco entre muestras de la recogida) --------
[numthreads(8, 8, 1)]
void CS_Pre(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= (uint2)pHalf)) return;
	float4 c = tHalf.Load(int3(id.xy, 0));
	int n = clamp((int)pSamples, 8, 256);
	float pr = min(abs(c.a) * 0.5 * 1.8 / sqrt((float)n), 3.0) * 0.5;	// separacion de las 5x5 tomas (px de media res.)
	if (pr < 0.05 || stateAt(0).w < 1.0) { uBokeh[id.xy] = c; return; }
	float2 inv = 1.0 / pHalf;
	float2 uv0 = (float2(id.xy) + 0.5) * inv;
	int2 lim = int2(pHalf) - 1;
	float3 acc = 0;
	float wsum = 0;
	[unroll] for (int y = -2; y <= 2; ++y) {
		[unroll] for (int x = -2; x <= 2; ++x) {
			float2 o = float2(x, y) * pr;
			float cq = tHalf.Load(int3(clamp(int2(id.xy) + int2(round(o)), int2(0, 0), lim), 0)).a;
			float w = (float)((3 - abs(x)) * (3 - abs(y))) / (1.0 + abs(cq - c.a));
			acc += tHalf.SampleLevel(sLinear, uv0 + o * inv, 0).rgb * w;
			wsum += w;
		}
	}
	uBokeh[id.xy] = float4(acc / wsum, c.a);
}


float2 mirrorHalf(float2 q)
{
	float2 m = pHalf - 1.0;
	q = abs(q);
	return m - abs(m - q);
}

// realce de las luces fuertes (pesan mas en el bokeh)
float highW(float3 c)
{
	return 1.0 + lHighlight * saturate(log2(1.0 + lumOf(c)) - 1.0);
}

[numthreads(8, 8, 1)]
void CS_Bokeh(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= (uint2)pHalf)) return;
	float4 ctr = tHalf.Load(int3(id.xy, 0));
	float rk = stateAt(0).w * 0.5;		// radio de muestreo en px de media resolucion
	if (rk < 0.5) { uBokeh[id.xy] = float4(ctr.rgb, 0); return; }
	float c0s = ctr.a * 0.5;			// CoC con signo, px de media resolucion
	float c0 = abs(c0s);
	float2 sp = screenPos((float2(id.xy) + 0.5) * 2.0);
	int n = clamp((int)pSamples, 8, 256);
	float3 pc = tPre.Load(int3(id.xy, 0)).rgb;
	// el centro representa 1 px y cada muestra pi*rk^2/n px (si no, la luz queda como un punto en el centro del disco)
	float w0 = highW(pc) / max(c0 * c0, 0.25) * (float)n / (3.14159265 * rk * rk);
	float3 accC = pc * w0;
	float3 accW = w0;
	float wf = 0.0;
	float rot = 6.2831853 * noiseOf((float2)id.xy);
	int2 lim = int2(pHalf) - 1;
	float2 inv = 1.0 / pHalf;
	[loop] for (int i = 0; i < n; ++i) {
		float fk = (float)i + 0.5;
		float r = rk * sqrt(fk / (float)n);
		float a = fk * 2.39996323 + rot;
		float2 dir = float2(cos(a), sin(a));
		float2 fq = mirrorHalf(float2(id.xy) + dir * r);	// en los bordes, espejo (no amontona muestras en el borde)
		int2 q = clamp(int2(round(fq)), int2(0, 0), lim);
		float cqs = tHalf.Load(int3(q, 0)).a * 0.5;
		float3 sc = tPre.SampleLevel(sLinear, (fq + 0.5) * inv, 0).rgb;
		float cq = abs(cqs);
		// lo que esta detras del centro no puede desenfocarse por encima de el
		float ce = (cqs > c0s) ? min(cq, c0) : cq;
		// forma del disco de la luz q vista desde este pixel (direccion de q hacia aqui = -dir)
		float R = ce * shapeR(-dir, sp);
		float rimK = (cqs < 0.0) ? lRimFront : lRimBack;
		float rn = r / max(R, 1.0e-3);
		float base = (1.0 + rimK * smoothstep(0.6, 1.0, rn) * 2.0) * highW(sc) / max(ce * ce, 0.25);
		// aberracion cromatica: el borde verde es mayor detras, el rojo y el azul delante
		float3 ca = lCA * ((cqs < 0.0) ? float3(1.0, -1.0, 1.0) : float3(-1.0, 1.0, -1.0));
		float3 w = saturate(R * (1.0 + ca) - r + 1.0) * base;
		accC += sc * w;
		accW += w;
		if (cqs < c0s - 0.5 && ce > 1.0) wf += w.g;	// cobertura de lo desenfocado de delante
	}
	uBokeh[id.xy] = float4(accC / max(accW, 1.0e-6), saturate(wf / max(accW.g, 1.0e-6)));
}

// ----- CS_Filter: quita grano (3x3 que solo mezcla vecinos con desenfoque parecido) ------------------------
[numthreads(8, 8, 1)]
void CS_Filter(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= (uint2)pHalf)) return;
	float4 b0 = tBokeh.Load(int3(id.xy, 0));
	float c0 = tHalf.Load(int3(id.xy, 0)).a;
	if (abs(c0) < 1.5 || stateAt(0).w < 1.0) { uBokeh[id.xy] = b0; return; }
	int2 lim = int2(pHalf) - 1;
	float4 acc = 0;
	float wsum = 0;
	[unroll] for (int y = -1; y <= 1; ++y) {
		[unroll] for (int x = -1; x <= 1; ++x) {
			int2 q = clamp(int2(id.xy) + int2(x, y), int2(0, 0), lim);
			float cq = tHalf.Load(int3(q, 0)).a;
			float w = ((x == 0 ? 2.0 : 1.0) * (y == 0 ? 2.0 : 1.0)) / (1.0 + abs(cq - c0));
			acc += tBokeh.Load(int3(q, 0)) * w;
			wsum += w;
		}
	}
	uBokeh[id.xy] = acc / wsum;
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
groupshared float4 gsC[SR * SR];	// suma de color (cerca del sol, o de todo si no hay sol)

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
	float2 sunPx = sun.xy * pHalf;
	float4 a = 0;
	float4 cc = 0;
	for (uint y = gt.y; y < (uint)pHalf.y; y += SR) {
		for (uint x = gt.x; x < (uint)pHalf.x; x += SR) {
			float3 c = tFlare.Load(int3(x, y, 0)).rgb;
			float l = lumOf(c);
			float2 p = float2(x, y) + 0.5;
			float near = (sun.w > 0.5 && length(p - sunPx) < rad) ? 1.0 : 0.0;
			a += float4(l, l * p.x, l * p.y, l * near);
			cc.rgb += c * ((sun.w > 0.5) ? near : 1.0);
		}
	}
	gsA[gi] = a; gsC[gi] = cc;
	GroupMemoryBarrierWithGroupSync();
	[unroll] for (uint s2 = SR * SR / 2; s2 > 0; s2 >>= 1) {
		if (gi < s2) { gsA[gi] += gsA[gi + s2]; gsC[gi] += gsC[gi + s2]; }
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
		e = t.w;
		smoothT = 0.12;
	} else {
		pos = (t.x > 1.0e-6) ? t.yz / t.x / pHalf : float2(0.5, 0.5);
		e = t.x;
		smoothT = 0.25;
		float2 pp = float2(uState[12], uState[13]);
		if (uState[15] > 0.5 && uState[14] > 0.01) pos = lerp(pp, pos, saturate(1.0 - exp(-pDt / 0.15)));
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

// ampliacion bilateral: de los 4 texeles de media resolucion pesan mas los de desenfoque parecido al del pixel
float4 bokehAt(float2 uv, float cs)
{
	float2 hp = uv * pHalf - 0.5;
	int2 b = int2(floor(hp));
	float2 f = hp - floor(hp);
	int2 lim = int2(pHalf) - 1;
	float4 acc = 0;
	float wsum = 0;
	[unroll] for (int j = 0; j < 4; ++j) {
		int2 o = int2(j & 1, j >> 1);
		int2 q = clamp(b + o, int2(0, 0), lim);
		float wb = ((o.x != 0) ? f.x : 1.0 - f.x) * ((o.y != 0) ? f.y : 1.0 - f.y);
		float cq = tHalf.Load(int3(q, 0)).a;
		float w = (wb + 1.0e-3) / (1.0 + abs(cq - cs));
		acc += tBokeh.Load(int3(q, 0)) * w;
		wsum += w;
	}
	return acc / wsum;
}

// desenfoque en un punto de la imagen (uv); con uv en el centro de un pixel es la imagen tal cual en lo enfocado
float3 dofAt(float2 uv, float4 st, float maxR, out float t)
{
	int2 p = clamp(int2(uv * pSize), int2(0, 0), int2(pSize) - 1);
	float cs = cocAt(distAt(p), float2(p) + 0.5, st.x, st.z, maxR);
	float3 sharp = tColor.SampleLevel(sLinear, uv, 0).rgb;
	float4 b = bokehAt(uv, cs);
	t = max(saturate(abs(cs) - 0.5), b.a);
	if (st.w < 0.5) t = 0.0;
	float3 o = lerp(sharp, b.rgb, saturate(t));
	float g = (st.w > 0.5) ? lGlow : 0.0;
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

// fantasmas: reflejos internos de la luz dominante, en la linea que la une con el centro de la imagen. Cada uno es
// un disco con la forma del diafragma del perfil (laminas, redondez, anamorfico), borde suave algo mas brillante y
// un poco de color en el borde. Su brillo sigue a la energia de la luz que se ve (si se tapa el sol, se apagan).
float3 ghostsAt(float2 uv)
{
	float4 s3 = stateAt(3);
	if (s3.w < 0.5 || s3.z < 1.0e-3) return 0;
	float3 src = stateAt(4).rgb;
	float aspect = pSize.x / pSize.y;
	// x = posicion (1 = la luz, 0 = el centro, negativo = al otro lado), y = radio (fraccion del ancho), z = brillo,
	// w = tinte (0 calido, 1 frio)
	static const float4 G[5] = { float4(-0.45, 0.022, 0.55, 0.2), float4(-0.95, 0.045, 0.35, 0.9), float4(0.35, 0.014, 0.50, 0.5),
	                             float4(-1.55, 0.075, 0.22, 0.7), float4(-0.20, 0.010, 0.45, 0.0) };
	float3 acc = 0;
	[unroll] for (int k = 0; k < 5; ++k) {
		float2 cg = 0.5 + (s3.xy - 0.5) * G[k].x;
		float2 dv = (uv - cg) * float2(1.0, 1.0 / aspect);		// en fracciones del ancho
		float r = length(dv);
		float R = G[k].y;
		if (r > R * 1.3) continue;
		float2 dir = (r > 1.0e-6) ? dv / r : float2(1.0, 0.0);
		float Rs = R * shapeR(dir, float2(0.0, 0.0));
		float soft = 0.18 * Rs;
		float3 Rc = Rs * float3(1.03, 1.0, 0.97);			// borde con un poco de color
		float3 v = 1.0 - smoothstep(Rc - soft, Rc + soft, r);
		v *= 0.55 + 0.45 * smoothstep(0.45 * Rs, Rs, r);	// borde algo mas brillante que el centro
		float3 tint = lerp(float3(1.0, 0.86, 0.66), float3(0.70, 0.86, 1.0), G[k].w);
		acc += v * tint * G[k].z;
	}
	return acc * src * s3.z * max(stateAt(2).w, 1.0e-3) * 3.0;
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
	bool whole = abs(eBreath) > 1.0e-5 || eCALat > 1.0e-6 || eVignette > 1.0e-4 || eStreak > 1.0e-4 || eGhosts > 1.0e-4;
	float3 o;
	if (!whole) {
		// solo profundidad de campo: lo enfocado no se escribe (conserva intactas las muestras MSAA de DCS)
		float t;
		o = dofAt(i.uv, st, maxR, t);
		if (!(t > 0.002) && !(lGlow > 0.001 && st.w > 0.5)) discard;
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
		if (eStreak > 1.0e-4) o += tFlare.SampleLevel(sLinear, uv, 0).rgb * eStreak * float3(0.45, 0.65, 1.0) * 3.0;
		if (eGhosts > 1.0e-4) o += ghostsAt(uv) * eGhosts;
		// vineteo: caida natural (cos^4) que se nota mas cerca de las esquinas
		if (eVignette > 1.0e-4) o *= lerp(1.0, pow(saturate(1.0 - 0.55 * r2), 2.0), saturate(eVignette));
	}
	if (any(isnan(o)) || any(isinf(o))) o = sharp;	// nunca dejar pasar un NaN al tone mapping
	return float4(o, 1.0);
}
