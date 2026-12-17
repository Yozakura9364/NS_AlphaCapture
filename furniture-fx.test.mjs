import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import test from 'node:test'

const fx = readFileSync(new URL('./NS_FurnitureCapture.fx', import.meta.url), 'utf8')
  .replace(/\/\/.*/g, '').replace(/\s+/g, ' ')

test('furniture exposes its own full-sized linear depth target and flags missing depth', () => {
  assert.match(fx, /#include "ReShade\.fxh"/)
  assert.match(fx, /uniform bool NSDepthReady < source = "bufready_depth"; >;/)
  assert.match(fx, /texture NS_FurnitureDepth < pooled = false; > \{ Width = BUFFER_WIDTH; Height = BUFFER_HEIGHT; Format = R32F; \};/)
  assert.match(fx, /return NSDepthReady \? ReShade::GetLinearizedDepth\(uv\) : -1\.0;/)
  assert.match(fx, /technique NS_FurnitureCapture .*pass CaptureDepth \{ VertexShader = PostProcessVS; PixelShader = NS_FurnitureDepthPS; RenderTarget = NS_FurnitureDepth; \} pass PreviewMask/)
  assert.doesNotMatch(fx, /enabled_in_screenshot\s*=\s*false/)
})

test('addon controls remain writable in performance mode and preview skips the back buffer when off', () => {
  for (const [type, name] of [['bool', 'Preview'], ['float', 'Near'], ['float', 'Far']]) {
    const source = 'ns_furniture_' + name.toLowerCase()
    assert.ok(fx.includes('uniform ' + type + ' NS_Furniture' + name + ' < source = "' + source + '"; >;'))
  }
  assert.match(fx, /if \(!NS_FurniturePreview\) position = float4\(2\.0, 2\.0, 0\.0, 1\.0\);/)
  assert.match(fx, /pass PreviewMask \{ VertexShader = NS_FurniturePreviewVS; PixelShader = NS_FurniturePreviewPS; ClearRenderTargets = false; \}/)
  assert.doesNotMatch(fx, /ReShade::BackBuffer|:\s*COLOR\b/)
})

test('mask samples the exported depth with exact near-inclusive and far-exclusive edges', () => {
  assert.match(fx, /sampler NS_FurnitureDepthSampler \{ Texture = NS_FurnitureDepth; MinFilter = POINT; MagFilter = POINT;/)
  assert.match(fx, /float d = tex2D\(NS_FurnitureDepthSampler, uv\)\.x;/)
  assert.match(fx, /float farLimit = NS_FurnitureFar > 0\.0 \? NS_FurnitureFar : 0\.135;/)
  assert.match(fx, /bool keep = d > 0\.0 && d < 1\.0 && d >= NS_FurnitureNear && d < farLimit;/)
  assert.match(fx, /float mask = keep \? 1\.0 : 0\.0; return float4\(mask, mask, mask, 1\.0\);/)
})
