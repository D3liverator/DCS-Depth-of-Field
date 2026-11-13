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
//   CS_Bokeh     media resolucion: desenfoque por recogida con discos (lo de detras no tapa lo de delante)
//   CS_Filter    media resolucion: quita grano del bokeh (3x3 que respeta la profundidad)
//   PS_Composite resolucion completa: ampliacion bilateral y mezcla con la imagen nitida solo donde hace falta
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
};

// Estado que se conserva entre fotogramas (en la GPU):
//   [0] = (enfoque suavizado m, enfoque buscado m, k, radio de muestreo px completos)
//   [1] = (distancia minima, distancia maxima, fov rad, 1 si es valido)
//   [2] = (punto de enfoque x, y en px, origen: 0 centro / 1 modelo / 2 externo / 3 fijo, 0)
RWStructuredBuffer<float4> uState : register(u0);
StructuredBuffer<float4>   sState : register(t3);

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
SamplerState sLinear : register(s0);

RWTexture2D<float4> uHalf  : register(u1);
RWTexture2D<float4> uBokeh : register(u2);

// tipo de superficie en el stencil de DCS (common/stencil.hlsl): bits 3-5; 1 = modelo
#define STENCIL_COMPOSITION_MASK  (7 << 3)
#define STENCIL_COMPOSITION_MODEL (1 << 3)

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

// ----- CS_Focus: punto de enfoque y rango (un grupo de 16x12 hilos) ---------------------------------------
#define FGX 16
#define FGY 12
groupshared uint gsKey;
groupshared uint gsDmin, gsDmax;
groupshared uint gsWinX, gsWinY, gsWinD;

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
	float prev = uState[0].x;
	float S = target;
	if (prev > 0.0 && prev < 1.0e7 && uState[1].w > 0.5) {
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

	uState[0] = float4(Sl, target, k, rk);
	uState[1] = float4(dmin, dmax, fov, 1.0);
	uState[2] = float4(fp, origin, 0.0);
}

// ----- CS_Down: media resolucion --------------------------------------------------------------------------
[numthreads(8, 8, 1)]
void CS_Down(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= (uint2)pHalf)) return;
	float4 st = sState[0];
	float maxR = maxRadiusPx();
	int2 p0 = int2(id.xy) * 2;
	float3 col = 0;
	float cmin = 1.0e9;
	[unroll] for (int j = 0; j < 4; ++j) {
		int2 p = min(p0 + int2(j & 1, j >> 1), int2(pSize) - 1);
		col += tColor.Load(int3(p, 0)).rgb;
		// el CoC del bloque es el de lo mas cercano (lo de delante manda en los bordes)
		cmin = min(cmin, cocOf(distAt(p), st.x, st.z, maxR));
	}
	uHalf[id.xy] = float4(col * 0.25, cmin);
}

// ----- CS_Bokeh: desenfoque a media resolucion -------------------------------------------------------------
float noiseOf(float2 p)
{
	return frac(52.9829189 * frac(dot(p, float2(0.06711056, 0.00583715))));
}

[numthreads(8, 8, 1)]
void CS_Bokeh(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= (uint2)pHalf)) return;
	float4 ctr = tHalf.Load(int3(id.xy, 0));
	float rk = sState[0].w * 0.5;		// radio de muestreo en px de media resolucion
	if (rk < 0.5) { uBokeh[id.xy] = float4(ctr.rgb, 0); return; }
	float c0s = ctr.a * 0.5;			// CoC con signo, px de media resolucion
	float c0 = abs(c0s);
	float w0 = 1.0 / max(c0 * c0, 0.25);
	float4 acc = float4(ctr.rgb * w0, w0);
	float wf = 0.0;
	float rot = 6.2831853 * noiseOf((float2)id.xy);
	int n = clamp((int)pSamples, 8, 256);
	int2 lim = int2(pHalf) - 1;
	[loop] for (int i = 0; i < n; ++i) {
		float fk = (float)i + 0.5;
		float r = rk * sqrt(fk / (float)n);
		float a = fk * 2.39996323 + rot;
		int2 q = clamp(int2(id.xy) + int2(round(float2(cos(a), sin(a)) * r)), int2(0, 0), lim);
		float4 sq = tHalf.Load(int3(q, 0));
		float cqs = sq.a * 0.5;
		float cq = abs(cqs);
		// lo que esta detras del centro no puede desenfocarse por encima de el
		float ce = (cqs > c0s) ? min(cq, c0) : cq;
		float w = saturate(ce - r + 1.0) / max(ce * ce, 0.25);
		acc += float4(sq.rgb * w, w);
		if (cqs < c0s - 0.5 && ce > 1.0) wf += w;	// cobertura de lo desenfocado de delante
	}
	uBokeh[id.xy] = float4(acc.rgb / acc.w, saturate(wf / acc.w));
}

// ----- CS_Filter: quita grano (3x3 que solo mezcla vecinos con desenfoque parecido) ------------------------
[numthreads(8, 8, 1)]
void CS_Filter(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= (uint2)pHalf)) return;
	float4 b0 = tBokeh.Load(int3(id.xy, 0));
	float c0 = tHalf.Load(int3(id.xy, 0)).a;
	if (abs(c0) < 1.5 || sState[0].w < 1.0) { uBokeh[id.xy] = b0; return; }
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

float4 PS_Composite(VSOut i) : SV_Target0
{
	int2 p = int2(i.pos.xy);
	float4 st = sState[0];
	float maxR = maxRadiusPx();
	float cs = cocOf(distAt(p), st.x, st.z, maxR);
	float3 sharp = tColor.Load(int3(p, 0)).rgb;
	if (pDebug > 1.5 && pDebug < 2.5) return float4(sharp, 1.0);	// depuracion 2: solo copia de la imagen

	float4 b = bokehAt(i.uv, cs);
	float t = max(saturate(abs(cs) - 0.5), b.a);
	if (st.w < 0.5) t = 0.0;

	if (pDebug > 0.5 && pDebug < 1.5) {
		// mapa: rojo = delante del enfoque, azul = detras, verde = modelos (aviones...), cruz = centro,
		// cuadro = punto de enfoque (verde si es un modelo, amarillo externo, blanco centro o fijo)
		float3 col = lerp(sharp, b.rgb, t);
		if (any(isnan(col)) || any(isinf(col))) col = float3(4.0, 0.0, 4.0);	// NaN en magenta
		float m = saturate(abs(cs) / maxR * 4.0);
		float3 tint = (cs < 0.0) ? float3(2.0, 0.35, 0.35) : float3(0.35, 0.6, 2.0);
		col *= lerp(float3(1, 1, 1), tint, m);
		if (isModelAt(p)) col *= float3(0.8, 1.3, 0.8);
		float2 dc = abs(i.pos.xy - pSize * 0.5);
		if (((dc.x < 1.0 && dc.y < 14.0) || (dc.y < 1.0 && dc.x < 14.0)) && max(dc.x, dc.y) > 3.0)
			col = float3(8.0, 8.0, 8.0);
		float4 s2 = sState[2];
		float2 df = abs(i.pos.xy - (s2.xy + 0.5));
		float dmax = max(df.x, df.y);
		if (dmax > 8.0 && dmax < 11.0)
			col = (s2.z > 0.5 && s2.z < 1.5) ? float3(1.0, 10.0, 1.0) : (s2.z > 1.5 && s2.z < 2.5) ? float3(10.0, 10.0, 1.0) : float3(8.0, 8.0, 8.0);
		return float4(col, 1.0);
	}
	if (!(t > 0.002)) discard;	// lo enfocado conserva intactas las muestras MSAA de DCS (y si t es NaN, tambien)
	float3 o = lerp(sharp, b.rgb, t);
	if (any(isnan(o)) || any(isinf(o))) o = sharp;	// nunca dejar pasar un NaN al tone mapping
	return float4(o, 1.0);
}
