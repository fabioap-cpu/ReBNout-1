// Screen RGB comes from the scene. The fade is carried by vertex alpha.
float3 scene = saturate(tex0.Sample(smp0, uv).rgb);
float3 lit = saturate(scene + v1.rgb);
return float4(saturate(lerp(fogin.rgb, lit, fogin.a)), saturate(v0.a));
