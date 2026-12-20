// Frame bindings, camera space, ambient visibility and sun shadows.
// A render pass consumes only its declared textures. See Renderer::draw.
cbuffer Frame : register(b0) {
    float2 pixel;
    float2 inputPixel;
    float2 halfExtent;
    float2 outputPixel;
    float3 haze;
    float exposure;
    float4 cameraRight, cameraUp, cameraForward;
    float4 sun, sunlight;
    float4 shadowX, shadowY, shadowZ;
    float4 shadowInfo;
    float4 split[3]; // snapped centre bias, scale and end depth
};
Texture2D<float4> source : register(t0);
Texture2D<float4> surfaces : register(t1);
Texture2D<float4> visibility : register(t2);
Texture2D<float4> bloom : register(t3);
Texture2D<float4> normals : register(t4);
Texture2D<float4> albedo : register(t5);
Texture2DArray<float> sunDepth : register(t6);
TextureCube<float4> reflectionCube : register(t7);

struct LocalLight {
    float4 position;
    float4 energy;
    float4 axis;
};
cbuffer CourseLights : register(b1) {
    float night;
    float dusk;
    float localCount;
    float poleCount;
    LocalLight lamps[32];
    float4 viewRect;
};

// Match the integer scissor, including odd-sized reduced resolution
// buffers. Filter taps must never reach into another camera's history.
float2 clampView(float2 uv, float2 spacing) {
    float2 lo = floor(viewRect.xy / spacing + 0.5) + 0.5;
    float2 hi = floor((viewRect.xy + viewRect.zw) / spacing + 0.5) - 0.5;
    return clamp(uv, lo * spacing, max(lo, hi) * spacing);
}
SamplerComparisonState shadowCompare : register(s2);
SamplerState linearClamp : register(s0);
SamplerState pointClamp : register(s1);

struct ScreenVertex {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

ScreenVertex fullscreen(uint id : SV_VertexID) {
    ScreenVertex o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.position = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}

float3 viewPoint(float2 uv, float depth) {
    uv = (uv - viewRect.xy) / viewRect.zw;
    return float3((uv * 2 - 1) * float2(1, -1) * halfExtent, 1) * depth;
}

float depthAt(float2 uv) {
    float4 encoded = surfaces.SampleLevel(pointClamp, uv, 0);
    return encoded.x + encoded.w;
}

// Ambient visibility at half resolution. The radius is in view space and
// capped in screen space. A fixed disk avoids temporal shimmer and ghosting.
float2 ambientVisibility(ScreenVertex i) : SV_Target {
    const float2 disk[12] = {
        float2(0.23,0.07), float2(-0.15,0.23), float2(-0.27,-0.16), float2(0.13,-0.34),
        float2(0.44,0.29), float2(-0.42,0.38), float2(-0.48,-0.33), float2(0.37,-0.48),
        float2(0.93,0.11), float2(-0.10,0.91), float2(-0.88,-0.12), float2(0.07,-0.97)
    };
    float2 uv = (floor(i.uv / pixel) + 0.5) * pixel;
    float depth = depthAt(uv);
    if (depth < 0.01) return float2(1, 0);
    float3 centre = viewPoint(uv, depth);
    float3 normal = normalize(normals.SampleLevel(pointClamp, uv, 0).xyz * 2 - 1);
    float radius = min(1.40, depth * 0.115);
    float2 footprint = 0.5 * radius * viewRect.zw / (depth * halfExtent);
    float occlusion = 0;
    [unroll] for (int j = 0; j < 12; ++j) {
        float2 neighbour = uv + disk[j] * footprint;
        neighbour = clampView(neighbour, pixel);
        float z = depthAt(neighbour);
        float3 delta = viewPoint(neighbour, z) - centre;
        float sq = dot(delta, delta);
        float cosine = dot(normal, delta) * rsqrt(max(sq, 1.e-7));
        float falloff = saturate(1 - sq / (radius * radius));
        occlusion += z > 0 ? saturate(cosine - 0.085) * falloff : 0;
    }
    return float2(1 - min(0.42, occlusion * 0.14), depth);
}

float visibilityAt(float2 uv, float depth) {
    // Depth-aware upsampling avoids a dark outline around the vehicle.
    uint width, height;
    visibility.GetDimensions(width,height);
    float2 visibilitySize = float2(width,height);
    float2 samplePoint = uv * visibilitySize.xy - 0.5;
    float2 base = floor(samplePoint);
    float2 part = frac(samplePoint);
    float sum = 0, weights = 0;
    [unroll] for (int y = 0; y < 2; ++y)
        [unroll] for (int x = 0; x < 2; ++x) {
            float2 tap = (base + float2(x, y) + 0.5) / visibilitySize.xy;
            float2 value = visibility.SampleLevel(pointClamp, clampView(tap, 1 / visibilitySize), 0).xy;
            float w = (x ? part.x : 1 - part.x) * (y ? part.y : 1 - part.y);
            w *= saturate(1 - 14 * abs(value.y - depth) / max(depth, 0.05));
            sum += w * value.x;
            weights += w;
        }
    return (sum + 0.01) / (weights + 0.01);
}

// Trace a short view-space ray on smooth wet surfaces. Misses, silhouettes
// and off-screen hits leave the environment response in place.
float4 traceScene(float3 origin, float3 direction) {
    float stride = max(0.13, origin.z * 0.025);
    float along = stride;
    [loop] for (int i = 0; i < 13; ++i) {
        float3 samplePosition = origin + direction * along;
        if (samplePosition.z < 0.08) break;
        float2 uv = 0.5 + float2(0.5, -0.5) * samplePosition.xy / (samplePosition.z * halfExtent);
        float2 border = min(uv, 1 - uv);
        if (min(border.x, border.y) < 0.001) break;
        uv = clampView(viewRect.xy + uv * viewRect.zw, pixel);
        float sceneZ = depthAt(uv);
        float diff = samplePosition.z - sceneZ;
        if (sceneZ > 0 && diff > 0.01 && diff < stride * 1.25) {
            // Route arrows are guidance, not luminous geometry.
            uint target = (uint)round(normals.SampleLevel(pointClamp,uv,0).w*255);
            if (target == SURFACE_Gate) return 0;
            float confidence = saturate(12 * min(border.x, border.y)) * (1 - i / 13.0);
            float3 hit = source.SampleLevel(linearClamp, uv, 0).rgb;
            return float4(hit * hit, confidence);
        }
        stride *= 1.26;
        along += stride;
    }
    return 0;
}

float3 worldDirection(float3 v) {
    return cameraRight.xyz * v.x + cameraUp.xyz * v.y + cameraForward.xyz * v.z;
}
float3 viewDirection(float3 v) {
    return float3(dot(v, cameraRight.xyz), dot(v, cameraUp.xyz), dot(v, cameraForward.xyz));
}
float3 worldPosition(float3 v) {
    return float3(cameraRight.w, cameraUp.w, cameraForward.w) + worldDirection(v);
}

// Orthographic projections in light space. Each slice uses one grid
// and one bias in world units. The blend range is based on camera depth,
// with an extra edge guard for wide fields of view and split-screen views.
float cascadeEdge(float2 lightXY, float depth, float4 region) {
    float2 extent = abs(lightXY*region.z + region.xy);
    return max(smoothstep(0.82,1,depth / region.w),
               smoothstep(0.85,0.986,max(extent.x,extent.y)));
}

float3 cascadeWeights(float2 lightXY, float depth) {
    float t0 = cascadeEdge(lightXY,depth,split[0]);
    float t1 = cascadeEdge(lightXY,depth,split[1]);
    float t2 = cascadeEdge(lightXY,depth,split[2]);
    return float3(1-t0, t0*(1-t1), t0*t1*(1-t2));
}

float sampleCascade(float3 v, float3 nv, float NoL, float4 region, uint layer) {
    const float unit = shadowInfo.x * 2 / region.z;
    // A sub-centimetre offset in the closest cascade preserves small
    // caster/receiver gaps, particularly beneath a tyre's round profile.
    v += nv * (unit * (0.32 + 0.82 * (1-NoL)));
    float2 local = float2(dot(shadowX.xyz,v),dot(shadowY.xyz,v));
    float2 uv = 0.5 + float2(0.5,-0.5) * (local*region.z+region.xy);
    float z = 0.5 + dot(shadowZ.xyz,v) - unit*0.16*shadowInfo.y;
    float2 plane = float2(dot(shadowX.xyz,nv),-dot(shadowY.xyz,nv));
    plane *= (unit*shadowInfo.y) / max(NoL,0.16);
    float sum = 0;
    [unroll] for (int j=-1;j<=1;++j)
        [unroll] for (int k=-1;k<=1;++k) {
            float2 tap = float2(j,k)*1.12;
            float weight = (2-abs(j)) * (2-abs(k));
            float2 address = uv + tap*shadowInfo.x;
            sum += weight * sunDepth.SampleCmpLevelZero(shadowCompare,float3(address,layer),z+dot(plane,tap));
        }
    return sum*(1.0/16);
}

float sunVisibility(float3 v, float3 n) {
    if (shadowInfo.z < 1 || shadowInfo.w == 0) return 1;
    float3 weights = cascadeWeights(float2(dot(shadowX.xyz,v),dot(shadowY.xyz,v)),v.z);
    float3 nv = viewDirection(n);
    float NoL = saturate(dot(n,sun.xyz));
    float coverage = 0;
    [unroll] for (uint layer=0;layer<3;++layer) {
        [branch] if (weights[layer]>0)
            coverage += weights[layer] * (1-sampleCascade(v,nv,NoL,split[layer],layer));
    }
    return saturate(1-coverage);
}

float groundOcclusion(float3 position, float3 normal) {
    if (normal.y < 0.35 || position.z > 40 || shadowInfo.z < 1) return 0;
    float3 p = worldDirection(position);
    float2 clipSpace = p.xz * shadowZ.w + float2(shadowX.w,shadowY.w);
    float fade = 1-smoothstep(0.77,0.985,max(abs(clipSpace.x),abs(clipSpace.y)));
    if (fade <= 0) return 0;
    // The lower envelope is rendered from actual body and wheel triangles.
    // The receiver plane follows the road. Occlusion falls with separation
    // and vanishes when the car jumps or is on another level of the track.
    const float2 disk[] = {
        float2(0,0), float2(0.055,0), float2(-0.055,0), float2(0,0.055), float2(0,-0.055),
        float2(0.123,0.089), float2(-0.089,0.123), float2(-0.123,-0.089), float2(0.089,-0.123),
        float2(0.314,0.066), float2(-0.066,0.314), float2(-0.314,-0.066), float2(0.066,-0.314)
    };
    float narrow = 0, wide = 0;
    [unroll] for (int j=0;j<13;++j) {
        float2 offset = disk[j];
        float2 uv = 0.5 + float2(0.5,-0.5) * (clipSpace + offset*shadowZ.w);
        float z = sunDepth.SampleLevel(pointClamp,float3(uv,3),0);
        float clearance = (z-0.5)/shadowInfo.y - p.y + dot(normal.xz,offset)/normal.y;
        float valid = smoothstep(-0.30,-0.075,clearance);
        if (j<5) narrow += valid*(1-smoothstep(0.015,0.21,clearance));
        wide += valid*(1-smoothstep(0.11,0.88,clearance));
    }
    return fade * saturate(narrow*(0.39/5) + wide*(0.77/13));
}
