// Reads a picture at another size, with Load. `center` = position in pixels of the source, `step` = source pixels per
// target pixel.

float3 R3Bilinear(Texture2D<float4> tex, int2 size, float2 center) {
    const float2 p = center - 0.5;  // texel centers are whole numbers
    const float2 f = frac(p);
    const int2 a = clamp(int2(floor(p)), int2(0, 0), size - 1);
    const int2 b = min(a + 1, size - 1);
    const float3 c00 = tex.Load(int3(a.x, a.y, 0)).rgb, c10 = tex.Load(int3(b.x, a.y, 0)).rgb;
    const float3 c01 = tex.Load(int3(a.x, b.y, 0)).rgb, c11 = tex.Load(int3(b.x, b.y, 0)).rgb;
    return lerp(lerp(c00, c10, f.x), lerp(c01, c11, f.x), f.y);
}

// The average of everything under the target pixel, for step > 1.
float3 R3Average(Texture2D<float4> tex, int2 size, float2 center, float2 step) {
    const float2 lo = center - step * 0.5, hi = center + step * 0.5;
    float4 sum = 0;
    for (int y = int(floor(lo.y)); float(y) < hi.y; ++y) {
        for (int x = int(floor(lo.x)); float(x) < hi.x; ++x) {
            const float2 cover = min(hi, float2(x, y) + 1) - max(lo, float2(x, y));  // at the edges only a part of the pixel
            const float weight = saturate(cover.x) * saturate(cover.y);
            sum += float4(tex.Load(int3(clamp(int2(x, y), int2(0, 0), size - 1), 0)).rgb, 1) * weight;
        }
    }
    return sum.rgb / max(sum.a, 1e-6);
}
