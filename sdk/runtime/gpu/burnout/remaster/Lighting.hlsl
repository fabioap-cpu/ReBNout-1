// Match a lens to the vehicle's rear emitter. Some sunset courses draw
// a second pass over the lens itself, independently of the visible flare.
// Geometry alone must never turn a parked car's lights on in daylight.
float rearSignal(float3 world) {
    if (night >= 1) return 1;
    float signal = night;
    [loop] for (uint j = (uint)poleCount; j < min(32u,(uint)localCount); ++j) {
        LocalLight lamp = lamps[j];
        if (lamp.energy.w != 2) continue;
        float3 delta = world-lamp.position.xyz;
        if (dot(delta,delta) > 3.24) continue;
        float braking = saturate((lamp.energy.r-0.20*night)/(0.32+0.58*night));
        signal = max(signal,braking);
    }
    return signal;
}

// Resolve the nearest surface in linear space. Sky, signs and sprite
// coverage have dedicated paths. UI is rendered after this pass.
float3 lightScene(ScreenVertex i) : SV_Target {
    const float debug = sunlight.w;
    // t3 aliases the particle layer for this pass only. Sprites were
    // depth tested when submitted. Scatter them over the lit surface
    // before HDR bloom, leaving albedo, depth and normals untouched.
    float4 particles = bloom.SampleLevel(pointClamp,i.uv,0);
    if (debug == 28) return particles.rgb;
    if (debug == 29) return particles.aaa;
    // Many small additive quads can land in the same pixel at a distance.
    // Compress only the excess over the alpha-covered smoke or mist.
    float3 glints = max(0, particles.rgb - particles.a);
    float peak = max(glints.r,max(glints.g,glints.b));
    particles.rgb -= glints*(1-rcp(1+peak*lerp(0.82,2.4,night)));
    if (debug == 10 || (debug>=15 && debug<=17) || debug==20) {
        uint layer = debug==10 ? 0 : debug==20 ? 3 : (uint)(debug-15);
        float z = sunDepth.SampleLevel(pointClamp,float3(i.uv,layer),0);
        return (z >= 1 ? 0 : saturate(0.5+(z-0.5)*(layer==3 ? 36 : 5))).xxx;
    }
    float4 material = surfaces.SampleLevel(pointClamp,i.uv,0);
    float4 attr = normals.SampleLevel(pointClamp,i.uv,0);
    float4 detail = albedo.SampleLevel(pointClamp,i.uv,0);
    float3 colour = clamp(source.SampleLevel(pointClamp,i.uv,0).rgb,0,5);
    float3 scene = colour*colour;
    float depth = material.x + material.w;
    float3 viewPos = viewPoint(i.uv,max(depth,0.001));
    float3 world = worldPosition(viewPos);
    float3 N = normalize(worldDirection(attr.xyz*2-1));
    float3 V = normalize(-worldDirection(viewPos));
    float3 L = sun.xyz;
    uint type = (uint)round(attr.a*255);
    float day = (1-night)*lerp(0.56+0.44*smoothstep(0.12,0.54,dot(haze,Y)),0.54,dusk);
    float3 skyLight = lerp(haze*haze,float3(0.55,0.70,0.97),day*0.73);
    skyLight = lerp(skyLight,float3(0.64,0.40,0.24),0.50*dusk);
    skyLight = lerp(skyLight,float3(0.076,0.124,0.247),night);
    float3 mist = night > 0 ? lampScattering(viewPos,-V,depth) : 0;
    bool background = type == SURFACE_Sky || type == SURFACE_Landscape;
    if (depth < 0.01 || shadowInfo.w == 0 || background) {
        if (debug > 0) return 0;
        float horizon = saturate(1-abs(V.y)*3);
        float halo = pow(saturate(dot(-V,L)),18) * sun.w;
        float amount = smoothstep(0.12,0.54,dot(colour,Y))*day;
        float3 lightSky = scene*(1+0.22*amount) + amount*(0.14*horizon*skyLight+0.58*halo*sunlight.rgb);
        // Keep highlight texture in bright sunset clouds. Preserve the
        // additional radiance of sun sprites composited over the dome.
        if (type == SURFACE_Sky && material.z > 0.5) {
            float peakSky = max(lightSky.r, max(lightSky.g, lightSky.b));
            float excess = max(0,peakSky-0.58);
            float shoulder = excess - excess/(1+3.1*excess);
            float sprite = smoothstep(0.035,0.18,dot(colour,Y)-detail.a);
            lightSky *= 1 - (1-sprite) * lerp(0.43,1,dusk) * shoulder / max(peakSky,0.001);
        }
        // Distant city lighting brightens the horizon at night.
        float3 nightSky = scene*float3(0.58,0.83,1.36) + float3(0.014,0.021,0.048)*horizon*horizon;
        return (lerp(lightSky,nightSky,night) + mist)*(1-particles.a) + particles.rgb;
    }
    bool margin = type==SURFACE_RoadEdge;
    float coverage = margin ? saturate(material.z)*smoothstep(0.78,0.91,N.y) : 1;
    bool road = type==SURFACE_Asphalt || type==SURFACE_WetRoad || (margin && coverage>0.001);
    bool car = type==SURFACE_Paint || type==SURFACE_VehicleGlass || type==SURFACE_Chrome;
    bool lens = type==SURFACE_TailLens;
    bool facade = type==SURFACE_GlazedFacade;
    bool wheel = type==SURFACE_VehiclePart || type==SURFACE_Rubber;
    bool plant = type==SURFACE_Vegetation || type==SURFACE_FoliageCard;
    bool water = type==SURFACE_Water;
    bool gate = type==SURFACE_Gate;
    float3 geometric = N;
    float shade = sunVisibility(viewPos,N);
    float contact = 0;
    [branch] if (!car && !plant && !gate && type!=SURFACE_TailLens && type!=SURFACE_VehiclePart)
        contact = groundOcclusion(viewPos,geometric);
    float ao = saturate(visibilityAt(i.uv,depth));
    float roughness = clamp(material.y,0.06,1);
    float3 f0 = margin ? 0.035 : material.zzz;
    float metal = type==SURFACE_Metal || type==SURFACE_Barrier ? 0.67 : 0;
    float footprint = max(2*halfExtent.y*pixel.y*depth/viewRect.w,0.0008);
    float3 linearMap = detail.rgb*detail.rgb;
    float3 base = scene;
    float wetness = 0;
    float visibility = 1-smoothstep(38,150,depth);
    float brighter = max(0,dot(colour,Y)-detail.a-0.035);
    float3 lights = scene*saturate(3*brighter);
    if (road && depth<175) {
        Pavement surface = pavement(world,footprint*rsqrt(max(0.055,dot(N,V))),N,detail.rgb,type==SURFACE_WetRoad,type==SURFACE_WetRoad ? 0.66 : material.y);
        base = lerp(linearMap,surface.albedo,coverage);
        N = normalize(lerp(N,surface.normal,coverage));
        roughness = lerp(0.89,surface.roughness,coverage);
        f0 = lerp(0.033,surface.f0,coverage);
        ao *= lerp(1,surface.ao,coverage);
        wetness = surface.water*coverage;
        // Decals and skid marks are separate geometry drawn after the
        // road. Reapply just the relative attenuation from those draws.
        float decal = saturate((dot(colour,Y)+0.01)/(detail.a+0.01));
        base *= decal*decal;
    } else if (car) {
        base = scene*0.87;
    } else if (lens) {
        base = linearMap*float3(0.42,0.13,0.12);
    } else if (!gate) {
        // Vertex tint supplies the time of day and local tunnel light.
        // Fine surface detail comes from albedo, never from a shadow mask.
        float blend = plant ? 0.44 : type==SURFACE_Composite ? 0.39 : 0.27;
        base = lerp(scene,linearMap,blend*day);
        if (plant) base *= float3(0.82,1.10,0.73);
        if (wheel) base = (scene*0.82+linearMap*0.18)*0.46;
        if (type==SURFACE_Solid) base = scene;
    }

    float3 skyIrradiance = lerp(float3(0.24,0.21,0.20),float3(0.49,0.57,0.68),saturate(N.y*0.5+0.5));
    float3 ambient = skyIrradiance * (0.25 + 0.75*day);
    ambient = lerp(ambient,float3(0.125,0.137,0.184),0.48*dusk);
    ambient = lerp(ambient,float3(0.083,0.125,0.218)*(0.65+0.35*saturate(N.y)),night);
    float3 sunEnergy = sunlight.rgb * float3(1.0,0.96,1.03) * (PI*2.50*shade*day*sun.w);
    sunEnergy += night*float3(0.108,0.173,0.320)*(PI*shade);
    float3 R = reflect(-V,N);
    float environment = saturate(0.12 + 1.65*R.y);
    float3 sky = lerp(0.065*skyLight,skyLight,environment);
    float3 reflection = filteredProbe(N,V,R,skyLight,sky,roughness,f0);
    reflection *= (0.56+0.44*shade) * (road ? 1-roughness : 0.65);
    if ((road && night>0.0) || facade) {
        float3 image = reflectionCube.SampleLevel(linearClamp,R,0).rgb;
        float3 radiance = localReflection(image,R,skyLight,day);
        float3 reflected = filteredProbe(N,V,R,skyLight,radiance,roughness,f0);
        reflection = lerp(reflection,reflected,facade ? 0.75 : 0.82);
    }
    if (!car && roughness<0.39+night*0.11 && depth<78 && !plant) {
        float3 D = viewDirection(R);
        if (D.z > -0.5) {
            float4 hit = traceScene(viewPos + viewDirection(geometric)*0.035,D);
            float3 fresnel = fresnelSchlick(f0,dot(N,V));
            reflection = lerp(reflection,hit.rgb*fresnel,hit.a*(1-roughness));
        }
    }
    Brdf brdf = directBrdf(N,V,L,base,f0,roughness,metal);
    float3 specular = min(brdf.specular*sunEnergy,5);
    float3 diffuse = brdf.diffuse*sunEnergy + ambient*base*(1-metal)*(1-f0);
    float3 lit = (diffuse+reflection)*ao + specular;
    if (car) {
        lit = carFinish(base,N,V,L,sunEnergy,skyLight,detail.rgb,ambient,roughness,ao,type,day);
    } else if (lens) {
        // Red pigment alone is not a light source. With the car parked
        // during the day a lens reflects the sky and the surrounding road.
        // Keep additive brake and running-light events from the vehicle.
        float red = saturate(detail.r-max(detail.g,detail.b));
        float glow = smoothstep(0.18,0.77,red);
        float signal = rearSignal(world);
        float overlay = max(colour.r-detail.r,0)*signal;
        lights *= signal;
        float3 plastic = base*(ambient+0.23*shade*day);
        float3 emission = float3(1,0.027,0.006)*(0.47*night*glow+3.8*overlay);
        lit = plastic + reflection*0.37 + emission + min(0.72,specular);
    } else if (facade) {
        // Restore the authored specular mask at skyline distance.
        lit = scene*(0.86+0.14*day) + reflection*1.32 + min(1.1,specular)*0.48;
    } else if (gate) {
        lit = scene*3.35 + linearMap*0.34;
    } else if (plant) {
        lit += base * (0.19+0.35*saturate(-dot(N,L))) * shade * day * float3(0.7,1,0.4);
    } else if (type==SURFACE_Luminous || type==SURFACE_LightSprite) {
        lit += scene*2.15*smoothstep(0.25,0.87,dot(colour,Y));
    } else if (water) {
        lit = lerp(lit,reflection+linearMap*0.58,0.72);
    }
    // Buildings carry original window and sign illumination. The new
    // road, glass, lenses and paint stay live at every time of day.
    if (!road && !car && !lens && !facade && !wheel) {
        float3 city = scene*lerp(1,float3(0.78,0.87,1.08),night);
        float windows = smoothstep(0.40,0.86,dot(colour,Y));
        city += scene*(0.34*night*windows);
        lit = lerp(city,lit,day*(0.34+0.66*sun.w));
    }
    float3 local = 0;
    if (localCount>0 && depth<120 && !gate && !water) {
        float3 lightBase = type==SURFACE_VehicleGlass ? 0.004 : base;
        local = localLighting(world,N,V,lightBase,f0,roughness,metal,ao,car,road);
        lit += local*(car || road || lens ? 1 : 0.48);
    }
    if (gate) lit = scene*2.90 + linearMap*0.26;
    float hazeAmount = 0.25*smoothstep(25,160,depth)*day;
    float3 aerial = lerp(0.58*haze*haze,skyLight,0.32);
    if (car || road || lens || gate || facade || wheel) visibility = 1;
    hazeAmount += 0.19*night*smoothstep(32,185,depth);
    aerial = lerp(aerial,float3(0.024,0.045,0.106),night);
    lit = lerp(lerp(scene,lit,visibility),aerial,hazeAmount);
    lit *= lerp(1,0.072,contact);
    lit = max(lit,lights*(1.52+night*1.22));
    lit += mist;
    if (debug==30) return lens ? float3(rearSignal(world),0.14,0) : 0;
    if (debug==21) return local;
    if (debug==22) return road ? float3(0.02,margin ? 0.32*coverage : 1,wetness) : 0;
    if (debug==23) return lens ? float3(1,0,0) : (facade ? float3(0.1,0.6,1) : 0);
    if (debug==24) return reflectionCube.SampleLevel(linearClamp,R,0).rgb;
    if (debug==26 || debug==27) return road ? local : 0;
    if (debug==25) return float3(night,dusk,min(1,poleCount/16));
    if (debug==1) return frac(type*float3(0.126,0.367,0.721));
    if (debug==2) return attr.xyz*attr.xyz;
    if (debug==3) return shade.xxx;
    if (debug==4) return linearMap;
    if (debug==5) return ao.xxx;
    if (debug==6) return wetness.xxx;
    if (debug==7) return saturate(depth/65).xxx;
    if (debug==8) return reflection;
    if (debug==9) return specular;
    if (debug==11) return float3(frac(world.xz*0.5), 0.1);
    if (debug==12) return float3(roughness,f0.x,wetness);
    if (debug==13) return base;
    if (debug==14) return cascadeWeights(float2(dot(shadowX.xyz,viewPos),dot(shadowY.xyz,viewPos)),depth);
    if (debug==18) return contact.xxx;
    if (debug==19) return type==SURFACE_VehiclePart ? float3(1,0.3,0) : car ? float3(0,0.2,0.42) : 0;
    return max(0,lit)*(1-particles.a) + particles.rgb;
}
