// Linear-light, energy-conserving microfacet lobes. Direct radiance
// already includes the sun's solid angle. Indirect lighting uses a
// diffuse hemisphere and the local environment captured by the scene.
static const float PI = 3.14159265;
static const float3 Y = float3(0.2126,0.7152,0.0722);

float3 fresnelSchlick(float3 f0, float cosine) {
    float m = 1-saturate(cosine);
    return f0 + (1-f0)*(m*m*m*m*m);
}
float ggxNdf(float NoH, float a2) {
    float d = (1-NoH*NoH) + a2*NoH*NoH;
    return a2 / max(PI*d*d,1.e-9);
}
float smithGGX(float NoL, float NoV, float a2) {
    float v = NoL * sqrt(NoV*NoV*(1-a2)+a2);
    float l = NoV * sqrt(NoL*NoL*(1-a2)+a2);
    return 0.5/max(v+l,1.e-5);
}

struct Brdf {
    float3 diffuse;
    float3 specular;
};

Brdf directBrdf(float3 N, float3 V, float3 L, float3 albedoLinear, float3 f0, float roughness, float metal) {
    float3 H = normalize(V + L);
    float NoL = saturate(dot(N,L));
    float NoV = max(0.002, saturate(dot(N,V)));
    float a = max(0.012,roughness*roughness);
    float3 F = fresnelSchlick(f0,dot(V,H));
    float D = ggxNdf(saturate(dot(N,H)),a*a);
    float G = smithGGX(NoL,NoV,a*a);
    Brdf b;
    b.specular = NoL * F * (D*G);
    b.diffuse = NoL * (1-F) * (1-metal) * albedoLinear / PI;
    return b;
}

float3 localReflection(float3 probe, float3 ray, float3 skyLight, float daytime) {
    // The local view is SDR. Recover sky radiance smoothly without boosting
    // dark buildings by the same amount. Reflections follow world normals.
    float y = dot(probe,Y);
    float skyWeight = smoothstep(0.28,0.70,y)*smoothstep(0.0,0.34,ray.y);
    float bright = smoothstep(0.36,0.85,y);
    float3 radiance = probe*probe*lerp(1.15+1.36*skyWeight,1.10+1.12*bright,night);
    float3 upper = lerp(0.12*skyLight,skyLight,saturate(ray.y*3));
    return radiance + upper * daytime * 0.055;
}

float3 filteredProbe(float3 N, float3 V, float3 ray, float3 skyLight, float3 env,
                     float roughness, float3 f0) {
    float NoV = saturate(dot(N,V));
    float3 F = fresnelSchlick(f0,NoV);
    float horizon = saturate(0.32+ray.y*1.9);
    float3 alongRay = lerp(skyLight*0.12, skyLight, horizon);
    float3 specular = lerp(env,alongRay,roughness*roughness);
    return (1-0.79*roughness)*F*specular;
}

float3 carFinish(float3 dye, float3 N, float3 V, float3 L, float3 sunEnergy, float3 skyLight,
                 float3 probe, float3 indirect, float roughness, float ao, uint type, float daytime) {
    float3 R = reflect(-V,N);
    // Resolve the moving six-face probe in linear light. The four side
    // faces include the buildings. The top cap in the original capture
    // can be an untextured colour. A second, broad lobe samples the skyline.
    float3 oblique = normalize(float3(R.x, R.y*0.32, R.z));
    float3 skyline = reflectionCube.SampleLevel(linearClamp,oblique,0).rgb;
    float3 live = reflectionCube.SampleLevel(linearClamp,R,0).rgb;
    float3 captured = lerp(probe,live,0.67*step(0.001,dot(live,Y)));
    float3 env = localReflection(captured,R,skyLight,daytime);
    float3 broad = localReflection(skyline,oblique,skyLight,daytime);
    // Skylight above the horizon remains visible in unlit stretches
    // between street lamps, even when the probe has a black upper cap.
    float3 scattered = night * skyLight * smoothstep(-0.07,0.58,R.y);
    env += scattered * 0.47;
    broad += scattered * 0.21;
    float elevation = smoothstep(0.31,0.84,R.y);
    // Keep the horizon visible on steeply raked glass and horizontal paint.
    env = lerp(env, broad, 0.60*elevation);
    float NoV = saturate(dot(N,V));
    if (type == SURFACE_VehicleGlass) {
        // Smoked safety glass. The second interface adds a smaller reflection.
        float3 tint = float3(0.047,0.073,0.092);
        float3 transmission = float3(0.55,0.73,0.81);
        float3 fresnel = fresnelSchlick(0.043,NoV);
        float3 internal = broad*transmission*transmission*(1-fresnel)*fresnel;
        float3 spec = filteredProbe(N,V,R,skyLight,env,roughness,0.043);
        Brdf glass = directBrdf(N,V,L,0,0.043,0.12,0);
        float3 cabin = tint*tint*(0.25+indirect);
        return cabin + spec*0.86 + internal*0.92 + min(5,glass.specular*sunEnergy);
    }
    if (type == SURFACE_Chrome) {
        Brdf chrome = directBrdf(N,V,L,0,0.64,roughness,1);
        return filteredProbe(N,V,R,skyLight,env,roughness,0.63) * ao + min(7,chrome.specular*sunEnergy);
    }
    // A dielectric clear coat above a metallic flake base. Light passing
    // through the top layer is attenuated both on entry and on exit.
    float NoL = saturate(dot(N,L));
    float3 topF = fresnelSchlick(0.045,NoV);
    float3 through = (1-topF) * (1-fresnelSchlick(0.045,NoL));
    float3 flakes = lerp(0.039,dye,0.34);
    Brdf base = directBrdf(N,V,L,dye,flakes,0.36,0.26);
    Brdf coat = directBrdf(N,V,L,0,0.045,0.165,0);
    float3 direct = (base.diffuse + base.specular)*through + coat.specular;
    float3 ambient = dye * indirect * (0.57+0.53*night) * (1-topF);
    ambient += dye * skyLight * night * (0.19+0.26*saturate(N.y));
    ambient += dye * broad * (0.14+0.12*night);
    float3 reflection = filteredProbe(N,V,R,skyLight,env,roughness,0.045);
    reflection += filteredProbe(N,V,R,skyLight,env,0.34,flakes)*0.40*(1-topF);
    return min(direct*sunEnergy,8) + (ambient+reflection*1.17) * ao;
}
