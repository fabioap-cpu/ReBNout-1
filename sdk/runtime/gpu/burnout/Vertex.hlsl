// Shared shader interface. Field order, register numbers and field names
// form the D3D12 contract with the upload buffer and the pipeline cache.
struct VOut {
    float4 pos : SV_Position;
    float4 d0 : COLOR0;
    float4 d1 : COLOR1;
    float4 b0 : COLOR2;
    float4 b1 : COLOR3;
    float4 tc0 : TEXCOORD0;
    float4 tc1 : TEXCOORD1;
    float4 tc2 : TEXCOORD2;
    float4 tc3 : TEXCOORD3;
    float fogamt : TEXCOORD4;
};

cbuffer VC : register(b0) { float4 c[192]; };
cbuffer DC : register(b1) {
    float4 surf;
    float4 fogp;
    float4 fogcolor;
    float4 misc;
    float4 pc[18];
    float4 tfactor;
    float4 texsize[4];
    float4 bumpmat[4];
    float4 bumplum[4];
    float4x4 wvp;
    float4 ext;
    float4 spread[4];
    float4x4 wv;
    float4x4 wvn;
    float4x4 tm[4];
    float4 mat[5];
    float4 amb;
    float4 lt[56];
    float4 rtshift;
    float4 current_diffuse;
    float4 projection;
    float4 zparams;
};

// Preserve zero products when a reciprocal overflows.
float4 safeProduct(float4 a, float4 b) {
    return (a == 0 || b == 0) ? (float4)0 : a * b;
}
float clampMagnitude(float value) {
    float magnitude = clamp(abs(value), 5.42101e-20, 1.84467e+19);
    return value < 0 ? -magnitude : magnitude;
}
float4 reciprocal(float v) { return (1.0 / v).xxxx; }
float4 boundedReciprocal(float v) { return clampMagnitude(1.0 / v).xxxx; }
float4 inverseLength(float squared) {
    return squared == 0 ? (1.#INF).xxxx : (rsqrt(abs(squared))).xxxx;
}
float4 surfaceLighting(float4 s) {
    const float cap = 127.99609375;
    float diffuse = max(s.x, 0);
    float specular = exp2(clamp(s.w, -cap, cap) * log2(max(s.y, 0)));
    return float4(1, diffuse, diffuse > 0 ? specular : 0, 1);
}
float fogfactor(float distance) {
    if (fogp.w == 3) return (fogp.y - distance) / (fogp.y - fogp.x);
    if (fogp.w == 1) return exp(-distance * fogp.z);
    if (fogp.w == 2) return exp(-(distance * fogp.z) * (distance * fogp.z));
    return 1;
}
float ReversedClip(float wz, float w) {
    if (zparams.x != 0) return zparams.x * (zparams.y - (w + zparams.z));
    return wz - zparams.z * w;
}

// A pipeline must keep its complete input signature, including attributes
// not read by this particular pass.
struct VertexInput {
    float4 position : ATTR0;
#if PACKED_NORMAL
    uint normal : ATTR2;
#elif FLOAT_NORMAL
    float4 normal : ATTR2;
#endif
#if HAS_COLOUR
    float4 colour : ATTR3;
#endif
#if HAS_UV
    float4 texcoord : ATTR9;
#endif
#if MORPH_INPUT
    uint targetNormal : ATTR11;
#endif
#if MORPH_INPUT || PULSE
    float4 auxiliary : ATTR12;
#endif
};

float4 decodeNormal(uint packedNormal) {
    // Sign extend the 11/11/10-bit components before normalization.
    int3 raw = int3(int(packedNormal << 21) >> 21, int(packedNormal << 10) >> 21, int(packedNormal) >> 22);
    return float4(max(float3(raw) / float3(1023, 1023, 511), -1), 1);
}

VOut main(VertexInput input) {
#if PACKED_NORMAL
    float4 meshNormal = decodeNormal(input.normal);
#endif
#if MORPH
    float4 targetNormal = decodeNormal(input.targetNormal);
#endif
// Keep projection precise. Multipass surfaces compare depth for equality.
    precise float4 position = input.position;
    precise float4 diffuse = float4(0,0,0,1);
    precise float4 specular = 0;
    precise float4 uv = float4(0,0,0,1);
    precise float4 reflection = float4(0,0,0,1);
    VOut o;
#if WORLD || SCREEN
    diffuse = input.colour;
    uv = input.texcoord;
#elif PULSE
    diffuse = input.colour;
    uv = input.texcoord;
    // A triangular pulse modulates a view-dependent highlight.
    precise float phase = safeProduct(c[105].yyyy, input.auxiliary.xxxx).x + c[105].x;
    precise float scaledPhase = safeProduct(phase.xxxx, c[105].wwww).x;
    precise float cycle = scaledPhase - floor(scaledPhase);
    precise float pulse = min(cycle, input.auxiliary.w - cycle);
    precise float3 view = position.xyz - c[101].xyz;
    view = safeProduct(view.xyzz, inverseLength(dot(view,view))).xyz;
    precise float highlight = dot(view, c[100].xyz);
    precise float power = surfaceLighting(float4(c[103].x, highlight, highlight, c[103].w)).z;
    precise float intensity = safeProduct(pulse.xxxx, c[105].zzzz).x + safeProduct(power.xxxx, c[103].yyyy).x;
    specular.rgb = safeProduct(c[102], intensity.xxxx).rgb;
    specular.a = c[104].w + safeProduct(intensity.xxxx, (c[103].x - c[104].w).xxxx).x;
#elif DEPTH_FADE
    // Fade between clip-space thresholds, then cut off at the far edge.
    precise float depth = dot(position, c[98]);
    precise float pastStart = (float)(c[100].x < depth);
    precise float beforeEnd = (float)(depth < c[100].y);
    precise float distancePastStart = safeProduct((depth - c[100].x).xxxx, pastStart.xxxx).x;
    precise float opacity = c[100].w - safeProduct(distancePastStart.xxxx, c[100].zzzz).x;
    diffuse.rgb = input.colour.rgb;
    diffuse.a = safeProduct(opacity.xxxx, beforeEnd.xxxx).x;
#elif SOLID
    diffuse = current_diffuse;
#elif MATERIAL
    diffuse = current_diffuse;
    uv = input.texcoord;
#elif OPACITY
    diffuse = float4(current_diffuse.rgb, c[100].w);
    uv = input.texcoord;
#elif SCROLL
    diffuse = float4(input.colour.rgb, c[100].w);
    uv.xy = input.texcoord.xy + c[189].xy;
#elif COLOUR
    diffuse = input.colour;
    uv = input.texcoord;
#elif LAMBERT
    precise float lighting = max(dot(-c[101].xyz, meshNormal.xyz), c[100].w);
    diffuse.rgb = safeProduct(c[100], lighting.xxxx).rgb + c[102].rgb;
    diffuse.a = c[103].w;
    uv = input.texcoord;
#elif BODY
    precise float3 normal = meshNormal.xyz;
#if MORPH
    precise float weight = c[111].w;
#if RADIAL
    precise float3 delta = position.xyz - c[111].xyz;
    weight = safeProduct((weight - dot(delta, delta)).xxxx, reciprocal(weight)).x;
    weight = min(max(weight, input.texcoord.z), input.texcoord.w);
#endif
    position = input.auxiliary;
    position.xyz = safeProduct(input.auxiliary - input.position, weight.xxxx).xyz + input.position.xyz;
    normal = safeProduct(targetNormal - meshNormal, weight.xxxx).xyz + meshNormal.xyz;
#endif
    // The paint lighting uses the deformed normal, while the reflection
    // uses the undeformed mesh so its highlights stay stable.
    precise float ndl = dot(normal, -c[104].xyz);
    precise float ndh = dot(normal, c[109].xyz);
    precise float4 lighting = surfaceLighting(float4(ndl, ndh, ndh, c[106].w));
    diffuse = safeProduct(lighting.yyyy, c[107]) + c[108];
    specular = safeProduct(c[105], safeProduct(lighting.zzzz, c[106].yyyy));
    uv = input.texcoord;
    precise float3 world = float3(dot(input.position,c[100]), dot(input.position,c[101]), dot(input.position,c[102]));
    precise float3 worldNormal = float3(dot(meshNormal.xyz,c[100].xyz), dot(meshNormal.xyz,c[101].xyz), dot(meshNormal.xyz,c[102].xyz));
    precise float3 eye = c[110].xyz - world;
    eye = safeProduct(eye.xyzz, inverseLength(dot(eye,eye))).xyz;
    reflection.xyz = safeProduct((worldNormal + worldNormal).xyzz, dot(eye,worldNormal).xxxx).xyz - eye;
#elif GLOSS
    precise float3 normal = meshNormal.xyz;
    precise float3 view = position.xyz - c[101].xyz;
    view = safeProduct(view.xyzz, inverseLength(dot(view,view))).xyz;
    precise float3 projected = safeProduct(normal.xyzz, dot(normal,c[100].xyz).xxxx).xyz;
    precise float3 reflectedLight = (projected + projected) - c[100].xyz;
    precise float highlight = dot(view, reflectedLight);
    precise float power = surfaceLighting(float4(c[103].x, highlight, highlight, c[103].w)).z;
    diffuse = float4(input.colour.xyz,c[104].w);
    specular.w = safeProduct(power.xxxx,c[103].yyyy).w;
    specular.rgb = safeProduct(c[102],specular.wwww).rgb;
#if SPHERE
    precise float3 axis = safeProduct(normal.xyzz,dot(normal,view).xxxx).xyz;
    precise float3 ray = (axis + axis) - view;
    // The repeated Z term is intentional.
    precise float3 radial = safeProduct(ray.xzzz,inverseLength(dot(ray.xzz,ray.xzz))).xyz;
    uv.x = safeProduct((dot(radial,c[105].xzz)+c[105].w).xxxx,-c[103].xxxx).x;
    uv.y = safeProduct((ray.y+c[105].w).xxxx,c[103].xxxx).y;
#else
    uv.xy = input.texcoord.xy + c[189].xy;
#endif
#endif

#if WORLD
    position.w = 1;
    precise float4 cp = mul(position, wvp);
    float2 sp = (float2(cp.x, -cp.y) / cp.w + 1) * 0.5 * surf.xy;
    if (surf.w == 0 && abs(sp.x - (surf.x - 0.5)) < 1e-3) cp.x = cp.w;
    if (surf.w == 0 && abs(sp.y - (surf.y - 0.5)) < 1e-3) cp.y = -cp.w;
    o.pos = cp;
    precise float wz = dot(position, wvp._m03_m13_m23_m33 - wvp._m02_m12_m22_m32);
    o.pos.z = ReversedClip(wz, cp.w);
    o.fogamt = fogfactor(abs(cp.z));
#else
#if SCREEN
    precise float4 p = float4(position.xy,position.z/surf.z,position.w == 0 ? 1 : 1 / position.w);
#else
    precise float4 p = float4(dot(position,c[96]),dot(position,c[97]),dot(position,c[98]),dot(position,c[99]));
    p.xyz = safeProduct(safeProduct(p.xyzz,c[58].xyzz),boundedReciprocal(p.w)).xyz + c[59].xyz;
#endif
    p.w = p.w == 0 ? 1 : clampMagnitude(p.w);
    // Expand half-pixel edges of full-screen passes at high resolution.
    if (surf.w == 0 && abs(p.x - (surf.x - 0.5)) < 1e-3) p.x = surf.x;
    if (surf.w == 0 && abs(p.y - (surf.y - 0.5)) < 1e-3) p.y = surf.y;
    precise float4 q = float4(p.x * 2 / surf.x - 1, 1 - p.y * 2 / surf.y, p.z * surf.z, p.w);
    q.xyz *= p.w;
    precise float wz = q.w - q.z;
#if !SCREEN && !DEPTH_FADE
    // Retain the original NaN guard and near-plane precision.
    if (all(position == position)) {
        float scale = c[58].z * surf.z;
        wz = scale * dot(position, c[99] - c[98]) + q.w * (1 - scale - c[59].z * surf.z);
    }
#endif
    o.pos = q;
    o.pos.z = ReversedClip(wz, q.w);
#if SCREEN || SOLID
    o.fogamt = fogfactor(0);
#else
    precise float fogDistance = dot(input.position,c[190]);
    o.fogamt = fogfactor(fogDistance);
#endif
#endif
    o.d0 = saturate(diffuse);
    o.d1 = saturate(specular);
#if WORLD || SCREEN
    o.b0 = o.d0;
#else
    o.b0 = float4(0,0,0,1);
#endif
    o.b1 = 0;
    o.tc0 = uv;
    o.tc1 = reflection;
    o.tc2 = o.tc3 = float4(0,0,0,1);
    return o;
}
