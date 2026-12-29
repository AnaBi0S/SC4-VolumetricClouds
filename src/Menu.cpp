#include "Menu.h"
#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include "cGZMessage.h"
#include "cGZPersistResourceKey.h"
#include "cIGZUIScriptService.h"
#include "cIGZWin.h"
#include "cIGZWinBtn.h"
#include "cIGZWinGen.h"
#include "cIGZWinMgr.h"
#include "cIGZWinSlider.h"
#include "cIGZWinText.h"
#include "cISC4App.h"
#include "cRZAutoRefCount.h"
#include "cRZBaseString.h"
#include "cRZBaseWinProc.h"
#include "GZServPtrs.h"
#include "StringResourceKey.h"
#include "StringResourceManager.h"
#include "generated/MenuIds.h"
#include "Log.h"
#include "Version.h"

using namespace MenuIds;

namespace {
	constexpr uint32_t kApplicationWindow = 0x6104489A;
	constexpr int kFromRight = 210;             // leaves room for the buttons of other mods
	constexpr ULONGLONG kSaveDelay = 400;       // after the last change

	struct Text { uint32_t id; char const *english, *russian; };
	constexpr Text kTexts[] = {
		{kTitle, "Volumetric Clouds", "Объёмные облака"},
		{kSkyHeader, "Sky", "Небо"},
		{kOftenHeader, "How often", "Как часто"},
		{kSkyLabel + 0, "Changes by itself", "Меняется само"},
		{kSkyLabel + 1, "Cumulus", "Кучевые"},
		{kSkyLabel + 2, "Stratocumulus", "Слоисто-кучевые"},
		{kSkyLabel + 3, "Altocumulus", "Высококучевые"},
		{kSkyLabel + 4, "Cirrus", "Перистые"},
		{kSkyLabel + 5, "Stratus", "Слоистые"},
		{kSkyLabel + 6, "Altostratus", "Высокослоистые"},
		{kSkyLabel + 7, "Cirrocumulus", "Перисто-кучевые"},
		{kQualityHeader, "Quality", "Качество"},
		{kQualityLabel + 0, "Low", "Низкое"},
		{kQualityLabel + 1, "Medium", "Среднее"},
		{kQualityLabel + 2, "High", "Высокое"},
		{kMeltLabel, "Fade under the cursor", "Таять под курсором"},
		{kRegionLabel, "Clouds on the region map", "Облака на карте региона"},
		{kEnabledLabel, "Clouds of this mod (off = the game's own)", "Облака мода (выкл. = облака игры)"},
		{kSliderLabel + 0, "Number of clouds", "Количество"},
		{kSliderLabel + 1, "Wind", "Ветер"},
		{kSliderLabel + 2, "Gusts", "Порывы"},
		{kSliderLabel + 3, "Change of shape", "Смена формы"},
		{kSliderLabel + 4, "Density", "Плотность"},
		{kSliderLabel + 5, "Ragged edges", "Рваные края"},
		{kSliderLabel + 6, "Soft edges", "Мягкие края"},
		{kSliderLabel + 7, "Sunlight", "Свет солнца"},
		{kSliderLabel + 8, "Light of the sky", "Свет неба"},
		{kSliderLabel + 9, "Shadow", "Тень"},
	};
	// The game has tips for buttons only, so a line at the bottom of the menu tells what is under the cursor:
	// the rectangle from one element to another.
	struct Help { uint32_t from, to; char const *english, *russian; };
	constexpr Help kHelps[] = {
		{kSkyRadio + 0, kSkyLabel + 0, "The kind of clouds changes every few minutes", "Вид облаков меняется каждые несколько минут"},
		{kSkyRadio + 1, kSkyLabel + 1, "Only cumulus: separate puffy heaps, fair weather", "Только кучевые: отдельные пышные облака, ясная погода"},
		{kSkyRadio + 2, kSkyLabel + 2, "Only stratocumulus: wide low lumpy clouds", "Только слоисто-кучевые: широкие низкие комковатые облака"},
		{kSkyRadio + 3, kSkyLabel + 3, "Only altocumulus: flocks of small tufts, higher up", "Только высококучевые: стаи мелких облачков повыше"},
		{kSkyRadio + 4, kSkyLabel + 4, "Only cirrus: thin high streaks", "Только перистые: тонкие полосы высоко в небе"},
		{kSkyRadio + 5, kSkyLabel + 5, "Only stratus: a low even grey sheet", "Только слоистые: низкая ровная серая пелена"},
		{kSkyRadio + 6, kSkyLabel + 6, "Only altostratus: a high even veil", "Только высокослоистые: высокая ровная дымка"},
		{kSkyRadio + 7, kSkyLabel + 7, "Only cirrocumulus: very small high ripples", "Только перисто-кучевые: очень мелкая рябь высоко в небе"},
		{kOftenSlider + 0, kOftenValue + 6, "How often this kind comes while the sky changes by itself; 0 = never", "Как часто приходит этот вид, когда небо меняется само; 0 = никогда"},
		{kQualityHeader, kQualityLabel + 2, "Higher looks smoother, lower is faster. Choose low if the game gets slower", "Чем выше, тем ровнее облака, чем ниже, тем быстрее игра"},
		{kMeltCheck, kMeltLabel, "Clouds fade under the mouse cursor, so they do not hide the city", "Облака тают под курсором и не закрывают город"},
		{kRegionCheck, kRegionLabel, "Whole clouds in the picture of the city on the region map, after you save it", "Целые облака на картинке города на карте региона, после сохранения"},
		{kEnabledCheck, kEnabledLabel, "Off = the flat clouds of the game come back", "Если выключить, вернутся плоские облака игры"},
		{kSliderLabel + 0, kSliderValue + 0, "How many clouds there are; 0.5 = half, 2 = twice as many", "Сколько облаков в небе; 0.5 = вдвое меньше, 2 = вдвое больше"},
		{kSliderLabel + 1, kSliderValue + 1, "How fast clouds drift; 0 = still, 1 = like the game's own clouds", "Как быстро плывут облака; 0 = стоят, 1 = как облака игры"},
		{kSliderLabel + 2, kSliderValue + 2, "How much clouds bend and tear when the wind turns; 0 = not at all", "Как сильно ветер гнёт и рвёт облака, когда меняется; 0 = никак"},
		{kSliderLabel + 3, kSliderValue + 3, "How fast clouds change their shape by themselves; 0 = never", "Как быстро облака сами меняют форму; 0 = никогда"},
		{kSliderLabel + 4, kSliderValue + 4, "How thick clouds are; less = more transparent", "Насколько облака плотные; меньше = прозрачнее"},
		{kSliderLabel + 5, kSliderValue + 5, "How torn the edges are; 0 = smooth", "Насколько рваные края у облаков; 0 = гладкие"},
		{kSliderLabel + 6, kSliderValue + 6, "How blurred the edges are; less = sharper", "Насколько размыты края облаков; меньше = резче"},
		{kSliderLabel + 7, kSliderValue + 7, "Brightness of the sunlit side", "Яркость освещённой стороны облаков"},
		{kSliderLabel + 8, kSliderValue + 8, "Brightness of the shaded side", "Яркость теневой стороны облаков"},
		{kSliderLabel + 9, kSliderValue + 9, "How dark the shadows on the ground are; 0 = none", "Насколько тёмные тени на земле; 0 = без теней"},
		{kDefaults, kDefaults, "Puts all settings back to their first values", "Возвращает все настройки к начальным значениям"},
	};
	constexpr Text kNoHelp = {MenuIds::kHelp, "Point at a setting to read what it does", "Наведите курсор на параметр, здесь появится описание"};
	constexpr Text kAuthorText = {kAuthor, "by AnaBi0S", "Автор: AnaBi0S"};
	constexpr Text kButtonTexts[] = {{kDefaults, "Defaults", "Сбросить"}, {kClose, "Close", "Закрыть"}};
	constexpr Text kTip = {kMenuButton, "Volumetric Clouds|Settings of the clouds", "Объёмные облака|Настройки облаков"};

	struct Slider { float Settings::*value; float low, step; int steps; };
	constexpr Slider kSliders[] = {
		{&Settings::amount, 0.2f, 0.1f, 18}, {&Settings::windSpeed, 0.0f, 0.25f, 40}, {&Settings::gusts, 0.0f, 0.1f, 20},
		{&Settings::change, 0.0f, 0.1f, 50}, {&Settings::density, 0.2f, 0.1f, 28}, {&Settings::raggedness, 0.0f, 0.05f, 20},
		{&Settings::softness, 0.05f, 0.05f, 19}, {&Settings::sunlight, 0.0f, 0.1f, 30}, {&Settings::skyLight, 0.0f, 0.1f, 20},
		{&Settings::shadow, 0.0f, 0.05f, 20},
	};
	constexpr int kSliderCount = int(std::size(kSliders));
	constexpr float kOftenStep = 0.5f;
	constexpr int kOftenSteps = 6;

	Menu::ChangedFunction gChanged = nullptr;
	UINT_PTR gTimer = 0;
	cIGZWin *gParent = nullptr, *gButton = nullptr, *gMenu = nullptr;
	cIGZWinProc* gProc = nullptr;
	int gHelp = -2;                             // the shown one of kHelps, -1 = none under the cursor, -2 = nothing written yet
	bool gFailed = false, gSyncing = false, gDirty = false, gToggle = false, gHide = false;
	ULONGLONG gSaveAt = 0;
	enum class Script { English, Utf8, Ansi } gScript = Script::English;

	int Nearest(float value, float low, float step, int steps) {
		int const i = int(std::lround((value - low) / step));
		return i < 0 ? 0 : i > steps ? steps : i;
	}

	std::string Translate(Text const& t) {
		if (gScript == Script::English) return t.english;
		if (gScript == Script::Utf8) return t.russian;
		wchar_t wide[256];
		char narrow[256];
		if (!MultiByteToWideChar(CP_UTF8, 0, t.russian, -1, wide, 256) || !WideCharToMultiByte(1251, 0, wide, -1, narrow, 256, nullptr, nullptr)) return t.english;
		return narrow;
	}

	// The Russian translation of the game replaces the English texts, so the game cannot tell the language.
	// One of its own texts can, and shows how it stores the letters as well.
	void FindLanguage() {
		int const wanted = SettingsFile::Get().language;
		cRZAutoRefCount<cIGZString> close;
		gScript = wanted == 2 ? Script::Utf8 : Script::English;
		if (wanted == 1 || !StringResourceManager::GetLocalizedString(StringResourceKey(0x6A231EAA, 0x6A6CF073), close) || !close) return;
		char const* const text = close->ToChar();
		int utf8 = 0, high = 0;
		for (char const* c = text; *c; ++c) {
			auto const b = static_cast<unsigned char>(*c);
			high += b >= 0x80;
			utf8 += b == 0xD0 || b == 0xD1;
		}
		if (utf8 * 2 == high && high >= 4) gScript = Script::Utf8;
		else if (high >= 4 && high == int(std::strlen(text))) gScript = Script::Ansi;
	}

	template <typename T> bool Find(cIGZWin* window, uint32_t id, uint32_t iid, cRZAutoRefCount<T>& control) {
		return window->GetChildAsRecursive(id, iid, control.AsPPVoid()) && control;
	}

	void SetText(uint32_t id, std::string const& text) {
		cRZAutoRefCount<cIGZWinText> control;
		if (Find(gMenu, id, GZIID_cIGZWinText, control)) control->SetCaption(cRZBaseString(text.c_str()));
	}

	void SetNumber(uint32_t id, float value) {
		char text[32];
		std::snprintf(text, sizeof(text), "%.4g", value);
		SetText(id, text);
	}

	void SetOn(uint32_t id, bool on) {
		cRZAutoRefCount<cIGZWinBtn> control;
		if (!Find(gMenu, id, GZIID_cIGZWinBtn, control) || control->IsOn() == on) return;
		if (on) control->ToggleOn();
		else control->ToggleOff();
	}

	void SetSlider(uint32_t id, int value) {
		cRZAutoRefCount<cIGZWinSlider> control;
		if (Find(gMenu, id, GZIID_cIGZWinSlider, control) && control->GetValue() != value) control->SetValue(value);
	}

	void Synchronize() {
		if (!gMenu) return;
		Settings const& s = SettingsFile::Get();
		gSyncing = true;
		for (int i = 0; i <= kCloudKinds; ++i) SetOn(kSkyRadio + uint32_t(i), s.sky == i);
		for (int i = 0; i < 3; ++i) SetOn(kQualityRadio + uint32_t(i), s.quality == i);
		SetOn(kMeltCheck, s.melt);
		SetOn(kRegionCheck, s.regionMap);
		SetOn(kEnabledCheck, s.enabled);
		for (int i = 0; i < kCloudKinds; ++i) {
			SetSlider(kOftenSlider + uint32_t(i), Nearest(s.often[i], 0.0f, kOftenStep, kOftenSteps));
			SetNumber(kOftenValue + uint32_t(i), s.often[i]);
		}
		for (int i = 0; i < kSliderCount; ++i) {
			Slider const& slider = kSliders[i];
			SetSlider(kSlider + uint32_t(i), Nearest(s.*slider.value, slider.low, slider.step, slider.steps));
			SetNumber(kSliderValue + uint32_t(i), s.*slider.value);
		}
		gSyncing = false;
	}

	void Change(Settings const& s) {
		gDirty = true;                          // the controls follow from the timer, not from inside their own message
		if (s == SettingsFile::Get()) return;
		SettingsFile::Set(s);
		gSaveAt = GetTickCount64() + kSaveDelay;
		if (gChanged) gChanged(s);
	}

	bool Within(uint32_t id, uint32_t first, int count) { return id >= first && id < first + uint32_t(count); }

	bool Click(uint32_t id) {
		Settings s = SettingsFile::Get();
		if (id == kMenuButton) { gToggle = true; return true; }
		if (id == kClose || id == kCloseX) { gHide = true; return true; }
		if (Within(id, kSkyRadio, kCloudKinds + 1)) s.sky = int(id - kSkyRadio);
		else if (Within(id, kQualityRadio, 3)) s.quality = int(id - kQualityRadio);
		else if (id == kMeltCheck) s.melt = !s.melt;
		else if (id == kRegionCheck) s.regionMap = !s.regionMap;
		else if (id == kEnabledCheck) s.enabled = !s.enabled;
		else if (id == kDefaults) {
			Settings const usual;
			int const language = s.language;
			bool const button = s.menuButton;
			s = usual;
			s.language = language;
			s.menuButton = button;
		} else return false;
		Change(s);
		return true;
	}

	bool Slide(uint32_t id) {
		int const kind = Within(id, kOftenSlider, kCloudKinds) ? int(id - kOftenSlider) : -1;
		int const plain = Within(id, kSlider, kSliderCount) ? int(id - kSlider) : -1;
		cRZAutoRefCount<cIGZWinSlider> control;
		if ((kind < 0 && plain < 0) || !gMenu || !Find(gMenu, id, GZIID_cIGZWinSlider, control)) return false;
		int const at = control->GetValue();
		Settings s = SettingsFile::Get();
		float& value = kind >= 0 ? s.often[kind] : s.*kSliders[plain].value;
		float const low = kind >= 0 ? 0.0f : kSliders[plain].low, step = kind >= 0 ? kOftenStep : kSliders[plain].step;
		int const steps = kind >= 0 ? kOftenSteps : kSliders[plain].steps;
		// A thumb that only shows a value from the file must not round it.
		if (Nearest(value, low, step, steps) == at) return true;
		value = std::round((low + step * float(at)) * 100.0f) / 100.0f;
		Change(s);
		return true;
	}

	// The words beside a round or square control work like the control itself.
	bool ClickWords(cIGZWin* window) {
		cIGZWinMgr* const manager = window->GetWindowManager();
		int32_t x = 0, y = 0;
		if (window != gMenu || !manager || !manager->GetCursorRelativePosition(window, x, y)) return false;
		struct Pair { uint32_t label, control; int count; };
		constexpr Pair pairs[] = {{kSkyLabel, kSkyRadio, kCloudKinds + 1}, {kQualityLabel, kQualityRadio, 3}, {kMeltLabel, kMeltCheck, 1}, {kRegionLabel, kRegionCheck, 1}, {kEnabledLabel, kEnabledCheck, 1}};
		for (Pair const& p : pairs)
			for (uint32_t i = 0; i < uint32_t(p.count); ++i) {
				cIGZWin* const label = window->GetChildWindowFromIDRecursive(p.label + i);
				if (label && x >= label->GetL() && x < label->GetR() && y >= label->GetT() && y < label->GetB()) return Click(p.control + i);
			}
		return false;
	}

	void ShowHelp() {
		cIGZWinMgr* const manager = gMenu->GetWindowManager();
		int32_t x = 0, y = 0;
		int found = -1;
		if (manager && manager->GetCursorRelativePosition(gMenu, x, y))
			for (int i = 0; i < int(std::size(kHelps)) && found < 0; ++i) {
				cIGZWin* const from = gMenu->GetChildWindowFromIDRecursive(kHelps[i].from);
				cIGZWin* const to = gMenu->GetChildWindowFromIDRecursive(kHelps[i].to);
				if (from && to && x >= from->GetL() && x < to->GetR() && y >= (std::min)(from->GetT(), to->GetT()) && y < (std::max)(from->GetB(), to->GetB())) found = i;
			}
		if (found == gHelp) return;
		gHelp = found;
		SetText(MenuIds::kHelp, Translate(found < 0 ? kNoHelp : Text{MenuIds::kHelp, kHelps[found].english, kHelps[found].russian}));
	}

	class MenuProc final : public cRZBaseWinProc {
		bool DoWinProcMessage(cIGZWin* window, cGZMessage& message) override {
			if (gSyncing) return false;
			if (message.dwMessageType == cIGZWin::tWinProcMessageTypes::MouseDownL) return ClickWords(window);
			if (message.dwMessageType != cIGZWin::tWinProcMessageTypes::Command) return false;
			switch (message.dwData1) {
			case cIGZWinBtn::tBtnWinProcCommands::Activated: return Click(message.dwData2);
			case cIGZWinSlider::tSliderWinProcCommands::Moved:
			case cIGZWinSlider::tSliderWinProcCommands::Released: return Slide(message.dwData2);
			default: return false;
			}
		}
	};

	cIGZWin* Create(uint32_t window) {
		cIGZUIScriptServicePtr scripts;
		cIGZWin* created = nullptr;
		if (!scripts || !scripts->CreateWindowFromScript(cGZPersistResourceKey(0, kGroup, window), gParent, window, GZIID_cIGZWin, reinterpret_cast<void**>(&created)) || !created) return nullptr;
		gParent->ChildAdd(created);
		cRZAutoRefCount<cIGZWinGen> general;
		if (created->QueryInterface(GZIID_cIGZWinGen, general.AsPPVoid()) && general) general->SetWinProc(gProc);
		return created;
	}

	void Destroy(cIGZWin*& window) {
		if (!window) return;
		cRZAutoRefCount<cIGZWinGen> general;
		if (window->QueryInterface(GZIID_cIGZWinGen, general.AsPPVoid()) && general) general->SetWinProc(nullptr);
		if (gParent) gParent->ChildDelete(window);
		window->Release();
		window = nullptr;
	}

	void PlaceButton() {
		int32_t const x = gParent->GetW() - kFromRight;
		if (gButton->GetL() != x || gButton->GetT() != 0) gButton->GZWinMoveTo(x < 0 ? 0 : x, 0);
	}

	bool CreateButton() {
		cISC4AppPtr app;
		cIGZWin* const main = app ? app->GetMainWindow() : nullptr;
		cIGZWin* const parent = main ? main->GetChildWindowFromID(kApplicationWindow) : nullptr;
		if (!parent) return false;
		gParent = parent;
		gParent->AddRef();
		if (!gProc) {
			gProc = new MenuProc();
			gProc->AddRef();
		}
		FindLanguage();
		gButton = Create(kButtonWindow);
		if (!gButton) return false;
		cRZAutoRefCount<cIGZWinBtn> control;
		if (Find(gButton, kMenuButton, GZIID_cIGZWinBtn, control)) control->SetTipText(cRZBaseString(Translate(kTip).c_str()));
		PlaceButton();
		gButton->ShowWindow();
		gButton->PullToFront();
		Log::Line("menu: button ready, %s", gScript == Script::English ? "English" : gScript == Script::Utf8 ? "Russian" : "Russian, code page 1251");
		return true;
	}

	bool OpenMenu() {
		if (!gMenu) {
			gMenu = Create(kMenuWindow);
			if (!gMenu) return false;
			gHelp = -2;
			SetText(kVersion, "v" SC4VC_VERSION);
			SetText(kAuthor, Translate(kAuthorText));
			for (Text const& t : kTexts) SetText(t.id, Translate(t));
			for (Text const& t : kButtonTexts) {
				cRZAutoRefCount<cIGZWinBtn> control;
				if (Find(gMenu, t.id, GZIID_cIGZWinBtn, control)) control->SetCaption(cRZBaseString(Translate(t).c_str()));
			}
			gSyncing = true;
			for (int i = 0; i < kCloudKinds + kSliderCount; ++i) {
				cRZAutoRefCount<cIGZWinSlider> control;
				if (!Find(gMenu, i < kCloudKinds ? kOftenSlider + uint32_t(i) : kSlider + uint32_t(i - kCloudKinds), GZIID_cIGZWinSlider, control)) continue;
				control->SetMinimumValue(0);
				control->SetMaximumValue(i < kCloudKinds ? kOftenSteps : kSliders[i - kCloudKinds].steps);
			}
			gSyncing = false;
			// Beside the city, not over the middle of it
			int32_t const x = gParent->GetW() - gMenu->GetW() - 20;
			gMenu->GZWinMoveTo(x < 0 ? 0 : x, 80);
		}
		Synchronize();
		gMenu->ShowWindow();
		gMenu->PullToFront();
		return true;
	}

	void CloseMenu() {
		if (!gMenu || !gMenu->IsVisible()) return;
		cIGZWinMgr* const manager = gMenu->GetWindowManager();
		cIGZWin* const focus = manager ? manager->GZGetFocus() : nullptr;
		gMenu->HideWindow();
		// Otherwise the keyboard would stay with a control that is gone
		if (focus && (focus == gMenu || focus->IsWinInParentChain(gMenu))) manager->GZSetFocus(gParent);
	}

	void Save(bool now) {
		if (!gSaveAt || (!now && GetTickCount64() < gSaveAt)) return;
		gSaveAt = 0;
		SettingsFile::Save();
	}

	void CALLBACK OnTimer(HWND, UINT, UINT_PTR, DWORD) {
		static bool busy = false;               // the game may pump messages while it makes a window
		if (busy || gFailed) return;
		busy = true;
		if (!gButton && SettingsFile::Get().menuButton && !CreateButton()) {
			gFailed = true;
			Log::Line("menu: no window. Is SC4VolumetricClouds.dat in the Plugins folder?");
		}
		if (gButton) {
			PlaceButton();
			if (gButton->IsVisible() != SettingsFile::Get().menuButton) {
				if (SettingsFile::Get().menuButton) gButton->ShowWindow();
				else { gButton->HideWindow(); gHide = true; }
			}
			if (gToggle && !(gMenu && gMenu->IsVisible())) {
				if (!OpenMenu()) Log::Line("menu: the window of the settings cannot be made");
			} else if (gToggle || gHide) CloseMenu();
			gToggle = gHide = false;
			if (gDirty) {
				gDirty = false;
				Synchronize();
			}
			if (gMenu && gMenu->IsVisible()) ShowHelp();
		}
		Save(false);
		busy = false;
	}
}

void Menu::Enter(ChangedFunction changed) {
	if (gTimer) return;
	gChanged = changed;
	gFailed = gToggle = gHide = false;
	gTimer = SetTimer(nullptr, 0, 50, &OnTimer);
}

void Menu::Leave() {
	if (gTimer) KillTimer(nullptr, gTimer);
	gTimer = 0;
	Save(true);
	CloseMenu();
	Destroy(gMenu);
	Destroy(gButton);
	if (gParent) gParent->Release();
	gParent = nullptr;
}

void Menu::ShowSettings() { gDirty = true; }
