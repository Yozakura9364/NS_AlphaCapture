#pragma once
#include "capture_profiles.hpp"
#include <d3d11.h>
#include <wrl/client.h>
#include <unordered_map>

namespace ns_capture {
using Microsoft::WRL::ComPtr;

inline float unpack_depth(const uint8_t *p, DXGI_FORMAT format) {
	if (format == DXGI_FORMAT_D16_UNORM) {
		uint16_t v;
		std::memcpy(&v, p, 2);
		return v / 65535.0f;
	}
	if (format == DXGI_FORMAT_D24_UNORM_S8_UINT) {
		uint32_t v;
		std::memcpy(&v, p, 4);
		return (v & 0xffffffu) / 16777215.0f;
	}
	float v;
	std::memcpy(&v, p, 4);
	return v;
}

inline float linear_depth(float raw, bool reversed) {
	if (!(raw >= 0 && raw <= 1))
		return -1;
	const float distance = reversed ? 1.0f - raw : raw;
	const float inverse = reversed ? raw : 1.0f - raw;
	return distance / (1.0f + 999.0f * inverse);
}

// One frame only. Rank depth-writing passes, separating successive users of
// a surface at clears. Copy into a private staging resource before a clear,
// but do not block on Map until the final winner is known.
class depth_frame {
	struct candidate {
		ComPtr<ID3D11Texture2D> texture;
		DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
		UINT width = 0, height = 0;
		uint64_t score = 0;
		int direction = 0;
	};
	std::unordered_map<ID3D11Resource *, candidate> surfaces;
	ComPtr<ID3D11DeviceContext> context;
	ComPtr<ID3D11Texture2D> staging;
	candidate best;
	UINT width = 0, height = 0;

	void snapshot(const candidate &surface) {
		if (surface.score <= best.score)
			return;
		D3D11_TEXTURE2D_DESC desc{};
		surface.texture->GetDesc(&desc);
		desc.BindFlags = desc.MiscFlags = 0;
		desc.Usage = D3D11_USAGE_STAGING;
		desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		switch (surface.format) {
		case DXGI_FORMAT_D32_FLOAT: desc.Format = DXGI_FORMAT_R32_TYPELESS; break;
		case DXGI_FORMAT_D32_FLOAT_S8X24_UINT: desc.Format = DXGI_FORMAT_R32G8X24_TYPELESS; break;
		case DXGI_FORMAT_D24_UNORM_S8_UINT: desc.Format = DXGI_FORMAT_R24G8_TYPELESS; break;
		case DXGI_FORMAT_D16_UNORM: desc.Format = DXGI_FORMAT_R16_TYPELESS; break;
		default: return;
		}
		ComPtr<ID3D11Device> device;
		context->GetDevice(&device);
		ComPtr<ID3D11Texture2D> copy;
		if (FAILED(device->CreateTexture2D(&desc, nullptr, &copy)))
			return;
		context->CopyResource(copy.Get(), surface.texture.Get());
		staging = std::move(copy);
		best = surface;
	}

public:
	bool active() const { return width != 0 && height != 0; }
	void begin(UINT w, UINT h) {
		*this = {};
		width = w;
		height = h;
	}
	void draw(ID3D11DeviceContext *ctx, UINT count) {
		if (!active() || !ctx || count < 3 || ctx->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE ||
			(context && context.Get() != ctx))
			return;
		ComPtr<ID3D11DepthStencilView> dsv;
		ctx->OMGetRenderTargets(0, nullptr, &dsv);
		if (!dsv)
			return;
		D3D11_DEPTH_STENCIL_VIEW_DESC view{};
		dsv->GetDesc(&view);
		if (view.ViewDimension != D3D11_DSV_DIMENSION_TEXTURE2D || (view.Flags & D3D11_DSV_READ_ONLY_DEPTH))
			return;
		ComPtr<ID3D11DepthStencilState> state;
		ctx->OMGetDepthStencilState(&state, nullptr);
		D3D11_DEPTH_STENCIL_DESC test{};
		if (state) {
			state->GetDesc(&test);
			if (!test.DepthEnable || test.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ZERO)
				return;
		} else {
			test.DepthFunc = D3D11_COMPARISON_LESS;
		}
		ComPtr<ID3D11Resource> resource;
		dsv->GetResource(&resource);
		auto &surface = surfaces[resource.Get()];
		if (!surface.texture) {
			if (FAILED(resource.As(&surface.texture)))
				return;
			D3D11_TEXTURE2D_DESC desc{};
			surface.texture->GetDesc(&desc);
			const double scale = double(desc.Width) / width;
			const double aspect = scale * height / desc.Height;
			// Accept internal render scaling, but reject shadow atlases and thumbnails.
			if (desc.SampleDesc.Count != 1 || desc.ArraySize != 1 || desc.MipLevels != 1 ||
				scale < 0.4 || scale > 2.0 || std::abs(aspect - 1) > 0.03)
				return;
			surface.format = view.Format;
			surface.width = desc.Width;
			surface.height = desc.Height;
		}
		if (!surface.width)
			return;
		if (!context)
			context = ctx;
		if (test.DepthFunc == D3D11_COMPARISON_GREATER_EQUAL || test.DepthFunc == D3D11_COMPARISON_GREATER)
			++surface.direction;
		if (test.DepthFunc == D3D11_COMPARISON_LESS_EQUAL || test.DepthFunc == D3D11_COMPARISON_LESS)
			--surface.direction;
		surface.score += 256u + std::min(count, 8192u);
	}
	void before_clear(ID3D11DeviceContext *ctx, ID3D11DepthStencilView *view) {
		if (!active() || !view || !context || ctx != context.Get())
			return;
		ComPtr<ID3D11Resource> resource;
		view->GetResource(&resource);
		const auto it = surfaces.find(resource.Get());
		if (it == surfaces.end() || !it->second.score)
			return;
		snapshot(it->second);
		it->second.score = 0;
		it->second.direction = 0;
	}
	bool read(UINT output_width, UINT output_height, std::vector<float> &depth) {
		depth.clear();
		if (!active() || !output_width || !output_height)
			return false;
		for (const auto &entry : surfaces)
			snapshot(entry.second);
		width = height = 0;
		surfaces.clear();
		if (!staging || !context)
			return false;
		depth.resize(size_t(output_width) * output_height);
		D3D11_MAPPED_SUBRESOURCE mapped{};
		if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
			depth.clear();
			return false;
		}
		const UINT step = best.format == DXGI_FORMAT_D16_UNORM ? 2 :
			best.format == DXGI_FORMAT_D32_FLOAT_S8X24_UINT ? 8 : 4;
		const bool valid = mapped.pData && mapped.RowPitch >= best.width * step;
		if (valid) {
			for (UINT y = 0; y < output_height; ++y) {
				const auto sy = (2 * y + 1) * best.height / (2 * output_height);
				const auto row = static_cast<const uint8_t *>(mapped.pData) + size_t(sy) * mapped.RowPitch;
				for (UINT x = 0; x < output_width; ++x) {
					const auto sx = (2 * x + 1) * best.width / (2 * output_width);
					const auto raw = unpack_depth(row + size_t(sx) * step, best.format);
					depth[size_t(y) * output_width + x] = linear_depth(raw, best.direction >= 0);
				}
			}
		}
		context->Unmap(staging.Get(), 0);
		*this = {};
		if (!valid)
			depth.clear();
		return valid;
	}
};
} // namespace ns_capture
