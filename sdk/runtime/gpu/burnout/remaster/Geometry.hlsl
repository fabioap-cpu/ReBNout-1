// Colour preserves the title's blend convention. All other targets belong
// to the nearest visible surface. Translucent layers, contact shadows and
// light sprites only modify colour. This keeps them out of the depth map.
struct GeometryOutput {
    float4 radiance : SV_Target0;
    float4 parameters : SV_Target1;
    float4 normalAndKind : SV_Target2;
    float4 albedo : SV_Target3;
};

float3 safeNormal(float3 v) {
    return v * rsqrt(max(dot(v,v), 1.e-18));
}
GeometryOutput encodeSurface(VOut i, float4 colour, float3 albedo, float4 material, float transmission) {
    // Surface derivatives on a single triangle retain fine slopes at a
    // distance where adjacent half-precision depth values are identical.
    float3 face = safeNormal(cross(ddx(i.b1.xyz), ddy(i.b1.xyz)));
    float3 n = i.b0.w > 0.5 ? safeNormal(i.b0.xyz) : face;
    if (dot(n,n) < 0.5) n = float3(0,0,-1);
    if (dot(n, i.b1.xyz) > 0) n = -n;
    // The vertex path supplies view-space Z for every layout. Reading the
    // interpolated coordinate avoids mixing clip W with its reciprocal.
    // A skydome uses object-space coordinates on a unit sphere. Its
    // apparent radius is not a distance to the camera. Mark it as empty
    // space for SSAO, reflections, contact and all shadow cascades.
    float depth = material.x == SURFACE_Sky ? 0 : clamp(abs(i.b1.z), 0.01, 60000);
    GeometryOutput o;
    o.radiance = clamp(colour, 0, float4(8,8,8,1));
    // Split depth into two binary16 fields so that micro-detail remains
    // stable under subpixel camera motion even on long sight lines.
    float coarse = floor(depth * 4) * 0.25;
    o.parameters = float4(coarse, material.yz, depth - coarse);
    o.normalAndKind = float4(n * 0.5 + 0.5, material.x / 255.0);
    // Reference luminance lets the light pass preserve later decals and
    // additive light, including the green start sign and brake sprites.
    o.albedo = saturate(float4(albedo, dot(colour.rgb, float3(0.2126,0.7152,0.0722))));
    return o;
}
