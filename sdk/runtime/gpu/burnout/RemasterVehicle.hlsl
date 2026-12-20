// The vehicle texture is a shared atlas. Body dye, polished metal, dark
// glass and the red lenses are different material responses in the same mesh.
// Track gloss draws can have the same texture binding as car panels.
Sample evaluateMaterial(VOut i, float4 texel) {
    Sample result;
    result.detail = texel.rgb;
    result.properties = ext;
    result.base = i.d0.rgb * texel.rgb;
#if TINT
    float3 tint = pc[2].rgb * texel.a;
    result.base = saturate(2 * result.base + tint * (BRIGHT_TINT ? 2 : 1));
    result.opacity = pc[16].a;
#elif GLOSS_EDGE || GLOSS_COVERAGE
    result.base = saturate(2 * result.base);
    // Smooth normals on illuminated façades, including the distant skyline.
    // The alpha plane governs the original strip-window highlights.
    if (i.tc2.w > 2.5) {
        float3 nf = normalize(i.tc2.xyz);
        float3 rf = reflect(-normalize(i.tc3.xyz),nf);
        float highlight = pow(saturate(dot(rf, i.tc1.xyz)),max(0.5,i.tc1.w));
        float mask = saturate(texel.a*i.d1.a);
        float3 reflected = i.d1.rgb * (mask*highlight);
        if (ext.x==SURFACE_GlazedFacade) {
            result.properties.z = lerp(0.031,0.123,mask);
            result.properties.y = lerp(0.54,0.24,mask);
            result.base += 1.65*reflected;
        } else if (ext.x!=SURFACE_Asphalt && ext.x!=SURFACE_WetRoad && ext.x!=SURFACE_RoadEdge) {
            result.base += reflected;
        }
    }
    result.opacity = GLOSS_COVERAGE ? i.d1.a : i.d0.a + (1-saturate(i.d0.a))*i.d1.a*texel.a;
#else
    result.opacity = saturate(saturate(i.d1.a * pc[6].a) * texel.a + pc[8].b);
    if (i.tc2.w > 1.5) {
        float3 n = normalize(i.tc2.xyz);
        float3 v = normalize(i.tc3.xyz);
        float3 environment = 0;
#if CUBE
        environment = localProbe.Sample(probeSampler, reflect(-v,n)).rgb;
#endif
        float redness = texel.r - max(texel.g, texel.b);
        float darkest = max(texel.r, max(texel.g,texel.b));
        float clean = min(texel.r, min(texel.g,texel.b));
        result.detail = environment;
        // Grey and black paint still have an untinted white atlas region.
        if (i.tc1.w<0.5 && redness > 0.095 && texel.r > 0.16) {
            result.properties = PROFILE_TailLens;
            result.base = texel.rgb;
            result.detail = texel.rgb;
        } else if ((NO_MAP && i.d0.a<0.96) || (darkest < 0.105 && i.tc1.w>0.5)) {
            result.properties = PROFILE_VehicleGlass;
            result.base = float3(0.055,0.072,0.091) + 0.48 * texel.rgb * (NO_MAP ? 0 : 1);
        } else if (darkest < 0.105) {
            result.properties = PROFILE_Rubber;
            result.base = texel.rgb;
            result.detail = texel.rgb;
        } else if (clean > 0.52 && i.d0.g > 0.8 && abs(i.d0.g-i.d0.b) < 0.025) {
            result.properties = PROFILE_Chrome;
        } else {
            // Recover the base-coat colour, free from directional vertex light.
            float3 dye = i.d0.rgb;
            float3 flake = max(0, dye - min(dye.r,min(dye.g,dye.b)));
            result.base = texel.rgb * (dye * 0.68 + flake * 0.37 + 0.006);
            result.properties = PROFILE_Paint;
        }
#if !DEFERRED
        // Preview meshes, mirrored vehicles and transparent glass use a
        // forward lobe when no scene G-buffer is bound.
        float edge = 1 - saturate(abs(dot(n,v)));
        float weight = result.properties.x == SURFACE_VehicleGlass ? 0.42 : 0.14;
        result.base = lerp(result.base,environment,weight+0.35*pow(edge,5));
#endif
    }
#endif
    return result;
}