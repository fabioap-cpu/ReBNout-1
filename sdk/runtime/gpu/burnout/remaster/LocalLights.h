#pragma once

#include "gpu/burnout/remaster/Lighting.h"
#include "gpu/burnout/remaster/Materials.h"
#include <array>
#include <cstdint>

namespace gpu {
struct Assembled;
}

namespace gpu::remaster {

// position.w is the physical falloff radius. energy.w identifies the
// emitter shape. The three rows for each light match LocalLights.hlsl.
struct LocalLight {
    Row position{};
    Row energy{};
    Row axis{};
};
struct LightList {
    static constexpr unsigned capacity = 32;
    Row environment{}; // night, dusk, local count, number of street lamps
    std::array<LocalLight, capacity> lamps{};
    Row viewport{0, 0, 1, 1};
};
static_assert(sizeof(LocalLight) == 48 && sizeof(LightList) == 1568);

class LocalLights {
public:
    void start(const TrackLibrary* course);
    void observeFlares(const Assembled& draw);
    void observeCar(const Registers& c);
    LightList select(const Camera& camera);

private:
    std::shared_ptr<const StreetLamps> street_;
    struct Car { Row centre, forward, right; };
    struct Flare { float x, y, depth, width; uint32_t colour; };
    std::array<Car, 12> cars_{};
    std::array<Flare, 320> flares_{};
    unsigned carCount_ = 0, flareCount_ = 0;
    float night_ = 0, dusk_ = 0;
    unsigned selectStreetLamps(const Camera& camera, LightList& list) const;
};

} // namespace gpu::remaster
