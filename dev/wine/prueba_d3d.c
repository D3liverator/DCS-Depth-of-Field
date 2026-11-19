/*
 * Prueba de lensdof.dll en Wine (sin DCS): imita lo que DCS hace en cada fotograma, con el mismo orden y los mismos
 * formatos: escena HDR (RGBA16F, MSAA) con profundidad D32_S8 y stencil (un "avion" = modelo a AVION_M metros delante de
 * un fondo a FONDO_M), y despues el tone mapping (Draw(3) con t0 = HDR, t4 = Texture3D, b7 = cPerView, salida RGBA8).
 * Uso: prueba_d3d.exe <carpeta Scripts\LensDOF> <MSAA> <salida.raw> [segundos] [sol_u sol_v]
 * Escribe la imagen final (RGBA8, W x H) en salida.raw y devuelve 0 si todo fue bien.
 */
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <initguid.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

static int W = 320, H = 180;	/* LENSDOF_PRUEBA_W / _H las cambian (imagenes grandes para mirarlas) */
#define NEAR_M 1.0f
#define FAR_M 20000.0f
#define AVION_M 30.0f
#define FONDO_M 5000.0f
#define FOV_DEG 40.0f

typedef HRESULT (WINAPI *PFN_Compile)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO *, ID3DInclude *, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob **, ID3DBlob **);
static PFN_Compile pCompile;

static ID3DBlob *compile(const char *src, const char *entry, const char *target, int ms) {
	char msb[8]; snprintf(msb, sizeof(msb), "%d", ms);
	D3D_SHADER_MACRO mac[] = { { "MS", msb }, { NULL, NULL } };
	ID3DBlob *b = NULL, *e = NULL;
	HRESULT hr = pCompile(src, strlen(src), "prueba", mac, NULL, entry, target, 0, 0, &b, &e);
	if (FAILED(hr)) { printf("ERROR compilando %s: %s\n", entry, e ? (const char *)ID3D10Blob_GetBufferPointer(e) : "?"); return NULL; }
	return b;
}

static const char *SRC =
"cbuffer S : register(b0) { float4 rect; float depth; float3 tint; };\n"
"struct V { float4 p : SV_Position; float2 uv : T; };\n"
"V VS(uint id : SV_VertexID) { V o; float2 uv = float2((id << 1) & 2, id & 2); o.uv = uv; o.p = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); return o; }\n"
"struct O { float4 c : SV_Target0; float d : SV_Depth; };\n"
"O PS_Escena(V i) {\n"
"  if (any(i.uv < rect.xy) || any(i.uv > rect.zw)) discard;\n"
"  int2 q = int2(i.p.xy) / 4;\n"
"  float chk = (tint.r > 2.5) ? 1.0 : (((q.x + q.y) & 1) ? 1.0 : 0.15);\n"
"  O o; o.c = float4(chk * tint, 1); o.d = depth; return o;\n"
"}\n"
"#if MS > 1\n"
"Texture2DMS<float4, MS> tHdr : register(t0);\n"
"float4 hdrAt(int2 p) { return tHdr.Load(p, 0); }\n"
"#else\n"
"Texture2D<float4> tHdr : register(t0);\n"
"float4 hdrAt(int2 p) { return tHdr.Load(int3(p, 0)); }\n"
"#endif\n"
"Texture3D<float4> tLut : register(t4);\n"
"float4 PS_Tonemap(V i) : SV_Target0 { float3 c = hdrAt(int2(i.p.xy)).rgb; c = c / (1 + c); return float4(c + tLut.Load(int4(0,0,0,0)).rgb * 0.0, 1); }\n";

/* profundidad de D3D (0 cerca, 1 lejos) para una distancia z con la proyeccion de la prueba */
static float depthOf(float z) { return FAR_M / (FAR_M - NEAR_M) - NEAR_M * FAR_M / ((FAR_M - NEAR_M) * z); }

static void mul4(const float *a, const float *b, float *o) {
	for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { float v = 0; for (int k = 0; k < 4; k++) v += a[i * 4 + k] * b[k * 4 + j]; o[i * 4 + j] = v; }
}

static void inv4(const float *m, float *o) {
	float a[4][8];
	for (int i = 0; i < 4; i++) for (int j = 0; j < 8; j++) a[i][j] = j < 4 ? m[i * 4 + j] : (j - 4 == i);
	for (int c = 0; c < 4; c++) {
		int p = c; for (int r = c + 1; r < 4; r++) if (fabsf(a[r][c]) > fabsf(a[p][c])) p = r;
		for (int j = 0; j < 8; j++) { float t = a[c][j]; a[c][j] = a[p][j]; a[p][j] = t; }
		float d = a[c][c]; for (int j = 0; j < 8; j++) a[c][j] /= d;
		for (int r = 0; r < 4; r++) if (r != c) { float f = a[r][c]; for (int j = 0; j < 8; j++) a[r][j] -= f * a[c][j]; }
	}
	for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) o[i * 4 + j] = a[i][j + 4];
}

int main(int argc, char **argv) {
	if (argc < 4) { printf("uso: prueba_d3d <carpeta LensDOF> <MSAA> <salida.raw>\n"); return 2; }
	int ms = atoi(argv[2]);
	if (getenv("LENSDOF_PRUEBA_W")) W = atoi(getenv("LENSDOF_PRUEBA_W"));
	if (getenv("LENSDOF_PRUEBA_H")) H = atoi(getenv("LENSDOF_PRUEBA_H"));
	int luces = getenv("LENSDOF_ESCENA") && !strcmp(getenv("LENSDOF_ESCENA"), "luces");
	int fila = getenv("LENSDOF_ESCENA") && !strcmp(getenv("LENSDOF_ESCENA"), "fila");
	int camara = getenv("LENSDOF_CAMARA") != NULL;
	float cxPrev = 0.0f;
	double secs = argc > 4 ? atof(argv[4]) : 1.5;
	HMODULE dc = LoadLibraryA("d3dcompiler_47.dll");
	pCompile = dc ? (PFN_Compile)(void *)GetProcAddress(dc, "D3DCompile") : NULL;
	if (!pCompile) { printf("ERROR sin d3dcompiler_47\n"); return 1; }

	char dll[MAX_PATH]; snprintf(dll, sizeof(dll), "%s\\lensdof.dll", argv[1]);
	HMODULE lm = LoadLibraryA(dll);
	if (!lm) { printf("ERROR no se carga %s (%lu)\n", dll, GetLastError()); return 1; }
	int (*luaopen)(void *) = (int (*)(void *))(void *)GetProcAddress(lm, "luaopen_lensdof");
	if (!luaopen) { printf("ERROR sin luaopen_lensdof\n"); return 1; }
	luaopen(NULL);	/* instala los ganchos (sin Lua) */

	WNDCLASSA wc; memset(&wc, 0, sizeof(wc)); wc.lpfnWndProc = DefWindowProcA; wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "prueba";
	RegisterClassA(&wc);
	HWND wnd = CreateWindowA("prueba", "prueba", WS_OVERLAPPEDWINDOW, 0, 0, W, H, NULL, NULL, wc.hInstance, NULL);
	DXGI_SWAP_CHAIN_DESC sd; memset(&sd, 0, sizeof(sd));
	sd.BufferCount = 1; sd.BufferDesc.Width = W; sd.BufferDesc.Height = H; sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.OutputWindow = wnd; sd.SampleDesc.Count = 1; sd.Windowed = TRUE; sd.SwapEffect = DXGI_SWAP_EFFECT_SEQUENTIAL;
	ID3D11Device *dev; ID3D11DeviceContext *c; IDXGISwapChain *sc;
	D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
	if (FAILED(D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &fl, 1, D3D11_SDK_VERSION, &sd, &sc, &dev, NULL, &c))) {
		printf("ERROR sin dispositivo D3D11\n"); return 1;
	}

	/* escena HDR, profundidad + stencil (como DCS), salida LDR, LUT 3D */
	D3D11_TEXTURE2D_DESC td; memset(&td, 0, sizeof(td));
	td.Width = W; td.Height = H; td.MipLevels = 1; td.ArraySize = 1; td.SampleDesc.Count = ms; td.Usage = D3D11_USAGE_DEFAULT;
	td.Format = DXGI_FORMAT_R16G16B16A16_FLOAT; td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
	ID3D11Texture2D *hdr; ID3D11RenderTargetView *hdrRtv; ID3D11ShaderResourceView *hdrSrv;
	if (FAILED(ID3D11Device_CreateTexture2D(dev, &td, NULL, &hdr))) { printf("ERROR textura HDR\n"); return 1; }
	ID3D11Device_CreateRenderTargetView(dev, (ID3D11Resource *)hdr, NULL, &hdrRtv);
	ID3D11Device_CreateShaderResourceView(dev, (ID3D11Resource *)hdr, NULL, &hdrSrv);
	td.Format = DXGI_FORMAT_R32G8X24_TYPELESS; td.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
	ID3D11Texture2D *dep; ID3D11DepthStencilView *dsv;
	if (FAILED(ID3D11Device_CreateTexture2D(dev, &td, NULL, &dep))) { printf("ERROR textura de profundidad\n"); return 1; }
	D3D11_DEPTH_STENCIL_VIEW_DESC dv; memset(&dv, 0, sizeof(dv));
	dv.Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT; dv.ViewDimension = ms > 1 ? D3D11_DSV_DIMENSION_TEXTURE2DMS : D3D11_DSV_DIMENSION_TEXTURE2D;
	if (FAILED(ID3D11Device_CreateDepthStencilView(dev, (ID3D11Resource *)dep, &dv, &dsv))) { printf("ERROR vista de profundidad\n"); return 1; }
	td.SampleDesc.Count = 1; td.Format = DXGI_FORMAT_R8G8B8A8_UNORM; td.BindFlags = D3D11_BIND_RENDER_TARGET;
	ID3D11Texture2D *ldr; ID3D11RenderTargetView *ldrRtv;
	ID3D11Device_CreateTexture2D(dev, &td, NULL, &ldr);
	ID3D11Device_CreateRenderTargetView(dev, (ID3D11Resource *)ldr, NULL, &ldrRtv);
	td.BindFlags = 0; td.Usage = D3D11_USAGE_STAGING; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ID3D11Texture2D *stg; ID3D11Device_CreateTexture2D(dev, &td, NULL, &stg);
	D3D11_TEXTURE3D_DESC t3; memset(&t3, 0, sizeof(t3));
	t3.Width = t3.Height = t3.Depth = 4; t3.MipLevels = 1; t3.Format = DXGI_FORMAT_R8G8B8A8_UNORM; t3.Usage = D3D11_USAGE_DEFAULT; t3.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	ID3D11Texture3D *lut; ID3D11ShaderResourceView *lutSrv;
	ID3D11Device_CreateTexture3D(dev, &t3, NULL, &lut); ID3D11Device_CreateShaderResourceView(dev, (ID3D11Resource *)lut, NULL, &lutSrv);
	int sinLut = getenv("LENSDOF_SIN_LUT") != NULL;
	int sinTono = getenv("LENSDOF_SIN_TONO") != NULL;	/* un tone mapping que LensDOF no reconoce (como tras cambiar DCS) */
	D3D11_TEXTURE2D_DESC tb; memset(&tb, 0, sizeof(tb));
	tb.Width = (W + 3) / 4; tb.Height = (H + 3) / 4; tb.MipLevels = 1; tb.ArraySize = 1; tb.SampleDesc.Count = 1;
	tb.Format = DXGI_FORMAT_R16G16B16A16_FLOAT; tb.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	ID3D11Texture2D *bloomT; ID3D11ShaderResourceView *bloomSrv;
	ID3D11Device_CreateTexture2D(dev, &tb, NULL, &bloomT); ID3D11Device_CreateShaderResourceView(dev, (ID3D11Resource *)bloomT, NULL, &bloomSrv);

	/* cPerView: gProjInv (matriz 6) y gNearFarFovZoom (byte 1600) */
	float view[404]; memset(view, 0, sizeof(view));
	float fov = FOV_DEG * 3.14159265f / 180.0f, xs = 1.0f / tanf(fov * 0.5f), ys = xs * W / H;
	float P[16] = { xs, 0, 0, 0,  0, ys, 0, 0,  0, 0, FAR_M / (FAR_M - NEAR_M), 1,  0, 0, -NEAR_M * FAR_M / (FAR_M - NEAR_M), 0 };
	float Pi[16]; inv4(P, Pi);
	for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { view[64 + i * 4 + j] = P[j * 4 + i]; view[80 + i * 4 + j] = Pi[j * 4 + i]; }	/* column_major */
	for (int i = 0; i < 4; i++) view[128 + i * 5] = 1.0f;	/* gPrevFrameTransform = identidad (camara quieta) */
	view[400] = NEAR_M; view[401] = FAR_M; view[402] = fov; view[403] = fov / 1.0471976f;
	/* gSunDirV (direccion del sol en ejes de la camara, z hacia delante): hacia la luz fuerte de la escena (uv 0.8075, 0.2135) */
	{ float su = argc > 6 ? (float)atof(argv[5]) : 0.8075f, sv = argc > 6 ? (float)atof(argv[6]) : 0.2135f;
	  float sx = (su * 2 - 1) / xs, sy = (1 - sv * 2) / ys, n = sqrtf(sx * sx + sy * sy + 1);
	  view[384] = sx / n; view[385] = sy / n; view[386] = 1 / n;
	  if (getenv("LENSDOF_SIN_SOL")) view[384] = view[385] = view[386] = 0; }	/* sin sol: los destellos siguen a la luz mas fuerte */
	D3D11_BUFFER_DESC bd; memset(&bd, 0, sizeof(bd)); bd.ByteWidth = sizeof(view); bd.Usage = D3D11_USAGE_DEFAULT; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	D3D11_SUBRESOURCE_DATA srd = { view, 0, 0 };
	ID3D11Buffer *viewCb; ID3D11Device_CreateBuffer(dev, &bd, &srd, &viewCb);
	bd.ByteWidth = 32; ID3D11Buffer *sceneCb; ID3D11Device_CreateBuffer(dev, &bd, NULL, &sceneCb);

	ID3DBlob *bVs = compile(SRC, "VS", "vs_5_0", ms), *bSc = compile(SRC, "PS_Escena", "ps_5_0", ms), *bTm = compile(SRC, "PS_Tonemap", "ps_5_0", ms);
	if (!bVs || !bSc || !bTm) return 1;
	ID3D11VertexShader *vs; ID3D11PixelShader *psSc, *psTm;
	ID3D11Device_CreateVertexShader(dev, ID3D10Blob_GetBufferPointer(bVs), ID3D10Blob_GetBufferSize(bVs), NULL, &vs);
	ID3D11Device_CreatePixelShader(dev, ID3D10Blob_GetBufferPointer(bSc), ID3D10Blob_GetBufferSize(bSc), NULL, &psSc);
	ID3D11Device_CreatePixelShader(dev, ID3D10Blob_GetBufferPointer(bTm), ID3D10Blob_GetBufferSize(bTm), NULL, &psTm);
	D3D11_DEPTH_STENCIL_DESC dd; memset(&dd, 0, sizeof(dd));
	dd.DepthEnable = TRUE; dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL; dd.DepthFunc = D3D11_COMPARISON_ALWAYS;
	dd.StencilEnable = TRUE; dd.StencilReadMask = dd.StencilWriteMask = 0xFF;
	dd.FrontFace.StencilFunc = dd.BackFace.StencilFunc = D3D11_COMPARISON_ALWAYS;
	dd.FrontFace.StencilPassOp = dd.BackFace.StencilPassOp = D3D11_STENCIL_OP_REPLACE;
	dd.FrontFace.StencilFailOp = dd.BackFace.StencilFailOp = dd.FrontFace.StencilDepthFailOp = dd.BackFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
	ID3D11DepthStencilState *dss; ID3D11Device_CreateDepthStencilState(dev, &dd, &dss);
	D3D11_RASTERIZER_DESC rd; memset(&rd, 0, sizeof(rd)); rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE; rd.DepthClipEnable = TRUE;
	rd.MultisampleEnable = ms > 1;
	ID3D11RasterizerState *rs; ID3D11Device_CreateRasterizerState(dev, &rd, &rs);
	D3D11_VIEWPORT vp = { 0, 0, W, H, 0, 1 };

	ULONGLONG t0 = GetTickCount64();
	for (int f = 0; f < 20 || GetTickCount64() - t0 < (ULONGLONG)(secs * 1000.0); f++) {
		/* escena: fondo (stencil 7<<3 = vacio... se usa 0 = superficie) y avion (stencil 1<<3 = modelo) */
		ID3D11DeviceContext_OMSetRenderTargets(c, 1, &hdrRtv, dsv);
		float clr[4] = { 0.2f, 0.3f, 0.5f, 1 };
		ID3D11DeviceContext_ClearRenderTargetView(c, hdrRtv, clr);
		ID3D11DeviceContext_ClearDepthStencilView(c, dsv, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
		ID3D11DeviceContext_RSSetViewports(c, 1, &vp); ID3D11DeviceContext_RSSetState(c, rs);
		ID3D11DeviceContext_IASetPrimitiveTopology(c, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ID3D11DeviceContext_VSSetShader(c, vs, NULL, 0); ID3D11DeviceContext_PSSetShader(c, psSc, NULL, 0);
		ID3D11DeviceContext_PSSetConstantBuffers(c, 0, 1, &sceneCb);
		float s1[8] = { 0, 0, 1, 1, depthOf(FONDO_M), luces ? 0.05f : 1.0f, luces ? 0.06f : 0.8f, luces ? 0.08f : 0.6f };
		ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource *)sceneCb, 0, NULL, s1, 0, 0);
		ID3D11DeviceContext_OMSetDepthStencilState(c, dss, 0);
		ID3D11DeviceContext_Draw(c, 3, 0);
		float s2[8] = { 0.30f, 0.40f, 0.62f, 0.62f, depthOf(AVION_M), 0.3f, 0.6f, 1.6f };	/* avion un poco a la izquierda del centro */
		ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource *)sceneCb, 0, NULL, s2, 0, 0);
		ID3D11DeviceContext_OMSetDepthStencilState(c, dss, 1 << 3);
		/* LENSDOF_PARPADEO=1: el avion desaparece 0,3 s de cada 0,5 s (como tapado por el humo): prueba del autofoco estable */
		if (!fila && (!getenv("LENSDOF_PARPADEO") || (GetTickCount64() - t0) % 500 >= 300)) ID3D11DeviceContext_Draw(c, 3, 0);
		/* LENSDOF_CAMARA=1 (con la escena fila): la camara se desliza hacia la izquierda durante 1,2 s (lo cercano se mueve
		   hacia la derecha en la imagen y va tapando lo de detras) y luego se queda quieta; cPerView lleva
		   gPrevFrameTransform (matriz 8: de la proyeccion de este fotograma a la del anterior) */
		float cx = 0.0f;
		if (camara) {
			float tt = (float)(GetTickCount64() - t0) / 1000.0f; if (tt > 1.2f) tt = 1.2f;
			cx = -(0.12f * 3.0f / (0.5f * xs)) * tt / 1.2f;		/* el ala (a 3 m) se mueve 0,12 del ancho */
			float T[16] = { 1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  cx - cxPrev, 0, 0, 1 }, A[16], M[16];
			mul4(Pi, T, A); mul4(A, P, M);
			for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) view[128 + i * 4 + j] = M[j * 4 + i];
			ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource *)viewCb, 0, NULL, view, 0, 0);
			cxPrev = cx;
		}
#define SHU(z) (-0.5f * xs * cx / (z))
		if (fila) {
			/* LENSDOF_ESCENA=fila: una fila de aviones (bandas a 18..74 m, de arriba = lejos a abajo = cerca) con reflejos
			   pequenos, un cable fino cerca que cruza la imagen y un ala muy cerca abajo a la izquierda */
			for (int q = 0; q < 8; ++q) {
				float y0 = 0.04f + 0.115f * q, z = 74.0f - 8.0f * q;
				float b[8] = { 0.15f + 0.02f * q + SHU(z), y0, 1.0f + SHU(z), y0 + 0.085f, depthOf(z), (q & 1) ? 1.4f : 0.9f, 0.25f, 0.2f };
				ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource *)sceneCb, 0, NULL, b, 0, 0);
				ID3D11DeviceContext_OMSetDepthStencilState(c, dss, 1 << 3);
				ID3D11DeviceContext_Draw(c, 3, 0);
				for (int k = 0; k < 3; ++k) {
					float u = 0.3f + 0.22f * k + 0.03f * q + SHU(z), v = y0 + 0.02f + 0.02f * k;
					float h[8] = { u, v, u + 3.0f / W, v + 3.0f / H, depthOf(z - 0.2f), 30.0f, 28.0f, 26.0f };
					ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource *)sceneCb, 0, NULL, h, 0, 0);
					ID3D11DeviceContext_Draw(c, 3, 0);
				}
			}
			for (int k = 0; k < 40; ++k) {		/* cable: escalones de 1 px de alto */
				float u = 0.1f + 0.02f * k + SHU(6.0f), v = 0.6f - 0.01f * k;
				float h[8] = { u, v, u + 0.02f, v + 1.5f / H, depthOf(6.0f), 0.9f, 0.85f, 0.7f };
				ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource *)sceneCb, 0, NULL, h, 0, 0);
				ID3D11DeviceContext_OMSetDepthStencilState(c, dss, 0);
				ID3D11DeviceContext_Draw(c, 3, 0);
			}
			if (camara) {	/* marca verde a 26 m que el ala acaba tapando del todo */
				float g[8] = { 0.40f + SHU(26.0f), 0.80f, 0.45f + SHU(26.0f), 0.90f, depthOf(26.0f), 0.2f, 1.6f, 0.2f };
				ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource *)sceneCb, 0, NULL, g, 0, 0);
				ID3D11DeviceContext_Draw(c, 3, 0);
			}
			float w[8] = { -0.2f + SHU(3.0f), 0.78f, 0.35f + SHU(3.0f), 1.0f, depthOf(3.0f), 0.8f, 0.8f, 0.75f };
			ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource *)sceneCb, 0, NULL, w, 0, 0);
			ID3D11DeviceContext_Draw(c, 3, 0);
		}
		if (luces) {
			/* LENSDOF_ESCENA=luces: fondo oscuro con luces puntuales repartidas por la imagen (bokeh de luces) */
			unsigned rnd = 12345u;
			for (int q = 0; q < 40; ++q) {
				rnd = rnd * 1664525u + 1013904223u; float u = (float)((rnd >> 8) & 0xFFFF) / 65535.0f;
				rnd = rnd * 1664525u + 1013904223u; float v = (float)((rnd >> 8) & 0xFFFF) / 65535.0f;
				rnd = rnd * 1664525u + 1013904223u; float l = 6.0f + 30.0f * (float)((rnd >> 8) & 0xFF) / 255.0f;
				float sq[8] = { u, v, u + 2.0f / W, v + 2.0f / H, depthOf(FONDO_M), l, l * 0.85f, l * 0.6f };
				ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource *)sceneCb, 0, NULL, sq, 0, 0);
				ID3D11DeviceContext_OMSetDepthStencilState(c, dss, 0);
				ID3D11DeviceContext_Draw(c, 3, 0);
			}
		}
		/* reflejo grande y muy claro arriba a la izquierda (como el sol en la cabina): no debe dar destellos */
		if (!luces && !fila) {
		float s4[8] = { 0.05f, 0.05f, 0.35f, 0.25f, depthOf(FONDO_M), 40.0f, 40.0f, 40.0f };
		ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource *)sceneCb, 0, NULL, s4, 0, 0);
		ID3D11DeviceContext_OMSetDepthStencilState(c, dss, 0);
		ID3D11DeviceContext_Draw(c, 3, 0);
		}
		/* una luz fuerte lejana arriba a la derecha (para los destellos) */
		float s3[8] = { 0.80f, 0.20f, 0.815f, 0.227f, depthOf(FONDO_M), 60.0f, 55.0f, 45.0f };
		ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource *)sceneCb, 0, NULL, s3, 0, 0);
		ID3D11DeviceContext_OMSetDepthStencilState(c, dss, 0);
		ID3D11DeviceContext_Draw(c, 3, 0);
		/* tone mapping (lo que busca LensDOF) */
		ID3D11DeviceContext_OMSetRenderTargets(c, 1, &ldrRtv, NULL);
		ID3D11DeviceContext_PSSetShader(c, psTm, NULL, 0);
		ID3D11DeviceContext_PSSetShaderResources(c, 0, 1, &hdrSrv);
		if (sinTono) { }
		else if (sinLut) ID3D11DeviceContext_PSSetShaderResources(c, 2, 1, &bloomSrv);	/* Color Grading desactivado: sin LUT, con bloom */
		else ID3D11DeviceContext_PSSetShaderResources(c, 4, 1, &lutSrv);
		ID3D11DeviceContext_PSSetConstantBuffers(c, 7, 1, &viewCb);
		ID3D11DeviceContext_Draw(c, 3, 0);
		ID3D11ShaderResourceView *nul[5] = { 0 };
		ID3D11DeviceContext_PSSetShaderResources(c, 0, 5, nul);
		if (getenv("LENSDOF_PRUEBA_BB")) {	/* la imagen final va a la pantalla, como en DCS */
			ID3D11Texture2D *bb = NULL; IDXGISwapChain_GetBuffer(sc, 0, &IID_ID3D11Texture2D, (void **)&bb);
			ID3D11DeviceContext_CopyResource(c, (ID3D11Resource *)bb, (ID3D11Resource *)ldr); ID3D11Texture2D_Release(bb);
		}
		IDXGISwapChain_Present(sc, 0, 0);
		Sleep(15);
	}
	if (getenv("LENSDOF_PRUEBA_BB")) {	/* lo que se presenta (el aviso de que no funciona se dibuja ahi) */
		ID3D11Texture2D *bb = NULL; IDXGISwapChain_GetBuffer(sc, 0, &IID_ID3D11Texture2D, (void **)&bb);
		ID3D11DeviceContext_CopyResource(c, (ID3D11Resource *)stg, (ID3D11Resource *)bb);
	} else
	ID3D11DeviceContext_CopyResource(c, (ID3D11Resource *)stg, (ID3D11Resource *)ldr);
	D3D11_MAPPED_SUBRESOURCE m;
	if (FAILED(ID3D11DeviceContext_Map(c, (ID3D11Resource *)stg, 0, D3D11_MAP_READ, 0, &m))) { printf("ERROR al leer la imagen\n"); return 1; }
	FILE *o = fopen(argv[3], "wb");
	for (int y = 0; y < H; y++) fwrite((char *)m.pData + y * m.RowPitch, 1, W * 4, o);
	fclose(o);
	ID3D11DeviceContext_Unmap(c, (ID3D11Resource *)stg, 0);
	printf("ok\n");
	ExitProcess(0);
}
