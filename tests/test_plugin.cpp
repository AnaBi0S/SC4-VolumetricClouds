// Runs the plugin's risky parts outside the game: loading, interfaces, and the stock cloud
// hook on a small imitation of the game's memory. A large empty array covers the addresses
// that the game's code and tables have.
#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "../src/CloudField.h"
#include "../src/Gust.h"
#include "../src/Sky.h"
#include "../src/Driver.h"
#include "../src/Log.h"
#include "../src/RegionPicture.h"
#include "../src/Renderer.h"
#include "../src/Settings.h"
#include "../src/StockClouds.h"
#include "cIGZCOMDirector.h"
#include "cIGZFrameWorkHooks.h"
#include "cIGZMessageTarget2.h"
#include "GZCLSIDDefs.h"

static uint8_t space[0x700000];
static int failed = 0;
#define CHECK(x) do { bool ok = (x); printf("%s  %s\n", ok ? "ok  " : "FAIL", #x); failed += !ok; } while (0)

static float effectAlpha = -1.0f;
static int effectCalls = 0;
static bool __fastcall FakeSetFloat(void*, void*, uint32_t type, float const* data, int count) {
	if (type == 3 && count == 1) { effectAlpha = *data; ++effectCalls; }
	return true;
}

// A stand-in for SCD3D11 with its version 1 interface
struct FrameContext { uint32_t size, version, event, generation; ID3D11Device* device; ID3D11DeviceContext* context; IDXGISwapChain* chain; ID3D11RenderTargetView* target; HWND window; };
using FrameCallback = void(__stdcall*)(FrameContext const*, void*);
static FrameCallback frameCallback = nullptr;
extern "C" BOOL __stdcall FakeRegister(FrameCallback c, void*) { if (frameCallback) return FALSE; frameCallback = c; return TRUE; }
extern "C" BOOL __stdcall FakeUnregister(FrameCallback c, void*) { if (frameCallback != c) return FALSE; frameCallback = nullptr; return TRUE; }
#pragma comment(linker, "/export:SCD3D11RegisterFrameCallback=_FakeRegister@8")
#pragma comment(linker, "/export:SCD3D11UnregisterFrameCallback=_FakeUnregister@8")
static bool drawResult = true;
static int gameDraws = 0, cloudDraws = 0, losses = 0;
static bool __fastcall FakeDraw(void*, void*) { ++gameDraws; return drawResult; }
static Renderer testRenderer;

// The driver object of SCD3D11: its own functions, some numbers and pointers, then the device, the context and the swap chain
struct FakeObject { void* table; uint32_t numbers[60]; ID3D11Texture2D* region; ID3D11Device* device; ID3D11DeviceContext* context; IDXGISwapChain* chain; uint32_t rest[1024]; };
static FakeObject fakeObject;
static void* fakeTable[2]{reinterpret_cast<void*>(&FakeDraw), nullptr};
static int objectDraws = 0;
static ID3D11Device* objectDevice = nullptr;
static HWND objectWindow = nullptr;

static void TestDriverObject(void** slot, ID3D11Device* device, ID3D11DeviceContext* context) {
	HWND const window = CreateWindowW(L"STATIC", L"", WS_OVERLAPPEDWINDOW, 0, 0, 640, 360, nullptr, nullptr, nullptr, nullptr);
	DXGI_SWAP_CHAIN_DESC desc{}; desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; desc.SampleDesc.Count = 1; desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; desc.BufferCount = 1; desc.OutputWindow = window; desc.Windowed = TRUE;
	ID3D11Device* second = nullptr; ID3D11DeviceContext* secondContext = nullptr; IDXGISwapChain* chain = nullptr;
	CHECK(SUCCEEDED(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &desc, &chain, &second, nullptr, &secondContext)));
	if (!chain) return;
	auto draw = [](Driver::Frame const& f) { ++objectDraws; objectDevice = f.device; objectWindow = f.window; };
	auto lost = [] { ++losses; };
	auto object = []() -> void* { return &fakeObject; };
	auto city = [&] { return reinterpret_cast<bool(__fastcall*)(void*, void*)>(*slot)(nullptr, nullptr); };
	fakeObject.table = fakeTable;
	for (int i = 0; i < 60; ++i) fakeObject.numbers[i] = uint32_t(i) * 0x01010101u;
	fakeObject.numbers[7] = uint32_t(uintptr_t(&fakeObject)); fakeObject.numbers[9] = uint32_t(uintptr_t(slot));       // pointers to other things
	fakeObject.device = device; fakeObject.context = context; fakeObject.chain = chain;

	// Another plugin has the callback. The clouds neither need it nor touch it.
	FrameCallback const theirs = [](FrameContext const*, void*) {};
	frameCallback = theirs; losses = 0;
	CHECK(Driver::Connect(draw, lost, object) && frameCallback == theirs && *slot != reinterpret_cast<void*>(&FakeDraw));
	city(); CHECK(objectDraws == 1 && objectDevice == device && objectWindow == window);
	// The device is made anew
	fakeObject.device = nullptr; fakeObject.context = nullptr;
	city(); city(); CHECK(objectDraws == 1 && losses == 1);
	ID3D11RenderTargetView* rtv = nullptr; ID3D11DepthStencilView* dsv = nullptr; context->OMGetRenderTargets(1, &rtv, &dsv);
	CD3D11_TEXTURE2D_DESC pd(DXGI_FORMAT_R8G8B8A8_UNORM, 640, 360, 1, 1, D3D11_BIND_RENDER_TARGET), dd(DXGI_FORMAT_D24_UNORM_S8_UINT, 640, 360, 1, 1, D3D11_BIND_DEPTH_STENCIL);
	ID3D11Texture2D *picture = nullptr, *depth = nullptr; ID3D11RenderTargetView* rtv2 = nullptr; ID3D11DepthStencilView* dsv2 = nullptr;
	second->CreateTexture2D(&pd, nullptr, &picture); second->CreateTexture2D(&dd, nullptr, &depth); second->CreateRenderTargetView(picture, nullptr, &rtv2); second->CreateDepthStencilView(depth, nullptr, &dsv2);
	secondContext->OMSetRenderTargets(1, &rtv2, dsv2);
	fakeObject.device = second; fakeObject.context = secondContext;
	city(); CHECK(objectDraws == 2 && objectDevice == second && losses == 1);
	Driver::Disconnect();
	CHECK(losses == 2 && frameCallback == theirs && *slot == reinterpret_cast<void*>(&FakeDraw));
	// Nothing to find and the callback is taken
	fakeObject.context = nullptr;
	CHECK(!Driver::Connect(draw, lost, object) && *slot == reinterpret_cast<void*>(&FakeDraw));
	fakeObject.context = secondContext; fakeObject.table = slot;                // a driver of somebody else
	CHECK(!Driver::Connect(draw, lost, [] () -> void* { static void* other = nullptr; return &other; }));
	frameCallback = nullptr;
	if (rtv) rtv->Release();
	if (dsv) dsv->Release();
	secondContext->ClearState(); secondContext->Flush();
	rtv2->Release(); dsv2->Release(); picture->Release(); depth->Release(); chain->Release(); secondContext->Release();
	CHECK(second->Release() == 0);
	DestroyWindow(window);
}

static void TestDriver() {
	auto* const slot = reinterpret_cast<void**>(0x00ABABB4);
	*slot = reinterpret_cast<void*>(&FakeDraw);
	ID3D11Device* device = nullptr; ID3D11DeviceContext* context = nullptr;
	CHECK(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)));
	if (!device) return;
	CD3D11_TEXTURE2D_DESC pd(DXGI_FORMAT_R8G8B8A8_TYPELESS, 640, 360, 1, 1, D3D11_BIND_RENDER_TARGET), dd(DXGI_FORMAT_R24G8_TYPELESS, 640, 360, 1, 1, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE);
	ID3D11Texture2D *picture = nullptr, *depth = nullptr; ID3D11RenderTargetView* rtv = nullptr; ID3D11DepthStencilView* dsv = nullptr;
	device->CreateTexture2D(&pd, nullptr, &picture); device->CreateTexture2D(&dd, nullptr, &depth);
	CD3D11_RENDER_TARGET_VIEW_DESC rd(D3D11_RTV_DIMENSION_TEXTURE2D, DXGI_FORMAT_R8G8B8A8_UNORM); CD3D11_DEPTH_STENCIL_VIEW_DESC sd(D3D11_DSV_DIMENSION_TEXTURE2D, DXGI_FORMAT_D24_UNORM_S8_UINT);
	device->CreateRenderTargetView(picture, &rd, &rtv); device->CreateDepthStencilView(depth, &sd, &dsv);
	context->OMSetRenderTargets(1, &rtv, dsv); context->ClearDepthStencilView(dsv, D3D11_CLEAR_DEPTH, 1, 0);

	auto draw = [](Driver::Frame const& f) {
		// One cloud in the middle of a view straight down
		float const origin[3]{0, 3000, 0}, right[3]{1600, 0, 0}, down[3]{0, 0, 900}, forward[3]{0, -6000, 0}, sun[3]{0.4f, 0.8f, 0.4f}, light[3]{1, 1, 1}, city[4]{1600, 900, 1, 0}, streak[2]{1, 0};
		float clouds[64]{800, 700, 450, 1}, shapes[64]{0, 1, 0, 1};
		testRenderer.Set("bActive", 1); testRenderer.Set("fOrigin", origin, 3); testRenderer.Set("fRight", right, 3); testRenderer.Set("fDown", down, 3); testRenderer.Set("fForward", forward, 3);
		testRenderer.Set("fSun", sun, 3); testRenderer.Set("fLight", light, 3); testRenderer.Set("fCity", city, 4); testRenderer.Set("fStreak", streak, 2);
		testRenderer.Set("fClouds", clouds, 64); testRenderer.Set("fShapes", shapes, 64);
		if (testRenderer.Draw(f.device, f.context, f.picture, f.depth) && f.width == 640 && f.height == 360 && f.window == reinterpret_cast<HWND>(7)) ++cloudDraws;
		else printf("      %s\n", testRenderer.Error());
	};
	CHECK(!testRenderer.Set("nonsense", 1.0f) && !testRenderer.Set("bActive", 1.0f) && !testRenderer.Set("fDensity", 1));
	CHECK(Driver::Connect(draw, [] { ++losses; testRenderer.Release(); }, nullptr) && Driver::Connect(draw, nullptr, nullptr) && frameCallback);     // no object: the callback
	FrameContext frame{sizeof(FrameContext), 1, 1, 1, device, context, nullptr, rtv, reinterpret_cast<HWND>(7)};
	auto city = [&] { return reinterpret_cast<bool(__fastcall*)(void*, void*)>(*slot)(nullptr, nullptr); };
	CHECK(*slot == reinterpret_cast<void*>(&FakeDraw));
	frameCallback(&frame, nullptr);
	void* const hook = *slot;
	CHECK(hook != reinterpret_cast<void*>(&FakeDraw));
	float const green[4]{0, 0.4f, 0, 1};
	bool fine = true;
	for (int i = 0; i < 60; ++i) { context->ClearRenderTargetView(rtv, green); fine &= city(); frameCallback(&frame, nullptr); }
	CHECK(fine && *slot == hook && gameDraws == 60 && cloudDraws == 60 && testRenderer.Baked());
	auto pixel = [&](UINT x, UINT y) {
		CD3D11_TEXTURE2D_DESC desc(DXGI_FORMAT_R8G8B8A8_TYPELESS, 640, 360, 1, 1, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ); ID3D11Texture2D* copy = nullptr; device->CreateTexture2D(&desc, nullptr, &copy);
		context->CopyResource(copy, picture); D3D11_MAPPED_SUBRESOURCE m{}; context->Map(copy, 0, D3D11_MAP_READ, 0, &m); uint32_t const v = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(m.pData) + y * m.RowPitch)[x]; context->Unmap(copy, 0); copy->Release(); return v; };
	printf("      cloud %06X, corner %06X\n", pixel(320, 180) & 0xFFFFFF, pixel(4, 4) & 0xFFFFFF);
	CHECK((pixel(320, 180) & 0xFF) > 60 && (pixel(4, 4) & 0xFFFFFF) == 0x006600);
	{
		// The region map: which clouds lie over the ground as a whole
		GameView view{{0, 3000, 0}, {1600, 0, 0}, {0, 0, 900}, {0, -6000, 0}};
		view.cityX = 1600; view.cityZ = 900;
		std::vector<unsigned char> shapes, ground;
		std::vector<float> values;
		auto read = [&] { bool const ok = Renderer::ReadDepth(context, depth, values); ground = RegionPicture::Ground(view, values, 640, 360); return ok; };
		float const shape[4]{0, 0.6f, 0, 1}, streak[2]{1, 0};
		auto whole = [&](float x, float z) { float const place[4]{x, 700, z, 1}; return RegionPicture::Whole(view, place, shape, streak, shapes, ground, 640, 360); };
		CHECK(testRenderer.ReadShapes(context, shapes) && read() && ground.size() == 640 * 360);
		CHECK(!whole(800, 450));                                                // nothing but sky
		context->ClearDepthStencilView(dsv, D3D11_CLEAR_DEPTH, 0.5f, 0);
		CHECK(read() && whole(800, 450));
		CHECK(!whole(60, 450) && !whole(1590, 450) && !whole(800, 20) && !whole(-3000, 450));
		for (int y = 0; y < 360; ++y) ground[size_t(y) * 640 + 320] = 0;        // the ground ends under it
		CHECK(!whole(800, 450) && whole(400, 450));
		view.cityX = 850; CHECK(read() && !whole(800, 450) && whole(400, 450));  // something is drawn there, but it is not the city
		CHECK(ground[180 * 640 + 337] && !ground[180 * 640 + 338]);             // without the wall at the edge
		view.cityX = 1600;
		context->ClearDepthStencilView(dsv, D3D11_CLEAR_DEPTH, 0.9f, 0); CHECK(read() && !whole(800, 450));     // far below the city
		context->ClearDepthStencilView(dsv, D3D11_CLEAR_DEPTH, 1, 0);
		int& working = *reinterpret_cast<int*>(0x00B2304C);
		CHECK(reinterpret_cast<uint8_t*>(&working) > space && reinterpret_cast<uint8_t*>(&working) < space + sizeof(space));
		auto now = [](uintptr_t caller) { return RegionPicture::Now(reinterpret_cast<void const*>(caller)); };
		using RegionPicture::Moment;
		working = 0; CHECK(now(0x005DE3F0) == Moment::City && now(0x00700000) == Moment::City);
		working = 1; CHECK(now(0x005DE3F0) == Moment::Picture && now(0x005DE4AC) == Moment::Other && now(0x005DE950) == Moment::City && now(0x00700000) == Moment::Other);
		working = 0;
	}
	drawResult = false; city(); CHECK(cloudDraws == 60); drawResult = true;      // the city was not drawn
	frame.event = 2; frameCallback(&frame, nullptr); CHECK(losses == 1 && !testRenderer.Baked());
	city(); CHECK(cloudDraws == 60);                                            // no device
	frame.event = 1; frameCallback(&frame, nullptr); city(); CHECK(cloudDraws == 61 && *slot == hook);      // a new device
	Driver::Disconnect();
	CHECK(losses == 2 && !frameCallback && *slot == reinterpret_cast<void*>(&FakeDraw));
	TestDriverObject(slot, device, context);
	context->ClearState(); context->Flush();
	rtv->Release(); dsv->Release(); picture->Release(); depth->Release(); context->Release();
	CHECK(device->Release() == 0);                                              // nothing of ours is left
}

int main(int count, char** arguments) {
	Log::Open(GetModuleHandleW(nullptr));
	// The game's update function and its vtable
	auto* code = reinterpret_cast<uint8_t*>(0x005B0000);
	auto* table = reinterpret_cast<uint8_t*>(0x00AA0000);
	if (code < space || table + 0x10000 > space + sizeof(space)) { printf("addresses are outside\n"); return 2; }
	DWORD old;
	VirtualProtect(code, 0x10000, PAGE_EXECUTE_READWRITE, &old);
	uint8_t const stub[] = {0xB0, 0x01, 0xC2, 0x08, 0x00};      // mov al,1 / ret 8
	memcpy(code + 0x8540, stub, sizeof(stub));
	void*& slot = *reinterpret_cast<void**>(table + 0xC58 + 9 * 4);
	slot = nullptr;
	CHECK(!StockClouds::Install());
	slot = code + 0x8540;
	CHECK(StockClouds::Install() && slot != code + 0x8540);

	TestDriver();

	static void* effectTable[32];
	effectTable[12] = reinterpret_cast<void*>(&FakeSetFloat);
	void* effect[1] = {effectTable};
	static uint8_t particle[0x60], description[0x200], emitter[0x40];
	char name[] = "cloudfx_expensive";
	auto f = [](void* p, int o) -> float& { return *reinterpret_cast<float*>(static_cast<uint8_t*>(p) + o); };
	auto p = [](void* b, int o) -> void*& { return *reinterpret_cast<void**>(static_cast<uint8_t*>(b) + o); };
	f(particle, 4) = 20; f(particle, 8) = 60; f(particle, 0xC) = 500; f(particle, 0x10) = 800; f(particle, 0x14) = 700;
	p(particle, 0x44) = effect;
	void* sentinel[3]; void* node[3] = {sentinel, sentinel, particle};
	sentinel[0] = sentinel[1] = node; sentinel[2] = nullptr;
	p(emitter, 0x14) = sentinel; p(emitter, 0x24) = description;
	p(description, 0x160) = name; p(description, 0x164) = name + strlen(name);

	using Apply = bool(__fastcall*)(void*, void*, float, void*);
	StockClouds::Cloud c[StockClouds::kMaxClouds];
	float wx = 0, wz = 0;
	auto apply = [&] { if (!reinterpret_cast<Apply>(slot)(emitter, nullptr, 0.016f, nullptr)) ++failed; };
	apply();
	CHECK(StockClouds::Read(c) == 1 && c[0].x == 500 && c[0].y == 800 && c[0].z == 700);
	CHECK(effectCalls == 0 && !StockClouds::Wind(wx, wz));
	f(particle, 4) += 3; f(particle, 0xC) += 15; f(particle, 0x14) -= 3;
	apply();
	CHECK(StockClouds::Wind(wx, wz) && fabsf(wx - 5) < 0.01f && fabsf(wz + 1) < 0.01f);
	f(particle, 4) = 0; f(particle, 0xC) = 3000;                             // reused: not wind
	apply();
	CHECK(StockClouds::Wind(wx, wz) && fabsf(wx - 5) < 0.01f && StockClouds::Read(c) == 1 && c[0].x == 3000);
	StockClouds::SetSpritesHidden(true);
	apply();
	CHECK(effectCalls == 1 && effectAlpha == 0.0f);
	Sleep(400);
	CHECK(StockClouds::Read(c) == 0);
	StockClouds::Clear();
	name[0] = 'f'; name[1] = 'o'; name[2] = 'g';                             // not a cloud
	effectCalls = 0;
	apply();
	CHECK(StockClouds::Read(c) == 0 && effectCalls == 0);
	p(emitter, 0x24) = reinterpret_cast<void*>(0x10);                        // rubbish must not crash
	apply();
	CHECK(StockClouds::Read(c) == 0);

	// Four hours of drifting for every size of city and several winds
	for (float size : {1024.0f, 2048.0f, 4096.0f}) for (int w = 0; w < 4; ++w) {
		float const winds[4][2] = {{9.8f, -1.8f}, {-10, 0}, {0, 10}, {-6, -7}};
		CloudField::Seed seeds[5];
		for (int i = 0; i < 5; ++i) seeds[i] = {size * (0.1f + 0.2f * i), 850.0f + 10 * i, size * 0.5f};
		CloudField field;
		field.Start(seeds, 5, size, size);
		int const number = field.Count();
		float jump = 0, closest = 1e9f; double overCity = 0; int steps = 0, entered = 0, sidesWrong = 0, close = 0;
		CloudField::Cloud old[CloudField::kMaxClouds];
		for (int i = 0; i < number; ++i) old[i] = field[i];
		float const dt = 0.05f;
		for (; steps < 4 * 3600 * 20; ++steps) {
			field.Update(dt, winds[w][0], winds[w][1], true);
			for (int i = 0; i < number; ++i) {
				CloudField::Cloud const& n = field[i];
				jump = std::max(jump, fabsf(n.presence - old[i].presence));
				if (n.id != old[i].id) {
					++entered;
					// Appears on a side the wind blows from
					float const wx0 = winds[w][0], wz0 = winds[w][1], margin = 5.0f;
					bool const sideX = wx0 > 0 ? n.x < -450 + margin : wx0 < 0 && n.x > size + 450 - margin;
					bool const sideZ = wz0 > 0 ? n.z < -450 + margin : wz0 < 0 && n.z > size + 450 - margin;
					sidesWrong += !(sideX || sideZ);
				}
				overCity += n.x > 0 && n.x < size && n.z > 0 && n.z < size;
				for (int k = 0; k < i; ++k) {
					float const d = hypotf(n.x - field[k].x, n.z - field[k].z);
					if (n.presence > 0 && field[k].presence > 0) { closest = std::min(closest, d); close += d < 800; }
				}
				old[i] = n;
			}
		}
		printf("      city %.0f wind %d: %d entered, %.1f clouds over the city, closest %.0f m, closer than 800 m %.1f%% of the time\n",
		       size, w, entered, overCity / steps, closest, 100.0 * close / steps);
		CHECK(number == (size < 2000 ? 5 : size < 4000 ? 7 : 12) && entered > 20 && sidesWrong == 0 && jump < 0.02f && overCity / steps > 0.8);
	}
	{
		CloudField field; CloudField::Seed seed{2000, 850, 2000};
		field.Start(&seed, 1, 4096, 4096);
		for (int i = 0; i < 200; ++i) field.Update(0.05f, 0, 0, true);
		CHECK(field[0].presence == 1.0f && field[0].x == 2000);                 // stands still on pause
		for (int i = 0; i < 100; ++i) field.Update(0.05f, 0, 0, false);
		CHECK(field[0].presence == 0.0f && field[5].presence == 0.0f);                 // clouds switched off in the game
	}

	{
		Gust g;
		float const dt = 0.02f;
		for (int i = 0; i < 5000; ++i) g.Update(dt, 12, -2, 1);
		CHECK(g.strength == 0 && g.rollX == 0);                                 // steady wind, steady clouds
		// The wind turns by 90 degrees within some seconds, as the plugin eases it
		float x = 12, z = 0, peak = 0, step = 0, lx = 0, lz = 0; float at = 0;
		Gust t; t.Update(dt, x, z, 1);
		for (int i = 0; i < 6000; ++i) {
			x += (0 - x) * (1 - expf(-dt / 5)); z += (12 - z) * (1 - expf(-dt / 5));
			t.Update(dt, x, z, 1);
			step = std::max(step, hypotf(t.leanX - lx, t.leanZ - lz)); lx = t.leanX; lz = t.leanZ;
			if (t.strength > peak) { peak = t.strength; at = i * dt; }
		}
		printf("      turn by 90: strength %.2f after %.0f s, billows moved %.0f m, fastest lean %.1f m/s\n", peak, at, hypotf(t.rollX, t.rollZ), step / dt);
		CHECK(peak > 0.4f && peak <= 1.0f && t.strength < 0.02f && t.rollX < 0 && t.rollZ > 0 && step / dt < 60);
		Gust off;
		off.Update(dt, 12, 0, 0);
		for (int i = 0; i < 500; ++i) off.Update(dt, -12, 0, 0);
		CHECK(off.strength == 0 && off.rollX == 0);
		float const before = t.leanX;
		t.Update(0, 5, 5, 1);
		CHECK(t.leanX == before);                                               // pause
	}

	{
		// 200 cities, 5 hours each
		double share[kCloudKinds]{}, all = 0; int changes = 0, wrong = 0; double first[kCloudKinds]{};
		for (uint32_t city = 0; city < 200; ++city) {
			Sky sky; sky.Start(city * 16 + 12345);
			++first[sky.Kind()];
			int before = sky.Kind(); double stay = 0;
			for (int s = 0; s < 5 * 3600; ++s) {
				sky.Update(1.0f);
				++share[sky.Kind()]; ++all; ++stay;
				if (sky.Kind() == before) continue;
				++changes;
				// Never straight from fair weather to an overcast sky or back
				wrong += (before == Cumulus && (sky.Kind() == Stratus || sky.Kind() == Altostratus)) || (sky.Kind() == Cumulus && (before == Stratus || before == Altostratus));
				wrong += stay < 4 * 60 - 2 || stay > 13 * 60 + 2;
				before = sky.Kind(); stay = 0;
			}
			float const left = sky.Left(); sky.Update(0); wrong += sky.Left() != left;    // pause
		}
		for (int k = 0; k < kCloudKinds; ++k) { printf("      %-14s %4.1f%% of the time, first in %.0f of 200\n", kCloudKindInfo[k].name, 100 * share[k] / all, first[k]); CHECK(share[k] / all > 0.02); }
		CHECK(wrong == 0 && share[Cumulus] / all > 0.25 && (share[Stratus] + share[Altostratus]) / all < 0.2);
	}
	// A new kind only comes in with the wind; a chosen one replaces all clouds softly
	for (float size : {1024.0f, 2048.0f, 4096.0f}) {
		CloudField::Seed seeds[5]; for (int i = 0; i < 5; ++i) seeds[i] = {size * (0.1f + 0.2f * i), 850, size * 0.5f};
		CloudField f; f.Start(seeds, 5, size, size);
		int jumped = 0; float step = 0, tight = 9, slow = 0; bool done = false; CloudField::Cloud old[CloudField::kMaxClouds];
		for (int i = 0; i < f.Count(); ++i) old[i] = f[i];
		auto run = [&](int kind, bool convert, int steps) {
			for (int s = 0; s < steps; ++s) {
				f.Update(0.05f, 12, 0, true, kind, convert);
				bool every = true;
				for (int i = 0; i < f.Count(); ++i) {
					auto const& n = f[i];
					if (n.kind != old[i].kind) jumped += old[i].presence > 0.01f || n.presence > 0.01f;
					step = std::max(step, fabsf(n.presence - old[i].presence));
					every &= n.kind == kind; old[i] = n;
				}
				if (every && !done) { done = true; slow = s * 0.05f; }
			}
		};
		run(Stratocumulus, false, 20 * 900);
		printf("      city %.0f: all clouds are of the new kind after %.0f s\n", size, slow);
		CHECK(done && jumped == 0);
		for (int k = kCloudKinds - 1; k >= 0; --k) {
			done = false; run(k, true, 200);
			CHECK(done && slow < 3 && jumped == 0 && f[0].presence >= 0 && f[0].size >= 0.7f && f[0].size <= 1);
			CHECK(fabsf(f[0].y - 850 - kCloudKindInfo[k].lift) < 0.1f);
		}
		CHECK(step < 0.035f);
	}

	{
		// The game may have made one cloud or five by the time the city opens
		for (int given = 1; given <= 5; given += 4) {
			CloudField::Seed seeds[5]; for (int i = 0; i < 5; ++i) seeds[i] = {300.0f + 350 * i, 850, 900};
			CloudField f; f.Start(seeds, given, 2048, 2048);
			CHECK(f.Count() == 7 && f[0].x == 300 && f[0].z == 900);
			uint32_t id[7]; for (int i = 0; i < 7; ++i) id[i] = f[i].id;
			int groups[4]{}; double seen = 0; int const steps = 20 * 3600;
			for (int s = 0; s < steps; ++s) {
				f.Update(0.05f, 12, 1, true);
				int fresh = 0;
				for (int i = 0; i < 7; ++i) { fresh += f[i].id != id[i]; id[i] = f[i].id; seen += f[i].presence > 0.5f; }
				if (fresh) ++groups[std::min(fresh, 3)];
			}
			printf("      %d from the game: came alone %d times, in twos %d, in threes %d, %.1f to be seen\n", given, groups[1], groups[2], groups[3], seen / steps);
			CHECK(groups[1] > 3 && groups[2] > 3 && seen / steps > 2);
			for (int i = 0; i < 7; ++i) id[i] = f[i].id;
			for (int s = 0; s < 2000; ++s) f.Update(0.05f, 0, 0, true);          // pause
			for (int i = 0; i < 7; ++i) CHECK(id[i] == f[i].id);
		}
	}
	{
		Vane v; float const dt = 0.05f;
		auto blow = [&](float x, float z, float seconds) { for (float s = 0; s < seconds; s += dt) v.Update(dt, x, z); };
		blow(-6, -1, 0.1f); CHECK(v.x < -0.9f);                     // the first measured one counts at once
		// What the log of the fifth game shows: over and back within seconds
		bool flipped = false;
		for (int i = 0; i < 20; ++i) { blow(6, 0.6f, 0.3f); flipped |= v.x > 0; blow(-6, 0.5f, 4); flipped |= v.x > 0; blow(6, 1, 1.4f); flipped |= v.x > 0; blow(-6, 1, 8); }
		CHECK(!flipped);
		blow(0.1f, 0.1f, 30); CHECK(v.x < -0.9f);                   // calm
		blow(1, 6, 4); CHECK(v.x < -0.9f); blow(1, 6, 2); CHECK(v.z > 0.9f);    // a real turn
		float behind = 1;                                           // a slow turn is followed all the way round
		for (int i = 0; i < 2400; ++i) { float const a = 1.4f + i * 0.0026f; v.Update(dt, cosf(a), sinf(a)); if (i > 100) behind = std::min(behind, v.x * cosf(a) + v.z * sinf(a)); }
		printf("      slow turn: never more than %.0f degrees behind\n", acosf(behind) * 57.3f);
		CHECK(behind > 0.8f);
		float const before = v.x; for (int i = 0; i < 100; ++i) v.Update(0, 6, 0); CHECK(v.x == before);    // pause
	}

	{
		// More and fewer clouds while playing: one by one, softly, without disturbing the others
		CloudField::Seed seed{500, 850, 900};
		CloudField f; f.Start(&seed, 1, 2048, 2048);
		float step = 0; bool moved = false;
		auto run = [&](float amount, int steps) {
			f.SetAmount(amount);
			for (int s = 0; s < steps; ++s) {
				CloudField::Cloud old[CloudField::kMaxClouds]; int const before = f.Count();
				for (int i = 0; i < before; ++i) old[i] = f[i];
				f.Update(0.05f, 0, 0, true);
				if (abs(f.Count() - before) > 1) moved = true;
				for (int i = 0; i < std::max(before, f.Count()); ++i) {
					float const a = i < before ? old[i].presence : 0, b = i < f.Count() ? f[i].presence : 0;
					step = std::max(step, fabsf(a - b));
					if (i < before && i < f.Count() && i < 7 && old[i].id != f[i].id) moved = true;
				}
			}
		};
		run(1, 200); CHECK(f.Count() == 7);
		run(2, 400); CHECK(f.Count() == 14);
		run(1, 1200); CHECK(f.Count() == 7);
		run(0.2f, 1200); CHECK(f.Count() == 1);
		run(1, 400); CHECK(f.Count() == 7);
		printf("      largest step of a cloud %.3f\n", step);
		CHECK(!moved && step < 0.035f);
		CloudField huge; huge.SetAmount(2); huge.Start(&seed, 1, 4096, 4096); CHECK(huge.Count() == CloudField::kMaxClouds);
	}
	{
		Sky sky; float often[kCloudKinds] = {1, 1, 1, 1, 0, 1, 1}; bool stratus = false;
		sky.SetOften(often); sky.Start(77);
		for (int s = 0; s < 100 * 3600; ++s) { sky.Update(1); stratus |= sky.Kind() == Stratus; }
		CHECK(!stratus);
		float only[kCloudKinds] = {0, 0, 0, 1, 0, 0, 0}; sky.SetOften(only); sky.Update(0.1f);
		CHECK(sky.Kind() == Cirrus);
		for (int s = 0; s < 3600; ++s) sky.Update(1); CHECK(sky.Kind() == Cirrus);
		for (uint32_t c = 0; c < 50; ++c) { Sky s; s.SetOften(only); s.Start(c * 991); s.Update(0.1f); failed += s.Kind() != Cirrus; }
		float none[kCloudKinds]{}; sky.SetOften(none); for (int s = 0; s < 3600; ++s) sky.Update(1);
		CHECK(sky.Kind() >= 0 && sky.Kind() < kCloudKinds);
	}
	{
		static int complaints; complaints = 0;
		auto complain = [](char const* line) { ++complaints; printf("      complaint: %s\n", line); };
		Settings const usual, file = Settings::Parse(Settings::DefaultText(), complain);
		CHECK(complaints == 0 && usual == file);     // the file says what the defaults are
		Settings const s = Settings::Parse("\xEF\xBB\xBF; x\r\n[Clouds]\r\n sky = CIRRUS ; why not\r\nAmount=0,5\r\nEnabled=no\r\nStratus = 0\r\nquality= High", complain);
		CHECK(complaints == 0 && s.sky == Cirrus + 1 && s.amount == 0.5f && !s.enabled && s.often[Stratus] == 0 && s.quality == 2 && s.windSpeed == 2 && !s.regionMap && Settings::Parse("RegionMap = on", nullptr).regionMap);
		Settings const bad = Settings::Parse("WindSpeed = 99\nShadow = nan\nDensity = 1x\nSky = green\nAmount\nFoo = 1\nGusts =\n= 3", complain);
		CHECK(complaints == 8 && bad.windSpeed == 10 && bad.shadow == 0.35f && bad.density == 1 && bad.sky == 0 && bad.gusts == 1);
	}
	{
		// What the menu writes: only the values change
		std::string const usual = Settings::DefaultText();
		Settings s; CHECK(s.Write(usual) == usual);
		s.sky = Cirrus + 1; s.windSpeed = 2.25f; s.often[Stratus] = 0; s.melt = false; s.quality = 0; s.language = 2; s.shadow = 0.05f; s.menuButton = false;
		std::string const written = s.Write(usual);
		CHECK(Settings::Parse(written.c_str(), nullptr) == s && s.Write(written) == written);
		CHECK(written.find("\nWindSpeed = 2.25       ; how fast clouds drift") != std::string::npos && written.find("\nSky = Cirrus ") != std::string::npos);
		CHECK(std::count(written.begin(), written.end(), '\n') == std::count(usual.begin(), usual.end(), '\n'));
		std::string const own = s.Write("\xEF\xBB\xBF; mine\r\nwindspeed=2,25\r\nFoo = 3\r\nSky=auto;x");
		CHECK(own.rfind("\xEF\xBB\xBF; mine\r\nwindspeed=2,25\r\nFoo = 3\r\nSky= Cirrus ;x\r\n", 0) == 0 && Settings::Parse(own.c_str(), nullptr) == s);
		CHECK(Settings::Parse(Settings().Write(written).c_str(), nullptr) == Settings() && Settings::Parse(s.Write("").c_str(), nullptr) == s);
	}
	{
		// Made when missing, read again after a change, never written over
		wchar_t path[MAX_PATH]; GetModuleFileNameW(nullptr, path, MAX_PATH); wcscpy_s(wcsrchr(path, L'\\') + 1, 40, L"SC4VolumetricClouds.ini");
		DeleteFileW(path);
		SettingsFile::Open(GetModuleHandleW(nullptr));
		CHECK(GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES && !SettingsFile::Refresh(0) && SettingsFile::Get().windSpeed == 2);
		auto write = [&](char const* text) { Sleep(30); FILE* h = nullptr; _wfopen_s(&h, path, L"wb"); if (h) { fputs(text, h); fclose(h); } };
		write("WindSpeed = 5\n");
		CHECK(!SettingsFile::Refresh(0.2) && SettingsFile::Refresh(1) && SettingsFile::Get().windSpeed == 5 && !SettingsFile::Refresh(2));
		write(""); CHECK(!SettingsFile::Refresh(3) && SettingsFile::Get().windSpeed == 5);          // in the middle of saving
		write("WindSpeed = 1\n"); CHECK(SettingsFile::Refresh(4) && SettingsFile::Get().windSpeed == 1);
		SettingsFile::Open(GetModuleHandleW(nullptr));
		CHECK(!SettingsFile::Refresh(5) && SettingsFile::Get().windSpeed == 1);
		{
			Settings s = SettingsFile::Get(); s.windSpeed = 7; SettingsFile::Set(s);
			CHECK(SettingsFile::Save() && !SettingsFile::Refresh(5.6) && SettingsFile::Get().windSpeed == 7);
			std::string text(4096, 0); FILE* h = nullptr; _wfopen_s(&h, path, L"rb"); text.resize(h ? fread(text.data(), 1, 4096, h) : 0); if (h) fclose(h);
			CHECK(text.rfind("WindSpeed = 7\n", 0) == 0);
			s.windSpeed = 1; SettingsFile::Set(s); CHECK(SettingsFile::Save());
		}
		DeleteFileW(path); CHECK(!SettingsFile::Refresh(6.2) && SettingsFile::Get().windSpeed == 1);
		CHECK(SettingsFile::Save() && GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES);       // the menu makes it again
		DeleteFileW(path);
	}

	// The real DLL, without the game and without SCD3D11
	HMODULE dll = LoadLibraryA(count > 1 ? arguments[1] : "SC4VolumetricClouds.dll");
	CHECK(dll != nullptr);
	if (!dll) return 1;
	auto get = reinterpret_cast<cIGZCOMDirector*(*)()>(GetProcAddress(dll, "GZDllGetGZCOMDirector"));
	CHECK(get != nullptr);
	cIGZCOMDirector* director = get();
	CHECK(director && director->GetDirectorID() == 0x5D1C0A37);
	void *hooks = nullptr, *target = nullptr, *none = nullptr;
	CHECK(director->QueryInterface(GZCLSID::kcIGZMessageTarget2, &target) && target);
	CHECK(director->QueryInterface(0x03FA40BF, &hooks) && hooks);            // cIGZFrameWorkHooks
	CHECK(!director->QueryInterface(0x12345678, &none) && !none);
	if (hooks) CHECK(static_cast<cIGZFrameWorkHooks*>(hooks)->PostAppInit());
	if (hooks) CHECK(static_cast<cIGZFrameWorkHooks*>(hooks)->PreAppShutdown());
	printf(failed ? "%d FAILED\n" : "all passed\n", failed);
	return failed;
}
