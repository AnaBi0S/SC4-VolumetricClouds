#pragma once
#include <string>
#include "CloudKinds.h"

// SC4VolumetricClouds.ini next to the DLL. Made anew when missing, read again when it changes.
struct Settings {
	bool enabled = true;
	int sky = 0;                        // 0 = changes by itself, then the kinds in order
	float amount = 1.0f;
	float often[kCloudKinds] = {1, 1, 1, 1, 1, 1, 1};
	float windSpeed = 2.0f;
	float gusts = 1.0f;
	float change = 1.0f;
	float density = 1.0f;
	float raggedness = 0.70f;
	float softness = 0.45f;
	float sunlight = 1.0f;
	float skyLight = 1.0f;
	float shadow = 0.35f;
	bool melt = true;                   // under the cursor
	int quality = 1;                    // 0 low, 1 medium, 2 high
	bool regionMap = false;             // clouds in the picture of the city on the region map
	bool menuButton = true;
	int language = 0;                   // of the menu: 0 as the game, 1 English, 2 Russian

	// Values that are missing or make no sense keep their defaults. Complain gets one line for each of the latter.
	static Settings Parse(char const* text, void (*complain)(char const* line));
	static char const* DefaultText();
	// The same text with the values of these settings. Comments, order and unknown lines stay.
	std::string Write(std::string const& text) const;
	bool operator==(Settings const&) const = default;
};

namespace SettingsFile {
	void Open(void* module);
	// Looks at the file at most twice a second. True when the settings have changed.
	bool Refresh(double now);
	Settings const& Get();
	void Set(Settings const& settings);     // in memory only
	bool Save();
}
