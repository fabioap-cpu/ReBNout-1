#include "gpu/burnout/remaster/Materials.h"

#include <algorithm>
#include <atomic>
#include <bitset>
#include <cmath>
#include <mutex>
#include <cstring>
#include "gpu/burnout/remaster/TrackSurfaces.h"
#include <string>

namespace gpu::remaster {
namespace {
std::atomic<std::shared_ptr<const TrackLibrary>> published;
constexpr uint32_t trackSignature = 0xb2300008;
constexpr uint32_t maxTextures = 1024;
constexpr size_t nameSize = 32;

std::string lower(std::string_view text) {
    std::string result(text);
    for (auto& ch : result)
        if (ch >= 'A' && ch <= 'Z') ch = char(ch - 'A' + 'a');
    return result;
}
} // namespace

Material classify(std::string_view name) {
    auto key = lower(name);
    // Each family has one reference dry roughness. Keep it continuous
    // through lane changes and transitions to a neighbouring shoulder.
    auto lane = [&](Surface kind) {
        Material road = properties(kind);
        if (kind == Surface::WetRoad) return road;
        if (key.starts_with("dst_")) road.roughness=0.755f;
        else if (key.starts_with("fwy_")) road.roughness=0.675f;
        else if (key.starts_with("cst_")) road.roughness=0.705f;
        else if (key.starts_with("apt_")) road.roughness=0.660f;
        else if (key.starts_with("mnt_")) road.roughness=0.785f;
        else road.roughness=0.720f;
        return road;
    };
    // These are mixed atlases. Their masks are evaluated at the texel,
    // keeping dirt banks, grass, drainage channels and kerbs distinct.
    if (key == "dst_rdoffdesert" || key == "dst_rdoffdesert2" ||
        key == "dst_rdoffwht" || key == "dst_rdoffwht_ct")
        return lane(Surface::DesertShoulder);
    if (key == "dst_rdoff_wline") return lane(Surface::DustShoulder);
    if (key == "fwy_mud") return lane(Surface::MudShoulder);
    if (key == "cst_road2gravel") return lane(Surface::GravelShoulder);
    if (key == "cty_roadedge") return lane(Surface::CityKerb);
    if (key == "fwy_hdshldcln") return lane(Surface::FreewayKerb);
    if (key == "cst_roadedge2" || key == "cst_roadgutter" ||
        key == "fwy_mroadshld" || key == "fwy_mroadshldch" ||
        key == "dst_roadoff01" || key == "apt_rd_maint_edg")
        return lane(Surface::RoadEdge);
    // These are entire lane atlases with painted lines, not decal polygons.
    if (key == "cst_roadwchev" || key == "cst_roadwdash" || key == "cst_roadwline" ||
        key == "cst_roadydash" || key == "cst_roadyline" || key == "cst_roadchevs" ||
        key == "cty_roadline" || key == "dst_rddot1" || key == "dst_rddotw_y")
        return lane(Surface::Asphalt);
    if (key == "apt_runway_greyw") return lane(Surface::WetRoad);
    // The street arrows and lane text live in the extra decal sheets.
    // These are drawn over the lane with normal alpha blending, unlike
    // the separate, luminous route indicators.
    if (key == "cty_decal" || key == "cst_decal" ||
        key == "dst_decal" || key == "fwy_decal")
        return properties(Surface::Marking);
    if (key == "d_arrws" || key == "d_barrier") return properties(Surface::Gate);
    switch (trackSurface(key)) {
    case TrackSurface::Masonry: return properties(Surface::Masonry);
    case TrackSurface::Asphalt: return lane(Surface::Asphalt);
    case TrackSurface::WetRoad: return lane(Surface::WetRoad);
    case TrackSurface::Vegetation: return properties(Surface::Vegetation);
    case TrackSurface::Ground: return properties(Surface::Ground);
    case TrackSurface::Metal: return properties(Surface::Metal);
    case TrackSurface::Glass: return properties(Surface::Glass);
    case TrackSurface::Luminous: return properties(Surface::Luminous);
    case TrackSurface::Water: return properties(Surface::Water);
    case TrackSurface::Sky: return properties(Surface::Sky);
    case TrackSurface::Marking: return properties(Surface::Marking);
    case TrackSurface::Concrete: return properties(Surface::Concrete);
    case TrackSurface::Wood: return properties(Surface::Wood);
    case TrackSurface::Fabric: return properties(Surface::Fabric);
    case TrackSurface::Stone: return properties(Surface::Stone);
    case TrackSurface::Snow: return properties(Surface::Snow);
    case TrackSurface::Sand: return properties(Surface::Sand);
    case TrackSurface::Sign: return properties(Surface::Sign);
    case TrackSurface::FoliageCard: return properties(Surface::FoliageCard);
    case TrackSurface::Landscape: return properties(Surface::Landscape);
    case TrackSurface::Barrier: return properties(Surface::Barrier);
    case TrackSurface::LightSprite: return properties(Surface::LightSprite);
    case TrackSurface::Composite: return properties(Surface::Composite);
    case TrackSurface::Unmapped: return {};
    }
    return {};
}

Material TrackLibrary::lookup(uint32_t image, uint32_t width, uint32_t height) const {
    auto match = textures.find(image);
    if (match == textures.end() || match->second.width != width || match->second.height != height)
        return {};
    return match->second.material;
}

TrackLibrary decodeTrack(std::span<const std::byte> bytes, uint32_t base) {
    TrackLibrary result;
    if (bytes.size() < 24) return result;
    auto word = [&](size_t offset) {
        uint32_t value;
        std::memcpy(&value, bytes.data() + offset, sizeof(value));
        return value;
    };
    if (word(0) != trackSignature) return result;
    const auto count = word(16);
    const auto tableAddress = word(20);
    if (!count || count > maxTextures || tableAddress < base) return result;
    const size_t table = tableAddress - base;
    if (table > bytes.size() || count > (bytes.size() - table) / 4) return result;
    result.textures.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        const auto address = word(table + i * 4);
        if (address < base) return {};
        const size_t entry = address - base;
        if (entry > bytes.size() || bytes.size() - entry < 184) return {};
        const auto width = word(entry + 108);
        const auto height = word(entry + 112);
        const auto pixels = word(entry + 180);
        if (!width || !height || width > 8192 || height > 8192 || !pixels) return {};
        const char* text = reinterpret_cast<const char*>(bytes.data() + entry + 16);
        const auto end = std::find(text, text + nameSize, '\0');
        if (end == text) return {};
        const auto key = lower(std::string_view(text, size_t(end - text)));
        // Match a sky set, including the reversed layouts. Fog luminance
        // also varies in tunnels and must never switch the headlights.
        if (key == "cst_skydark" || key == "apt_skylong") result.night = 1;
        if (key == "fwy_sunset_04" || key == "skyshort" || key == "skyp2p1") result.dusk = 1;
        const auto material = classify(key);
        result.textures.emplace(pixels, TextureRecord{width, height, material});
    }
    return result;
}

// The streamed world has four adjacent light lists. List 1 describes
// reflected sprites on wet ground. Only list 3 contains the actual bulbs
// of the street lamps. Copy those records once, without retaining pointers
// into the streaming ring or using frame-dependent billboard coordinates.
struct StreetDirectory {
    static constexpr unsigned maxSectors = 256;
    static constexpr size_t maxLights = 4096;
    std::string course;
    bool reverse{};
    std::bitset<maxSectors> loaded;
    std::mutex writer;
    std::atomic<std::shared_ptr<const StreetLamps>> lamps;
};

std::shared_ptr<const StreetLamps> TrackLibrary::streetLights() const {
    return streetDirectory ? streetDirectory->lamps.load(std::memory_order_acquire) : nullptr;
}

static std::string_view fileStem(std::string_view path) {
    auto slash = path.find_last_of("/\\");
    if (slash != path.npos) path.remove_prefix(slash+1);
    auto dot = path.rfind('.');
    return path.substr(0,dot);
}

static bool reversedCourse(std::string_view path) {
    return path.find("/reverse/") != path.npos || path.find("\\reverse\\") != path.npos;
}

void observeWorldRead(std::string_view path, uint64_t offset, const void* data, size_t length) {
    if (!data || offset%worldSectorSize || length<0x920 || path.size()<5) return;
    const auto suffix = lower(path.substr(path.size()-4));
    if (suffix != ".psw" && suffix != ".p2w") return;
    const auto course = currentTrack();
    if (!course || !course->streetDirectory) return;
    auto& directory = *course->streetDirectory;
    const auto index = offset/worldSectorSize;
    if (index >= directory.maxSectors || lower(fileStem(path)) != directory.course ||
        reversedCourse(lower(path)) != directory.reverse) return;
    std::lock_guard lock(directory.writer);
    if (directory.loaded.test(index)) return;

    const auto bytes = static_cast<const std::byte*>(data);
    auto word = [&](size_t at) {
        uint32_t result;
        std::memcpy(&result,bytes+at,4);
        return result;
    };
    constexpr size_t stride = 48;
    if (word(0xc0) != worldSectorSize) return;
    size_t cursor = word(0x908);
    const auto limit = std::min(length,size_t(worldSectorSize));
    if (cursor<0x920 || cursor>limit || (cursor&15)) return;
    for (unsigned group=0; group<4; ++group) {
        size_t count = word(0x8f8+4*group);
        if (word(0x908+4*group)!=cursor || count>(limit-cursor)/stride) return;
        if (group!=3) cursor+=count*stride;
    }
    const size_t count = word(0x904);
    if (count==0) {
        directory.loaded.set(index);
        return;
    }
    // A lamp on the boundary of adjacent sectors can occur twice.
    auto previous = directory.lamps.load(std::memory_order_acquire);
    auto next = std::make_shared<StreetLamps>();
    next->reserve(std::min(directory.maxLights,(previous ? previous->size() : 0)+count));
    if (previous) *next = *previous;
    for (size_t j=0; j<count; ++j) {
        std::array<float,12> record;
        std::memcpy(record.data(),bytes+cursor+j*stride,stride);
        if (!(record[3]>0 && record[3]<10000 && record[4]>0 && record[4]<80 &&
              record[5]>0 && record[5]<32)) return;
        StreetLamp lamp{};
        lamp.extent=record[4];
        lamp.intensity=record[5];
        for (size_t k=0;k<3;++k) {
            if (!(std::abs(record[k]) < 1.e6f && record[k+8]>=0 && record[k+8]<=255)) return;
            lamp.location[k]=record[k];
            lamp.colour[k]=record[k+8]/128.f;
        }
        const auto duplicate = [&](const StreetLamp& old) { return old.location == lamp.location; };
        if (std::none_of(next->begin(),next->end(),duplicate)) {
            if (next->size() == directory.maxLights) return;
            next->push_back(lamp);
        }
    }
    directory.loaded.set(index);
    directory.lamps.store(std::move(next), std::memory_order_release);
}

void observeTrackRead(std::string_view path, uint32_t base, const void* data, size_t length) {
    if (path.size() < 4 || lower(path.substr(path.size() - 4)) != ".pss") return;
    if (!data) length = 0;
    auto bytes = std::span(static_cast<const std::byte*>(data), length);
    // Discard the old map even when a replacement is incomplete. Never use
    // a previous course's classification for a recycled texture address.
    auto course = std::make_shared<TrackLibrary>(decodeTrack(bytes, base));
    if (course->night>0) {
        course->streetDirectory=std::make_shared<StreetDirectory>();
        course->streetDirectory->course=lower(fileStem(path));
        course->streetDirectory->reverse=reversedCourse(lower(path));
    }
    published.store(std::move(course),std::memory_order_release);
}

std::shared_ptr<const TrackLibrary> currentTrack() {
    return published.load(std::memory_order_acquire);
}

} // namespace gpu::remaster
