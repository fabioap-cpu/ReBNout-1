#include "gpu/burnout/remaster/LocalLights.h"
#include "gpu/vertex.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <dxgiformat.h>

namespace gpu::remaster {
namespace {
float distance2(const Row& a, const Row& b) {
    const float x=a[0]-b[0], y=a[1]-b[1], z=a[2]-b[2];
    return x*x + y*y + z*z;
}
bool finitePosition(const Row& a) {
    return std::abs(a[0])<1.e6f && std::abs(a[1])<1.e6f && std::abs(a[2])<1.e6f;
}
float project(const Row& a, const Row& b, const Row& axis) {
    return (a[0]-b[0])*axis[0] + (a[1]-b[1])*axis[1] + (a[2]-b[2])*axis[2];
}
} // namespace

void LocalLights::start(const TrackLibrary* course) {
    street_=course ? course->streetLights() : nullptr;
    night_=course ? course->night : 0;
    dusk_=course ? course->dusk : 0;
    carCount_=flareCount_=0;
}

void LocalLights::observeCar(const Registers& c) {
    // The undamaged glass is submitted in the vehicle's rigid reference
    // frame once per body. Doors, mirrors and bumpers have separate local
    // transforms and must not each spawn a new pair of headlamps.
    if (!(c[108][3]>0.01f && c[108][3]<0.82f && c[106][1]>0.5f)) return;
    if (carCount_ == cars_.size()) return;
    Row centre{c[100][3],c[101][3],c[102][3],1};
    if (!finitePosition(centre)) return;
    for (unsigned i=0; i<carCount_; ++i)
        if (distance2(cars_[i].centre, centre)<1.0f) return;
    Row forward{c[100][2],c[101][2],c[102][2],0};
    Row right{c[100][0],c[101][0],c[102][0],0};
    if (std::abs(distance2(forward, Row{})-1)>0.20f ||
        std::abs(distance2(right, Row{})-1)>0.20f ||
        !finitePosition(forward) || !finitePosition(right)) return;
    cars_[carCount_++] = {centre, forward, right};
}

void LocalLights::observeFlares(const Assembled& draw) {
    // Capture only uniform-colour additive quads, with depth testing on.
    // No HUD primitives, target coordinates, texture addresses or readbacks.
    if ((draw.regs & 9) != 9 || draw.topology != Topology::Triangles || draw.strip ||
        draw.elements[0].format != DXGI_FORMAT_R32G32B32A32_FLOAT) return;
    const unsigned count = draw.index_count ? draw.index_count : draw.draw_count;
    if ((draw.index_count && !draw.index_src) || count % 6) return;
    auto read = [&](unsigned j, unsigned slot, void* dest, size_t bytes) {
        int64_t index = j;
        if (draw.index_count) {
            index = draw.index16 ? static_cast<const uint16_t*>(draw.index_src)[j]
                                 : static_cast<const uint32_t*>(draw.index_src)[j];
            index += draw.base_vertex;
        }
        const auto attr = draw.elements[slot];
        if (index < 0 || attr.buffer >= draw.buffers.size()) return false;
        const auto& buffer = draw.buffers[attr.buffer];
        if (!buffer.src || !buffer.stride || uint64_t(index) > buffer.bytes / buffer.stride) return false;
        const size_t offset = size_t(index) * buffer.stride + attr.offset;
        if (offset > buffer.bytes || bytes > buffer.bytes - offset) return false;
        std::memcpy(dest, buffer.src + offset, bytes);
        return true;
    };
    for (unsigned j = 0; j < count && flareCount_ < flares_.size(); j += 6) {
        // Indices 0 and 2 form a diagonal of the projected quad.
        Row a{}, b{};
        uint32_t colour = 0, other = 0;
        if (!read(j,0,a.data(),16) || !read(j+2,0,b.data(),16) ||
            !read(j,3,&colour,4) || !read(j+2,3,&other,4)) return;
        if (other != colour || (colour >> 24) < 2 || !(a[2]>0 && a[2]<1) ||
            a[2]!=b[2] || !(std::abs(b[0]-a[0])>0.15f) || !(std::abs(b[1]-a[1])>0.15f)) continue;
        flares_[flareCount_++] = {(a[0]+b[0])*0.5f,(a[1]+b[1])*0.5f,a[2],std::abs(b[0]-a[0]),colour};
    }
}

unsigned LocalLights::selectStreetLamps(const Camera& camera, LightList& list) const {
    if (!street_ || night_==0) return 0;
    // Do not re-project bulbs from flares. The same lamp stays in place
    // through pauses, camera cuts, occlusion and changing fields of view.
    struct Candidate { float rank; const StreetLamp* lamp; };
    constexpr unsigned maxVisible = 16;
    std::array<Candidate,maxVisible+1> active{};
    unsigned count=0;
    for (const auto& lamp : *street_) {
        Row p{lamp.location[0],lamp.location[1],lamp.location[2],0};
        const float distance = distance2(p,camera.eye);
        if (distance>125*125) continue;
        const float z = project(p,camera.eye,camera.forward);
        if (z<-48) continue;
        const float score = distance + std::max(-z,0.f)*32.f;
        if (count==active.size() && score>=active[count-1].rank) continue;
        unsigned at=std::min(count,unsigned(active.size()-1));
        while (at && active[at-1].rank > score) {
            active[at]=active[at-1];
            --at;
        }
        active[at]={score,&lamp};
        if (count<active.size()) ++count;
    }
    const float limit = count>maxVisible ? active[maxVisible].rank : 125*125;
    unsigned n=0;
    for (unsigned j=0; j<std::min(count,maxVisible); ++j) {
        const auto& lamp = *active[j].lamp;
        float falloff = std::clamp((limit-active[j].rank)/std::max(1.f,0.30f*limit),0.f,1.f);
        float strength=night_*falloff*std::clamp(lamp.intensity,0.34f,1.8f);
        if (strength<=0) continue;
        float radius = std::clamp(17.f + lamp.extent*1.9f,26.f,49.f);
        const auto& p=lamp.location;
        const auto& c=lamp.colour;
        list.lamps[n++]={{p[0],p[1],p[2],radius},
            {c[0]*strength,c[1]*strength,c[2]*strength,0}, {0,-1,0,lamp.extent}};
    }
    return n;
}

LightList LocalLights::select(const Camera& camera) {
    LightList result{};
    result.environment = {night_,dusk_,0,0};
    if (!camera.measured || camera.screen[0] == 0 || camera.screen[1] == 0) return result;
    std::array<float,12> brakes{};
    for (unsigned n=0; n<flareCount_; ++n) {
        const auto& sprite = flares_[n];
        float z = camera.depthBias / (sprite.depth - camera.depthScale);
        if (!(z>0 && z<155)) continue;
        const float u = (sprite.x-camera.screen[2])/camera.screen[0];
        const float v = (sprite.y-camera.screen[3])/camera.screen[1];
        Row where{};
        for (unsigned k=0; k<3; ++k)
            where[k] = camera.eye[k]+z*(camera.forward[k]+u*camera.right[k]+v*camera.up[k]);
        if (!finitePosition(where)) continue;
        float red = float(sprite.colour>>16&255), green = float(sprite.colour>>8&255);
        float blue = float(sprite.colour&255);
        float width = sprite.width*z/std::abs(camera.screen[0]);
        if (width < 2 && red > 48 && red > 2.2f*std::max(green,blue)) {
            // Associate a real rear flare with the nearest visible car. The
            // title biases its depth to clear the lens, so allow that offset.
            unsigned nearest = carCount_;
            float best = 12.25f;
            for (unsigned j=0; j<carCount_; ++j) {
                const auto& car = cars_[j];
                float d = distance2(where,car.centre);
                if (d>=best || project(where,car.centre,car.forward)>-0.65f ||
                    std::abs(project(where,car.centre,car.right))>1.3f) continue;
                best = d;
                nearest = j;
            }
            if (nearest < carCount_) brakes[nearest] = std::max(brakes[nearest],std::clamp((red-87)/38,0.f,1.f));
        }
    }

    unsigned count = selectStreetLamps(camera,result);
    result.environment[3] = float(count);
    // Keep room for the player's own beams in a crowded scene.
    std::array<unsigned,12> carOrder{};
    for (unsigned j=0;j<carCount_;++j) carOrder[j]=j;
    std::sort(carOrder.begin(),carOrder.begin()+carCount_,[&](unsigned a,unsigned b) {
        return distance2(cars_[a].centre,camera.eye)<distance2(cars_[b].centre,camera.eye);
    });
    for (unsigned i=0;i<carCount_ && count+2<=result.lamps.size();++i) {
        unsigned j=carOrder[i];
        const auto& car = cars_[j];
        if (distance2(car.centre,camera.eye)>78*78) continue;
        auto at = [&](float offset, float range) {
            Row p = car.centre;
            for (unsigned k=0;k<3;++k) p[k]+=offset*car.forward[k];
            p[1]+=0.12f;
            p[3]=range;
            return p;
        };
        if (night_>0) {
            Row aim=car.forward;
            aim[1]-=0.038f;
            result.lamps[count++]={at(1.86f,61.0f),{night_,0.94f*night_,0.78f*night_,1},aim};
        }
        if (night_>0 || brakes[j]>0) {
            Row back{-car.forward[0],-car.forward[1],-car.forward[2],0};
            const float intensity = 0.20f*night_ + (0.32f+0.58f*night_)*brakes[j];
            result.lamps[count++]={at(-1.76f,5.6f),{intensity,0.038f*intensity,0.009f*intensity,2},back};
        }
    }
    result.environment[2]=float(count);
    return result;
}

} // namespace gpu::remaster
