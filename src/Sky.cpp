#include "Sky.h"

namespace {
	// Minutes a kind stays. A cloud needs about four to cross a city of 2 km.
	constexpr float kStay[kCloudKinds][2] = {{8, 13}, {6, 9}, {6, 9}, {6, 9}, {4, 6}, {4, 6}, {5, 7}};
	// Chance of the next kind, row = the kind before
	constexpr float kNext[kCloudKinds][kCloudKinds] = {
		//Cu    Sc     Ac     Ci     St     As     Cc
		{0.00f, 0.40f, 0.28f, 0.32f, 0.00f, 0.00f, 0.00f},   // cumulus
		{0.60f, 0.00f, 0.25f, 0.00f, 0.15f, 0.00f, 0.00f},   // stratocumulus
		{0.50f, 0.20f, 0.00f, 0.00f, 0.00f, 0.10f, 0.20f},   // altocumulus
		{0.55f, 0.00f, 0.00f, 0.00f, 0.00f, 0.20f, 0.25f},   // cirrus
		{0.00f, 0.75f, 0.00f, 0.00f, 0.00f, 0.25f, 0.00f},   // stratus
		{0.00f, 0.00f, 0.45f, 0.35f, 0.20f, 0.00f, 0.00f},   // altostratus
		{0.00f, 0.00f, 0.50f, 0.50f, 0.00f, 0.00f, 0.00f},   // cirrocumulus
	};
	// Half of the cities open under cumulus
	constexpr float kFirst[kCloudKinds] = {0.50f, 0.14f, 0.13f, 0.13f, 0.02f, 0.03f, 0.05f};
}

float Sky::Random() {
	state ^= state << 13;
	state ^= state >> 17;
	state ^= state << 5;
	return float(state >> 8) / 16777216.0f;
}

void Sky::Enter(int next) {
	kind = next;
	left = 60.0f * (kStay[kind][0] + (kStay[kind][1] - kStay[kind][0]) * Random());
}

int Sky::Pick(float const* chances, float at) const {
	float weights[kCloudKinds], total = 0.0f;
	for (int i = 0; i < kCloudKinds; ++i) total += weights[i] = chances[i] * often[i];
	// Every follower is switched off: any other kind that is not
	if (total <= 0.0f)
		for (int i = 0; i < kCloudKinds; ++i) total += weights[i] = i == kind ? 0.0f : often[i];
	if (total <= 0.0f) return often[kind] > 0.0f ? kind : int(Cumulus);
	at *= total;
	int last = 0;
	for (int i = 0; i < kCloudKinds; ++i) {
		if (weights[i] <= 0.0f) continue;
		last = i;
		if (at < weights[i]) return i;
		at -= weights[i];
	}
	return last;
}

void Sky::SetOften(float const (&fresh)[kCloudKinds]) {
	float total = 0.0f;
	for (int i = 0; i < kCloudKinds; ++i) total += often[i] = fresh[i];
	if (often[kind] <= 0.0f && total > 0.0f) left = 0.0f;       // the present one has just been switched off
}

void Sky::Start(uint32_t seed) {
	state = seed * 2654435761u ^ 0x9E3779B9u;
	if (!state) state = 1;
	for (int i = 0; i < 4; ++i) Random();
	Enter(Pick(kFirst, Random()));
}

void Sky::Update(float seconds) {
	left -= seconds;
	if (left <= 0.0f) Enter(Pick(kNext[kind], Random()));
}
