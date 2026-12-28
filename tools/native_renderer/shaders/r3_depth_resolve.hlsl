// With MSAA: the depth of the scene for the passes that read it (shadows, ambient occlusion, soft particles). An average of
// the samples would be a depth where nothing is, so this takes the first sample of each pixel.

Texture2DMS<float> r3Depth : register(t0);

float PSMain(float4 pos : SV_Position) : SV_Depth {
    return r3Depth.Load(int2(pos.xy), 0);
}
