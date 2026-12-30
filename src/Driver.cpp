#include "Driver.h"
#include <psapi.h>
#include <wrl/client.h>
#include <intrin.h>
#include <cwchar>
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
	Driver::ObjectFunction gObject = nullptr;
	HMODULE gModule = nullptr;                      // SCD3D11
	void** gPlace = nullptr;                        // where its object keeps the context, null = the callback lends it
	void* gOwner = nullptr;                         // that object
	bool gConnected = false;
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

	HMODULE ModuleOf(void const* address) {
		HMODULE module = nullptr;
		GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<wchar_t const*>(address), &module);
		return module;
	}

	bool Readable(void const* address, size_t bytes) {
		MEMORY_BASIC_INFORMATION info{};
		if (reinterpret_cast<uintptr_t>(address) % sizeof(void*) || !VirtualQuery(address, &info, sizeof(info)) || info.State != MEM_COMMIT || (info.Protect & (PAGE_GUARD | PAGE_NOACCESS))) return false;
		return static_cast<char const*>(address) + bytes <= static_cast<char const*>(info.BaseAddress) + info.RegionSize;
	}

	// An object of Direct3D or DXGI: its functions belong to one of the two libraries. The table of them may not:
	// a context has its own copy.
	template <typename T> bool Ask(void* candidate, ComPtr<T>& result) {
		if (!candidate || !Readable(candidate, sizeof(void*))) return false;
		void* const table = *static_cast<void**>(candidate);
		if (!Readable(table, sizeof(void*))) return false;
		wchar_t path[MAX_PATH]{};
		HMODULE const module = ModuleOf(*static_cast<void**>(table));
		if (!module || !GetModuleFileNameW(module, path, MAX_PATH)) return false;
		wchar_t const* const slash = std::wcsrchr(path, L'\\');
		wchar_t const* const name = slash ? slash + 1 : path;
		if (_wcsicmp(name, L"d3d11.dll") && _wcsicmp(name, L"dxgi.dll")) return false;
		return SUCCEEDED(static_cast<IUnknown*>(candidate)->QueryInterface(IID_PPV_ARGS(&result)));
	}

	void Forget() {
		if (gLost && gDevice) gLost();
		if (gPlace) {                               // only then the references are ours
			gContext->Release();
			gDevice->Release();
		}
		gPlace = nullptr;
		gOwner = nullptr;
		gDevice = nullptr;
		gContext = nullptr;
		gWindow = nullptr;
	}

	// The object of SCD3D11 holds the device, the context and the swap chain side by side near its beginning.
	// They are found by what they are, so another version of SCD3D11 may keep them elsewhere.
	bool FindDevice() {
		constexpr size_t kFields = 0x1000 / sizeof(void*), kNear = 8;
		void* const object = gObject ? gObject() : nullptr;
		if (!object || !Readable(object, sizeof(void*)) || ModuleOf(*static_cast<void**>(object)) != gModule) return false;
		void** const fields = static_cast<void**>(object);
		for (size_t i = 1; i < kFields && Readable(fields + i, sizeof(void*)); ++i) {
			ComPtr<ID3D11DeviceContext> context;
			if (!Ask(fields[i], context) || context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) continue;
			for (size_t k = i + 1; k <= i + kNear && Readable(fields + k, sizeof(void*)); ++k) {
				ComPtr<IDXGISwapChain> chain;
				DXGI_SWAP_CHAIN_DESC desc{};
				if (!Ask(fields[k], chain) || FAILED(chain->GetDesc(&desc))) continue;
				context->GetDevice(&gDevice);
				gContext = context.Detach();
				gWindow = desc.OutputWindow;
				gPlace = fields + i;
				gOwner = object;
				return true;
			}
		}
		return false;
	}

	// SCD3D11 may have made a new device since the last picture.
	void CheckDevice() {
		if (gUnregister) return;                    // the callback tells
		if (gPlace && gObject() == gOwner && *gPlace == gContext) return;
		Forget();
		if (FindDevice()) Log::Line("driver: a new device");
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
		if (!drawn || !gDraw) return drawn;
		CheckDevice();
		if (gDevice) DrawClouds(_ReturnAddress());
		return drawn;
	}

	bool HookDraw() {
		if (gGameDraw) return true;
		gGameDraw = *reinterpret_cast<GameDraw*>(kDrawSlot);
		if (WriteSlot(reinterpret_cast<void*>(&DrawHook))) {
			Log::Line("driver: drawing before the interface");
			return true;
		}
		gGameDraw = nullptr;
		static bool logged = false;
		if (!logged) Log::Line("driver: the game's Draw cannot be hooked");
		logged = true;
		return false;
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
		HookDraw();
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

bool Driver::Connect(DrawFunction draw, LostFunction lost, ObjectFunction object) {
	if (gConnected) return true;
	auto const enter = reinterpret_cast<RegisterFunction>(FindExport("SCD3D11RegisterFrameCallback"));
	auto const leave = reinterpret_cast<RegisterFunction>(FindExport("SCD3D11UnregisterFrameCallback"));
	if (!enter || !leave) {
		Log::Line("driver: SCD3D11 is not there. The clouds need SCD3D11 0.5.0 or later in the Plugins folder");
		return false;
	}
	gDraw = draw;
	gLost = lost;
	gObject = object;
	gModule = ModuleOf(reinterpret_cast<void const*>(enter));
	if (FindDevice()) {
		if (!HookDraw()) {
			Forget();
			return false;
		}
		Log::Line("driver: the device is found, the frame callback stays free");
		return gConnected = true;
	}
	Log::Line("driver: no device in the driver object, trying the frame callback");
	if (!enter(&OnFrame, nullptr)) {
		Log::Line("driver: another plugin already uses the only frame callback of SCD3D11, no clouds");
		return false;
	}
	gUnregister = leave;
	return gConnected = true;
}

void Driver::Disconnect() {
	if (gUnregister) gUnregister(&OnFrame, nullptr);
	gUnregister = nullptr;
	Forget();
	gConnected = false;
	gDraw = nullptr;
	// Another plugin may have hooked the same place later. Then ours stays and only passes calls on.
	if (gGameDraw && *reinterpret_cast<void**>(kDrawSlot) == reinterpret_cast<void*>(&DrawHook)) {
		if (WriteSlot(reinterpret_cast<void*>(gGameDraw))) gGameDraw = nullptr;
	}
}
