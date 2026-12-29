#include "Log.h"
#include <Windows.h>
#include <cstdarg>
#include <cstdio>
#include <string>

namespace {
	FILE* gFile = nullptr;
	int gLines = 0;
}

void Log::Open(void* module) {
	if (gFile) return;
	wchar_t path[MAX_PATH]{};
	GetModuleFileNameW(static_cast<HMODULE>(module), path, MAX_PATH);
	std::wstring folder(path);
	folder.resize(folder.find_last_of(L"\\/") + 1);         // ...\Plugins\ 
	std::wstring logs = folder + L"..\\Logs\\";
	DWORD const attributes = GetFileAttributesW(logs.c_str());
	bool const haveLogs = attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
	gFile = _wfsopen(((haveLogs ? logs : folder) + L"SC4VolumetricClouds.log").c_str(), L"w", _SH_DENYWR);
}

void Log::Line(char const* format, ...) {
	if (!gFile || gLines > 4000) return;
	++gLines;
	SYSTEMTIME t;
	GetLocalTime(&t);
	fprintf(gFile, "%02d:%02d:%02d.%03d ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
	va_list args;
	va_start(args, format);
	vfprintf(gFile, format, args);
	va_end(args);
	fputc('\n', gFile);
	fflush(gFile);
}
