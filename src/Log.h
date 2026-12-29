#pragma once
// Appends one line to SC4VolumetricClouds.log. The file is started anew with every launch.
namespace Log {
	void Open(void* module);
	void Line(char const* format, ...);
}
