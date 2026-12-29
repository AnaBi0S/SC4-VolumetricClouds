#pragma once
#include <cstdint>

// The game's own clouds: where they are, how the wind carries them, and hiding their sprites.
//
// SimCity 4 1.1.641 only. A "cloudcontroller" emitter keeps a few invisible particles that
// drift over the city; each one carries a "cloudfx" effect with the sprites and the shadow.
namespace StockClouds {
	struct Cloud {
		float x, y, z;      // world position of the game's particle
	};

	constexpr int kMaxClouds = 16;

	bool Install();
	// Hidden sprites come back by themselves on the next frame after this is set to false.
	void SetSpritesHidden(bool hidden);
	// Clouds the game has right now. None at close zooms.
	int Read(Cloud (&clouds)[kMaxClouds]);
	// Metres per second, measured on the game's clouds. False until there is a measurement.
	bool Wind(float& x, float& z);
	void Clear();
}
