#pragma once
#include <cstddef>

// What tools/bake makes of the shader
namespace Baked {
	struct Code { unsigned const* data; size_t size; };
	// Width 0 = half of the screen, depth 0 = not a volume
	struct Texture { char const* name; unsigned width, height, depth, format; bool target, storage; };
	struct Sampler { unsigned filter, u, v, w; };
	struct Uniform { char const* name; unsigned offset, size; bool isFloat; unsigned start[4]; };
	struct Binding { unsigned slot; int index; };
	constexpr int kScreen = -1, kDepth = -2;    // instead of the index of a texture
	struct Pass {
		char const* name;
		Code vertex, pixel;             // without a vertex shader the other one is a compute shader
		unsigned groups[3];
		int targets[4], targetCount;    // none = the screen
		Binding textures[8]; int textureCount;
		Binding samplers[8]; int samplerCount;
		Binding storages[4]; int storageCount;
	};
}
