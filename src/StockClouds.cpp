#include "StockClouds.h"
#include "Log.h"
#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace {
	// Slot 9 (update and draw) of the vtable for emitters whose particles carry an effect.
	constexpr uintptr_t kApplySlot = 0x00AA0C58 + 9 * 4;
	constexpr uintptr_t kApply = 0x005B8540;

	// Offsets in the emitter, its description and its particles
	constexpr int kEmitterParticles = 0x14;     // sentinel node of a list { next, previous, particle }
	constexpr int kEmitterDescription = 0x24;
	constexpr int kDescriptionEffectName = 0x160;
	constexpr int kParticleAge = 0x04;
	constexpr int kParticleLife = 0x08;
	constexpr int kParticlePosition = 0x0C;
	constexpr int kParticleEffect = 0x44;       // cISC4VisualEffect*
	constexpr int kSetFloatParamsSlot = 12;
	constexpr uint32_t kParamAlpha = 3;

	using ApplyFunction = bool(__fastcall*)(void* self, void* edx, float delta, void* renderer);
	using SetFloatParamsFunction = bool(__fastcall*)(void* self, void* edx, uint32_t type, float const* data, int count);

	struct Track {
		void const* particle;
		float x, y, z, age;
		float anchorX, anchorZ, anchorAge;      // start of the wind measurement
		double seen;
	};

	constexpr int kMaxTracks = 32;
	Track gTracks[kMaxTracks]{};
	int gTrackCount = 0;
	float gWindX = 0.0f, gWindZ = 0.0f;
	bool gHaveWind = false;
	double gNow = 0.0;
	bool gHidden = false;
	bool gFaulted = false;
	ApplyFunction gApply = nullptr;
	int gLoggedClouds = 0;
	bool gLoggedEmitter = false;

	template <typename T> T Read(void const* base, int offset) {
		return *reinterpret_cast<T const*>(static_cast<uint8_t const*>(base) + offset);
	}

	double Clock() {
		LARGE_INTEGER frequency, now;
		QueryPerformanceFrequency(&frequency);
		QueryPerformanceCounter(&now);
		return double(now.QuadPart) / double(frequency.QuadPart);
	}

	bool IsCloudEmitter(void const* emitter) {
		void const* const description = Read<void const*>(emitter, kEmitterDescription);
		if (!description) return false;
		char const* const name = Read<char const*>(description, kDescriptionEffectName);
		char const* const end = Read<char const*>(description, kDescriptionEffectName + 4);
		return name && end - name >= 8 && end - name < 64 && _strnicmp(name, "cloudfx_", 8) == 0;
	}

	void Seen(void const* particle) {
		float const age = Read<float>(particle, kParticleAge);
		float const life = Read<float>(particle, kParticleLife);
		float const* const p = reinterpret_cast<float const*>(static_cast<uint8_t const*>(particle) + kParticlePosition);
		if (!(life > 0.0f) || !std::isfinite(age) || !std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) return;

		Track* track = nullptr;
		for (int i = 0; i < gTrackCount; ++i)
			if (gTracks[i].particle == particle) track = &gTracks[i];
		if (!track) {
			// Take the place of one that is gone
			for (int i = 0; i < gTrackCount && !track; ++i)
				if (gNow - gTracks[i].seen > 1.0) track = &gTracks[i];
			if (!track) {
				if (gTrackCount == kMaxTracks) return;
				track = &gTracks[gTrackCount++];
			}
			track->particle = particle;
			track->age = 1e9f;
		}
		// The game reuses its particles: a younger one is a new cloud.
		if (age < track->age) {
			track->anchorX = p[0];
			track->anchorZ = p[2];
			track->anchorAge = age;
			if (gLoggedClouds < 20) {
				++gLoggedClouds;
				Log::Line("game's cloud: at %.0f %.0f %.0f, age %.1f of %.1f s", p[0], p[1], p[2], age, life);
			}
		} else if (age - track->anchorAge > 2.0f) {
			float const span = age - track->anchorAge;
			float const x = (p[0] - track->anchorX) / span, z = (p[2] - track->anchorZ) / span;
			if (std::fabs(x) < 60.0f && std::fabs(z) < 60.0f) {
				float const weight = gHaveWind ? 0.2f : 1.0f;
				gWindX += (x - gWindX) * weight;
				gWindZ += (z - gWindZ) * weight;
				if (!gHaveWind) Log::Line("wind: %.2f %.2f m/s", gWindX, gWindZ);
				gHaveWind = true;
			}
			track->anchorX = p[0];
			track->anchorZ = p[2];
			track->anchorAge = age;
		}
		track->x = p[0];
		track->y = p[1];
		track->z = p[2];
		track->age = age;
		track->seen = gNow;
	}

	void Visit(void* emitter) {
		if (!IsCloudEmitter(emitter)) return;
		if (!gLoggedEmitter) {
			gLoggedEmitter = true;
			Log::Line("stock clouds: first emitter, carries '%s'",
			          Read<char const*>(Read<void const*>(emitter, kEmitterDescription), kDescriptionEffectName));
		}
		gNow = Clock();
		void* const sentinel = Read<void*>(emitter, kEmitterParticles);
		if (!sentinel) return;
		int guard = 0;
		for (void* node = Read<void*>(sentinel, 0); node && node != sentinel && guard < 64; node = Read<void*>(node, 0), ++guard) {
			void* const particle = Read<void*>(node, 8);
			if (!particle) continue;
			Seen(particle);
			void* const effect = Read<void*>(particle, kParticleEffect);
			if (gHidden && effect) {
				float const zero = 0.0f;
				auto const set = reinterpret_cast<SetFloatParamsFunction>(Read<void**>(effect, 0)[kSetFloatParamsSlot]);
				set(effect, nullptr, kParamAlpha, &zero, 1);
			}
		}
	}

	bool __fastcall ApplyHook(void* self, void* edx, float delta, void* renderer) {
		bool const result = gApply(self, edx, delta, renderer);
		if (!gFaulted) {
			__try {
				Visit(self);
			} __except (EXCEPTION_EXECUTE_HANDLER) {
				gFaulted = true;
				gTrackCount = 0;
				Log::Line("stock clouds: reading failed with %08lX, switched off", GetExceptionCode());
			}
		}
		return result;
	}
}

bool StockClouds::Install() {
	if (gApply) return true;
	void** const slot = reinterpret_cast<void**>(kApplySlot);
	if (*slot != reinterpret_cast<void*>(kApply)) {
		Log::Line("stock clouds: unexpected code pointer %p, not touched", *slot);
		return false;
	}
	DWORD protection = 0;
	if (!VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &protection)) return false;
	gApply = reinterpret_cast<ApplyFunction>(kApply);
	*slot = reinterpret_cast<void*>(&ApplyHook);
	VirtualProtect(slot, sizeof(*slot), protection, &protection);
	return true;
}

void StockClouds::SetSpritesHidden(bool hidden) {
	if (hidden != gHidden) Log::Line("stock clouds: sprites %s", hidden ? "hidden" : "shown");
	gHidden = hidden;
}

void StockClouds::Clear() {
	gTrackCount = 0;
	gHaveWind = false;
	gWindX = gWindZ = 0.0f;
}

bool StockClouds::Wind(float& x, float& z) {
	x = gWindX;
	z = gWindZ;
	return gHaveWind;
}

int StockClouds::Read(Cloud (&clouds)[kMaxClouds]) {
	double const now = Clock();
	int count = 0;
	for (int i = 0; i < gTrackCount && count < kMaxClouds; ++i)
		if (now - gTracks[i].seen < 0.3) clouds[count++] = Cloud{gTracks[i].x, gTracks[i].y, gTracks[i].z};
	return count;
}
