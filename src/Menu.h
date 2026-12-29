#pragma once
#include "Settings.h"

// A button at the top of the city view and a window with the settings, both made of the game's own
// controls. Their layout comes from SC4VolumetricClouds.dat. Without that file there is no menu.
namespace Menu {
	using ChangedFunction = void (*)(Settings const&);

	// Call while the city is on screen; the windows come a moment later, from a timer.
	void Enter(ChangedFunction changed);
	void Leave();
	void ShowSettings();        // they have changed outside the menu
}
