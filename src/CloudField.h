#pragma once
#include <cstdint>
#include "CloudKinds.h"

// Clouds that cross the city. They start where the game has put its own ones, drift with the
// game's wind, dissolve past the downwind edge and form anew past the upwind one.
class CloudField {
public:
	static constexpr int kMaxClouds = 16;

	struct Cloud {
		float x, y, z;
		float presence;     // 0 = gone, 1 = full size
		uint32_t id;        // a new one after each crossing
		int kind;           // CloudKind
		float size;         // 1 = usual for its kind, less where there is no room
		float formed;       // 0..1 while it turns into another kind
		bool waiting;       // has left, and waits unseen for others to come back with
	};
	struct Seed {
		float x, y, z;
	};

	void Clear();
	bool Empty() const { return count == 0; }
	int Count() const { return count; }
	Cloud const& operator[](int index) const { return clouds[index]; }

	// How many clouds there are depends on the city alone. The seeds are the places of the first ones.
	// 1 = usual. May change at any time.
	void SetAmount(float amount);
	void Start(Seed const* seeds, int seedCount, float cityX, float cityZ, int kind = Cumulus);
	// Clouds that enter are of the given kind. With convert the ones already there turn into it too.
	// Wind in metres per second. When not shown, the clouds dissolve but keep their places.
	void Update(float delta, float windX, float windZ, bool shown, int kind = Cumulus, bool convert = false);

private:
	Cloud clouds[kMaxClouds]{};
	int count = 0;
	int wanted = 0;
	float amount = 1.0f;
	float heights[kMaxClouds]{};
	float sizeX = 0.0f, sizeZ = 0.0f;
	float show = 0.0f;
	int group = 1;              // how many come in together next time
	float waited = 0.0f;        // metres the wind has gone since the first of them left
	uint32_t state = 0x9E3779B9u;
	uint32_t nextId = 1;

	float Random();
	int Wanted() const;
	void Adjust(float delta, int kind);
	float Room(float x, float z, int self, int kind) const;
	void Become(int index, float x, float z, int kind);
	void Reform(int index, int kind);
	float EdgeFade(float x, float z) const;
	void EnterTogether(float windX, float windZ, int kind);
	void Enter(int index, float windX, float windZ, int kind);
};
