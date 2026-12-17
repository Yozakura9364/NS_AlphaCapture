// NS Alpha Capture reads the linear depth from this frame alongside the game RGB.
#include "ReShade.fxh"

uniform bool NSDepthReady < source = "bufready_depth"; >;

// Addon-owned values stay out of presets. Leave them uninitialized so that
// ReShade performance mode keeps them writable instead of baking in constants.
uniform bool NS_FurniturePreview < source = "ns_furniture_preview"; >;
uniform float NS_FurnitureNear < source = "ns_furniture_near"; >;
uniform float NS_FurnitureFar < source = "ns_furniture_far"; >;

texture NS_FurnitureDepth < pooled = false; >
{
	Width = BUFFER_WIDTH;
	Height = BUFFER_HEIGHT;
	Format = R32F;
};

sampler NS_FurnitureDepthSampler
{
	Texture = NS_FurnitureDepth;
	MinFilter = POINT;
	MagFilter = POINT;
	MipFilter = POINT;
};

float NS_FurnitureDepthPS(float4 position : SV_Position, float2 uv : TEXCOORD) : SV_Target
{
	return NSDepthReady ? ReShade::GetLinearizedDepth(uv) : -1.0;
}

void NS_FurniturePreviewVS(uint id : SV_VertexID, out float4 position : SV_Position, out float2 uv : TEXCOORD)
{
	PostProcessVS(id, position, uv);
	// Clip the entire preview triangle when disabled, including on capture frames.
	if (!NS_FurniturePreview)
		position = float4(2.0, 2.0, 0.0, 1.0);
}

float4 NS_FurniturePreviewPS(float4 position : SV_Position, float2 uv : TEXCOORD) : SV_Target
{
	const float d = tex2D(NS_FurnitureDepthSampler, uv).x;
	const float farLimit = NS_FurnitureFar > 0.0 ? NS_FurnitureFar : 0.135;
	const bool keep = d > 0.0 && d < 1.0 && d >= NS_FurnitureNear && d < farLimit;
	const float mask = keep ? 1.0 : 0.0;
	return float4(mask, mask, mask, 1.0);
}

technique NS_FurnitureCapture
<
	ui_label = "NS_FurnitureCapture";
	ui_tooltip = "Enable Generic Depth and place this technique last. Use the NS Alpha Capture addon to preview the furniture mask.";
>
{
	pass CaptureDepth
	{
		VertexShader = PostProcessVS;
		PixelShader = NS_FurnitureDepthPS;
		RenderTarget = NS_FurnitureDepth;
	}

	pass PreviewMask
	{
		VertexShader = NS_FurniturePreviewVS;
		PixelShader = NS_FurniturePreviewPS;
		ClearRenderTargets = false;
	}
}
