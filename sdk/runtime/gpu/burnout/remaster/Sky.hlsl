// The panorama is a low frequency weather chart for each route. Its
// chromaticity and brightness place the breaks in the cloud deck. All
// fine structure and lighting are evaluated on a continuous curved shell.
// Neither pixel position nor frame number is a source of cloud noise.
float skyNoise(float2 p) {
    // Four integer lattice corners in parallel, also for negative cells.
    uint2 c = uint2(int2(floor(p)));
    const uint dx = 0x9e3779b9u, dy = 0x85ebca6bu;
    uint4 h = c.x * dx + c.y * dy + uint4(0, dx, dy, dx + dy);
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    float4 v = float4(h >> 8) * (1.0 / 16777216.0);
    float2 f = frac(p);
    f = f * f * (3 - 2 * f);
    float2 a = lerp(v.xz, v.yw, f.x);
    return lerp(a.x, a.y, f.y);
}

float2 nextCloudBand(float2 p) {
    return float2(1.63*p.x-1.24*p.y, 1.24*p.x+1.63*p.y)+float2(12.1, 21.3);
}

float cloudField(float2 p, float footprint) {
    float density = 0;
    float weight = 0.47;
    [unroll] for (int j=0; j<7; ++j) {
        float fade = 1 - smoothstep(0.30, 0.85, footprint);
        density += (skyNoise(p) - 0.5) * (weight * fade);
        weight *= 0.63;
        footprint *= 2.048;
        p = nextCloudBand(p);
    }
    return density;
}

float3 skyMaterial(float3 position, float3 guide, float isNight, float twilight) {
    // Intersect a unit view ray with a cloud shell above a sphere. This
    // stays finite at the horizon and has no longitude or cubemap seams.
    float3 ray = normalize(position);
    float elevation = abs(ray.y);
    float distanceToShell = 2.0 / (elevation + sqrt(elevation*elevation + 0.098));
    float2 p = ray.xz * distanceToShell;
    float2 uv = p * float2(2.42, 2.92) + float2(0.19, 0.65);
    float footprint = max(length(ddx(uv)), length(ddy(uv)));

    // Separate clear blue, overcast, amber and dark cloud banks. Preserve
    // the local temperature of the artist's sky even in sunlit haze.
    float luma = dot(guide,float3(0.2126,0.7152,0.0722));
    float amber = smoothstep(0.025,0.225,guide.r-guide.b);
    float warm = max(amber, twilight * 0.52);
    float blue = smoothstep(0.045,0.27,guide.b-guide.r);
    float bank = smoothstep(0.47,0.86,luma) * (1-0.77*blue);
    bank = lerp(bank, 0.34+0.38*(1-amber), warm);
    bank = lerp(bank, smoothstep(0.045,0.23,luma), isNight);

    // High ice filaments and a separate, denser layer of billows.
    float2 drift = float2(skyNoise(uv*0.49),skyNoise(uv*0.47+18.7))-0.5;
    float2 ice = p*float2(2.15,5.6) + drift*1.3;
    float veil = 0.64*skyNoise(ice) + 0.36*skyNoise(nextCloudBand(ice));
    // Erode the billow outlines on two scales. Avoid aliasing the small
    // curls when the same sky is viewed in a low resolution mirror.
    float2 curl = float2(skyNoise(uv*3.22+drift),skyNoise(uv*3.29-drift+26.1))-0.5;
    float2 mass = uv + 0.95*drift + 0.21*veil +
                  0.25*curl*(1-smoothstep(0.06,0.22,footprint));
    float noise = cloudField(mass,footprint);
    float shape = noise + lerp(-0.22,0.215,bank);
    float fibres = cloudField(mass*3.74+float2(2.1,16.9),footprint*3.74);
    shape += 0.28*fibres;
    float thickness = smoothstep(-0.095,0.195,shape);
    float coverage = 1 - exp2(-3.65*thickness);
    float shade = skyNoise(mass+float2(0.17,-0.23)) - skyNoise(mass);
    float rim = coverage*(1-coverage)*4;
    shade += (fibres - noise*0.26)*0.46;
    float haze = smoothstep(0.0,0.105,elevation);
    float height = smoothstep(0.01,0.51,elevation);

    float3 clearDay = lerp(float3(0.73,0.83,0.91),float3(0.31,0.48,0.73),sqrt(height));
    float3 sunset = lerp(float3(1.0,0.68,0.43),float3(0.44,0.45,0.62),height);
    float3 air = lerp(clearDay,sunset,warm);
    float3 scatter = lerp(float3(0.96,0.98,1.0),float3(1.0,0.80,0.65),warm);
    float3 shadow = lerp(float3(0.50,0.60,0.74),float3(0.49,0.37,0.42),warm);
    float3 lit = lerp(shadow,scatter,saturate(0.76 + 0.85*shade - 0.38*thickness + 0.33*rim));
    float3 clouds = lerp(air,lit,coverage);
    clouds += (veil-0.49)*float3(0.16,0.15,0.12)*(1-0.7*coverage);
    float3 nocturnal = lerp(float3(0.035,0.056,0.106),float3(0.17,0.196,0.267),
                             saturate(coverage*(0.78+shade) + 0.24*veil));
    float3 layer = lerp(clouds,nocturnal,isNight);
    // Retain broad light shafts and the warm/cold balance. Reduce the
    // contribution of generated texture near the vanishing line.
    float mixAmount = lerp(0.32,0.48,isNight) * haze;
    // A cold overcast must not shift towards the clear-sky blue.
    float coolOvercast = (1-warm)*(1-blue)*smoothstep(0.48,0.73,luma);
    float3 result = lerp(guide,layer,mixAmount);
    result = lerp(result,dot(result,float3(0.2126,0.7152,0.0722)) + (guide-luma),
                  coolOvercast*0.65);
    result += (noise*0.052 + shade*0.04 + fibres*0.085) * haze * lerp(1,0.32,isNight);
    return saturate(result);
}
