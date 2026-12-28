// The picture under the HUD (Renderer::SaveUnderHud). Without anti-aliasing the HUD is drawn over the only picture of the
// scene, but the title may want the picture without the HUD in its next frame. Only the pixels that the HUD is going to
// cover are kept: SavePS runs with the triangles and the vertex shaders of the HUD. RestorePS puts them back.
#include "shaders/r3_common.hlsli"

Texture2D<float4> r3Picture : register(t0);  // SavePS: the scene, RestorePS: the pixels that were kept

float4 SavePS(R3V2P i) : SV_Target {
    const float4 c = r3Picture.Load(int3(i.pos.xy, 0));
    return float4(c.rgb, max(c.a, 1.0 / 255.0));  // alpha 0 = not kept
}

float4 RestorePS(float4 pos : SV_Position) : SV_Target {
    const float4 c = r3Picture.Load(int3(pos.xy, 0));
    clip(c.a - 0.5 / 255.0);
    return c;
}
