// "Resolution Scale": the finished scene without the HUD (t0) and its depth (t1) into targets of the unscaled size, where the
// HUD is drawn. The title keeps its depth buffer there, so the depth goes along (nearest pixel).

#include "r3_resample.hlsli"

Texture2D<float4> r3Scene : register(t0);
Texture2D<float> r3Depth : register(t1);

cbuffer R3ScaleScene : register(b0, space1) {
    float4 r3Map;  // scene pixel = target pixel * xy + zw
};

struct R3ScaleOut {
    float4 color : SV_Target;
    float depth : SV_Depth;
};

R3ScaleOut PSMain(float4 pos : SV_Position) {
    uint w, h;
    r3Scene.GetDimensions(w, h);
    const int2 size = int2(w, h);
    const float2 center = pos.xy * r3Map.xy + r3Map.zw;
    R3ScaleOut o;
    o.color = float4(r3Map.x > 1.0 ? R3Average(r3Scene, size, center, r3Map.xy) : R3Bilinear(r3Scene, size, center), 1);
    o.depth = r3Depth.Load(int3(clamp(int2(floor(center)), int2(0, 0), size - 1), 0));
    return o;
}
