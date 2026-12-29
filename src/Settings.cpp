#include "Settings.h"
#include <Windows.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>
#include "Log.h"

namespace {
	constexpr char kDefaultText[] =
R"(; SC4 Volumetric Clouds
; Save this file while the game runs, and the clouds change at once.
; Delete it to get the defaults back: the mod makes a new one at the next start.
; After each value: what it changes | what it can be | default

[Clouds]
Enabled = on           ; the clouds of this mod; off = the game's own clouds | on, off | on
Sky = auto             ; kind of clouds; auto = changes every few minutes | auto, Cumulus, Stratocumulus, Altocumulus, Cirrus, Stratus, Altostratus, Cirrocumulus | auto
Amount = 1             ; how many clouds; 0.5 = half, 2 = twice as many | 0.2 to 2 | 1
WindSpeed = 2          ; how fast clouds drift; 0 = still, 1 = like the game's own clouds | 0 to 10 | 2
Gusts = 1              ; how much clouds bend and tear when the wind turns; 0 = not at all | 0 to 2 | 1
Change = 1             ; how fast clouds change their shape by themselves; 0 = never | 0 to 5 | 1
MeltUnderCursor = on   ; clouds fade under the mouse cursor | on, off | on
RegionMap = off        ; clouds on the region map after saving a city; only whole ones, none cut at the edge | on, off | off

[Kinds]
; How often each kind comes while Sky = auto; 0 = never, 1 = usual, 3 = three times the usual chance
Cumulus = 1            ; separate puffy heaps, fair weather | 0 to 10 | 1
Stratocumulus = 1      ; wide low lumpy clouds | 0 to 10 | 1
Altocumulus = 1        ; flocks of small tufts, higher up | 0 to 10 | 1
Cirrus = 1             ; thin high streaks | 0 to 10 | 1
Stratus = 1            ; low even grey sheet | 0 to 10 | 1
Altostratus = 1        ; high even veil | 0 to 10 | 1
Cirrocumulus = 1       ; very small high ripples | 0 to 10 | 1

[Look]
Density = 1            ; how thick clouds are; less = more transparent | 0.2 to 3 | 1
Raggedness = 0.7       ; how torn the edges are; 0 = smooth | 0 to 1 | 0.7
Softness = 0.45        ; how blurred the edges are; less = sharper | 0.05 to 1 | 0.45
Sunlight = 1           ; brightness of the sunlit side | 0 to 3 | 1
SkyLight = 1           ; brightness of the shaded side | 0 to 2 | 1
Shadow = 0.35          ; shadow on the ground; 0 = none, 1 = black | 0 to 1 | 0.35
Quality = medium       ; how finely clouds are drawn; low = faster, high = slower | low, medium, high | medium

[Menu]
MenuButton = on        ; the cloud button at the top of the city view, it opens these settings | on, off | on
Language = auto        ; of the menu; auto = as the game | auto, English, Russian | auto
)";

	wchar_t gPath[MAX_PATH]{};
	Settings gSettings;
	FILETIME gStamp{};
	double gNextLook = 0.0;

	bool GetFile(wchar_t const* path, std::string& text) {
		HANDLE const file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
		if (file == INVALID_HANDLE_VALUE) return false;
		text.assign(64 * 1024, '\0');
		DWORD read = 0;
		bool const done = ReadFile(file, text.data(), DWORD(text.size()), &read, nullptr) && read > 0;
		CloseHandle(file);
		text.resize(done ? read : 0);
		return done;
	}

	bool PutFile(wchar_t const* path, std::string const& text, DWORD how) {
		HANDLE const file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, how, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE) return false;
		DWORD written = 0;
		bool const done = WriteFile(file, text.data(), DWORD(text.size()), &written, nullptr) && written == text.size();
		CloseHandle(file);
		return done;
	}

	std::string WithReturns(char const* source) {
		std::string text;
		for (char const* c = source; *c; ++c) { if (*c == '\n') text += '\r'; text += *c; }
		return text;
	}

	std::string Trim(std::string const& s) {
		size_t const a = s.find_first_not_of(" \t\r\xEF\xBB\xBF"), b = s.find_last_not_of(" \t\r");
		return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
	}

	bool Same(std::string const& a, char const* b) { return _stricmp(a.c_str(), b) == 0; }

	bool Number(std::string text, float low, float high, float& value) {
		for (char& c : text) if (c == ',') c = '.';     // 0,5 is how many people write it
		char* end = nullptr;
		float const v = std::strtof(text.c_str(), &end);
		if (text.empty() || *end || !std::isfinite(v)) return false;
		value = v < low ? low : v > high ? high : v;
		return v >= low && v <= high;
	}

	bool Switch(std::string const& text, bool& value) {
		bool const on = Same(text, "on") || Same(text, "yes") || Same(text, "true") || Same(text, "1");
		if (!on && !Same(text, "off") && !Same(text, "no") && !Same(text, "false") && !Same(text, "0")) return false;
		value = on;
		return true;
	}

	struct Slider { char const* name; float Settings::*value; float low, high; };
	constexpr Slider kSliders[] = {
		{"Amount", &Settings::amount, 0.2f, 2.0f}, {"WindSpeed", &Settings::windSpeed, 0.0f, 10.0f}, {"Gusts", &Settings::gusts, 0.0f, 2.0f},
		{"Change", &Settings::change, 0.0f, 5.0f}, {"Density", &Settings::density, 0.2f, 3.0f}, {"Raggedness", &Settings::raggedness, 0.0f, 1.0f},
		{"Softness", &Settings::softness, 0.05f, 1.0f}, {"Sunlight", &Settings::sunlight, 0.0f, 3.0f}, {"SkyLight", &Settings::skyLight, 0.0f, 2.0f},
		{"Shadow", &Settings::shadow, 0.0f, 1.0f},
	};
	struct Toggle { char const* name; bool Settings::*value; };
	constexpr Toggle kToggles[] = {{"Enabled", &Settings::enabled}, {"MeltUnderCursor", &Settings::melt}, {"RegionMap", &Settings::regionMap}, {"MenuButton", &Settings::menuButton}};
	struct Choice { char const* name; int Settings::*value; int count; char const* names[3]; };
	constexpr Choice kChoices[] = {{"Quality", &Settings::quality, 3, {"low", "medium", "high"}}, {"Language", &Settings::language, 3, {"auto", "English", "Russian"}}};

	bool Apply(Settings& s, std::string const& key, std::string const& text) {
		for (Slider const& slider : kSliders)
			if (Same(key, slider.name)) return Number(text, slider.low, slider.high, s.*slider.value);
		for (int i = 0; i < kCloudKinds; ++i)
			if (Same(key, kCloudKindInfo[i].name)) return Number(text, 0.0f, 10.0f, s.often[i]);
		for (Toggle const& toggle : kToggles)
			if (Same(key, toggle.name)) return Switch(text, s.*toggle.value);
		for (Choice const& choice : kChoices)
			if (Same(key, choice.name)) {
				for (int i = 0; i < choice.count; ++i) if (Same(text, choice.names[i])) { s.*choice.value = i; return true; }
				return false;
			}
		if (Same(key, "Sky")) {
			if (Same(text, "auto")) { s.sky = 0; return true; }
			for (int i = 0; i < kCloudKinds; ++i)
				if (Same(text, kCloudKindInfo[i].name)) { s.sky = i + 1; return true; }
		}
		return false;
	}

	std::string Short(float value) {
		char text[32];
		std::snprintf(text, sizeof(text), "%.4g", value);
		return text;
	}

	// Every setting with its value as text, in the order of the file
	std::vector<std::pair<std::string, std::string>> List(Settings const& s) {
		std::vector<std::pair<std::string, std::string>> all;
		std::string sky = s.sky ? kCloudKindInfo[s.sky - 1].name : "auto";
		if (s.sky) sky[0] = char(std::toupper(static_cast<unsigned char>(sky[0])));
		all.emplace_back("Sky", sky);
		for (Slider const& slider : kSliders) all.emplace_back(slider.name, Short(s.*slider.value));
		for (int i = 0; i < kCloudKinds; ++i) {
			std::string name = kCloudKindInfo[i].name;
			name[0] = char(std::toupper(static_cast<unsigned char>(name[0])));
			all.emplace_back(name, Short(s.often[i]));
		}
		for (Toggle const& toggle : kToggles) all.emplace_back(toggle.name, s.*toggle.value ? "on" : "off");
		for (Choice const& choice : kChoices) all.emplace_back(choice.name, choice.names[s.*choice.value]);
		return all;
	}
}

std::string Settings::Write(std::string const& text) const {
	auto const all = List(*this);
	std::vector<bool> found(all.size());
	std::string result;
	bool const windows = text.find("\r\n") != std::string::npos;
	for (size_t at = 0; at < text.size();) {
		size_t end = text.find('\n', at);
		size_t const next = end == std::string::npos ? text.size() : end + 1;
		if (end == std::string::npos) end = text.size();
		if (end > at && text[end - 1] == '\r') --end;
		std::string line = text.substr(at, end - at);
		size_t const comment = (std::min)(line.find_first_of(";#"), line.size());
		size_t const equals = line.find('=');
		if (equals < comment) {
			std::string const key = Trim(line.substr(0, equals));
			for (size_t i = 0; i < all.size(); ++i) {
				if (!Same(key, all[i].first.c_str())) continue;
				found[i] = true;
				Settings same = *this;
				// Leave a line alone that says the same in the user's own way
				if (Apply(same, key, Trim(line.substr(equals + 1, comment - equals - 1))) && same == *this) break;
				std::string fresh = line.substr(0, equals) + "= " + all[i].second;
				if (comment < line.size()) {
					fresh.resize((std::max)(comment, fresh.size() + 1), ' ');
					fresh += line.substr(comment);
				}
				line = fresh;
				break;
			}
		}
		result += line + text.substr(end, next - end);
		at = next;
	}
	char const* const newline = windows ? "\r\n" : "\n";
	for (size_t i = 0; i < all.size(); ++i)
		if (!found[i]) {
			if (!result.empty() && result.back() != '\n') result += newline;
			result += all[i].first + " = " + all[i].second + newline;
		}
	return result;
}

char const* Settings::DefaultText() { return kDefaultText; }

Settings Settings::Parse(char const* text, void (*complain)(char const*)) {
	Settings s;
	std::string const all = text;
	for (size_t at = 0; at < all.size();) {
		size_t end = all.find('\n', at);
		if (end == std::string::npos) end = all.size();
		std::string line = all.substr(at, end - at);
		at = end + 1;
		line = Trim(line.substr(0, line.find_first_of(";#")));
		if (line.empty() || line[0] == '[') continue;
		size_t const equals = line.find('=');
		if (equals == std::string::npos || !Apply(s, Trim(line.substr(0, equals)), Trim(line.substr(equals + 1))))
			if (complain) complain(line.c_str());
	}
	return s;
}

void SettingsFile::Open(void* module) {
	GetModuleFileNameW(static_cast<HMODULE>(module), gPath, MAX_PATH);
	wchar_t* const name = std::wcsrchr(gPath, L'\\');
	size_t const start = name ? size_t(name + 1 - gPath) : 0;
	if (wcscpy_s(gPath + start, MAX_PATH - start, L"SC4VolumetricClouds.ini")) { gPath[0] = 0; return; }
	// CREATE_NEW never touches a file that is there
	if (PutFile(gPath, WithReturns(kDefaultText), CREATE_NEW)) Log::Line("settings: SC4VolumetricClouds.ini made");
}

void SettingsFile::Set(Settings const& settings) { gSettings = settings; }

bool SettingsFile::Save() {
	if (!gPath[0]) return false;
	std::string old;
	if (!GetFile(gPath, old)) {
		if (GetFileAttributesW(gPath) != INVALID_FILE_ATTRIBUTES) {     // there, but locked: do not lose what it says
			Log::Line("settings: the file cannot be read, nothing saved");
			return false;
		}
		old = WithReturns(kDefaultText);
	}
	std::wstring const fresh = std::wstring(gPath) + L".new";
	WIN32_FILE_ATTRIBUTE_DATA data{};
	if (!PutFile(fresh.c_str(), gSettings.Write(old), CREATE_ALWAYS) || !MoveFileExW(fresh.c_str(), gPath, MOVEFILE_REPLACE_EXISTING)) {
		Log::Line("settings: cannot be saved, error %lu", GetLastError());
		DeleteFileW(fresh.c_str());
		return false;
	}
	if (GetFileAttributesExW(gPath, GetFileExInfoStandard, &data)) gStamp = data.ftLastWriteTime;       // our own change is not news
	return true;
}

Settings const& SettingsFile::Get() { return gSettings; }

bool SettingsFile::Refresh(double now) {
	if (now < gNextLook || !gPath[0]) return false;
	gNextLook = now + 0.5;
	WIN32_FILE_ATTRIBUTE_DATA data{};
	if (!GetFileAttributesExW(gPath, GetFileExInfoStandard, &data) || CompareFileTime(&data.ftLastWriteTime, &gStamp) == 0) return false;
	// An editor may be in the middle of saving. Then the file is empty or locked, and the next look finds it.
	std::string text;
	if (!GetFile(gPath, text)) return false;
	gStamp = data.ftLastWriteTime;
	Settings const fresh = Settings::Parse(text.c_str(), [](char const* line) { Log::Line("settings: not understood or out of range: %.80s", line); });
	bool const changed = !(fresh == gSettings);
	gSettings = fresh;
	Log::Line("settings: read%s", changed ? ", changed" : "");
	return changed;
}
