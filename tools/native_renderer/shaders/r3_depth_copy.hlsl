// Copy of the scene depth for soft particles (C_NOOV_SOFT.psh, sampler 1). On the Xbox 360 the title gets the depth as
// an 8:8:8:8 texture and puts it together from 24 bits. The D32 depth of the scene is written here in the same layout
// (a = high byte, r = middle, g = low), so the converted shader works unchanged. The texture has the size of the scene;
// r3Rect is the rectangle of the picture in it (x, y = origin, z, w = scale from a pixel of the copy to a pixel of the
// depth).

Texture2D<float> r3Depth : register(t0);

cbuffer R3DepthCopy : register(b0, space1) {
    float4 r3Rect;
};

struct R3CopyV2P {
    float4 pos : SV_Position;
};

R3CopyV2P VSMain(uint vid : SV_VertexID) {
    R3CopyV2P o;
    float2 uv = float2((vid << 1) & 2, vid & 2);
    o.pos = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}

float4 PSMain(R3CopyV2P i) : SV_Target {
    const int2 p = int2(r3Rect.xy + floor(i.pos.xy) * r3Rect.zw);
    // At most 0xFFFF00: an empty background (depth 1.0) as 0xFFFFFF decodes to 1.0000001 after rounding, the inverse
    // projection then gives a negative view depth and clip() drops the particle (waves and smoke in front of the sky).
    // 0xFFFFFE decodes to exactly 1.0, a division by zero. 0xFFFF00 is about 16000 units away.
    const uint v = min(uint(saturate(r3Depth.Load(int3(p, 0))) * 16777215.0 + 0.5), 16776960u);  // 0xFFFF00
    return float4(float((v >> 8) & 255u), float(v & 255u), 0.0, float((v >> 16) & 255u)) / 255.0;
}
