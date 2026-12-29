#pragma once
#include <Windows.h>
#include <d3d11.h>

// The way into the picture of the game: SCD3D11 lends its Direct3D 11 device, and a hook of
// cSC43DRender::Draw gives the moment when the city is drawn and the interface is not yet.
namespace Driver {
	struct Frame {
		ID3D11Device* device;
		ID3D11DeviceContext* context;
		ID3D11RenderTargetView* picture;
		ID3D11Texture2D* depth;
		HWND window;
		unsigned width, height;
		void const* caller;             // the place in the game that has asked for the picture
	};
	using DrawFunction = void (*)(Frame const&);
	using LostFunction = void (*)();        // the device is about to go: release everything made with it

	// May be called again after a failure. The hook itself follows with the first frame, because
	// SCD3D11 has to hook the same place before.
	bool Connect(DrawFunction draw, LostFunction lost);
	void Disconnect();
}
