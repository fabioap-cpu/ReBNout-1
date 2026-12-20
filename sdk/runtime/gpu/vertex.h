#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "gpu/state.h"

namespace gpu {

enum class Topology : uint8_t { Points, Lines, Triangles };

// how the vertex shader finishes an element the input assembler reads raw, 4 bits per register in Assembled::decode
enum VertexDecode : uint8_t {
    kDecodeNone,
    kDecodeW1,       // 3 components read as 4: w = 1
    kDecodeInt,      // SHORT: integers to float
    kDecodeIntW1,    // SHORT3
    kDecodePacked,   // NORMPACKED3, 11:11:10 signed in a uint
    kDecodeFloat2H,  // x y w as 3 floats
};

// a buffer the draw reads: guest vertices as they are, or the float4 copy converted on the CPU
struct VertexBuffer {
    const uint8_t* src = nullptr;
    uint32_t bytes = 0, stride = 0;
};

// where input register r comes from: host vertex format (a DXGI_FORMAT), buffer, byte offset in the vertex
struct VertexElement {
    uint8_t format = 0, buffer = 0;
    uint16_t offset = 0;
};

// The producer validates the title's primitive once. The numeric values are
// also used by capture and by the legacy Draw interface.
enum class MeshPrimitive : uint8_t {
    Points = 1, Lines, LineLoop, LineStrip, Triangles, TriangleStrip, Fan, Quads, QuadStrip, Polygon,
};

// A value stored in the render queue. Stream addresses refer to the fenced
// vertex storage, never to mutable resource headers or to the queue itself.
// Indices travel separately as a byte offset into the owning batch.
struct NativeMesh {
    enum class Encoding : uint8_t { Unknown, Colour, NormalShort, Float, Byte, Short, Packed, Float2H };
    struct Stream {
        const uint8_t* data = nullptr;
        uint32_t stride = 0;
    };
    struct Attribute {
        uint32_t offset = 0;
        uint8_t slot = 0, format = 0;  // stream slot and DXGI format
        Encoding encoding = Encoding::Unknown;  // CPU conversion only
        uint8_t components = 0;
    };

    MeshPrimitive primitive = MeshPrimitive::Triangles;
    bool pretransformed = false, convert = false;
    uint8_t stream_count = 0;
    uint16_t regs = 0;
    bool countSamples = false;  // occlusion query state at submission
    uint32_t first = 0, count = 0, base_vertex = 0;
    uint64_t decode = 0;
    std::array<Stream, 16> streams{};
    std::array<Attribute, 16> attributes{};
};

// Capture the declaration, stream bindings and base vertex on the producing
// thread. This reads the header's data word, never the vertices themselves.
bool CaptureNativeMesh(const State& s, uint32_t prim, uint32_t first, uint32_t count, NativeMesh& mesh);

// one draw's vertices and indices as the input assembler takes them
struct Assembled {
    std::vector<float> vertices;    // converted path: vertex_count * regs * 4
    std::vector<uint32_t> indices;  // converted path, or the list rebuilt for fans, quads and loops
    uint16_t regs = 0;              // input registers present, bit per v register
    uint32_t vertex_count = 0;
    Topology topology = Topology::Triangles;
    bool strip = false;             // line or triangle strip, drawn as a strip
    bool pretransformed = false;    // FVF XYZRHW
    uint64_t decode = 0;            // VertexDecode per register, 4 bits each
    std::array<VertexElement, 16> elements{};
    std::array<VertexBuffer, 16> buffers{};
    uint32_t buffer_count = 0;
    const void* index_src = nullptr;  // the title's 16 bit indices, or indices
    bool index16 = false;
    uint32_t index_count = 0;         // 0: an unindexed draw of draw_count vertices
    uint32_t draw_count = 0;
    int32_t base_vertex = 0;
    std::array<std::vector<uint8_t>, 16> gathered;  // raw vertices copied in draw order when the indices are sparse
};

// the FVF bits translated to the register layout the XDK's declarations use
void FvfInputs(uint32_t fvf, VertexShader& out);

// The native consumer needs neither the title's state nor its memory map.
bool Assemble(const NativeMesh& mesh, const uint8_t* indices, Assembled& out);

// false when there is nothing to draw
// indices: the title's 16 bit indices, null for an unindexed draw
bool Assemble(const State& s, uint32_t prim, uint32_t start, uint32_t count, const uint8_t* indices, Assembled& out);

}  // namespace gpu
