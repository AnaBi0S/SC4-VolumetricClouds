#pragma once

// What the shader needs to know about the city view, read from the game once per frame.
struct GameView {
	// world = origin + right * u + down * v + forward * depth, all of them 0..1
	float origin[3], right[3], down[3], forward[3];
	float sun[3];           // unit vector to the sun
	float light[3];         // colour of the game's light, dark at night
	float timeOfDay;
	bool night;
	float pace;             // speed of the game's animations: 0 on pause, then 1, 1.5 and 2
	bool cloudsEnabled;     // the game's own "clouds and fog" setting
	float cityX, cityZ;     // metres
};

namespace GameViewReader {
	// False outside a city.
	bool Read(float screenWidth, float screenHeight, GameView& view);
}
