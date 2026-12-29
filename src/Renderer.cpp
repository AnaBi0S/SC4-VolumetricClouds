#include "Renderer.h"
#include <algorithm>
#include <cstring>
#include "generated/Shader.h"

using namespace Baked;

namespace {
	constexpr int kBakingRuns = 40;         // the noise takes 32 of them
	constexpr int kBakingPasses = 4;        // they do nothing after that

	DXGI_FORMAT DepthFormat(DXGI_FORMAT format) {
		switch (format) {
		case DXGI_FORMAT_R24G8_TYPELESS: return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
		case DXGI_FORMAT_R32G8X24_TYPELESS: return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
		case DXGI_FORMAT_R32_TYPELESS: return DXGI_FORMAT_R32_FLOAT;
		case DXGI_FORMAT_R16_TYPELESS: return DXGI_FORMAT_R16_UNORM;
		default: return DXGI_FORMAT_UNKNOWN;
		}
	}
}

namespace {
	// Calls row(y, data) for every row of the texture
	template <typename Row> bool ReadTexture(ID3D11DeviceContext* context, ID3D11Texture2D* texture, Row row) {
		Microsoft::WRL::ComPtr<ID3D11Device> device;
		Microsoft::WRL::ComPtr<ID3D11Texture2D> copy;
		D3D11_TEXTURE2D_DESC desc;
		texture->GetDevice(&device);
		texture->GetDesc(&desc);
		if (desc.SampleDesc.Count != 1 || desc.MipLevels != 1 || desc.ArraySize != 1) return false;
		desc.Usage = D3D11_USAGE_STAGING;
		desc.BindFlags = desc.MiscFlags = 0;
		desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		if (FAILED(device->CreateTexture2D(&desc, nullptr, &copy))) return false;
		context->CopyResource(copy.Get(), texture);
		D3D11_MAPPED_SUBRESOURCE map;
		if (FAILED(context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &map))) return false;
		for (UINT y = 0; y < desc.Height; ++y) row(y, static_cast<unsigned char const*>(map.pData) + size_t(y) * map.RowPitch);
		context->Unmap(copy.Get(), 0);
		return true;
	}
}

bool Renderer::ReadShapes(ID3D11DeviceContext* context, std::vector<unsigned char>& shapes) {
	if (!Baked()) return false;
	for (size_t i = 0; i < surfaces.size(); ++i) {
		if (std::strcmp(kTextures[i].name, "Sheet") != 0) continue;
		Ref<ID3D11Texture2D> texture;
		size_t const pitch = size_t(kTextures[i].width) * 2;
		shapes.resize(pitch * kTextures[i].height);
		return SUCCEEDED(surfaces[i].resource.As(&texture)) &&
		       ReadTexture(context, texture.Get(), [&](UINT y, unsigned char const* data) { std::memcpy(&shapes[y * pitch], data, pitch); });
	}
	return false;
}

bool Renderer::ReadGround(ID3D11DeviceContext* context, ID3D11Texture2D* depth, std::vector<unsigned char>& ground) {
	constexpr float kSky = 0.9999f;         // as in the shader
	D3D11_TEXTURE2D_DESC desc;
	depth->GetDesc(&desc);
	if (DepthFormat(desc.Format) == DXGI_FORMAT_UNKNOWN) return false;
	ground.resize(size_t(desc.Width) * desc.Height);
	return ReadTexture(context, depth, [&](UINT y, unsigned char const* data) {
		unsigned char* const out = &ground[size_t(y) * desc.Width];
		auto const words = reinterpret_cast<uint32_t const*>(data);
		auto const floats = reinterpret_cast<float const*>(data);
		for (UINT x = 0; x < desc.Width; ++x) {
			float value;
			switch (desc.Format) {
			case DXGI_FORMAT_R24G8_TYPELESS: value = float(words[x] & 0xFFFFFFu) / 16777215.0f; break;
			case DXGI_FORMAT_R32G8X24_TYPELESS: value = floats[x * 2]; break;
			case DXGI_FORMAT_R32_TYPELESS: value = floats[x]; break;
			default: value = float(reinterpret_cast<uint16_t const*>(data)[x]) / 65535.0f; break;
			}
			out[x] = value < kSky;
		}
	});
}

void Renderer::Defaults() {
	if (!uniforms.empty()) return;
	uniforms.resize(kUniformSize);
	for (Uniform const& u : kUniforms) std::memcpy(&uniforms[u.offset], u.start, (std::min)(u.size, 16u));
}

bool Renderer::Set(char const* name, float const* values, int count) {
	Defaults();
	for (Uniform const& u : kUniforms)
		if (std::strcmp(u.name, name) == 0 && u.isFloat && unsigned(count) * 4 <= u.size) {
			std::memcpy(&uniforms[u.offset], values, size_t(count) * 4);
			return true;
		}
	return false;
}

bool Renderer::Set(char const* name, int value) {
	Defaults();
	for (Uniform const& u : kUniforms)
		if (std::strcmp(u.name, name) == 0 && !u.isFloat && u.size == 4) {
			std::memcpy(&uniforms[u.offset], &value, 4);
			return true;
		}
	return false;
}

bool Renderer::Baked() const { return drawn >= kBakingRuns; }

void Renderer::Release() {
	std::vector<unsigned char> kept;
	kept.swap(uniforms);
	*this = Renderer{};
	uniforms.swap(kept);
}

bool Renderer::Create(Surface& surface, int index, unsigned width, unsigned height) {
	Texture const& t = kTextures[index];
	surface = Surface{};
	surface.width = width;
	surface.height = height;
	auto const format = static_cast<DXGI_FORMAT>(t.format);
	UINT const bind = D3D11_BIND_SHADER_RESOURCE | (t.target ? D3D11_BIND_RENDER_TARGET : 0) | (t.storage ? D3D11_BIND_UNORDERED_ACCESS : 0);
	HRESULT hr;
	if (t.depth) {
		CD3D11_TEXTURE3D_DESC const desc(format, width, height, t.depth, 1, bind);
		Ref<ID3D11Texture3D> texture;
		hr = device->CreateTexture3D(&desc, nullptr, &texture);
		surface.resource = texture;
	} else {
		CD3D11_TEXTURE2D_DESC const desc(format, width, height, 1, 1, bind);
		Ref<ID3D11Texture2D> texture;
		hr = device->CreateTexture2D(&desc, nullptr, &texture);
		surface.resource = texture;
	}
	if (SUCCEEDED(hr)) hr = device->CreateShaderResourceView(surface.resource.Get(), nullptr, &surface.view);
	if (SUCCEEDED(hr) && t.target) hr = device->CreateRenderTargetView(surface.resource.Get(), nullptr, &surface.target);
	if (SUCCEEDED(hr) && t.storage) hr = device->CreateUnorderedAccessView(surface.resource.Get(), nullptr, &surface.storage);
	return SUCCEEDED(hr);
}

bool Renderer::Prepare(ID3D11Device* newDevice, ID3D11DeviceContext1* context) {
	if (device.Get() == newDevice) return true;
	Release();
	Defaults();
	Ref<ID3D11Device1> device1;
	if (FAILED(newDevice->QueryInterface(IID_PPV_ARGS(&device1)))) return Fail("Direct3D 11.1 is missing");
	device = newDevice;

	D3D_FEATURE_LEVEL const level = device->GetFeatureLevel();
	if (level < D3D_FEATURE_LEVEL_11_0) { device.Reset(); return Fail("the graphics card does not support Direct3D 11"); }
	UINT const flags = device->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED ? D3D11_1_CREATE_DEVICE_CONTEXT_STATE_SINGLETHREADED : 0;
	HRESULT hr = device1->CreateDeviceContextState(flags, &level, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device1), nullptr, &state);

	CD3D11_BUFFER_DESC const constantsDesc(kUniformSize, D3D11_BIND_CONSTANT_BUFFER);
	if (SUCCEEDED(hr)) hr = device->CreateBuffer(&constantsDesc, nullptr, &constants);
	CD3D11_RASTERIZER_DESC rasterDesc{CD3D11_DEFAULT()};
	rasterDesc.CullMode = D3D11_CULL_NONE;
	if (SUCCEEDED(hr)) hr = device->CreateRasterizerState(&rasterDesc, &raster);
	CD3D11_DEPTH_STENCIL_DESC depthDesc{CD3D11_DEFAULT()};
	depthDesc.DepthEnable = FALSE;
	if (SUCCEEDED(hr)) hr = device->CreateDepthStencilState(&depthDesc, &noDepth);
	for (Sampler const& s : kSamplers) {
		CD3D11_SAMPLER_DESC desc{CD3D11_DEFAULT()};
		desc.Filter = static_cast<D3D11_FILTER>(s.filter);
		desc.AddressU = static_cast<D3D11_TEXTURE_ADDRESS_MODE>(s.u);
		desc.AddressV = static_cast<D3D11_TEXTURE_ADDRESS_MODE>(s.v);
		desc.AddressW = static_cast<D3D11_TEXTURE_ADDRESS_MODE>(s.w);
		if (SUCCEEDED(hr)) hr = device->CreateSamplerState(&desc, &samplers.emplace_back());
	}
	for (Pass const& p : kPasses) {
		auto& vertex = vertexShaders.emplace_back();
		auto& pixel = pixelShaders.emplace_back();
		auto& compute = computeShaders.emplace_back();
		if (FAILED(hr)) break;
		if (!p.vertex.data) hr = device->CreateComputeShader(p.pixel.data, p.pixel.size, nullptr, &compute);
		else {
			hr = device->CreateVertexShader(p.vertex.data, p.vertex.size, nullptr, &vertex);
			if (SUCCEEDED(hr)) hr = device->CreatePixelShader(p.pixel.data, p.pixel.size, nullptr, &pixel);
		}
	}
	bool created = SUCCEEDED(hr);
	surfaces.resize(std::size(kTextures));
	for (size_t i = 0; i < surfaces.size() && created; ++i)
		if (kTextures[i].width) created = Create(surfaces[i], int(i), kTextures[i].width, kTextures[i].height);
	if (!created) {
		Release();
		return Fail("the card refused a shader or a texture");
	}
	// The counter that runs the baking has to start from 0
	float const zero[4]{};
	for (Surface const& s : surfaces)
		if (s.target) context->ClearRenderTargetView(s.target.Get(), zero);

	CD3D11_QUERY_DESC const disjoint(D3D11_QUERY_TIMESTAMP_DISJOINT), stamp(D3D11_QUERY_TIMESTAMP);
	for (Timer& t : timers)
		if (FAILED(device->CreateQuery(&disjoint, &t.disjoint)) || FAILED(device->CreateQuery(&stamp, &t.begin)) ||
		    FAILED(device->CreateQuery(&stamp, &t.end))) t = Timer{};
	return true;
}

bool Renderer::Resize(ID3D11DeviceContext1* context, ID3D11Texture2D* picture, DXGI_FORMAT format) {
	D3D11_TEXTURE2D_DESC desc;
	picture->GetDesc(&desc);
	if (scene.width == desc.Width && scene.height == desc.Height) return true;
	if (desc.SampleDesc.Count != 1 || desc.ArraySize != 1 || desc.Width < 2 || desc.Height < 2) return Fail("unknown kind of picture");
	scene = Surface{};
	desc.MipLevels = 1;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	desc.CPUAccessFlags = desc.MiscFlags = 0;
	Ref<ID3D11Texture2D> copy;
	CD3D11_SHADER_RESOURCE_VIEW_DESC const view(D3D11_SRV_DIMENSION_TEXTURE2D, format, 0, 1);
	if (FAILED(device->CreateTexture2D(&desc, nullptr, &copy)) || FAILED(device->CreateShaderResourceView(copy.Get(), &view, &scene.view)))
		return Fail("no copy of the picture");
	scene.resource = copy;
	float const zero[4]{};
	for (size_t i = 0; i < surfaces.size(); ++i)
		if (!kTextures[i].width) {
			if (!Create(surfaces[i], int(i), desc.Width / 2, desc.Height / 2)) return Fail("no texture of half the size");
			context->ClearRenderTargetView(surfaces[i].target.Get(), zero);
		}
	float const texel[2]{1.0f / float(desc.Width / 2), 1.0f / float(desc.Height / 2)};
	Set("fLowTexel", texel, 2);
	scene.width = desc.Width;       // last, so that a failure is tried again
	scene.height = desc.Height;
	return true;
}

bool Renderer::ReadTimer(ID3D11DeviceContext1* context, Timer& t) {
	if (!t.running) return true;
	D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock{};
	UINT64 begin = 0, end = 0;
	// Never waits. Dropping late results would leave only the quick frames, so the timer stays busy instead.
	bool const known = context->GetData(t.disjoint.Get(), &clock, sizeof(clock), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK &&
	                   context->GetData(t.begin.Get(), &begin, sizeof(begin), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK &&
	                   context->GetData(t.end.Get(), &end, sizeof(end), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK;
	if (!known) return false;
	t.running = false;
	if (clock.Disjoint || !clock.Frequency || drawn < kBakingRuns) return true;
	float const now = float(double(end - begin) * 1000.0 / double(clock.Frequency));
	milliseconds += (now - milliseconds) * (milliseconds > 0.0f ? 0.05f : 1.0f);
	return true;
}

void Renderer::Passes(ID3D11DeviceContext1* context, ID3D11RenderTargetView* picture) {
	ID3D11Buffer* const buffer = constants.Get();
	for (size_t n = drawn < kBakingRuns ? 0 : kBakingPasses; n < std::size(kPasses); ++n) {
		Pass const& p = kPasses[n];
		bool const compute = !p.vertex.data;
		// Nothing may be read and written at once
		context->ClearState();
		ID3D11RenderTargetView* targets[4]{picture};
		unsigned width = scene.width, height = scene.height;
		for (int i = 0; i < p.targetCount; ++i) {
			Surface const& s = surfaces[size_t(p.targets[i])];
			targets[i] = s.target.Get();
			width = s.width;
			height = s.height;
		}
		for (int i = 0; i < p.textureCount; ++i) {
			int const index = p.textures[i].index;
			ID3D11ShaderResourceView* const view = index == kScreen ? scene.view.Get() : index == kDepth ? depthView.Get() : surfaces[size_t(index)].view.Get();
			if (compute) context->CSSetShaderResources(p.textures[i].slot, 1, &view);
			else context->PSSetShaderResources(p.textures[i].slot, 1, &view);
		}
		for (int i = 0; i < p.samplerCount; ++i) {
			ID3D11SamplerState* const sampler = samplers[size_t(p.samplers[i].index)].Get();
			if (compute) context->CSSetSamplers(p.samplers[i].slot, 1, &sampler);
			else context->PSSetSamplers(p.samplers[i].slot, 1, &sampler);
		}
		if (compute) {
			for (int i = 0; i < p.storageCount; ++i)
				context->CSSetUnorderedAccessViews(p.storages[i].slot, 1, surfaces[size_t(p.storages[i].index)].storage.GetAddressOf(), nullptr);
			context->CSSetConstantBuffers(0, 1, &buffer);
			context->CSSetShader(computeShaders[n].Get(), nullptr, 0);
			context->Dispatch(p.groups[0], p.groups[1], p.groups[2]);
			continue;
		}
		context->OMSetRenderTargets(UINT((std::max)(p.targetCount, 1)), targets, nullptr);
		context->OMSetDepthStencilState(noDepth.Get(), 0);
		context->RSSetState(raster.Get());
		CD3D11_VIEWPORT const viewport(0.0f, 0.0f, float(width), float(height));
		context->RSSetViewports(1, &viewport);
		context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		context->VSSetConstantBuffers(0, 1, &buffer);
		context->PSSetConstantBuffers(0, 1, &buffer);
		context->VSSetShader(vertexShaders[n].Get(), nullptr, 0);
		context->PSSetShader(pixelShaders[n].Get(), nullptr, 0);
		context->Draw(3, 0);
	}
	context->ClearState();
}

bool Renderer::Draw(ID3D11Device* newDevice, ID3D11DeviceContext* anyContext, ID3D11RenderTargetView* picture, ID3D11Texture2D* depth) {
	Ref<ID3D11DeviceContext1> context;
	if (FAILED(anyContext->QueryInterface(IID_PPV_ARGS(&context)))) return Fail("Direct3D 11.1 is missing");
	if (!Prepare(newDevice, context.Get())) return false;

	Ref<ID3D11Resource> resource;
	Ref<ID3D11Texture2D> texture;
	picture->GetResource(&resource);
	D3D11_RENDER_TARGET_VIEW_DESC pictureDesc;
	picture->GetDesc(&pictureDesc);
	if (FAILED(resource.As(&texture)) || pictureDesc.ViewDimension != D3D11_RTV_DIMENSION_TEXTURE2D) return Fail("unknown kind of picture");
	if (!Resize(context.Get(), texture.Get(), pictureDesc.Format)) return false;
	if (depthTexture.Get() != depth) {
		depthTexture.Reset();
		depthView.Reset();
		D3D11_TEXTURE2D_DESC desc;
		depth->GetDesc(&desc);
		CD3D11_SHADER_RESOURCE_VIEW_DESC const view(D3D11_SRV_DIMENSION_TEXTURE2D, DepthFormat(desc.Format), 0, 1);
		if (view.Format == DXGI_FORMAT_UNKNOWN || desc.SampleDesc.Count != 1 || !(desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) ||
		    desc.Width != scene.width || desc.Height != scene.height || FAILED(device->CreateShaderResourceView(depth, &view, &depthView)))
			return Fail("the depth cannot be read");
		depthTexture = depth;
	}

	Timer& t = timers[timer];
	bool const measure = ReadTimer(context.Get(), t) && t.end;

	Ref<ID3DDeviceContextState> theirs;
	context->SwapDeviceContextState(state.Get(), &theirs);
	context->ClearState();
	if (measure) {
		context->Begin(t.disjoint.Get());
		context->End(t.begin.Get());
	}
	context->UpdateSubresource(constants.Get(), 0, nullptr, uniforms.data(), 0, 0);
	context->CopyResource(scene.resource.Get(), texture.Get());
	Passes(context.Get(), picture);
	if (measure) {
		context->End(t.end.Get());
		context->End(t.disjoint.Get());
		t.running = true;
		timer = (timer + 1) % int(std::size(timers));
	}
	context->SwapDeviceContextState(theirs.Get(), nullptr);
	if (drawn < kBakingRuns) ++drawn;
	return true;
}
