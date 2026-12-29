#include "Driver.h"
#include <psapi.h>
#include <wrl/client.h>
#include <intrin.h>
#include <iterator>
#include "Log.h"

using Microsoft::WRL::ComPtr;

namespace {
	constexpr uintptr_t kDrawSlot = 0x00ABABB4;     // cSC43DRender::Draw in the vtable

	// The public interface of SCD3D11, version 1
	enum Event : uint32_t { kRender = 1, kBeforeDeviceDestroy = 2 };
	struct Context {
		uint32_t size, version;
		Event event;
		uint32_t generation;
		ID3D11Device* device;
		ID3D11DeviceContext* context;
		IDXGISwapChain* swapChain;
		ID3D11RenderTargetView* target;
		HWND window;
	};
	using Callback = void(__stdcall*)(Context const*, void*);
	using RegisterFunction = BOOL(__stdcall*)(Callback, void*);
	using GameDraw = bool(__fastcall*)(void* self, void* edx);

	Driver::DrawFunction gDraw = nullptr;
	Driver::LostFunction gLost = nullptr;
	RegisterFunction gUnregister = nullptr;
	GameDraw gGameDraw = nullptr;
	ID3D11Device* gDevice = nullptr;                // valid between the first frame and kBeforeDeviceDestroy
	ID3D11DeviceContext* gContext = nullptr;
	HWND gWindow = nullptr;

	bool WriteSlot(void* value) {
		auto* const slot = reinterpret_cast<void**>(kDrawSlot);
		DWORD protection = 0;
		if (!VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &protection)) return false;
		*slot = value;
		VirtualProtect(slot, sizeof(*slot), protection, &protection);
		return true;
	}

	void DrawClouds(void const* caller) {
		Driver::Frame frame{gDevice, gContext, nullptr, nullptr, gWindow, 0, 0, caller};
		ComPtr<ID3D11RenderTargetView> picture;
		ComPtr<ID3D11DepthStencilView> depthView;
		gContext->OMGetRenderTargets(1, &picture, &depthView);
		ComPtr<ID3D11Resource> pictureResource, depthResource;
		ComPtr<ID3D11Texture2D> texture, depth;
		if (picture) picture->GetResource(&pictureResource);
		if (depthView) depthView->GetResource(&depthResource);
		if (!pictureResource || !depthResource || FAILED(pictureResource.As(&texture)) || FAILED(depthResource.As(&depth))) {
			static bool logged = false;
			if (!logged) Log::Line("driver: no picture or no depth at the end of a frame");
			logged = true;
			return;
		}
		D3D11_TEXTURE2D_DESC desc;
		texture->GetDesc(&desc);
		frame.picture = picture.Get();
		frame.depth = depth.Get();
		frame.width = desc.Width;
		frame.height = desc.Height;
		gDraw(frame);
	}

	bool __fastcall DrawHook(void* self, void* edx) {
		bool const drawn = gGameDraw(self, edx);
		if (drawn && gDevice && gDraw) DrawClouds(_ReturnAddress());
		return drawn;
	}

	void __stdcall OnFrame(Context const* frame, void*) {
		if (frame->event == kBeforeDeviceDestroy) {
			if (gLost) gLost();
			gDevice = nullptr;
			gContext = nullptr;
			return;
		}
		if (frame->event != kRender) return;
		if (gDevice && gDevice != frame->device && gLost) gLost();
		gDevice = frame->device;
		gContext = frame->context;
		gWindow = frame->window;
		if (gGameDraw) return;
		auto const present = *reinterpret_cast<GameDraw*>(kDrawSlot);
		gGameDraw = present;
		if (WriteSlot(reinterpret_cast<void*>(&DrawHook))) Log::Line("driver: drawing before the interface");
		else {
			gGameDraw = nullptr;
			static bool logged = false;
			if (!logged) Log::Line("driver: the game's Draw cannot be hooked");
			logged = true;
		}
	}

	FARPROC FindExport(char const* name) {
		HMODULE modules[1024];
		DWORD bytes = 0;
		if (!K32EnumProcessModules(GetCurrentProcess(), modules, sizeof(modules), &bytes)) return nullptr;
		size_t const count = bytes / sizeof(HMODULE) < std::size(modules) ? bytes / sizeof(HMODULE) : std::size(modules);
		for (size_t i = 0; i < count; ++i)
			if (FARPROC const found = GetProcAddress(modules[i], name)) return found;
		return nullptr;
	}
}

bool Driver::Connect(DrawFunction draw, LostFunction lost) {
	if (gUnregister) return true;
	auto const enter = reinterpret_cast<RegisterFunction>(FindExport("SCD3D11RegisterFrameCallback"));
	auto const leave = reinterpret_cast<RegisterFunction>(FindExport("SCD3D11UnregisterFrameCallback"));
	if (!enter || !leave) {
		Log::Line("driver: SCD3D11 is not there. The clouds need SCD3D11 0.5.0 or later in the Plugins folder");
		return false;
	}
	gDraw = draw;
	gLost = lost;
	if (!enter(&OnFrame, nullptr)) {
		Log::Line("driver: another plugin already uses the only frame callback of SCD3D11");
		return false;
	}
	gUnregister = leave;
	return true;
}

void Driver::Disconnect() {
	if (gUnregister) gUnregister(&OnFrame, nullptr);
	gUnregister = nullptr;
	if (gLost && gDevice) gLost();
	gDevice = nullptr;
	gContext = nullptr;
	gDraw = nullptr;
	// Another plugin may have hooked the same place later. Then ours stays and only passes calls on.
	if (gGameDraw && *reinterpret_cast<void**>(kDrawSlot) == reinterpret_cast<void*>(&DrawHook)) {
		if (WriteSlot(reinterpret_cast<void*>(gGameDraw))) gGameDraw = nullptr;
	}
}
