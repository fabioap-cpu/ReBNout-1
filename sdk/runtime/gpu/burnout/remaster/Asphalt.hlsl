// Material variation is evaluated in track space. The surface therefore
// moves with the road at every camera angle, including reversing and replays.
float2 hashCell(float2 coord) {
    uint2 h = uint2(int2(coord));
    h = h * 1664525u + 1013904223u;
    h.x += h.y * 1664525u;
    h.y += h.x * 22695477u;
    h ^= h >> 16;
    h *= uint2(2246822519u, 3266489917u);
    h ^= h >> 13;
    return float2(h & 0x00ffffffu) * (1.0 / 16777216.0);
}
float noise2(float2 p) {
    float2 cell = floor(p);
    float2 f = frac(p);
    f = f*f*(3 - 2*f);
    float a = lerp(hashCell(cell).x, hashCell(cell + float2(1,0)).x, f.x);
    float b = lerp(hashCell(cell + float2(0,1)).x, hashCell(cell + 1).x, f.x);
    return lerp(a,b,f.y);
}

float fracture(float2 p) {
    float2 base = floor(p);
    float2 f = frac(p);
    float first = 8, second = 8;
    [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x) {
            float2 offset = float2(x,y);
            float2 delta = offset + 0.1 + 0.8 * hashCell(base + offset) - f;
            float d = dot(delta, delta);
            second = min(second, max(first, d));
            first = min(first, d);
        }
    return sqrt(second) - sqrt(first);
}

// Procedural asphalt. All values are material inputs (linear reflectance,
// dielectric F0, perceptual roughness, normal and micro-occlusion).
// A street light or a vehicle shadow can never be part of the base colour.
struct Pavement {
    float3 albedo;
    float3 normal;
    float roughness;
    float f0;
    float ao;
    float water;
};

Pavement pavement(float3 world, float footprint, float3 up, float3 markingMap, bool wet, float dryRoughness) {
    // All pattern frequencies are measured in cycles per track unit.
    float2 p = world.xz;
    float macro = noise2(p*0.265);
    float patches = noise2(p*1.03);
    float aggregate = noise2(p*6.7);
    float dither = noise2(p*33);
    float coarse = 1 - smoothstep(0.014,0.07,footprint);
    float fine = 1 - smoothstep(0.005,0.021,footprint);
    float2 grain = float2(noise2(p*108),noise2(p*95+27));
    float2 warp = float2(patches,noise2(p*1.55+12)) * 0.21;
    warp += float2(aggregate,noise2(p*11)) * 0.041;
    warp += (grain - 0.5) * 0.009 * fine;
    float gap = fracture(p*0.62 + warp);
    float damage = smoothstep(0.43,0.79, 0.52*macro + 0.26*patches + 0.22*aggregate);
    float width = 0.003 + 0.004*damage;
    float cracks = (1-smoothstep(width,width+max(0.003,footprint),gap)) * damage;
    cracks *= saturate(0.012 / max(footprint,0.001));

    // A compacted aggregate has a rough dry surface and darker pits.
    float stone = 1 + (macro-0.5)*0.20 + (patches-0.5)*0.16;
    stone += (aggregate-0.5)*0.15 + (dither-0.5)*0.27*coarse + (grain.x-0.5)*0.38*fine;
    // Asphalt made with coarser aggregate is paler and rougher.
    float coarseMix = saturate((dryRoughness-0.66)*8);
    float3 pigmentBase = lerp(float3(0.095,0.098,0.106),float3(0.15,0.141,0.122),coarseMix);
    float3 dry = pigmentBase * stone;
    // Decode the original white and yellow lines. Isolate bright neutral
    // paint and high-chroma yellow. Do not mix the original road lighting.
    float white = smoothstep(0.503,0.68,min(markingMap.r,min(markingMap.g,markingMap.b)));
    float yellow = smoothstep(0.115,0.33,min(markingMap.r,markingMap.g)-markingMap.b);
    yellow *= smoothstep(0.34,0.61,markingMap.r);
    float markings = max(white,yellow);
    float3 pigment = lerp(float3(0.49,0.475,0.44),float3(0.60,0.39,0.055),yellow);
    dry = lerp(dry,pigment*stone,markings);

    // Low areas retain water. Wet weather also coats the high spots.
    float drainage = 0.60*macro + 0.26*patches + 0.11*aggregate + 0.03*lerp(0.5,dither,coarse);
    float puddle = smoothstep(wet ? 0.43 : 0.675, wet ? 0.62 : 0.735, drainage);
    // Porous dry asphalt retains more water along the coast than a
    // sunlit expressway. Only explicitly wet lanes get a continuous film.
    float dew = 0.46*night*smoothstep(0.22,0.68,drainage);
    // A dry dusty shoulder is unlikely to retain pools of rain.
    if (!wet) puddle *= 1-smoothstep(0.725,0.754,dryRoughness);
    float film = wet ? 0.61 + 0.39*puddle : lerp(dew,1,puddle);
    float2 slope = float2(dither-0.5,aggregate-0.5)*(0.062*coarse) + (grain-0.5)*(0.105*fine);
    Pavement road;
    road.water = film;
    road.roughness = lerp(dryRoughness + (dither-0.5)*0.19*coarse - markings*0.10,0.135,film);
    // Filter micro-facets that project to less than a pixel at grazing angles.
    road.roughness = sqrt(road.roughness*road.roughness+0.013*(1-fine)*film);
    road.f0 = lerp(0.041,0.020,film);
    road.normal = normalize(up + float3(slope.x,0,slope.y)*(1-0.89*film));
    road.albedo = dry * (1-0.46*film) * (1-0.14*night) * (1-0.51*cracks);
    road.ao = 1-0.35*cracks;
    return road;
}
