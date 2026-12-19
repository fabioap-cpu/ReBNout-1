// Stage operations accepted by BurnoutPixelHlsl. Colour and opacity can
// choose different operations on the same pair of inputs.
#define BO2_VERTEX 2
#define BO2_TEXTURE 3
#define BO2_MODULATE 4
#define BO2_MODULATE_2X 5
#define BO2_MODULATE_4X 6
#define BO2_ADD 7

float4 diffuse = v0;
float3 specular = v1.rgb;
float visibility = fogin.a;

#if VERTEX_ONLY
float4 paint = float4(saturate(diffuse.rgb), saturate(diffuse.a));
#else
#if WIDE_GLOW
float4 base = spreadtap(tex0, smp0, uv, spread[0], 1);
#else
float4 base = tex0.Sample(smp0, uv);
#endif

#if MASK_TARGET || SOFT_SHADOW || NO_SHADOW
// Disabled masks must not write colour or depth. Mode 1 keeps the original sample.
#if NO_SHADOW
discard;
#elif MASK_TARGET
if (projection.x == 0) discard;
if (projection.x == 2)
#endif
#if MASK_TARGET || SOFT_SHADOW
{
    // Half a texel on either side keeps the projected mask centred.
    float2 halfTexel = 0.5 / texsize[0].xy;
    float2 topRight = float2(halfTexel.x, -halfTexel.y);
    float2 bottomLeft = float2(-halfTexel.x, halfTexel.y);
    base = (tex0.SampleLevel(smp0, uv + halfTexel, 0) +
            tex0.SampleLevel(smp0, uv - halfTexel, 0) +
            tex0.SampleLevel(smp0, uv + topRight, 0) +
            tex0.SampleLevel(smp0, uv + bottomLeft, 0)) * 0.25;
}
#endif
#endif
#if CUTOUT
if (base.a == 0) discard;
#endif
#if RGB_MODE == BO2_TEXTURE
float3 colour = base.rgb;
#elif RGB_MODE == BO2_MODULATE
float3 colour = diffuse.rgb * base.rgb;
#elif RGB_MODE == BO2_MODULATE_2X
float3 colour = diffuse.rgb * base.rgb * 2;
#elif RGB_MODE == BO2_ADD
float3 colour = diffuse.rgb + base.rgb;
#endif

#if ALPHA_MODE == BO2_VERTEX
float opacity = diffuse.a;
#elif ALPHA_MODE == BO2_TEXTURE
float opacity = base.a;
#elif ALPHA_MODE == BO2_MODULATE
float opacity = diffuse.a * base.a;
#elif ALPHA_MODE == BO2_MODULATE_2X
float opacity = diffuse.a * base.a * 2;
#elif ALPHA_MODE == BO2_MODULATE_4X
float opacity = diffuse.a * base.a * 4;
#endif
float4 paint = float4(saturate(colour), saturate(opacity));
#endif

paint.rgb = saturate(paint.rgb + specular);
float4 result = float4(lerp(fogin.rgb, paint.rgb, visibility), paint.a);
#if TEST_ALPHA
alphatest(result.a);
#endif
result.rgb = saturate(result.rgb);
return result;
