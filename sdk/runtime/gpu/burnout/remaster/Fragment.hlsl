// All geometry and forward materials use the same coverage contract.
// Tracking coverage separately prevents blending and decals corrupting the
// nearest surface in the deferred buffers.
Texture2D<float4> colourMap : register(t0);
SamplerState detailSampler : register(s0);
#if CUBE
TextureCube<float4> localProbe : register(t1);
SamplerState probeSampler : register(s1);
#endif

struct Sample {
    float3 base;
    float opacity;
    float3 detail;
    float4 properties;
};

float2 coordinates(VOut i) {
    float4 t = i.tc0;
#if RECTANGLE
    // A scaled screen rectangle may be extended by a fraction of a pixel.
    // Reconstruct the unextended UV so 2D text and icons stay aligned.
    float2 extra = i.edges.zw - i.edges.xy;
    float2 delta = float2(ddx(i.edges.x),ddy(i.edges.y));
    t += abs(delta.x)>1.e-9 ? ddx(t)*(extra.x/delta.x) : 0;
    t += abs(delta.y)>1.e-9 ? ddy(t)*(extra.y/delta.y) : 0;
#endif
#if PROJECTIVE
    t.xy /= abs(t.w) > 1.e-8 ? t.w : 1;
#endif
#if TEXEL_UNITS
    t.xy /= max(texsize[0].xy,1);
#endif
    float2 uv = t.xy + texsize[0].zw;
#if TARGET
    uv += rtshift.x * (ddx(uv) + ddy(uv));
#endif
    return uv;
}

float4 readColour(float2 uv) {
#if NO_MAP
    return 1;
#elif DOWNSAMPLE
    // Integrate the footprint of a small reflection face at current scale.
    int n = clamp(int(spread[0].z), 1, 16);
    float4 sum = 0;
    [loop] for (int j=0; j<n; ++j)
        [loop] for (int k=0; k<n; ++k)
            sum += colourMap.SampleLevel(detailSampler, uv + (float2(k,j) - (n-1)*0.5)*spread[0].xy, 0);
    return sum / (n*n);
#else
    return colourMap.Sample(detailSampler, uv);
#endif
}

void checkCoverage(float alpha) {
#if TEST_ALPHA
    int f = int(misc.y), ref = int(misc.x);
    int a = int(round(255*alpha));
    bool keep = f == 1 ? a < ref : f == 2 ? a == ref : f == 3 ? a <= ref :
                f == 4 ? a > ref : f == 5 ? a != ref : f == 6 ? a >= ref : f >= 7;
    if (!keep) discard;
#endif
}
