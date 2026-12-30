// SC4 Volumetric Clouds: draws clouds with volume in place of the flat ones of SimCity 4.
#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>
#include "cIGZFrameWork.h"
#include "cIGZGraphicSystem2.h"
#include "cIGZMessage2.h"
#include "cIGZMessageServer2.h"
#include "cIGZMessageTarget2.h"
#include "GZCLSIDDefs.h"
#include "cRZCOMDllDirector.h"
#include "GZServPtrs.h"
#include "CloudField.h"
#include "Driver.h"
#include "GameView.h"
#include "Gust.h"
#include "Sky.h"
#include "Log.h"
#include "Menu.h"
#include "Version.h"
#include "RegionPicture.h"
#include "Renderer.h"
#include "Settings.h"
#include "StockClouds.h"

namespace {
	constexpr uint32_t kDirectorID = 0x5D1C0A37;
	constexpr float kMeltRadius = 500.0f;       // alphaAttractor of the stock clouds
	constexpr float kCloudCentre = 90.0f;       // the game's particle is this far above our flat base

	HMODULE gModule = nullptr;
	constexpr uint32_t kPostCityInit = 0x26D31EC1;
	constexpr uint32_t kPreCityShutdown = 0x26D31EC2;
	constexpr float kHeightClear = 1000.0f;     // metres of world on the screen: no clouds this close
	constexpr float kWind = 6.0f;               // metres per second at game speed 1 and slider 1
	constexpr float kHeightFull = 1700.0f;      // the two far zooms, where the stock clouds live

	CloudField gField;
	Gust gGust;
	Sky gSky;
	int gShownSky = -1;
	Vane gVane;
	float gStreak[2]{1.0f, 0.0f};              // way of the streaks and rows, one for the whole sky
	float gLoggedTurn[2]{};
	float gSeedDelay = 0.0f;                    // time since the game's first cloud in this city
	float gWind[2]{};
	bool gHaveWind = false;
	float gZoom = 0.0f;
	float gMotion = 1.0f;                       // eased pace of the game, 0 on pause
	double gTime = 0.0;                         // seconds of cloud life, for the noise

	bool gSupported = false;
	bool gConnected = false;
	bool gInCity = false;
	bool gPictureChosen = false;                // which clouds go on the region map, for the pictures of one saving
	bool gBroken = false;                       // drawing has failed, the game keeps its own clouds
	Renderer gRenderer;

	struct Melt {
		uint32_t id;
		float value;
	};
	std::vector<Melt> gMelt;
	double gLastFrame = 0.0;
	float gSun[3]{};
	bool gHaveSun = false;

	double Clock() {
		LARGE_INTEGER frequency, now;
		QueryPerformanceFrequency(&frequency);
		QueryPerformanceCounter(&now);
		return double(now.QuadPart) / double(frequency.QuadPart);
	}

	// The stock rule: a cloud fades by its distance to the view ray under the cursor.
	float MeltTarget(GameView const& view, float u, float v, float const (&p)[3]) {
		float const f = std::sqrt(view.forward[0] * view.forward[0] + view.forward[1] * view.forward[1] + view.forward[2] * view.forward[2]);
		float d[3], along = 0.0f;
		for (int i = 0; i < 3; ++i) {
			d[i] = p[i] - (view.origin[i] + view.right[i] * u + view.down[i] * v);
			along += d[i] * view.forward[i] / f;
		}
		float square = 0.0f;
		for (int i = 0; i < 3; ++i) {
			float const across = d[i] - along * view.forward[i] / f;
			square += across * across;
		}
		float const x = std::sqrt(square) / kMeltRadius;
		return x < 0.25f ? 0.0f : x < 0.5f ? (x - 0.25f) * 0.4f : x < 0.75f ? 0.1f + (x - 0.5f) * 0.4f : (std::min)(0.2f + (x - 0.75f) * 3.2f, 1.0f);
	}

	void MoveClouds(GameView const& view, float delta, float speed, float gustPower, int chosenSky) {
		if (gField.Empty()) {
			StockClouds::Cloud own[StockClouds::kMaxClouds];
			int const count = StockClouds::Read(own);
			if (count > 0) gSeedDelay += delta;
			// The game makes its clouds one by one, but all within a moment.
			if (gSeedDelay < 0.5f || count == 0) return;
			CloudField::Seed seeds[StockClouds::kMaxClouds];
			for (int i = 0; i < count; ++i) seeds[i] = {own[i].x, own[i].y, own[i].z};
			gSky.Start(GetTickCount());
			gShownSky = -1;
			gField.Start(seeds, count, view.cityX, view.cityZ, chosenSky >= 0 ? chosenSky : gSky.Kind());
			float const length = std::hypot(gVane.x, gVane.z);
			gStreak[0] = gVane.x / length;
			gStreak[1] = gVane.z / length;
			Log::Line("clouds: %d, the first %d where the game has them", gField.Count(), (std::min)(count, gField.Count()));
		}
		float x = 0.0f, z = 0.0f;
		if (StockClouds::Wind(x, z)) gVane.Update(delta * gMotion, x, z);
		x = gVane.x;
		z = gVane.z;
		// Take only the direction. The measured speed differs a lot from one cloud to the next.
		float const scale = kWind / std::hypot(x, z);
		x *= scale;
		z *= scale;
		if (x * gLoggedTurn[0] + z * gLoggedTurn[1] < 0.94f * kWind * kWind) {      // about 20 degrees
			static int lines = 0;
			if (lines++ < 200) Log::Line("wind: turned to %.2f %.2f", x / kWind, z / kWind);
			gLoggedTurn[0] = x;
			gLoggedTurn[1] = z;
		}
		float const turn = gHaveWind ? 1.0f - std::exp(-delta / 5.0f) : 1.0f;
		gWind[0] += (x - gWind[0]) * turn;
		gWind[1] += (z - gWind[1]) * turn;
		gHaveWind = true;
		gMotion += (view.pace - gMotion) * (1.0f - std::exp(-delta / 0.6f));
		gTime += delta * gMotion;
		gGust.Update(delta * gMotion, gWind[0], gWind[1], gustPower);
		gSky.Update(delta * gMotion);
		int const sky = chosenSky >= 0 ? chosenSky : gSky.Kind();
		if (sky != gShownSky) {
			gShownSky = sky;
			if (chosenSky >= 0) Log::Line("sky: %s, chosen in the settings", kCloudKindInfo[sky].name);
			else Log::Line("sky: %s for %.1f min", kCloudKindInfo[sky].name, gSky.Left() / 60.0f);
		}
		// Moving by a scaled step keeps appearing and dissolving in real time.
		gField.Update(delta, gWind[0] * speed * gMotion, gWind[1] * speed * gMotion, view.cloudsEnabled, sky, chosenSky >= 0);
	}

	void LeaveCity() {
		StockClouds::Clear();
		gField.Clear();
		gGust.Clear();
		gVane.Clear();
		gMelt.clear();
		gSeedDelay = 0.0f;
		gHaveWind = false;
		gZoom = 0.0f;
		gTime = 0.0;
	}

	void ApplySettings(Settings const& s) {
		gRenderer.Set("fDensity", s.density);
		gRenderer.Set("fErosion", s.raggedness);
		gRenderer.Set("fSoftness", s.softness);
		gRenderer.Set("fChangeSpeed", s.change);
		gRenderer.Set("fSunPower", s.sunlight);
		gRenderer.Set("fAmbient", s.skyLight);
		gRenderer.Set("fShadowStrength", s.shadow);
		constexpr int kSteps[] = {28, 48, 72};
		gRenderer.Set("iSteps", kSteps[std::clamp(s.quality, 0, 2)]);
		gField.SetAmount(s.amount);
		gSky.SetOften(s.often);
	}

	void SetCloud(CloudField::Cloud const& c, float opacity, float* place, float* shape) {
		place[0] = c.x;
		place[1] = c.y - kCloudCentre;
		place[2] = c.z;
		place[3] = c.presence;
		uint32_t h = c.id * 2654435761u;
		h ^= h >> 15;
		CloudKindInfo const& kind = kCloudKindInfo[c.kind];
		shape[0] = float(kind.firstShape + int(h % uint32_t(kind.shapes)));     // of the baked sheet
		shape[1] = (0.85f + 0.30f * float((h >> 8) & 255u) / 255.0f) * kind.size * c.size;
		shape[2] = float((h >> 16) & 255u);         // place in the noise
		shape[3] = opacity;
	}

	struct Places { float place[CloudField::kMaxClouds][4], shape[CloudField::kMaxClouds][4]; };

	void Paint(Driver::Frame const& frame, GameView const& view, float const (&sun)[3], float const (&gust)[4], Places const& clouds) {
		float const city[4]{view.cityX, view.cityZ, float(gField.Count()), float(gTime)}, roll[2]{gGust.rollX, gGust.rollZ};
		gRenderer.Set("bActive", 1);
		gRenderer.Set("fOrigin", view.origin, 3);
		gRenderer.Set("fRight", view.right, 3);
		gRenderer.Set("fDown", view.down, 3);
		gRenderer.Set("fForward", view.forward, 3);
		gRenderer.Set("fSun", sun, 3);
		gRenderer.Set("fLight", view.light, 3);
		gRenderer.Set("fGust", gust, 4);
		gRenderer.Set("fRoll", roll, 2);
		gRenderer.Set("fStreak", gStreak, 2);
		gRenderer.Set("fCity", city, 4);
		gRenderer.Set("fClouds", clouds.place[0], CloudField::kMaxClouds * 4);
		gRenderer.Set("fShapes", clouds.shape[0], CloudField::kMaxClouds * 4);
		if (gRenderer.Draw(frame.device, frame.context, frame.picture, frame.depth)) return;
		gBroken = true;
		Log::Line("renderer: %s. The game keeps its own clouds", gRenderer.Error());
		StockClouds::SetSpritesHidden(false);
	}

	// Nothing moves here: the game lays several pictures over each other.
	void DrawRegionPicture(Driver::Frame const& frame) {
		static uint32_t whole = 0;              // one bit for each cloud
		bool const first = !gPictureChosen;
		Settings const& settings = SettingsFile::Get();
		GameView view{};
		if (!settings.enabled || !settings.regionMap || gBroken || !gRenderer.Baked() || gField.Empty() ||
		    !GameViewReader::Read(float(frame.width), float(frame.height), view)) return;
		Places clouds{};
		int const count = gField.Count();
		for (int i = 0; i < count; ++i) SetCloud(gField[i], 1.0f, clouds.place[i], clouds.shape[i]);
		if (first) {
			gPictureChosen = true;
			whole = 0;
			std::vector<unsigned char> shapes;
			std::vector<float> depth;
			if (!gRenderer.ReadShapes(frame.context, shapes) || !Renderer::ReadDepth(frame.context, frame.depth, depth)) {
				Log::Line("region map: the picture cannot be read, no clouds on it");
				return;
			}
			std::vector<unsigned char> const ground = RegionPicture::Ground(view, depth, int(frame.width), int(frame.height));
			size_t const seen = size_t(std::count(ground.begin(), ground.end(), 1));
			int found = 0;
			for (int i = 0; i < count; ++i)
				if (gField[i].presence > 0.0f &&
				    RegionPicture::Whole(view, clouds.place[i], clouds.shape[i], gStreak, shapes, ground, int(frame.width), int(frame.height))) {
					whole |= 1u << i;
					++found;
				}
			Log::Line("region map: %d of %d clouds are whole, the city is %.0f%% of the picture, depth %.4f in the corner and %.4f in the middle", found, count,
			          100.0 * double(seen) / double(ground.size()), depth.front(), depth[depth.size() / 2 + frame.width / 2]);
		}
		if (!whole) return;
		for (int i = 0; i < count; ++i)
			if (!(whole >> i & 1)) clouds.place[i][3] = 0.0f;
		float const calm[4]{};
		Paint(frame, view, view.sun, calm, clouds);
	}

	void OnDraw(Driver::Frame const& frame) {
		RegionPicture::Moment const moment = RegionPicture::Now(frame.caller);
		if (moment == RegionPicture::Moment::Picture) DrawRegionPicture(frame);
		else gPictureChosen = false;
		if (moment != RegionPicture::Moment::City) return;

		double const now = Clock();
		if (SettingsFile::Refresh(now)) {
			ApplySettings(SettingsFile::Get());
			Menu::ShowSettings();
		}
		Settings const& settings = SettingsFile::Get();


		if (gInCity) Menu::Enter(&ApplySettings);       // the city is on screen now, so its windows exist

		GameView view{};
		bool const ready = settings.enabled && !gBroken && GameViewReader::Read(float(frame.width), float(frame.height), view);
		StockClouds::SetSpritesHidden(ready);
		if (!ready) {
			gHaveSun = false;
			return;
		}

		float const delta = static_cast<float>(std::clamp(now - gLastFrame, 0.0, 0.1));
		gLastFrame = now;

		// The game turns its sun with the camera in steps, so ease into the new direction.
		float const ease = gHaveSun ? 1.0f - std::exp(-delta / 0.25f) : 1.0f;
		float length = 0.0f;
		for (int i = 0; i < 3; ++i) {
			gSun[i] += (view.sun[i] - gSun[i]) * ease;
			length += gSun[i] * gSun[i];
		}
		length = std::sqrt(length);
		if (length > 0.01f) for (float& s : gSun) s /= length;
		gHaveSun = true;

		MoveClouds(view, delta, settings.windSpeed, settings.gusts, settings.sky - 1);
		int const count = gField.Count();

		float const worldHeight = std::sqrt(view.down[0] * view.down[0] + view.down[1] * view.down[1] + view.down[2] * view.down[2]);
		float const far01 = std::clamp((worldHeight - kHeightClear) / (kHeightFull - kHeightClear), 0.0f, 1.0f);
		gZoom += (far01 * far01 * (3.0f - 2.0f * far01) - gZoom) * (1.0f - std::exp(-delta / 0.35f));

		POINT mouse{};
		RECT client{};
		float u = -10.0f, v = -10.0f;
		if (settings.melt && GetCursorPos(&mouse) && ScreenToClient(frame.window, &mouse) && GetClientRect(frame.window, &client) &&
		    client.right > 0 && client.bottom > 0) {
			u = float(mouse.x) / float(client.right);
			v = float(mouse.y) / float(client.bottom);
		}

		Places clouds{};
		std::vector<Melt> melt;
		bool visible = false;
		for (int i = 0; i < count; ++i) {
			CloudField::Cloud const& c = gField[i];
			float const p[3]{c.x, c.y, c.z};
			float const target = settings.melt ? MeltTarget(view, u, v, p) : 1.0f;
			float value = target;
			for (Melt const& m : gMelt)
				if (m.id == c.id) value = m.value + (target - m.value) * (1.0f - std::exp(-delta / 0.18f));
			melt.push_back({c.id, value});
			SetCloud(c, value * gZoom, clouds.place[i], clouds.shape[i]);
			visible |= c.presence > 0.0f && value * gZoom > 0.002f;
		}
		gMelt.swap(melt);

		float const gust[4]{gGust.leanX, gGust.leanZ, gGust.strength, 0.0f};
		// Close to the ground there is nothing to draw, only the noise to bake for later
		if (!visible && gRenderer.Baked()) return;
		Paint(frame, view, gSun, gust, clouds);
		if (gBroken) return;
		static double nextReport = now + 20.0;
		if (now >= nextReport) {
			nextReport = now + 60.0;
			Log::Line("renderer: %.2f ms on the graphics card, %ux%u, %s", gRenderer.Milliseconds(), frame.width, frame.height, kCloudKindInfo[gShownSky < 0 ? 0 : gShownSky].name);
		}
	}

	void OnLost() {
		gRenderer.Release();
		gBroken = false;
	}

	void* GameDriver() {
		cIGZGraphicSystem2Ptr const system;
		return system ? reinterpret_cast<void*>(system->GetGDriver()) : nullptr;
	}

	bool IsGame641() {
		// First bytes of the functions this mod depends on
		struct Guard { uintptr_t address; unsigned char bytes[8]; };
		constexpr Guard guards[] = {
			{0x005B8540, {0x83, 0xEC, 0x24, 0x56, 0x8B, 0xF1, 0x8A, 0x46}},
			{0x00800120, {0x83, 0xEC, 0x20, 0x8B, 0x44, 0x24, 0x24, 0xD9}},
		};
		if (reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) != 0x00400000) return false;
		for (Guard const& guard : guards) {
			MEMORY_BASIC_INFORMATION info{};
			if (!VirtualQuery(reinterpret_cast<void const*>(guard.address), &info, sizeof(info)) || info.State != MEM_COMMIT ||
			    std::memcmp(reinterpret_cast<void const*>(guard.address), guard.bytes, sizeof(guard.bytes)) != 0) return false;
		}
		return true;
	}

	class CloudsDirector final : public cRZCOMDllDirector, public cIGZMessageTarget2 {
	public:
		bool QueryInterface(uint32_t riid, void** object) override {
			if (riid != GZCLSID::kcIGZMessageTarget2) return cRZCOMDllDirector::QueryInterface(riid, object);
			*object = static_cast<cIGZMessageTarget2*>(this);
			AddRef();
			return true;
		}
		uint32_t AddRef() override { return cRZCOMDllDirector::AddRef(); }
		uint32_t Release() override { return cRZCOMDllDirector::Release(); }

		uint32_t GetDirectorID() const override { return kDirectorID; }

		bool OnStart(cIGZCOM*) override {
			cIGZFrameWork* const frameWork = RZGetFrameWork();
			if (frameWork) frameWork->AddHook(static_cast<cIGZFrameWorkHooks*>(this));
			return true;
		}

		bool PostAppInit() override {
			Log::Open(gModule);
			Log::Line("SC4 Volumetric Clouds " SC4VC_VERSION ", build " __DATE__ " " __TIME__);
			if (!IsGame641()) {
				Log::Line("not SimCity 4 1.1.641, doing nothing");
				return true;
			}
			gSupported = true;
			SettingsFile::Open(gModule);
			SettingsFile::Refresh(0.0);
			ApplySettings(SettingsFile::Get());
			cIGZMessageServer2Ptr messages;
			if (messages) {
				messages->AddNotification(this, kPostCityInit);
				messages->AddNotification(this, kPreCityShutdown);
			}
			return true;
		}

		bool DoMessage(cIGZMessage2* message) override {
			if (message->GetType() == kPostCityInit) {
				LeaveCity();
				Connect();
				gInCity = true;
			} else if (message->GetType() == kPreCityShutdown) {
				gInCity = false;
				Menu::Leave();
				LeaveCity();
			}
			return true;
		}

		void Connect() {
			if (gConnected || !gSupported) return;
			gConnected = Driver::Connect(&OnDraw, &OnLost, &GameDriver);
			if (gConnected) Log::Line("driver: SCD3D11 found, stock clouds %s", StockClouds::Install() ? "connected" : "not connected");
		}

		bool PreAppShutdown() override {
			gInCity = false;
			Menu::Leave();
			if (gConnected) Driver::Disconnect();
			gConnected = false;
			gRenderer.Release();
			StockClouds::SetSpritesHidden(false);
			return true;
		}
	};
}

cRZCOMDllDirector* RZGetCOMDllDirector() {
	static CloudsDirector director;
	return &director;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
	if (reason == DLL_PROCESS_ATTACH) {
		gModule = instance;
		DisableThreadLibraryCalls(instance);
	}
	return TRUE;
}
