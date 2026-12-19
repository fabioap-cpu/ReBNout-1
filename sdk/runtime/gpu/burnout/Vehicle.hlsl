// Material body inserted after PixelHeader. Preserve signed intermediate
// values until the original fog and output clamps.
float4 diffuse = v0;
float4 specular = v1;
#if HAS_PAINT
float2 paintUV = tc0.xy / tc0.w + texsize[0].zw;
float4 paint = tex0.Sample(smp0, paintUV);
#else
float4 paint = float4(0, 0, 0, 1);
#endif
#if CUTOUT
if (paint.a == 0) discard;
#endif

#if TINTED
float3 paintTint = pc[2].rgb;
#if DOUBLE_BASE_LIGHT
// This variant doubles the diffuse term before the signed clamp and tint.
float3 baseLight = clamp(diffuse.rgb * paint.rgb * 2, -1, 1);
float3 lit = clamp(paintTint * paint.a + baseLight, -1, 1);
#else
float3 baseLight = clamp(diffuse.rgb * paint.rgb, -1, 1);
float3 lit = clamp((paintTint * paint.a + baseLight) * 2, -1, 1);
#endif
float tintedOpacity = pc[16].a;
float opacity = tintedOpacity;
#elif EDGE_LIGHT || SPECULAR_ALPHA
float3 baseLight = clamp(paint.rgb * diffuse.rgb, -1, 1);
float3 lit = clamp((specular.rgb * paint.a + baseLight) * 2, -1, 1);
#if SPECULAR_ALPHA
float opacity = specular.a;
#else
float edge = clamp((1 - saturate(diffuse.a)) * specular.a, -1, 1);
float opacity = clamp(edge * paint.a + diffuse.a, -1, 1);
#endif
#else
#if HAS_ENVIRONMENT
float3 environment = tex1.Sample(smp1, tc1.xyz).rgb;
#else
float3 environment = 0;
#endif
// This material uses the blue channel to weight the reflection.
float reflectionScale = pc[0].a;
float strength = clamp(environment.b * reflectionScale, -1, 1);
float3 reflected = clamp(environment * strength + specular.rgb, -1, 1);
float3 lit = clamp(paint.rgb * diffuse.rgb + reflected, -1, 1);
float specularOpacity = pc[6].a;
float opacityScale = clamp(specular.a * specularOpacity, -1, 1);
float opacityBias = pc[8].b;
float opacity = clamp(opacityScale * paint.a + opacityBias, -1, 1);
#endif
float3 fogged = lerp(max(fogin.rgb, 0), max(lit, 0), max(fogin.a, 0));
float outputAlpha = max(opacity, 0);
#if TEST_ALPHA
alphatest(outputAlpha);
#endif
return float4(saturate(fogged), outputAlpha);
