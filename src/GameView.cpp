#include "GameView.h"
#include "Log.h"
#include <Windows.h>
#include <cmath>
#include "cISC4App.h"
#include "cISC4City.h"
#include "cISC43DRender.h"
#include "cISC4LightingManager.h"
#include "cISC4RenderProperties.h"
#include "cISC4Simulator.h"
#include "cISC4View3DWin.h"
#include "cRZAutoRefCount.h"
#include "cS3DVector3.h"
#include "GZServPtrs.h"
#include "SC4UI.h"

namespace {
	// bool cS3DCamera::UnProject(screen, world): x and y in pixels, z from -1 (near) to 1 (far)
	using UnProjectFunction = bool(__fastcall*)(cS3DCamera* camera, void* edx, cS3DVector3 const& screen, cS3DVector3& world);
	auto const UnProject = reinterpret_cast<UnProjectFunction>(0x00800120);

	bool gLogged = false;
	bool gFaulted = false;
	float gLoggedLight = -1.0f;

	bool Finite(float const* v) {
		return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
	}

	float Length(float const* v) {
		return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
	}

	bool ReadCamera(cS3DCamera* camera, float width, float height, GameView& view) {
		cS3DVector3 corner, right, down, back;
		if (!UnProject(camera, nullptr, cS3DVector3(0.0f, 0.0f, -1.0f), corner) ||
		    !UnProject(camera, nullptr, cS3DVector3(width, 0.0f, -1.0f), right) ||
		    !UnProject(camera, nullptr, cS3DVector3(0.0f, height, -1.0f), down) ||
		    !UnProject(camera, nullptr, cS3DVector3(0.0f, 0.0f, 1.0f), back)) return false;
		float const o[3]{corner.fX, corner.fY, corner.fZ};
		float const r[3]{right.fX - o[0], right.fY - o[1], right.fZ - o[2]};
		float const d[3]{down.fX - o[0], down.fY - o[1], down.fZ - o[2]};
		float const f[3]{back.fX - o[0], back.fY - o[1], back.fZ - o[2]};
		if (!Finite(o) || !Finite(r) || !Finite(d) || !Finite(f)) return false;
		if (Length(r) < 1.0f || Length(d) < 1.0f || Length(f) < 1.0f || f[1] >= 0.0f) return false;
		for (int i = 0; i < 3; ++i) {
			view.origin[i] = o[i];
			view.right[i] = r[i];
			view.down[i] = d[i];
			view.forward[i] = f[i];
		}
		return true;
	}

	bool ReadUnguarded(cISC43DRender* renderer, float width, float height, GameView& view) {
		cS3DCamera* const camera = renderer->GetCamera();
		if (!camera || !ReadCamera(camera, width, height, view)) return false;

		view.sun[0] = -0.5f; view.sun[1] = 0.7f; view.sun[2] = -0.5f;
		view.light[0] = view.light[1] = view.light[2] = 1.0f;
		cISC4LightingManager* const lighting = renderer->GetLightingManager();
		if (!lighting) return true;
		cS3DVector3 shadow, light;
		lighting->GetShadowDirection(shadow);
		lighting->GetGlobalLight(light);
		view.timeOfDay = lighting->GetTimeOfDay();
		view.night = lighting->IsNight();
		float s[3]{shadow.fX, shadow.fY, shadow.fZ};
		float const length = Length(s);
		if (Finite(s) && length > 0.001f) {
			// Whichever way the game means it, the sun is above the ground.
			float const sign = (s[1] < 0.0f ? -1.0f : 1.0f) / length;
			for (int i = 0; i < 3; ++i) view.sun[i] = s[i] * sign;
		}
		float const l[3]{light.fX, light.fY, light.fZ};
		if (Finite(l))
			for (int i = 0; i < 3; ++i) view.light[i] = l[i] < 0.0f ? 0.0f : l[i] > 2.0f ? 2.0f : l[i];

		float const brightness = view.light[0] + view.light[1] + view.light[2];
		if (!gLogged || std::fabs(brightness - gLoggedLight) > 0.25f) {
			gLoggedLight = brightness;
			Log::Line("light: time %.3f, night %d, colour %.3f %.3f %.3f, raw shadow direction %.3f %.3f %.3f", view.timeOfDay,
			          int(view.night), l[0], l[1], l[2], s[0], s[1], s[2]);
		}
		return true;
	}

	// Only the player's own pause stops the clouds. IsAnyPaused also counts the hidden pause, which
	// the game uses for itself, and clouds used to freeze whenever the camera moved.
	float ReadPace(cISC4Simulator* simulator) {
		if (!simulator) return 1.0f;
		bool const paused = simulator->IsPaused();
		float pace = paused ? 0.0f : simulator->GetAnimationTimeDilation();
		if (!std::isfinite(pace) || pace < 0.0f || pace > 10.0f) pace = 1.0f;

		int const state = int(paused) | int(simulator->IsHiddenPaused()) << 1 | int(simulator->IsEmergencyPaused()) << 2 |
		                  simulator->GetSimSpeed() << 3;
		static int lastState = -1, lines = 0;
		if (state != lastState && lines < 200) {
			lastState = state;
			++lines;
			Log::Line("pace: %.2f (pause %d, hidden %d, emergency %d, game speed %d)", pace, state & 1, state >> 1 & 1,
			          state >> 2 & 1, state >> 3);
		}
		return pace;
	}

	bool ReadGuarded(cISC43DRender* renderer, float width, float height, GameView& view) {
		__try {
			return ReadUnguarded(renderer, width, height, view);
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			gFaulted = true;
			Log::Line("view: reading failed with %08lX, switched off", GetExceptionCode());
			return false;
		}
	}
}

bool GameViewReader::Read(float width, float height, GameView& view) {
	if (gFaulted) return false;
	cISC4AppPtr app;
	cISC4City* const city = app ? app->GetCity() : nullptr;
	if (!city) {
		gLogged = false;
		return false;
	}
	cRZAutoRefCount<cISC4View3DWin> window = SC4UI::GetView3DWin();
	cISC43DRender* const renderer = window ? window->GetRenderer() : nullptr;
	if (!renderer || !ReadGuarded(renderer, width, height, view)) return false;
	view.cityX = city->CellCountX() * city->CellWidthX();
	view.cityZ = city->CellCountZ() * city->CellWidthZ();
	cISC4Simulator* const simulator = city->GetSimulator();
	view.pace = ReadPace(simulator);
	cISC4RenderProperties* const properties = app->GetRenderProperties();
	int32_t const clouds = properties ? properties->BoolPropertyIDFromName("RenderCloudsAndFog") : -1;
	view.cloudsEnabled = clouds < 0 || properties->BoolValue(clouds);
	if (!gLogged) {
		gLogged = true;
		Log::Line("view: screen %.0fx%.0f, city %.0fx%.0f m", width, height, view.cityX, view.cityZ);
		Log::Line("view: origin %.1f %.1f %.1f", view.origin[0], view.origin[1], view.origin[2]);
		Log::Line("view: right %.2f %.2f %.2f, down %.2f %.2f %.2f", view.right[0], view.right[1], view.right[2], view.down[0],
		          view.down[1], view.down[2]);
		Log::Line("view: forward %.1f %.1f %.1f, length %.1f", view.forward[0], view.forward[1], view.forward[2],
		          Length(view.forward));
	}
	return true;
}
