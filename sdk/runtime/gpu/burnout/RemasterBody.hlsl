// Input layout is a property of the submitted mesh. The colour, shadow
// and reflection views use exactly the same deformed position.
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


float3 unpackSignedNormal(uint v) {
    int3 n = int3(int(v << 21) >> 21, int(v << 10) >> 21, int(v) >> 22);
    return max(-1, n / float3(1023, 1023, 511));
}

float transmittance(float distance) {
    if (fogp.w == 3) return (fogp.y-distance) / max(fogp.y-fogp.x, 1.e-6);
    float thickness = distance * fogp.z;
    if (fogp.w == 1) return exp(-thickness);
    if (fogp.w == 2) return exp(-thickness * thickness);
    return 1;
}

// Z is reversed on all depth targets. Some views store linear W.
float deviceDepth(float w, float wz) {
    if (zparams.x != 0) return zparams.x * (zparams.y - (w + zparams.z));
    return wz - zparams.z * w;
}

float2 snapBoundary(float2 pixel) {
    if (surf.w == 0) {
        if (abs(pixel.x + 0.5 - surf.x) < 0.001) pixel.x = surf.x;
        if (abs(pixel.y + 0.5 - surf.y) < 0.001) pixel.y = surf.y;
    }
    return pixel;
}

VOut main(VertexInput input) {
    VOut o = (VOut)0;
    precise float4 p = input.position;
    float3 n = 0;
#if PACKED_NORMAL
    n = unpackSignedNormal(input.normal);
#endif
#if MORPH && BODY
    precise float t = c[111].w;
#if RADIAL
    float3 local = p.xyz - c[111].xyz;
    t = clamp(1 - dot(local,local)/max(t,1.e-9), input.texcoord.z, input.texcoord.w);
#endif
    p.xyz = lerp(input.position.xyz, input.auxiliary.xyz, t);
    p.w = input.auxiliary.w;
    n = lerp(n, unpackSignedNormal(input.targetNormal), t);
#endif

    o.tc0 = float4(0,0,0,1);
#if HAS_UV
    o.tc0 = input.texcoord;
#endif
    o.tc1.w = o.tc2.w = o.tc3.w = 1;
    o.fogamt = 1;
    o.d0 = current_diffuse;
#if HAS_COLOUR
    o.d0 = input.colour;
#endif

#if SCREEN
    float w = p.w == 0 ? 1 : rcp(p.w);
    float2 xy = snapBoundary(p.xy);
    o.pos = float4((xy / surf.xy * float2(2,-2) + float2(-1,1)) * w, deviceDepth(w,w-p.z*w), w);
#if RECTANGLE
    o.edges = float4(p.xy, xy);
#endif
    o.fogamt = transmittance(0);
#elif WORLD
    p.w = 1;
    precise float4 clip = mul(p, wvp);
    float2 before = (clip.xy * float2(1,-1) / clip.w + 1) * 0.5 * surf.xy;
    float2 after = snapBoundary(before);
    if (after.x != before.x) clip.x = clip.w;
    if (after.y != before.y) clip.y = -clip.w;
#if RECTANGLE
    o.edges = float4(before, after);
#endif
    o.pos = clip;
    o.pos.z = deviceDepth(clip.w, dot(p, wvp._m03_m13_m23_m33 - wvp._m02_m12_m22_m32));
    o.fogamt = transmittance(abs(clip.z));
    o.b1 = float4(mul(p, wv).xyz, 1);
#else
    // Convert viewport coordinates once. Keep view Z independent of
    // SV_Position and of the depth format selected for rasterization.
    precise float4 q = float4(dot(p,c[96]),dot(p,c[97]),dot(p,c[98]),dot(p,c[99]));
    float w = q.w == 0 ? 1 : q.w;
    float2 xy = snapBoundary(q.xy * c[58].xy / w + c[59].xy);
    precise float2 projected = (xy / surf.xy * float2(2,-2) + float2(-1,1)) * w;
    float range = c[58].z * surf.z;
    precise float wz = range * dot(p, c[99] - c[98]) + w * (1 - range - c[59].z * surf.z);
    o.pos = float4(projected, deviceDepth(w,wz), w);
    float3 right = c[96].xyz, up = c[97].xyz, forward = c[99].xyz;
    float3 inv = rsqrt(max(1.e-12,float3(dot(right,right),dot(up,up),dot(forward,forward))));
    o.b1 = float4(q.xyw * inv, 1);
#if PACKED_NORMAL
    o.b0 = float4(float3(dot(n,right),dot(n,up),dot(n,forward))*inv, 1);
#endif
#if SOLID
    o.fogamt = transmittance(0);
#else
    o.fogamt = transmittance(dot(input.position,c[190]));
#endif
#if BODY
    // Paint dye and coverage remain independent of baked diffuse lighting.
    // The local cubemap is sampled per fragment using the deformed normal.
    o.d0 = float4(c[107].rgb + c[108].rgb, c[108].a);
    o.d1 = float4(c[105].rgb, 1);
    // Keep the paint mask separate from atlas colours. An uncoated red
    // texel is a lens, a clear-coated one may be a red body panel.
    o.tc1 = float4(p.xyz, c[106].y);
    if (c[106].y>0.5 && c[108].a<0.92 && dot(c[107].rgb,c[107].rgb)<0.001) {
        // Subtle side curvature of laminated glazing, in local car space.
        n = normalize(n + float3(0.165*p.x,0.10*(p.y-0.8),0));
        o.b0.xyz = float3(dot(n,right),dot(n,up),dot(n,forward))*inv;
    }
    float3 world = float3(dot(p,c[100]),dot(p,c[101]),dot(p,c[102]));
    o.tc2 = float4(dot(n,c[100].xyz),dot(n,c[101].xyz),dot(n,c[102].xyz),2);
    o.tc3 = float4(c[110].xyz - world,1);
#elif GLOSS
    o.d0.a = c[104].w;
    o.d1 = float4(c[102].rgb,c[103].y);
    o.tc1 = float4(-c[100].xyz,c[103].w);
    o.tc2 = float4(n,3);
    o.tc3 = float4(c[101].xyz - p.xyz,1);
#if SPHERE
    float3 ray = -reflect(normalize(p.xyz - c[101].xyz),normalize(n));
    float3 radial = ray.xzz * rsqrt(max(dot(ray.xzz,ray.xzz),1.e-10));
    o.tc0.xy = float2(-(dot(radial,c[105].xzz)+c[105].w), ray.y + c[105].w) * c[103].x;
#else
    o.tc0.xy += c[189].xy;
#endif
#elif SCROLL
    // Object coordinates lock the sky to the same direction in the
    // player view, the other player's view and the six reflection faces.
    o.tc3.xyz = p.xyz;
    o.d0.a = c[100].w;
    o.tc0.xy += c[189].xy;
#elif OPACITY
    o.d0.a = c[100].w;
#elif DEPTH_FADE
    float delta = max(0, q.z - c[100].x);
    o.d0.a = q.z < c[100].y ? c[100].w - delta*c[100].z : 0;
#elif LAMBERT
    o.d0 = float4(c[100].rgb * max(c[100].w,dot(n,-c[101].xyz)) + c[102].rgb,c[103].w);
#elif PULSE
    float phase = frac((c[105].x+c[105].y*input.auxiliary.x)*c[105].w);
    float pulse = min(phase,input.auxiliary.w - phase);
    float highlight = pow(saturate(dot(normalize(p.xyz-c[101].xyz),c[100].xyz)),max(c[103].w,1.e-3));
    o.d1 = float4(c[102].rgb*(pulse*c[105].z+highlight*c[103].y),lerp(c[104].w,c[103].x,highlight));
#endif
#endif
    o.d0 = saturate(o.d0);
    return o;
}