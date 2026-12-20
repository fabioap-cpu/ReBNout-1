// The same foliage and fence silhouettes must reach the shadow atlas.
// Use an explicit coverage test. Flat opaque meshes use a depth-only PSO.
Texture2D albedo : register(t0);
SamplerState materialSampler : register(s0);
void main(float4 position : SV_Position, float2 uv : TEXCOORD0) {
    clip(albedo.Sample(materialSampler, uv).a - 0.45);
}
