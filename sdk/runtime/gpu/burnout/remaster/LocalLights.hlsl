// The headlights and tail lamps share a vehicle transform, but the
// receiving surface sees two physical sources. Use the transverse axis
// even on hills so a car's heading, not the camera, controls the beams.
float3 incidentLamp(float3 offset, float3 axis, float3 energy, float range,
                    float sourceSize, float kind, float3 N, float3 V,
                    float3 base, float3 f0, float roughness, float metal,
                    float ao, bool vehicle, bool road) {
    float d2 = dot(offset,offset);
    float r2 = range*range;
    if (d2 >= r2 || d2 < 0.004) return 0;
    float3 L = offset*rsqrt(d2);
    if (dot(L,N) <= 0.0001) return 0;
    float cosine = -dot(axis,L);
    float power;
    if (kind < 0.5) {
        float aperture = smoothstep(0.30,0.88,cosine);
        power = (600+58*sourceSize)*aperture/(17+d2);
        if (!road) power *= vehicle ? 0.60 : 0.75;
    } else if (kind < 1.5) {
        // A low beam is wider horizontally than vertically. Its upper
        // edge follows the projected pitch instead of pointing skywards.
        float pitch = L.y + axis.y;
        // Most flux travels in a narrow band just below the horizon.
        // The soft shoulder lights the pavement immediately beside it.
        float cutoff = smoothstep(-0.035,-0.011,pitch);
        float hotspot = 1-smoothstep(-0.014,0.091,pitch);
        float longBeam = 22500*hotspot*hotspot*smoothstep(0.936,0.994,cosine);
        float spill = 360*smoothstep(0.808,0.991,cosine);
        power = (longBeam + spill)*cutoff*smoothstep(0.6,6.0,d2)/(29+d2);
        // High incidence on a sign should not turn its entire face white.
        power /= 1 + power * (road ? 0.008 : 0.074);
    } else {
        power = 12*smoothstep(-0.14,0.92,cosine)/(1.35+d2);
    }
    if (power < 0.0005) return 0;
    float edge = saturate(1 - (d2*d2)/(r2*r2));
    float3 incoming = energy*(power*edge*edge);
    // Keep a finite highlight on smooth paint and on the wet road.
    float spread = kind < 0.5 ? 0.34 : 0.12;
    float alpha = sqrt(saturate(roughness*roughness + spread*rsqrt(d2)));
    Brdf lobe = directBrdf(N,V,L,base,f0,alpha,metal);
    float3 spec = lobe.specular;
    if (vehicle) {
        Brdf clearcoat = directBrdf(N,V,L,0,0.045,max(0.17,alpha*0.68),0);
        spec += clearcoat.specular;
    }
    return incoming * (lobe.diffuse*ao + spec);
}

float3 localLighting(float3 world, float3 N, float3 V, float3 base, float3 f0,
                     float roughness, float metal, float ao, bool vehicle, bool road) {
    float3 lit = 0;
    [loop] for (uint j=0; j < min(32u,(uint)localCount); ++j) {
        LocalLight lamp = lamps[j];
        float3 offset = lamp.position.xyz - world;
        float range = lamp.position.w;
        if (dot(offset,offset) > (range+1)*(range+1)) continue;
        float kind = lamp.energy.w;
        if ((sunlight.w==26 && kind!=1) || (sunlight.w==27 && kind!=2)) continue;
        // Keep a car's own bulbs from tinting its bumpers and exhaust.
        if (vehicle && kind >= 0.5 && dot(offset,offset)<2.56) continue;
        float3 axis = normalize(lamp.axis.xyz);
        if (kind < 0.5) {
            lit += incidentLamp(offset,axis,lamp.energy.rgb,range,lamp.axis.w,kind,
                                N,V,base,f0,roughness,metal,ao,vehicle,road);
        } else {
            // At a near-vertical angle (a crash) do not generate NaNs.
            float3 side = float3(axis.z,0,-axis.x);
            side *= 0.66*rsqrt(max(0.001,dot(side,side)));
            lit += incidentLamp(offset+side,axis,lamp.energy.rgb,range,0,kind,
                                N,V,base,f0,roughness,metal,ao,vehicle,road);
            lit += incidentLamp(offset-side,axis,lamp.energy.rgb,range,0,kind,
                                N,V,base,f0,roughness,metal,ao,vehicle,road);
        }
    }
    return min(lit,6);
}

// Thin shafts in the mist are integrated against the visible segment of
// the camera ray. Foreground geometry therefore hides distant light bulbs.
float3 lampScattering(float3 viewPos, float3 worldRay, float depth) {
    float3 origin = float3(cameraRight.w, cameraUp.w, cameraForward.w);
    float3 glow = 0;
    float limit = depth > 0.01 ? length(viewPos) : 1500;
    [loop] for (uint j=0; j<min(16u,(uint)poleCount); ++j) {
        float3 delta = lamps[j].position.xyz-origin;
        float z = dot(delta,worldRay);
        if (z<0 || z>limit+2) continue;
        float3 offset = worldRay*min(z,limit)-delta;
        float halo = saturate(1-dot(offset,offset)/110);
        float cone = saturate(-offset.y*0.22+0.4);
        glow += lamps[j].energy.rgb * (0.015*halo*halo*cone*saturate(z*0.053));
    }
    return glow;
}
