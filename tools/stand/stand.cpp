// stand: draws the clouds outside the game over a synthetic SC4-like scene, with the renderer of the DLL and its
// baked shader. Saves the last frame as a PNG and prints the time.
//
// stand -o out.png [-frames N] [-dt ms] [-time ms] [-yaw deg] [-pitch deg] [-world units] [-daylight 0..1] [-kind a[,b]]
//       [-clouds N] [-seed N] [-city metres] [-base metres] [-melt 0..1] [-gust x,z,strength,rollx,rollz]
//       [-region 0|1] (the picture for the region map, cut along the ground: 1 = only whole clouds)
//       [-set constant=v[,v,v]] [-crop x,y,w,h]

#include "../../src/CloudKinds.h"
#include "../../src/RegionPicture.h"
#include "../../src/Renderer.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <map>
#include <string>
#include <vector>
#include <wincodec.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

static void Check(HRESULT hr, const char *what) {
	if (FAILED(hr)) { printf("FAILED %s 0x%08lX\n", what, hr); exit(3); }
}

static const UINT W = 2560, H = 1440;

// Orthographic city: ground plane, side walls, boxes for buildings. The view centre looks
// at the target point and has depth 0.5.
static const char kScene[] = R"(
cbuffer C : register(b0) { float yaw, pitch, world, scale, daylight, aspect, map, pad; };
float4 VS(uint id : SV_VertexID) : SV_Position { float2 uv = float2((id << 1) & 2, id & 2); return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); }
float H1(float2 p) { p = frac(p * float2(123.34, 456.21)); p += dot(p, p + 45.32); return frac(p.x * p.y); }
float N2(float2 p) { float2 i = floor(p), f = frac(p); f = f * f * (3 - 2 * f);
  return lerp(lerp(H1(i), H1(i + float2(1, 0)), f.x), lerp(H1(i + float2(0, 1)), H1(i + 1), f.x), f.y); }
bool Box(float3 o, float3 d, float3 a, float3 b, inout float t, out float3 n) {
  float3 inv = 1 / d, t0 = (a - o) * inv, t1 = (b - o) * inv, lo = min(t0, t1), hi = max(t0, t1);
  float tn = max(lo.x, max(lo.y, lo.z)), tf = min(hi.x, min(hi.y, hi.z)); n = 0;
  if (tn > tf || tn >= t) return false;
  t = tn; n = tn == lo.x ? float3(-sign(d.x), 0, 0) : tn == lo.y ? float3(0, -sign(d.y), 0) : float3(0, 0, -sign(d.z)); return true; }
void PS(float4 p : SV_Position, out float4 color : SV_Target0, out float depth : SV_Target1) {
  float2 uv = p.xy / float2(2560, 1440);
  float3 f = float3(sin(yaw) * cos(pitch), -sin(pitch), cos(yaw) * cos(pitch));
  float3 r = float3(cos(yaw), 0, -sin(yaw)), u = cross(f, r);
  float3 o = float3(1024, 270, 1024) + r * (uv.x - 0.5) * world * aspect + u * (0.5 - uv.y) * world - f * scale * 0.5;
  float t = scale; float3 n, m; float3 c = float3(0.196, 0.208, 0.314);
  if (Box(o, f, float3(0, 70, 0), float3(2048, 270, 2048), t, n)) {
    float3 w = o + f * t;
    if (n.y > 0) { float g = N2(w.xz / 40) * .5 + N2(w.xz / 9) * .3 + N2(w.xz / 3) * .2;
      c = lerp(float3(0.20, 0.25, 0.10), float3(0.36, 0.40, 0.18), g);
      float river = abs(w.z - 1300 - 220 * sin(w.x / 330)); c = lerp(float3(0.48, 0.62, 0.86), c, smoothstep(70, 95, river));
      float2 road = abs(frac(w.xz / 128) - .5) * 128; if (max(road.x, road.y) > 58 && w.z < 1000 && w.x > 200 && w.x < 1500) c = 0.3; }
    else c = float3(0.40, 0.38, 0.37) * (n.x != 0 ? .8 : 1.1) * (0.9 + .1 * sin(w.y / 6)); }
  [loop] for (int i = 0; i < 100; ++i) {
    int2 q = int2(i % 10, i / 10); float h = H1(q + 3.1), k = H1(q + 9.7);
    float3 a = float3(260 + q.x * 128 + 20 * k, 270, 110 + q.y * 88), b = a + float3(40 + 30 * h, 10 + 35 * k + (h > .85 ? 170 : 0), 40);
    if (Box(o, f, a, b, t, m)) c = lerp(float3(.55, .5, .46), float3(.45, .33, .28), k) * (m.y > 0 ? 1 : abs(m.x) > 0 ? .62 : .8); }
  c *= lerp(float3(.33, .33, .5), 1, daylight);
  color = float4(c, 1); depth = t >= scale ? (map > 0 ? .95 : 1) : t / scale;     // the picture for the region map has something behind the city
}
)";

struct Tex {
	ComPtr<ID3D11Resource> resource;
	ComPtr<ID3D11ShaderResourceView> srv;
	ComPtr<ID3D11RenderTargetView> rtv;
};

static void SavePng(ID3D11Device *device, ID3D11DeviceContext *context, ID3D11Texture2D *texture, const char *path, const int crop[4]) {
	D3D11_TEXTURE2D_DESC desc; texture->GetDesc(&desc);
	desc.Usage = D3D11_USAGE_STAGING; desc.BindFlags = 0; desc.MiscFlags = 0; desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Texture2D> staging; Check(device->CreateTexture2D(&desc, nullptr, &staging), "staging");
	context->CopyResource(staging.Get(), texture);
	D3D11_MAPPED_SUBRESOURCE map; Check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map), "map");
	int x0 = crop[2] ? crop[0] : 0, y0 = crop[2] ? crop[1] : 0;
	UINT w = crop[2] ? crop[2] : desc.Width, h = crop[2] ? crop[3] : desc.Height;
	std::vector<BYTE> rgb(w * h * 3);
	for (UINT y = 0; y < h; ++y) {
		const BYTE *row = static_cast<const BYTE *>(map.pData) + (y + y0) * map.RowPitch;
		for (UINT x = 0; x < w; ++x) for (int c = 0; c < 3; ++c) {
			float v = 0;
			if (desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM) v = row[(x + x0) * 4 + c] / 255.0f;
			else if (desc.Format == DXGI_FORMAT_R8_UNORM) v = row[x + x0] / 255.0f;
			else if (desc.Format == DXGI_FORMAT_R8G8_UNORM) v = c < 2 ? row[(x + x0) * 2 + c] / 255.0f : 0;
			rgb[(y * w + x) * 3 + 2 - c] = static_cast<BYTE>(v * 255.0f + 0.5f);
		}
	}
	context->Unmap(staging.Get(), 0);
	ComPtr<IWICImagingFactory> factory; Check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)), "wic");
	ComPtr<IWICStream> stream; factory->CreateStream(&stream);
	std::wstring wide(path, path + std::strlen(path));
	Check(stream->InitializeFromFilename(wide.c_str(), GENERIC_WRITE), "png file");
	ComPtr<IWICBitmapEncoder> encoder; factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
	encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache);
	ComPtr<IWICBitmapFrameEncode> frame; encoder->CreateNewFrame(&frame, nullptr); frame->Initialize(nullptr);
	frame->SetSize(w, h); WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR; frame->SetPixelFormat(&format);
	Check(frame->WritePixels(h, w * 3, static_cast<UINT>(rgb.size()), rgb.data()), "png write");
	frame->Commit(); encoder->Commit();
}

static int kinds[2] = {0, -1};   // -kind a[,b]: every second cloud is of kind b

// Flat kinds need room, as CloudField gives them.
static const float kSpread[5][2] = {{0.42f, 0.45f}, {-0.02f, 0.0f}, {0.88f, 0.05f}, {0.0f, 0.85f}, {0.9f, 0.9f}};

int main(int argc, char **argv) {
	std::string output = "out.png";
	std::map<std::string, std::vector<float>> overrides;
	int frames = 90, region = -1, crop[4] = {}; int cloudCount = 5, cloudSeed = 1; float citySize = 2048, gust[5] = {}, streak = 20, cloudBase = 700, melt = 1, dt = 16.667f, yaw = 25, pitch = 40, world = 1881.4f, daylight = 1, startTime = 0;
	for (int i = 1; i < argc; ++i) {
		std::string a = argv[i]; auto next = [&] { return std::string(++i < argc ? argv[i] : ""); };
		if (a == "-o") output = next();
		else if (a == "-region") region = atoi(next().c_str());
		else if (a == "-frames") frames = atoi(next().c_str()); else if (a == "-dt") dt = (float)atof(next().c_str());
		else if (a == "-time") startTime = (float)atof(next().c_str());
		else if (a == "-yaw") yaw = (float)atof(next().c_str()); else if (a == "-pitch") pitch = (float)atof(next().c_str());
		else if (a == "-world") world = (float)atof(next().c_str()); else if (a == "-daylight") daylight = (float)atof(next().c_str());
		else if (a == "-kind") sscanf_s(next().c_str(), "%d,%d", &kinds[0], &kinds[1]); else if (a == "-gust") sscanf_s(next().c_str(), "%f,%f,%f,%f,%f", &gust[0], &gust[1], &gust[2], &gust[3], &gust[4]); else if (a == "-clouds") cloudCount = atoi(next().c_str()); else if (a == "-seed") cloudSeed = atoi(next().c_str());
		else if (a == "-city") citySize = (float)atof(next().c_str()); else if (a == "-base") cloudBase = (float)atof(next().c_str()); else if (a == "-melt") melt = (float)atof(next().c_str());
		else if (a == "-crop") sscanf_s(next().c_str(), "%d,%d,%d,%d", &crop[0], &crop[1], &crop[2], &crop[3]);
		else if (a == "-set") { std::string s = next(); size_t e = s.find('='); std::vector<float> v; const char *p = s.c_str() + e + 1; char *q;
			for (;;) { v.push_back(strtof(p, &q)); if (*q != ',') break; p = q + 1; } overrides[s.substr(0, e)] = v; }
		else { printf("unknown option %s\n", a.c_str()); return 1; }
	}
	const float scale = 12218.2f, kDeg = 3.14159265f / 180;

	CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	ComPtr<ID3D11Device> device; ComPtr<ID3D11DeviceContext> context; D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_1;
	Check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &device, nullptr, &context), "device");

	auto target = [&](DXGI_FORMAT format, Tex &t) {
		CD3D11_TEXTURE2D_DESC d(format, W, H, 1, 1, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
		ComPtr<ID3D11Texture2D> r; Check(device->CreateTexture2D(&d, nullptr, &r), "target");
		device->CreateShaderResourceView(r.Get(), nullptr, &t.srv); device->CreateRenderTargetView(r.Get(), nullptr, &t.rtv); t.resource = r;
	};
	Tex back, sceneColor, sceneDepth;
	target(DXGI_FORMAT_R8G8B8A8_UNORM, back); target(DXGI_FORMAT_R8G8B8A8_UNORM, sceneColor); target(DXGI_FORMAT_R32_FLOAT, sceneDepth);

	// Scene
	ComPtr<ID3DBlob> vsCode, psCode, error; ComPtr<ID3D11VertexShader> sceneVS; ComPtr<ID3D11PixelShader> scenePS;
	Check(D3DCompile(kScene, sizeof(kScene) - 1, nullptr, nullptr, nullptr, "VS", "vs_5_0", 0, 0, &vsCode, &error), "scene vs");
	if (FAILED(D3DCompile(kScene, sizeof(kScene) - 1, nullptr, nullptr, nullptr, "PS", "ps_5_0", 0, 0, &psCode, &error))) { printf("%s\n", (char *)error->GetBufferPointer()); return 3; }
	device->CreateVertexShader(vsCode->GetBufferPointer(), vsCode->GetBufferSize(), nullptr, &sceneVS); device->CreatePixelShader(psCode->GetBufferPointer(), psCode->GetBufferSize(), nullptr, &scenePS);
	const float sceneConstants[8] = {yaw * kDeg, pitch * kDeg, world, scale, daylight, (float)W / H, region >= 0 ? 1.0f : 0.0f, 0};
	CD3D11_BUFFER_DESC sceneDesc(sizeof(sceneConstants), D3D11_BIND_CONSTANT_BUFFER); D3D11_SUBRESOURCE_DATA init = {sceneConstants}; ComPtr<ID3D11Buffer> sceneCB; device->CreateBuffer(&sceneDesc, &init, &sceneCB);
	{
		ID3D11RenderTargetView *rt[2] = {sceneColor.rtv.Get(), sceneDepth.rtv.Get()}; context->OMSetRenderTargets(2, rt, nullptr);
		CD3D11_VIEWPORT vp(0.f, 0.f, (float)W, (float)H); context->RSSetViewports(1, &vp); context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		context->VSSetShader(sceneVS.Get(), nullptr, 0); context->PSSetShader(scenePS.Get(), nullptr, 0); context->PSSetConstantBuffers(0, 1, sceneCB.GetAddressOf()); context->Draw(3, 0); context->ClearState();
	}

	// What SC4VolumetricClouds.dll gives in the game. The scene's city spans 0..2048, so other sizes only move the clouds.
	auto game = [&](const std::string &s, float now) -> std::vector<float> {
		const float y = yaw * kDeg, p = pitch * kDeg, w = world * W / H;
		const float r[3] = {cosf(y), 0, -sinf(y)}, d[3] = {sinf(y) * cosf(p), -sinf(p), cosf(y) * cosf(p)};
		const float up[3] = {d[1] * r[2] - d[2] * r[1], d[2] * r[0] - d[0] * r[2], d[0] * r[1] - d[1] * r[0]}, middle[3] = {1024, 270, 1024};
		std::vector<float> v;
		if (s == "bActive") return {1};
		if (s == "fOrigin") for (int i = 0; i < 3; ++i) v.push_back(middle[i] - r[i] * w / 2 + up[i] * world / 2 - d[i] * scale / 2);
		if (s == "fRight") for (int i = 0; i < 3; ++i) v.push_back(r[i] * w);
		if (s == "fDown") for (int i = 0; i < 3; ++i) v.push_back(-up[i] * world);
		if (s == "fForward") for (int i = 0; i < 3; ++i) v.push_back(d[i] * scale);
		if (s == "fSun") { const float a = 150 * kDeg, e = 45 * kDeg; v = {(r[0] * cosf(a) + sinf(y) * sinf(a)) * cosf(e), sinf(e), (r[2] * cosf(a) + cosf(y) * sinf(a)) * cosf(e)}; }
		if (s == "fLight") v = {daylight, daylight, std::min(1.f, daylight * 1.3f)};
		if (s == "fGust") v = {gust[0], gust[1], gust[2], 0};
		if (s == "fStreak") v = {cosf(streak * kDeg), sinf(streak * kDeg)};
		if (s == "fRoll") v = {gust[3], gust[4]};
		if (s == "fCity") v = {citySize, citySize, (float)cloudCount, now / 1000};
		if (s == "fClouds" || s == "fShapes") for (int i = 0; i < 16; ++i) {
			unsigned h = (cloudSeed * 31u + i + 1) * 2654435761u; h ^= h >> 15; auto part = [&](int shift) { return ((h >> shift) & 255) / 255.f; };
			const CloudKindInfo &info = kCloudKindInfo[kinds[kinds[1] >= 0 ? i & 1 : 0]];
			if (s == "fClouds") { v.push_back((kinds[0] || kinds[1] >= 0 ? kSpread[i % 5][0] + 0.12f * part(3) : 0.12f + 0.76f * part(3)) * citySize); v.push_back(cloudBase + 30 * part(9) + info.lift); v.push_back((kinds[0] || kinds[1] >= 0 ? kSpread[i % 5][1] + 0.12f * part(17) : 0.12f + 0.76f * part(17)) * citySize); v.push_back(i < cloudCount ? 1.f : 0.f); }
			else { v.push_back((float)(info.firstShape + h % info.shapes)); v.push_back((0.85f + 0.3f * part(8)) * info.size); v.push_back((float)((h >> 16) & 255)); v.push_back(melt); }
		}
		return v;
	};

	// As the game has it: a typeless picture, a depth buffer of 24 bits, and a state of its own that must survive
	CD3D11_TEXTURE2D_DESC pd(DXGI_FORMAT_R8G8B8A8_TYPELESS, W, H, 1, 1, D3D11_BIND_RENDER_TARGET), dd(DXGI_FORMAT_R24G8_TYPELESS, W, H, 1, 1, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE);
	ComPtr<ID3D11Texture2D> picture, depth; ComPtr<ID3D11RenderTargetView> rtv; ComPtr<ID3D11DepthStencilView> dsv;
	Check(device->CreateTexture2D(&pd, nullptr, &picture), "picture"); Check(device->CreateTexture2D(&dd, nullptr, &depth), "depth");
	CD3D11_RENDER_TARGET_VIEW_DESC rd(D3D11_RTV_DIMENSION_TEXTURE2D, DXGI_FORMAT_R8G8B8A8_UNORM); CD3D11_DEPTH_STENCIL_VIEW_DESC sd(D3D11_DSV_DIMENSION_TEXTURE2D, DXGI_FORMAT_D24_UNORM_S8_UINT);
	Check(device->CreateRenderTargetView(picture.Get(), &rd, &rtv), "rtv"); Check(device->CreateDepthStencilView(depth.Get(), &sd, &dsv), "dsv");
	static const char kDepthCode[] = "Texture2D<float> t:register(t0); float PS(float4 p:SV_Position):SV_Depth{return t.Load(int3(p.xy,0));}";
	ComPtr<ID3DBlob> code; ComPtr<ID3D11PixelShader> ps; Check(D3DCompile(kDepthCode, sizeof(kDepthCode) - 1, nullptr, nullptr, nullptr, "PS", "ps_5_0", 0, 0, &code, nullptr), "depth ps"); device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &ps);
	CD3D11_DEPTH_STENCIL_DESC always{CD3D11_DEFAULT()}; always.DepthFunc = D3D11_COMPARISON_ALWAYS; ComPtr<ID3D11DepthStencilState> ds; device->CreateDepthStencilState(&always, &ds);
	CD3D11_VIEWPORT vp(0.f, 0.f, (float)W, (float)H); context->RSSetViewports(1, &vp); context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); context->OMSetDepthStencilState(ds.Get(), 7);
	context->OMSetRenderTargets(0, nullptr, dsv.Get()); context->VSSetShader(sceneVS.Get(), nullptr, 0); context->PSSetShader(ps.Get(), nullptr, 0); context->PSSetShaderResources(0, 1, sceneDepth.srv.GetAddressOf()); context->Draw(3, 0);
	context->OMSetRenderTargets(1, rtv.GetAddressOf(), dsv.Get());

	Renderer renderer;
	auto mapView = [&] {
		GameView view{}; view.cityX = view.cityZ = 2048;
		auto copy = [&](const char *name, float *to) { std::vector<float> v = game(name, 0); std::copy(v.begin(), v.end(), to); };
		copy("fOrigin", view.origin); copy("fRight", view.right); copy("fDown", view.down); copy("fForward", view.forward);
		return view;
	};
	auto mapGround = [&](const GameView &view) { std::vector<float> values; if (!Renderer::ReadDepth(context.Get(), depth.Get(), values)) exit(6); return RegionPicture::Ground(view, values, W, H); };
	auto set = [&](const char *name, const std::vector<float> &v) {
		if (!renderer.Set(name, v.data(), (int)v.size()) && !renderer.Set(name, (int)v[0])) { printf("no constant %s\n", name); exit(1); }
	};
	LARGE_INTEGER fq, t0, t1; QueryPerformanceFrequency(&fq); double cpu = 0;
	for (int f = 0; f < frames; ++f) {
		context->CopyResource(picture.Get(), sceneColor.resource.Get());
		for (const char *name : {"bActive", "fOrigin", "fRight", "fDown", "fForward", "fSun", "fLight", "fGust", "fRoll", "fStreak", "fCity", "fClouds", "fShapes"}) set(name, game(name, startTime + f * dt));
		if (region == 1 && renderer.Baked()) {
			GameView view = mapView(); std::vector<unsigned char> shapes;
			std::vector<float> places = game("fClouds", 0), forms = game("fShapes", 0), way = game("fStreak", 0); int whole = 0;
			if (!renderer.ReadShapes(context.Get(), shapes)) { printf("FAILED to read back\n"); return 6; }
			std::vector<unsigned char> ground = mapGround(view);
			for (int i = 0; i < cloudCount; ++i)
				if (RegionPicture::Whole(view, &places[i * 4], &forms[i * 4], way.data(), shapes, ground, W, H)) ++whole; else places[i * 4 + 3] = 0;
			set("fClouds", places);
			if (f == frames - 1) printf("%d of %d clouds are whole\n", whole, cloudCount);
		}
		for (auto &o : overrides) set(o.first.c_str(), o.second);
		QueryPerformanceCounter(&t0);
		if (!renderer.Draw(device.Get(), context.Get(), rtv.Get(), depth.Get())) { printf("FAILED %s\n", renderer.Error()); return 5; }
		QueryPerformanceCounter(&t1); if (f >= 45) cpu += double(t1.QuadPart - t0.QuadPart) * 1000 / fq.QuadPart;
		context->Flush(); if (f % 8 == 7) Sleep(3);
	}
	ComPtr<ID3D11RenderTargetView> r2; ComPtr<ID3D11DepthStencilView> d2; context->OMGetRenderTargets(1, &r2, &d2); ComPtr<ID3D11DepthStencilState> s2; UINT ref = 0; context->OMGetDepthStencilState(&s2, &ref);
	ComPtr<ID3D11PixelShader> p2; context->PSGetShader(&p2, nullptr, nullptr); D3D11_VIEWPORT v2; UINT one = 1; context->RSGetViewports(&one, &v2); ComPtr<ID3D11ShaderResourceView> t2; context->PSGetShaderResources(0, 1, &t2);
	printf("state of the game %s\n", r2 == rtv && d2 == dsv && s2 == ds && ref == 7 && p2 == ps && t2 == sceneDepth.srv && one == 1 && v2.Width == W ? "kept" : "LOST");
	printf("TOTAL %.3f ms on the card, %.3f ms of the processor\n", renderer.Milliseconds(), frames > 45 ? cpu / (frames - 45) : 0);
	context->CopyResource(back.resource.Get(), picture.Get());
	if (region >= 0) {      // as the game cuts it out
		std::vector<unsigned char> ground = mapGround(mapView());
		CD3D11_TEXTURE2D_DESC cd(DXGI_FORMAT_R8G8B8A8_UNORM, W, H, 1, 1, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE); ComPtr<ID3D11Texture2D> cut; Check(device->CreateTexture2D(&cd, nullptr, &cut), "cut");
		context->CopyResource(cut.Get(), back.resource.Get()); D3D11_MAPPED_SUBRESOURCE m; Check(context->Map(cut.Get(), 0, D3D11_MAP_READ_WRITE, 0, &m), "cut map");
		for (UINT y = 0; y < H; ++y) for (UINT x = 0; x < W; ++x) if (!ground[y * W + x]) reinterpret_cast<unsigned *>(static_cast<BYTE *>(m.pData) + y * m.RowPitch)[x] = 0xFF000000;
		context->Unmap(cut.Get(), 0); context->CopyResource(back.resource.Get(), cut.Get());
	}
	SavePng(device.Get(), context.Get(), static_cast<ID3D11Texture2D *>(back.resource.Get()), output.c_str(), crop);
	renderer.Release();
	return 0;
}
