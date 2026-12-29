#pragma once
#include <d3d11_1.h>
#include <wrl/client.h>
#include <vector>

// Draws the baked effect over the game's picture. Leaves the state of the context as it was,
// because the graphics driver of the game remembers what it has set.
class Renderer {
public:
	bool Set(char const* uniform, float const* values, int count);
	bool Set(char const* uniform, float value) { return Set(uniform, &value, 1); }
	bool Set(char const* uniform, int value);

	// The picture must be a view of a plain 2D texture, the depth linear and readable by shaders.
	bool Draw(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11RenderTargetView* picture, ID3D11Texture2D* depth);
	void Release();

	// Both wait for the graphics card, so they are not for every frame.
	// Shapes: pairs of body and top, as in tSheet. Ground: 1 where the city is, 0 where there is nothing behind.
	bool ReadShapes(ID3D11DeviceContext* context, std::vector<unsigned char>& shapes);
	static bool ReadGround(ID3D11DeviceContext* context, ID3D11Texture2D* depth, std::vector<unsigned char>& ground);

	bool Baked() const;                     // the noise is ready
	char const* Error() const { return error; }     // of the last failed Draw
	float Milliseconds() const { return milliseconds; }     // of the graphics card, smoothed; 0 = not known yet

private:
	template <typename T> using Ref = Microsoft::WRL::ComPtr<T>;
	struct Surface {
		Ref<ID3D11Resource> resource;
		Ref<ID3D11ShaderResourceView> view;
		Ref<ID3D11RenderTargetView> target;
		Ref<ID3D11UnorderedAccessView> storage;
		unsigned width = 0, height = 0;
	};
	struct Timer {
		Ref<ID3D11Query> disjoint, begin, end;
		bool running = false;
	};

	std::vector<unsigned char> uniforms;
	Ref<ID3D11Device> device;
	Ref<ID3DDeviceContextState> state;
	Ref<ID3D11Buffer> constants;
	Ref<ID3D11RasterizerState> raster;
	Ref<ID3D11DepthStencilState> noDepth;
	std::vector<Ref<ID3D11SamplerState>> samplers;
	std::vector<Ref<ID3D11VertexShader>> vertexShaders;
	std::vector<Ref<ID3D11PixelShader>> pixelShaders;
	std::vector<Ref<ID3D11ComputeShader>> computeShaders;
	std::vector<Surface> surfaces;
	Surface scene;                          // copy of the picture, to read from
	Ref<ID3D11Texture2D> depthTexture;      // of the game
	Ref<ID3D11ShaderResourceView> depthView;
	Timer timers[4];
	int timer = 0;
	int drawn = 0;                          // the first runs bake the noise
	float milliseconds = 0.0f;
	char const* error = "";

	bool Fail(char const* what) { error = what; return false; }
	void Defaults();
	bool Prepare(ID3D11Device* device, ID3D11DeviceContext1* context);
	bool Resize(ID3D11DeviceContext1* context, ID3D11Texture2D* picture, DXGI_FORMAT format);
	bool Create(Surface& surface, int index, unsigned width, unsigned height);
	void Passes(ID3D11DeviceContext1* context, ID3D11RenderTargetView* picture);
	bool ReadTimer(ID3D11DeviceContext1* context, Timer& t);     // false = still running
};
