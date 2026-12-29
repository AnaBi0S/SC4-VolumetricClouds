#include "Gust.h"
#include <algorithm>
#include <cmath>

namespace {
	constexpr float kSettle = 14.0f;        // seconds for a cloud to get used to a new wind
	constexpr float kFollow = 2.5f;         // seconds for a cloud to start bending
	constexpr float kFull = 0.8f;           // change against the speed of the wind that counts as full strength
	constexpr float kLean = 130.0f;         // metres at full strength
	constexpr float kRoll = 9.0f;           // metres per second at full strength
}

void Gust::Update(float delta, float windX, float windZ, float power) {
	if (!started) {
		started = true;
		slowX = windX;
		slowZ = windZ;
	}
	float const settle = 1.0f - std::exp(-delta / kSettle);
	slowX += (windX - slowX) * settle;
	slowZ += (windZ - slowZ) * settle;

	float const x = windX - slowX, z = windZ - slowZ;
	float const change = std::hypot(x, z);
	float const speed = (std::max)({std::hypot(windX, windZ), std::hypot(slowX, slowZ), 0.5f});
	float const amount = std::clamp(change / (speed * kFull), 0.0f, 1.0f);
	float const target = std::clamp(amount * amount * (3.0f - 2.0f * amount) * power, 0.0f, 1.5f);
	float const follow = 1.0f - std::exp(-delta / kFollow);
	float const alongX = change > 0.001f ? x / change : 0.0f, alongZ = change > 0.001f ? z / change : 0.0f;
	leanX += (alongX * target * kLean - leanX) * follow;
	leanZ += (alongZ * target * kLean - leanZ) * follow;
	strength = (std::min)(std::hypot(leanX, leanZ) / kLean, 1.0f);
	rollX += leanX / kLean * kRoll * delta;
	rollZ += leanZ / kLean * kRoll * delta;
}

void Vane::Update(float delta, float windX, float windZ) {
	constexpr float kHold = 5.0f;           // seconds
	constexpr float kSame = 0.85f;          // cosine of about 30 degrees
	float const length = std::hypot(windX, windZ);
	if (length < 0.5f) return;              // in a calm the direction means nothing, so the last one stays
	windX /= length;
	windZ /= length;
	bool const same = windX * newX + windZ * newZ > kSame;
	held = same ? held + delta : 0.0f;
	// Keep comparing with where it began, or a slow turn would never be noticed as one
	if (!same) {
		newX = windX;
		newZ = windZ;
	}
	if (!measured || held >= kHold) {
		x = windX;
		z = windZ;
		measured = true;
	}
}
