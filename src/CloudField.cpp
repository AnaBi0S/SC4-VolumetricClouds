#include "CloudField.h"
#include <algorithm>
#include <cmath>

namespace {
	constexpr float kEdge = 450.0f;         // past the edge of the city a cloud dissolves over this distance
	constexpr float kShare = 1100.0f;       // one cloud for a square of this size
	constexpr int kFewest = 5, kMost = 12;
	// Metres of wind a cloud waits for company, and the depth of a group. Less in a small city, or it would be empty.
	float Patience(float x, float z) { return std::clamp((std::min)(x, z) * 0.45f - 350.0f, 100.0f, 700.0f); }
	constexpr float kAppear = 6.0f;         // seconds
	constexpr float kReform = 2.5f;         // seconds to dissolve, and as many to form again

	float Smooth(float x) {
		x = std::clamp(x, 0.0f, 1.0f);
		return x * x * (3.0f - 2.0f * x);
	}
}

float CloudField::Random() {
	state ^= state << 13;
	state ^= state >> 17;
	state ^= state << 5;
	return float(state >> 8) / 16777216.0f;
}

// Distance to the closest neighbour, 1 = just enough for both
float CloudField::Room(float x, float z, int self, int kind) const {
	float room = 1e9f;
	for (int i = 0; i < count; ++i)
		if (i != self && !clouds[i].waiting)
			room = (std::min)(room, std::hypot(clouds[i].x - x, clouds[i].z - z) /
			                        (kCloudKindInfo[kind].radius + kCloudKindInfo[clouds[i].kind].radius));
	return room;
}

void CloudField::Become(int index, float x, float z, int kind) {
	float const size = std::clamp(Room(x, z, index, kind), 0.7f, 1.0f);
	clouds[index] = Cloud{x, heights[index] + kCloudKindInfo[kind].lift, z, 0.0f, nextId++, kind, size, 1.0f, false};
}

// Invisible at this moment, so it may as well move to where a cloud of the new kind fits.
void CloudField::Reform(int index, int kind) {
	float x = clouds[index].x, z = clouds[index].z, best = Room(x, z, index, kind);
	for (int n = 0; n < 24 && best < 1.0f; ++n) {
		float const tx = Random() * sizeX, tz = Random() * sizeZ, room = Room(tx, tz, index, kind);
		if (room > best) { best = room; x = tx; z = tz; }
	}
	Become(index, x, z, kind);
	clouds[index].formed = 0.0f;
}

float CloudField::EdgeFade(float x, float z) const {
	float const out = (std::max)({-x, x - sizeX, -z, z - sizeZ, 0.0f});
	return 1.0f - Smooth(out / kEdge);
}

void CloudField::Clear() {
	count = 0;
	show = 0.0f;
	group = 1;
	waited = 0.0f;
}

int CloudField::Wanted() const {
	int const usual = std::clamp(int((sizeX + 2.0f * kEdge) * (sizeZ + 2.0f * kEdge) / (kShare * kShare) + 0.5f), kFewest, kMost);
	return std::clamp(int(float(usual) * amount + 0.5f), 1, kMaxClouds);
}

void CloudField::SetAmount(float newAmount) {
	amount = newAmount;
	if (count) wanted = Wanted();
}

// After a change of the amount clouds form or dissolve in place, one by one.
void CloudField::Adjust(float delta, int kind) {
	if (count < wanted) {
		int const i = count;
		heights[i] = heights[int(Random() * float(count)) % count];
		clouds[i] = Cloud{Random() * sizeX, 0.0f, Random() * sizeZ, 0.0f, 0, kind, 1.0f, 0.0f, true};
		++count;
		Reform(i, kind);
	} else if (count > wanted) {
		Cloud& last = clouds[count - 1];
		last.formed -= 2.0f * delta / kReform;
		if (last.waiting || last.formed <= 0.0f) --count;
	}
}

void CloudField::Start(Seed const* seeds, int seedCount, float cityX, float cityZ, int kind) {
	Clear();
	sizeX = cityX;
	sizeZ = cityZ;
	if (seedCount <= 0) return;
	int const number = wanted = Wanted();
	// The game makes its clouds one by one, so at this moment there may be five of them or only one.
	seedCount = (std::min)(seedCount, number);
	for (int i = 0; i < seedCount; ++i) {
		state ^= uint32_t(int(seeds[i].x * 16.0f)) * 2654435761u + uint32_t(int(seeds[i].z * 16.0f));
		if (!state) state = 1;
		heights[i] = seeds[i].y;
		float x = seeds[i].x, z = seeds[i].z, best = Room(x, z, i, kind);
		// The game does not mind clouds inside each other. Move such a one to the emptiest place found.
		if (best < 1.0f)
			for (int n = 0; n < 32; ++n) {
				float const tx = Random() * sizeX, tz = Random() * sizeZ, room = Room(tx, tz, i, kind);
				if (room > best) { best = room; x = tx; z = tz; }
			}
		Become(i, x, z, kind);
		count = i + 1;
	}
	for (int i = seedCount; i < number; ++i) {
		heights[i] = seeds[i % seedCount].y + 30.0f * (Random() - 0.5f);
		float x = 0.0f, z = 0.0f, best = -1.0f;
		for (int n = 0; n < 32 && best < 1.0f; ++n) {
			float const tx = -kEdge + Random() * (sizeX + 2.0f * kEdge), tz = -kEdge + Random() * (sizeZ + 2.0f * kEdge);
			float const room = Room(tx, tz, i, kind);
			if (room > best) { best = room; x = tx; z = tz; }
		}
		Become(i, x, z, kind);
		count = i + 1;
	}
}

// From a random point go back against the wind to where clouds are still invisible.
void CloudField::Enter(int index, float windX, float windZ, int kind) {
	float bestX = 0.0f, bestZ = 0.0f, best = -1.0f;
	for (int n = 0; n < 96 && best < 1.0f; ++n) {
		float x = -kEdge + Random() * (sizeX + 2.0f * kEdge), z = -kEdge + Random() * (sizeZ + 2.0f * kEdge);
		float const backX = windX > 0.0f ? (x + kEdge) / windX : windX < 0.0f ? (x - sizeX - kEdge) / windX : 1e9f;
		float const backZ = windZ > 0.0f ? (z + kEdge) / windZ : windZ < 0.0f ? (z - sizeZ - kEdge) / windZ : 1e9f;
		float const back = (std::min)(backX, backZ) + Random() * Patience(sizeX, sizeZ) / std::hypot(windX, windZ);
		x -= windX * back;
		z -= windZ * back;
		float const room = Room(x, z, index, kind);
		if (room > best) { best = room; bestX = x; bestZ = z; }
	}
	Become(index, bestX, bestZ, kind);
}

// Sometimes a cloud comes alone, sometimes two or three close to each other.
void CloudField::EnterTogether(float windX, float windZ, int kind) {
	for (int i = 0; i < count; ++i)
		if (clouds[i].waiting) Enter(i, windX, windZ, kind);
	group = 1 + int(Random() * 3.0f);
	waited = 0.0f;
}

void CloudField::Update(float delta, float windX, float windZ, bool shown, int kind, bool convert) {
	if (!count) return;
	Adjust(delta, kind);
	show = std::clamp(show + (shown ? delta : -delta * 2.0f) / kAppear, 0.0f, 1.0f);
	float const presence = Smooth(show);
	bool const windy = std::hypot(windX, windZ) > 0.01f;
	int waiting = 0;
	for (int i = 0; i < count; ++i) {
		Cloud& c = clouds[i];
		if (c.waiting) {
			++waiting;
			c.kind = kind;
			continue;
		}
		c.x += windX * delta;
		c.z += windZ * delta;
		// Only a cloud that has left on the downwind side starts over.
		bool const left = (windX > 0.0f && c.x > sizeX + kEdge) || (windX < 0.0f && c.x < -kEdge) ||
		                  (windZ > 0.0f && c.z > sizeZ + kEdge) || (windZ < 0.0f && c.z < -kEdge);
		if (windy && left) {
			c.waiting = true;
			c.presence = 0.0f;
			++waiting;
			continue;
		}
		if (convert && c.kind != kind) {
			c.formed -= delta / kReform;
			if (c.formed <= 0.0f) Reform(i, kind);
		} else c.formed = (std::min)(c.formed + delta / kReform, 1.0f);
		c.presence = presence * EdgeFade(c.x, c.z) * Smooth(c.formed);
	}
	if (!waiting || !windy) return;
	waited += std::hypot(windX, windZ) * delta;
	if (waiting >= group || waited >= Patience(sizeX, sizeZ)) EnterTogether(windX, windZ, kind);
}
