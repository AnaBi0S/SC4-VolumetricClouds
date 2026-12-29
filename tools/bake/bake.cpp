// bake: compiles SC4VolumetricClouds.hlsl into a C++ header, so that the DLL needs no shader compiler.
//
// bake <file.hlsl> <out.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <d3d11.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <string>
#include <vector>
#include <wrl/client.h>
#include "../../src/Baked.h"

using Microsoft::WRL::ComPtr;

// A texture is t<Name> where it is read and u<Name> where a compute shader writes it.
// Width 0 = half of the screen.
struct Texture { const char *name; unsigned width, height, depth; DXGI_FORMAT format; bool target, storage; };
static const Texture kTextures[] = {
	{"State", 1, 1, 0, DXGI_FORMAT_R32_FLOAT, true, false},
	{"StatePrev", 1, 1, 0, DXGI_FORMAT_R32_FLOAT, true, false},
	{"Noise", 128, 128, 128, DXGI_FORMAT_R8G8B8A8_UNORM, false, true},
	{"Sheet", 1024, 2560, 0, DXGI_FORMAT_R8G8_UNORM, true, false},
	{"Cover", 1024, 1024, 0, DXGI_FORMAT_R16G16B16A16_FLOAT, true, false},
	{"Place", 1024, 1024, 0, DXGI_FORMAT_R32G32B32A32_FLOAT, true, false},
	{"Cloud", 0, 0, 0, DXGI_FORMAT_R16G16B16A16_FLOAT, true, false},
	{"Aux", 0, 0, 0, DXGI_FORMAT_R8G8_UNORM, true, false},
};

struct Sampler { const char *name; D3D11_FILTER filter; D3D11_TEXTURE_ADDRESS_MODE address; };
static const Sampler kSamplers[] = {
	{"sLinearClamp", D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_CLAMP},
	{"sPointClamp", D3D11_FILTER_MIN_MAG_MIP_POINT, D3D11_TEXTURE_ADDRESS_CLAMP},
	{"sLinearWrap", D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_WRAP},
};

// In the order they run. The first four only bake. No targets = the screen, groups = a compute shader.
struct Pass { const char *entry; std::vector<const char *> targets; unsigned groups[3]; };
static const Pass kPasses[] = {
	{"PS_StateCopy", {"StatePrev"}, {}},
	{"PS_State", {"State"}, {}},
	{"CS_Noise", {}, {16, 16, 1}},
	{"PS_Sheet", {"Sheet"}, {}},
	{"PS_Cover", {"Cover", "Place"}, {}},
	{"PS_March", {"Cloud", "Aux"}, {}},
	{"PS_Composite", {}, {}},
};

static int Find(const std::string &name) {
	if (name == "Scene") return Baked::kScreen;
	if (name == "Depth") return Baked::kDepth;
	for (int i = 0; i < (int)std::size(kTextures); ++i) if (name == kTextures[i].name) return i;
	printf("no texture %s\n", name.c_str()); exit(4);
}

static ComPtr<ID3DBlob> Compile(const std::string &source, const char *path, const char *entry, const char *profile) {
	ComPtr<ID3DBlob> code, errors;
	const HRESULT hr = D3DCompile(source.data(), source.size(), path, nullptr, nullptr, entry, profile, D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
	if (errors) printf("%s", (const char *)errors->GetBufferPointer());
	if (FAILED(hr)) exit(2);
	return code;
}

int main(int argc, char **argv) {
	if (argc < 3) return 1;
	FILE *in = nullptr, *out = nullptr;
	if (fopen_s(&in, argv[1], "rb")) { printf("cannot read %s\n", argv[1]); return 3; }
	std::string source; char buffer[4096];
	for (size_t n; (n = fread(buffer, 1, sizeof(buffer), in)) > 0;) source.append(buffer, n);
	fclose(in);

	std::string codes, passes, uniforms;
	size_t total = 0; int count = 0; unsigned uniformSize = 0;
	auto emit = [&](const char *entry, ID3DBlob *code) {
		// Only the program itself: names and other extras stay out of the DLL
		ComPtr<ID3DBlob> bare;
		if (FAILED(D3DStripShader(code->GetBufferPointer(), code->GetBufferSize(), D3DCOMPILER_STRIP_REFLECTION_DATA | D3DCOMPILER_STRIP_DEBUG_INFO, &bare))) exit(2);
		std::vector<unsigned> words((bare->GetBufferSize() + 3) / 4); std::memcpy(words.data(), bare->GetBufferPointer(), bare->GetBufferSize());
		const std::string name = "k" + std::to_string(count++);
		codes += std::string("	// ") + entry + "\n	inline constexpr unsigned " + name + "[] = {";
		char word[16]; for (size_t i = 0; i < words.size(); ++i) { sprintf_s(word, "%s0x%X,", i % 24 ? "" : "\n", words[i]); codes += word; }
		codes += "\n	};\n"; total += bare->GetBufferSize();
		return "{" + name + ", " + std::to_string(bare->GetBufferSize()) + "}";
	};

	const std::string screen = emit("VS_Screen", Compile(source, argv[1], "VS_Screen", "vs_5_0").Get());
	for (const Pass &p : kPasses) {
		const bool compute = p.groups[0] != 0;
		ComPtr<ID3DBlob> code = Compile(source, argv[1], p.entry, compute ? "cs_5_0" : "ps_5_0");
		ComPtr<ID3D11ShaderReflection> shader; D3D11_SHADER_DESC desc;
		if (FAILED(D3DReflect(code->GetBufferPointer(), code->GetBufferSize(), IID_PPV_ARGS(&shader))) || FAILED(shader->GetDesc(&desc))) return 2;

		std::string textures, samplers, storages; int textureCount = 0, samplerCount = 0, storageCount = 0;
		for (UINT i = 0; i < desc.BoundResources; ++i) {
			D3D11_SHADER_INPUT_BIND_DESC b; shader->GetResourceBindingDesc(i, &b);
			auto binding = [&](int index) { return "{" + std::to_string(b.BindPoint) + ", " + std::to_string(index) + "}, "; };
			if (b.Type == D3D_SIT_TEXTURE) { textures += binding(Find(b.Name + 1)); ++textureCount; }
			else if (b.Type == D3D_SIT_UAV_RWTYPED) { storages += binding(Find(b.Name + 1)); ++storageCount; }
			else if (b.Type == D3D_SIT_SAMPLER) {
				const auto s = std::find_if(std::begin(kSamplers), std::end(kSamplers), [&](const Sampler &x) { return !std::strcmp(x.name, b.Name); });
				if (s == std::end(kSamplers)) { printf("no sampler %s\n", b.Name); return 4; }
				samplers += binding(int(s - std::begin(kSamplers))); ++samplerCount;
			} else if (b.Type != D3D_SIT_CBUFFER || b.BindPoint != 0) { printf("%s is not supported\n", b.Name); return 4; }
			else if (uniforms.empty()) {
				// Every pass sees the same buffer, so one of them is enough
				ID3D11ShaderReflectionConstantBuffer *constants = shader->GetConstantBufferByName(b.Name); D3D11_SHADER_BUFFER_DESC size; constants->GetDesc(&size);
				uniformSize = size.Size;
				for (UINT n = 0; n < size.Variables; ++n) {
					ID3D11ShaderReflectionVariable *v = constants->GetVariableByIndex(n); D3D11_SHADER_VARIABLE_DESC d; v->GetDesc(&d); D3D11_SHADER_TYPE_DESC type; v->GetType()->GetDesc(&type);
					unsigned start[4] = {}; if (d.DefaultValue) std::memcpy(start, d.DefaultValue, std::min(d.Size, 16u));
					char line[256]; sprintf_s(line, "		{\"%s\", %u, %u, %s, {0x%X, 0x%X, 0x%X, 0x%X}},\n", d.Name, d.StartOffset, d.Size, type.Type == D3D_SVT_FLOAT ? "true" : "false", start[0], start[1], start[2], start[3]);
					uniforms += line;
				}
			}
		}
		if (textureCount > 8 || samplerCount > 8 || storageCount > 4 || p.targets.size() > 4) { printf("%s uses too much\n", p.entry); return 4; }
		std::string targets; for (const char *t : p.targets) targets += std::to_string(Find(t)) + ", ";
		const std::string body = emit(p.entry, code.Get());
		passes += std::string("		{\"") + p.entry + "\", " + (compute ? "{nullptr, 0}" : screen) + ", " + body + ", {" + std::to_string(p.groups[0]) + ", " + std::to_string(p.groups[1]) + ", " + std::to_string(p.groups[2]) +
			"}, {" + targets + "}, " + std::to_string(p.targets.size()) + ", {" + textures + "}, " + std::to_string(textureCount) + ", {" + samplers + "}, " + std::to_string(samplerCount) + ", {" + storages + "}, " + std::to_string(storageCount) + "},\n";
	}

	if (fopen_s(&out, argv[2], "wb")) { printf("cannot write %s\n", argv[2]); return 3; }
	fprintf(out, "// Made by tools/bake from SC4VolumetricClouds.hlsl. Do not edit.\n#pragma once\n#include \"../Baked.h\"\n\nnamespace Baked {\n%s	inline constexpr Texture kTextures[] = {\n", codes.c_str());
	for (const Texture &t : kTextures) fprintf(out, "		{\"%s\", %u, %u, %u, %u, %s, %s},\n", t.name, t.width, t.height, t.depth, (unsigned)t.format, t.target ? "true" : "false", t.storage ? "true" : "false");
	fprintf(out, "	};\n	inline constexpr Sampler kSamplers[] = {\n");
	for (const Sampler &s : kSamplers) fprintf(out, "		{%u, %u, %u, %u},\n", (unsigned)s.filter, (unsigned)s.address, (unsigned)s.address, (unsigned)s.address);
	fprintf(out, "	};\n	inline constexpr Uniform kUniforms[] = {\n%s	};\n	inline constexpr unsigned kUniformSize = %u;\n	inline constexpr Pass kPasses[] = {\n%s	};\n}\n", uniforms.c_str(), uniformSize, passes.c_str());
	fclose(out);
	printf("baked %d shaders, %zu KB\n", count, total / 1024);
	return 0;
}
