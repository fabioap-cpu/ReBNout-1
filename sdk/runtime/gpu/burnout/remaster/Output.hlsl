#if DEFERRED
GeometryOutput main(VOut i) {
#else
float4 main(VOut i) : SV_Target {
#endif
#if LEGACY_PROJECTION
    // Stock vehicle projections are intentionally not a Remaster material.
    // Directional and contact shadows come from the scene renderer.
    discard;
#endif
    float2 uv = coordinates(i);
    float4 texel = readColour(uv);
#if CUTOUT
    if (texel.a == 0) discard;
#endif
    Sample m = evaluateMaterial(i,texel);
#if SKY_MATERIAL
    // The projected binding is shared with the track. Only a measured
    // camera-centred sky dome carries the extra flag in ext.z.
    [branch] if (ext.x == SURFACE_Sky && ext.z == 1) {
        float2 spreadUV = 0.003 * float2(1,2);
        float3 chart = (colourMap.SampleLevel(detailSampler,uv+spreadUV,0).rgb +
                        colourMap.SampleLevel(detailSampler,uv-spreadUV,0).rgb +
                        colourMap.SampleLevel(detailSampler,uv+float2(spreadUV.x,-spreadUV.y),0).rgb +
                        colourMap.SampleLevel(detailSampler,uv+float2(-spreadUV.x,spreadUV.y),0).rgb)*0.25;
        float3 guide = lerp(m.base,saturate(chart*i.d0.rgb*2),0.84);
        m.base = skyMaterial(i.tc3.xyz,guide,ext.y,ext.w);
        m.detail = m.base;
        m.properties = PROFILE_Sky;
        m.properties.z = 1; // identify dome pixels independently of sky-themed scenery
    }
#endif
    m.opacity = saturate(m.opacity);
    checkCoverage(m.opacity);
    float3 colour = lerp(max(fogcolor.rgb,0), max(m.base,0), saturate(i.fogamt));
#if DEFERRED
    // For a RoadEdge only, the specular slot carries coverage. The light
    // pass derives F0 from the asphalt film or the dry substrate instead.
    // Use the authored gloss plane where available. The coast's BC1
    // gravel transition has no alpha, but one cross-road UV gradient.
    float coverage = -1;
    if (m.properties.x == SURFACE_RoadEdge) coverage = 1;
    if (m.properties.x == SURFACE_DesertShoulder) coverage = smoothstep(0.135,0.455,texel.a);
    if (m.properties.x == SURFACE_DustShoulder) coverage = smoothstep(0.350,0.595,texel.a);
    if (m.properties.x == SURFACE_MudShoulder) coverage = smoothstep(0.065,0.290,texel.a);
    if (m.properties.x == SURFACE_GravelShoulder) coverage = 1-smoothstep(0.30,0.68,saturate(uv.y));
    if (m.properties.x == SURFACE_CityKerb) coverage = 1-smoothstep(0.43,0.52,frac(uv.y));
    if (m.properties.x == SURFACE_FreewayKerb) coverage = smoothstep(0.09,0.26,texel.a);
    if (coverage >= 0) {
        m.properties.x = SURFACE_RoadEdge;
        m.properties.z = coverage;
    }
    return encodeSurface(i,float4(colour,m.opacity),m.detail,m.properties,i.fogamt);
#else
    // Road paint is an albedo decal. Coverage comes from the original
    // combiner, and pavement shading applies once, including cast shadows.
    if (ext.x == SURFACE_Marking) return float4(texel.rgb,m.opacity);
    if (ext.x == SURFACE_Particle) {
        // Store linear radiance. Spray and smoke scatter ambient light,
        // whereas sparks are additive. Neither changes the road BRDF.
        float3 ambient = lerp(float3(0.73,0.77,0.82),float3(0.12,0.16,0.23),ext.y);
        float3 illumination = ext.z > 0.5 ? 1 : ambient;
        float opacity = m.opacity * (ext.z > 0.5 ? lerp(0.45,0.24,ext.y) : 0.74);
        return float4(saturate(colour*colour*illumination),opacity);
    }
    if (ext.x == SURFACE_LightSprite) {
        // The game also emits weak red running-light sprites on sunset
        // tracks. Retain the stronger brake signal regardless of time.
        float red = i.d0.r;
        bool rear = red > 2.2 * max(i.d0.g,i.d0.b) && red > 0.018;
        float brakes = smoothstep(87.0/255,125.0/255,red);
        if (rear) colour *= max(ext.y,brakes);
        // Traffic submits a second, neutral additive halo for headlights
        // even in daylight. Restrict it to night, leaving coloured signals.
        bool headlamp = abs(red-i.d0.g) < 0.001 && abs(red-i.d0.b) < 0.001;
        if (headlamp) colour *= ext.y;
    }
    return float4(saturate(colour),m.opacity);
#endif
}