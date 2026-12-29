#pragma once

// How a change of the wind bends the clouds. While the wind is steady everything is at rest.
class Gust {
public:
	float leanX = 0.0f, leanZ = 0.0f;   // metres the tops are pushed ahead of the base
	float strength = 0.0f;              // 0..1
	float rollX = 0.0f, rollZ = 0.0f;   // metres the billows have travelled through the clouds, ever growing

	// Wind in metres per second, already smooth. Power scales the effect, 0 turns it off.
	void Update(float delta, float windX, float windZ, float power);
	void Clear() { *this = Gust{}; }

private:
	float slowX = 0.0f, slowZ = 0.0f;   // the wind the clouds have got used to
	bool started = false;
};

// The measured wind often flips over for a second or two and back. Only a direction that has
// lasted for some seconds counts.
class Vane {
public:
	float x = 4.9f, z = -0.9f;          // seen in the game, until it is measured in this city

	void Update(float delta, float windX, float windZ);
	void Clear() { *this = Vane{}; }

private:
	float newX = 0.0f, newZ = 0.0f, held = 0.0f;
	bool measured = false;
};
