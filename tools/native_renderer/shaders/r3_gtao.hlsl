// Ambient occlusion of the scene: XeGTAO (Intel, MIT, third_party/xegtao) on the scene depth. The title has no G-buffer,
// so the normals are made from the depth as well. Passes (ambient_occlusion.h):
//   DepthCS                               scene depth (t0) -> view depth with 5 levels (u2-u6)
//   MainMediumCS, MainHighCS, MainUltraCS view depth (t0) -> occlusion (u2), edges (u3)
//   DenoiseCS, DenoiseLastCS              occlusion (t0), edges (t1) -> occlusion (u2)
//   ApplyVS/ApplyPS                       occlusion (t0), view depth (t1) -> factor (blended: scene * factor)
// They cover the whole scene target. The bars around the picture have depth 1 and the last pass leaves them out.

// 32-bit floats: normals made from a 16-bit depth show as stripes on flat walls.
#define XE_GTAO_USE_HALF_FLOAT_PRECISION 0
#define XE_GTAO_FP32_DEPTHS
#define XE_GTAO_GENERATE_NORMALS_INPLACE
#define VA_SATURATE saturate  // from vaShared.hlsl of the sample that XeGTAO comes with
#include "third_party/xegtao/XeGTAO.h"

cbuffer R3Gtao : register(b0) {  // AmbientOcclusion::Consts
    GTAOConstants r3Gtao;
    float4 r3Fog;  // fogParam of the title: x > 0 = on, y = start, z = end (view depth)
    float4 r3Apply;  // x = exponent of the factor
};

#include "third_party/xegtao/XeGTAO.hlsli"

SamplerState r3Point : register(s7);  // nearest, clamp
Texture2D<float> r3DepthT0 : register(t0);
Texture2D<uint> r3TermT0 : register(t0);
Texture2D<float> r3EdgesT1 : register(t1);
Texture2D<float> r3DepthT1 : register(t1);
RWTexture2D<float> r3Depth0 : register(u2);
RWTexture2D<float> r3Depth1 : register(u3);
RWTexture2D<float> r3Depth2 : register(u4);
RWTexture2D<float> r3Depth3 : register(u5);
RWTexture2D<float> r3Depth4 : register(u6);
RWTexture2D<uint> r3TermOut : register(u2);
RWTexture2D<unorm float> r3EdgesOut : register(u3);

// The same noise in every frame (NoiseIndex 0 in XeGTAO): there is no temporal anti-aliasing here that would average it.
float2 R3Noise(uint2 p) {
    const uint index = HilbertIndex(p.x % XE_HILBERT_WIDTH, p.y % XE_HILBERT_WIDTH);
    return frac(0.5 + index * float2(0.75487766624669276005, 0.5698402909980532659114));
}

[numthreads(8, 8, 1)]
void DepthCS(uint2 id : SV_DispatchThreadID, uint2 group : SV_GroupThreadID) {
    XeGTAO_PrefilterDepths16x16(id, group, r3Gtao, r3DepthT0, r3Point, r3Depth0, r3Depth1, r3Depth2, r3Depth3, r3Depth4);
}

void R3Main(uint2 p, float slices, float steps) {
    // The normal given here is replaced inside (XE_GTAO_GENERATE_NORMALS_INPLACE).
    XeGTAO_MainPass(p, slices, steps, R3Noise(p), float3(0, 0, -1), r3Gtao, r3DepthT0, r3Point, r3TermOut, r3EdgesOut);
}

[numthreads(8, 8, 1)]
void MainMediumCS(uint2 p : SV_DispatchThreadID) { R3Main(p, 2, 2); }

[numthreads(8, 8, 1)]
void MainHighCS(uint2 p : SV_DispatchThreadID) { R3Main(p, 3, 3); }

[numthreads(8, 8, 1)]
void MainUltraCS(uint2 p : SV_DispatchThreadID) { R3Main(p, 9, 3); }

[numthreads(8, 8, 1)]
void DenoiseCS(uint2 id : SV_DispatchThreadID) {
    XeGTAO_Denoise(id * uint2(2, 1), r3Gtao, r3TermT0, r3EdgesT1, r3Point, r3TermOut, false);
}

[numthreads(8, 8, 1)]
void DenoiseLastCS(uint2 id : SV_DispatchThreadID) {
    XeGTAO_Denoise(id * uint2(2, 1), r3Gtao, r3TermT0, r3EdgesT1, r3Point, r3TermOut, true);
}

float4 ApplyVS(uint vid : SV_VertexID) : SV_Position {
    const float2 uv = float2((vid << 1) & 2, vid & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float4 ApplyPS(float4 pos : SV_Position) : SV_Target {
    const int3 p = int3(pos.xy, 0);
    const float term = r3TermT0.Load(p) / 255.0;
    // Where the title fades to the color of the fog, the occlusion fades with it.
    const float fog = r3Fog.x > 0 ? saturate((r3Fog.z - r3DepthT1.Load(p)) / max(r3Fog.z - r3Fog.y, 1e-3)) : 1.0;
    return float4(lerp(1.0, pow(saturate(term), r3Apply.x), fog).xxx, 1.0);
}
