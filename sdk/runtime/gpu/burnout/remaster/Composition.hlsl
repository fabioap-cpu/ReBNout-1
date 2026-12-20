float3 readView(float2 uv) {
    return source.SampleLevel(linearClamp, clampView(uv, inputPixel), 0).rgb;
}

float3 brightPass(float2 uv) {
    float3 colour = readView(uv);
    float peak = max(colour.r, max(colour.g, colour.b));
    float knee = smoothstep(0.64-0.26*night, 1.18-0.32*night, peak);
    return colour * (knee * saturate((peak - (0.58-0.18*night)) / max(peak, 0.001)));
}

float3 lightSources(ScreenVertex i) : SV_Target {
    float2 d = inputPixel;
    return (brightPass(i.uv + d) + brightPass(i.uv - d) +
            brightPass(i.uv + float2(d.x, -d.y)) + brightPass(i.uv + float2(-d.x, d.y))) * 0.25;
}

float3 gaussian(float2 uv, float2 axis) {
    float3 value = readView(uv) * 0.227027;
    value += (readView(uv + axis * 1.384615) +
              readView(uv - axis * 1.384615)) * 0.316216;
    value += (readView(uv + axis * 3.230769) +
              readView(uv - axis * 3.230769)) * 0.070270;
    return value;
}

float3 blurHorizontal(ScreenVertex i) : SV_Target {
    return gaussian(i.uv, float2(max(inputPixel.x, 1.0 / 500.0), 0));
}
float3 blurVertical(ScreenVertex i) : SV_Target {
    return gaussian(i.uv, float2(0, max(inputPixel.y, 1.0 / 375.0)));
}

float4 compositeScene(ScreenVertex i) : SV_Target {
    float3 lit = source.SampleLevel(pointClamp, i.uv, 0).rgb;
    uint width, height;
    bloom.GetDimensions(width, height);
    float2 tap = clampView(i.uv, 1.0 / float2(width, height));
    float3 glow = bloom.SampleLevel(linearClamp, tap, 0).rgb;
    float alpha = visibility.SampleLevel(pointClamp, i.uv, 0).a;
    if (sunlight.w > 0) return float4(sqrt(saturate(lit)), alpha);
    float3 mapped = max((lit + glow * (0.24+0.18*night)) * exposure, 0);
    mapped = pow(mapped, 1.035) * (1.10+0.07*night);
    // Shoulder compression preserves hue when a highlight exceeds display white.
    float peak = max(mapped.r, max(mapped.g, mapped.b));
    float headroom = max(0, peak - 0.78);
    mapped *= (peak - headroom + headroom / (1 + headroom / 0.22)) / max(peak, 1.e-6);
    return float4(sqrt(saturate(mapped)), alpha);
}
