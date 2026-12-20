#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "gpu/state.h"

namespace gpu {

// What the renderer uploads a console texture format as
enum class Host : uint8_t { BGRA8, BC1, BC2, BC3, R32F, R16Unorm, None };

struct FormatInfo {
    const char* name;
    uint8_t bits;      // bits per texel, or bytes per 4x4 block for BC formats
    bool swizzled;     // Morton order in memory
    bool compressed;   // 4x4 blocks
    bool depth;
    Host host;
};

const FormatInfo& Format(uint32_t xbox_format);

// a D3DPixelContainer decoded
struct TextureDesc {
    uint32_t data = 0;  // guest virtual address of level 0
    uint32_t format = 0;
    uint32_t width = 1, height = 1, depth = 1, levels = 1;
    uint32_t pitch = 0;  // linear formats only
    bool cube = false;
    bool linear = false;
};

// A snapshot of one binding. The descriptor owns the current address;
// format always points into the immutable format table. No pixel or palette
// data is retained here, even when two draws refer to the same header.
struct TextureBinding {
    TextureDesc desc{};
    const FormatInfo* format = nullptr;
    explicit operator bool() const { return format != nullptr; }
};

TextureBinding ResolveTexture(uint32_t header);

// Keep this object local to a single draw. Reuse its resolved views for depth
// tests, material selection and constants. A new binding, an explicit write
// or an extension callback can require a fresh read within that draw.
class DrawTextureBindings {
public:
    const TextureBinding& resolve(size_t stage, uint32_t header, bool refresh = false);
    const TextureBinding& operator[](size_t stage) const { return slots_[stage].image; }

private:
    struct Slot {
        TextureBinding image;
        uint64_t generation = 0;
        uint32_t header = 0;
    };
    std::array<Slot, 4> slots_{};
};

// Rows are a borrowed view of the input or the converter's scratch storage.
// Consume before requesting the next subresource. Pitched rows include padding.
struct TextureRows {
    std::span<const uint8_t> bytes;
    uint32_t pitch;
};

class TextureUpload {
public:
    TextureUpload(const TextureDesc& desc, const FormatInfo& format, const uint8_t* pixels,
                  const uint32_t* palette);
    // requestCopy gives extension observers a tightly packed vector even for
    // formats which can normally go straight into an upload allocation.
    TextureRows level(uint32_t face, uint32_t mip, bool requestCopy = false);
    const std::vector<uint8_t>& decoded() const { return decoded_; }

private:
    enum class Storage { Convert, BgraRows, Blocks };
    struct BlockLevel {
        uint32_t offset, size, pitch;
    };

    TextureDesc desc_;
    const uint8_t* pixels_;
    const uint32_t* palette_;
    Storage storage_ = Storage::Convert;
    // The header stores the mip count in four bits. Cube faces are padded
    // once after the complete chain, even if the host only binds mip zero.
    std::array<BlockLevel, 15> levels_;
    uint32_t faceStride_ = 0;
    std::vector<uint8_t> decoded_;
};

bool Describe(uint32_t header, TextureDesc& out);
bool DescribeSurface(const Surface& s, TextureDesc& out);
uint32_t LevelSize(const TextureDesc& d, uint32_t level);
uint32_t LevelOffset(const TextureDesc& d, uint32_t level);
uint32_t FaceSize(const TextureDesc& d);  // cube face stride
uint32_t TotalSize(const TextureDesc& d);

// converts one level (one face) from guest memory into what Host describes, rows tightly packed
void DecodeLevel(const TextureDesc& d, uint32_t level, uint32_t face, const uint8_t* guest, const uint32_t* palette,
                 std::vector<uint8_t>& out, uint32_t& row_pitch);

uint32_t LinearColorFormat(uint32_t fmt);
uint32_t LinearDepthFormat(uint32_t fmt);
void SurfaceSize(const Surface& s, uint32_t& w, uint32_t& h);
// Decode the same 20 bytes the producer is about to queue. A binding's old
// format and size can predate a subsequent edit of the resource header.
SurfaceExtent CaptureSurfaceExtent(std::span<const uint8_t, 20> snapshot);
void QueuedSurfaceSize(const Surface& s, uint32_t& w, uint32_t& h, bool refresh = false);

// CopyRects done in guest memory, false when the formats do not allow it
bool CopySurfaceMemory(const Surface& src, const Surface& dst, uint32_t count, uint32_t rects, uint32_t points);

// the title locked a resource, the next bind re-uploads it
void MarkDirty(uint32_t resource);
uint64_t TextureWriteGeneration();
uint64_t DirtyEpoch(uint32_t data_va);
// Most recent write overlapping [data_va, data_va + bytes), across both physical aliases.
uint64_t DirtyEpoch(uint32_t data_va, uint32_t bytes);

// vertex declarations and pixel shader constant routing, both follow the XDK's definitions
void ParseDeclaration(VertexShader& vs);
// SetPixelShaderConstant: the stages of the current shader mapped to these registers take the values
void ApplyPixelConstants(State& s, uint32_t first, uint32_t count);
uint32_t PackColor(const std::array<float, 4>& c);

}  // namespace gpu
