// Track surfaces, decals, foliage cutouts, interface and light sprites.
// These material inputs are independent of any previous framebuffer.
Sample evaluateMaterial(VOut i, float4 texel) {
    Sample result;
    result.properties = ext;
    result.detail = texel.rgb;
    float4 tint = i.d0;
#if COLOUR_SOURCE == 2
    result.base = tint.rgb;
#elif COLOUR_SOURCE == 3
    result.base = texel.rgb;
#elif COLOUR_SOURCE == 4
    result.base = texel.rgb * tint.rgb;
#elif COLOUR_SOURCE == 5
    result.base = texel.rgb * tint.rgb * 2;
#elif COLOUR_SOURCE == 7
    result.base = texel.rgb + tint.rgb;
#else
#error Unknown surface colour input
#endif
#if COVERAGE_SOURCE == 2
    result.opacity = tint.a;
#elif COVERAGE_SOURCE == 3
    result.opacity = texel.a;
#elif COVERAGE_SOURCE == 4
    result.opacity = tint.a * texel.a;
#elif COVERAGE_SOURCE == 5
    result.opacity = tint.a * texel.a * 2;
#elif COVERAGE_SOURCE == 6
    result.opacity = tint.a * texel.a * 4;
#else
#error Unknown surface coverage input
#endif
    result.opacity = saturate(result.opacity);
    if (misc.w != 0) result.base += i.d1.rgb;
    result.base = saturate(result.base);
    return result;
}