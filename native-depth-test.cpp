#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "native_depth.hpp"
#include <cstdio>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "depth check %d: %s\n", __LINE__, #expr); return 1; } } while(false)

int main() {
	using namespace ns_capture;
	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11DeviceContext> ctx;
	CHECK(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
		D3D11_SDK_VERSION, &device, nullptr, &ctx)));
	for (auto format : {DXGI_FORMAT_D16_UNORM, DXGI_FORMAT_D24_UNORM_S8_UINT,
		DXGI_FORMAT_D32_FLOAT, DXGI_FORMAT_D32_FLOAT_S8X24_UINT}) {
		D3D11_TEXTURE2D_DESC d{};
		d.Width = 7;
		d.Height = 3;
		d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
		d.Format = format;
		d.BindFlags = D3D11_BIND_DEPTH_STENCIL;
		ComPtr<ID3D11Texture2D> texture;
		ComPtr<ID3D11DepthStencilView> dsv;
		CHECK(SUCCEEDED(device->CreateTexture2D(&d, nullptr, &texture)));
		CHECK(SUCCEEDED(device->CreateDepthStencilView(texture.Get(), nullptr, &dsv)));
		ctx->OMSetRenderTargets(0, nullptr, dsv.Get());
		for (bool reversed : {false, true}) {
			D3D11_DEPTH_STENCIL_DESC test{};
			test.DepthEnable = TRUE;
			test.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
			test.DepthFunc = reversed ? D3D11_COMPARISON_GREATER_EQUAL : D3D11_COMPARISON_LESS;
			ComPtr<ID3D11DepthStencilState> state;
			CHECK(SUCCEEDED(device->CreateDepthStencilState(&test, &state)));
			ctx->OMSetDepthStencilState(state.Get(), 0);
			const auto flags = D3D11_CLEAR_DEPTH | ((format == DXGI_FORMAT_D24_UNORM_S8_UINT ||
				format == DXGI_FORMAT_D32_FLOAT_S8X24_UINT) ? D3D11_CLEAR_STENCIL : 0);
			ctx->ClearDepthStencilView(dsv.Get(), flags, reversed ? 0.25f : 0.75f, 0xa5);
			depth_frame frame;
			std::vector<float> result;
			frame.begin(7, 3);
			frame.before_clear(ctx.Get(), dsv.Get());
			CHECK(!frame.read(7, 3, result));
			frame.begin(14, 6);
			frame.draw(ctx.Get(), 900);
			CHECK(frame.read(14, 6, result) && result.size() == 84);
			for (float v : result)
				CHECK(std::abs(v - 0.75f / 250.75f) < 0.000001f);
			CHECK(!frame.read(7, 3, result) && result.empty());
			frame.begin(7, 3);
			frame.draw(ctx.Get(), 900);
			frame.before_clear(ctx.Get(), dsv.Get());
			ctx->ClearDepthStencilView(dsv.Get(), flags, 0.5f, 0);
			frame.draw(ctx.Get(), 6);
			CHECK(frame.read(7, 3, result) && result.size() == 21);
			CHECK(std::abs(result.back() - 0.75f / 250.75f) < 0.000001f);
			frame.begin(7, 7);
			frame.draw(ctx.Get(), 900);
			CHECK(!frame.read(7, 7, result));
		}
	}
	CHECK(linear_depth(1.0f, true) == 0.0f && linear_depth(0.0f, true) == 1.0f);
	std::puts("DX11 WARP native depth tests OK (4 DSV formats, both directions, clear and scale)");
}
