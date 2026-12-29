#pragma once

// The kinds of clouds. The order is the order of their shapes in the shader's sheet.
enum CloudKind { Cumulus, Stratocumulus, Altocumulus, Cirrus, Stratus, Altostratus, Cirrocumulus, kCloudKinds };

struct CloudKindInfo {
	char const* name;
	float size;         // of a patch, 1 = 1230 m
	float radius;       // metres it needs around itself at that size
	float lift;         // metres above the game's own clouds
	int firstShape, shapes;
	float height;       // of the tallest top, metres: kKinds.y * THICKNESS of the shader
};

inline constexpr CloudKindInfo kCloudKindInfo[kCloudKinds] = {
	{"cumulus", 1.00f, 475.0f, 0.0f, 0, 64, 330.0f},
	{"stratocumulus", 1.25f, 610.0f, 0.0f, 64, 16, 105.6f},
	{"altocumulus", 1.30f, 630.0f, 180.0f, 80, 16, 72.6f},
	{"cirrus", 1.50f, 680.0f, 300.0f, 96, 16, 56.1f},
	{"stratus", 1.45f, 700.0f, -40.0f, 112, 16, 79.2f},
	{"altostratus", 1.55f, 740.0f, 200.0f, 128, 16, 52.8f},
	{"cirrocumulus", 1.25f, 610.0f, 270.0f, 144, 16, 42.9f},
};
