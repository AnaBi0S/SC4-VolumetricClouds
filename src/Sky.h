#pragma once
#include <cstdint>
#include "CloudKinds.h"

// Which kind of clouds the wind brings now. One kind at a time, for some minutes, and after it only
// a kind that follows it in nature, so the sky never is a jumble of everything.
class Sky {
public:
	// 1 = usual, 0 = never. May change at any time.
	void SetOften(float const (&often)[kCloudKinds]);
	void Start(uint32_t seed);
	void Update(float seconds);         // of cloud time: stands still on pause
	int Kind() const { return kind; }
	float Left() const { return left; }

private:
	int kind = Cumulus;
	float left = 0.0f;
	uint32_t state = 1;
	float often[kCloudKinds] = {1, 1, 1, 1, 1, 1, 1};

	float Random();
	int Pick(float const* chances, float at) const;
	void Enter(int next);
};
