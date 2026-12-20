#include "gpu/vertex.h"

#include <algorithm>
#include <bit>
#include <cstring>

#include <dxgiformat.h>

#include "core/log.h"
#include "kernel/kernel.h"

namespace gpu {

namespace {

constexpr uint32_t kTypeFloat2H = 0x72;  // FLOAT2H
// D3DVSDT_NONE: a FLOAT with no components, the register reads no stream data
constexpr uint32_t kTypeNone = 0x02;

using Encoding = NativeMesh::Encoding;

// Resolve the title's attribute code before the draw enters the render queue.
Encoding AttributeEncoding(uint32_t type) {
    if (type == kTypeFloat2H) return Encoding::Float2H;
    switch (type & 15) {
        case 0: return Encoding::Colour;
        case 1: return Encoding::NormalShort;
        case 2: return Encoding::Float;
        case 4: return Encoding::Byte;
        case 5: return Encoding::Short;
        case 6: return Encoding::Packed;
        default: return Encoding::Unknown;
    }
}

void Convert(const NativeMesh::Attribute& attribute, const uint8_t* p, float* o) {
    o[0] = 0;
    o[1] = 0;
    o[2] = 0;
    o[3] = 1;
    const auto n = attribute.components;
    if (attribute.encoding == Encoding::Float2H) {
        float v[3];
        std::memcpy(v, p, 12);
        o[0] = v[0];
        o[1] = v[1];
        o[3] = v[2];
        return;
    }
    switch (attribute.encoding) {
        case Encoding::Colour:  // bytes B G R A
            o[0] = p[2] / 255.0f;
            o[1] = p[1] / 255.0f;
            o[2] = p[0] / 255.0f;
            o[3] = p[3] / 255.0f;
            break;
        case Encoding::NormalShort:
            for (uint32_t i = 0; i < n; i++) {
                int16_t s;
                std::memcpy(&s, p + i * 2, 2);
                o[i] = std::max(s / 32767.0f, -1.0f);
            }
            break;
        case Encoding::Float:
            std::memcpy(o, p, n * 4);
            break;
        case Encoding::Byte:
            for (uint32_t i = 0; i < n; i++) o[i] = p[i] / 255.0f;
            break;
        case Encoding::Short:
            for (uint32_t i = 0; i < n; i++) {
                int16_t s;
                std::memcpy(&s, p + i * 2, 2);
                o[i] = s;
            }
            break;
        case Encoding::Packed: {  // 11 11 10 signed
            uint32_t v;
            std::memcpy(&v, p, 4);
            int32_t x = int32_t(v << 21) >> 21;
            int32_t y = int32_t(v << 10) >> 21;
            int32_t z = int32_t(v) >> 22;
            o[0] = std::max(x / 1023.0f, -1.0f);
            o[1] = std::max(y / 1023.0f, -1.0f);
            o[2] = std::max(z / 511.0f, -1.0f);
            break;
        }
        default:
            break;
    }
}

// D3DVSDT type as the input assembler reads it: DXGI format, what the vertex shader does after, bytes the format reads
struct HostElement {
    uint8_t format = 0;
    uint8_t decode = kDecodeNone;
    uint8_t bytes = 0;
};
HostElement HostFormat(uint32_t type) {
    switch (type) {
        case 0x12: return {DXGI_FORMAT_R32_FLOAT, kDecodeNone, 4};
        case 0x22: return {DXGI_FORMAT_R32G32_FLOAT, kDecodeNone, 8};
        case 0x32: return {DXGI_FORMAT_R32G32B32_FLOAT, kDecodeNone, 12};
        case 0x42: return {DXGI_FORMAT_R32G32B32A32_FLOAT, kDecodeNone, 16};
        case kTypeFloat2H: return {DXGI_FORMAT_R32G32B32_FLOAT, kDecodeFloat2H, 12};
        case 0x40: return {DXGI_FORMAT_B8G8R8A8_UNORM, kDecodeNone, 4};  // D3DCOLOR, bytes B G R A
        case 0x11: return {DXGI_FORMAT_R16_SNORM, kDecodeNone, 2};
        case 0x21: return {DXGI_FORMAT_R16G16_SNORM, kDecodeNone, 4};
        case 0x31: return {DXGI_FORMAT_R16G16B16A16_SNORM, kDecodeW1, 8};
        case 0x41: return {DXGI_FORMAT_R16G16B16A16_SNORM, kDecodeNone, 8};
        case 0x14: return {DXGI_FORMAT_R8_UNORM, kDecodeNone, 1};
        case 0x24: return {DXGI_FORMAT_R8G8_UNORM, kDecodeNone, 2};
        case 0x34: return {DXGI_FORMAT_R8G8B8A8_UNORM, kDecodeW1, 4};
        case 0x44: return {DXGI_FORMAT_R8G8B8A8_UNORM, kDecodeNone, 4};
        case 0x15: return {DXGI_FORMAT_R16_SINT, kDecodeInt, 2};
        case 0x25: return {DXGI_FORMAT_R16G16_SINT, kDecodeInt, 4};
        case 0x35: return {DXGI_FORMAT_R16G16B16A16_SINT, kDecodeIntW1, 8};
        case 0x45: return {DXGI_FORMAT_R16G16B16A16_SINT, kDecodeInt, 8};
        case 0x16: return {DXGI_FORMAT_R32_UINT, kDecodePacked, 4};
        default: return {};
    }
}

// the index list for a primitive the input assembler has no topology for, or for converted vertices
template <typename F>
void ListIndices(MeshPrimitive prim, uint32_t count, F local, std::vector<uint32_t>& ix, Topology& topology) {
    ix.reserve(size_t(count) * 3);
    topology = Topology::Triangles;
    switch (prim) {
        case MeshPrimitive::Points:
            topology = Topology::Points;
            for (uint32_t i = 0; i < count; i++) ix.push_back(local(i));
            break;
        case MeshPrimitive::Lines:
            topology = Topology::Lines;
            for (uint32_t i = 0; i + 1 < count; i += 2) ix.insert(ix.end(), {local(i), local(i + 1)});
            break;
        case MeshPrimitive::LineLoop:
        case MeshPrimitive::LineStrip:
            topology = Topology::Lines;
            for (uint32_t i = 0; i + 1 < count; i++) ix.insert(ix.end(), {local(i), local(i + 1)});
            if (prim == MeshPrimitive::LineLoop && count > 2) ix.insert(ix.end(), {local(count - 1), local(0)});
            break;
        case MeshPrimitive::Triangles:
            for (uint32_t i = 0; i + 2 < count; i += 3) ix.insert(ix.end(), {local(i), local(i + 1), local(i + 2)});
            break;
        case MeshPrimitive::TriangleStrip:
            for (uint32_t i = 0; i + 2 < count; i++) {
                if (i & 1) ix.insert(ix.end(), {local(i + 1), local(i), local(i + 2)});
                else ix.insert(ix.end(), {local(i), local(i + 1), local(i + 2)});
            }
            break;
        case MeshPrimitive::Fan:
        case MeshPrimitive::Polygon:
            for (uint32_t i = 1; i + 1 < count; i++) ix.insert(ix.end(), {local(0), local(i), local(i + 1)});
            break;
        case MeshPrimitive::Quads:
            for (uint32_t i = 0; i + 3 < count; i += 4) {
                ix.insert(ix.end(), {local(i), local(i + 1), local(i + 2), local(i), local(i + 2), local(i + 3)});
            }
            break;
        case MeshPrimitive::QuadStrip:
            for (uint32_t i = 0; i + 3 < count; i += 2) {
                ix.insert(ix.end(), {local(i), local(i + 1), local(i + 2), local(i + 1), local(i + 3), local(i + 2)});
            }
            break;
    }
}

uint32_t TypeBytes(uint32_t t) {
    if (t == kTypeFloat2H) return 12;
    uint32_t kind = t & 15;
    uint32_t n = (t >> 4) & 15;
    switch (kind) {
        case 0: return 4;
        case 1: case 5: return 2 * n;
        case 4: return n;
        case 6: return 4;
        default: return 4 * n;
    }
}

constexpr uint32_t kResData = 4;

void ResetAssembled(Assembled& out) {
    out.vertices.clear();
    out.indices.clear();
    out.regs = 0;
    out.vertex_count = 0;
    out.topology = Topology::Triangles;
    out.strip = false;
    out.decode = 0;
    out.buffer_count = 0;
    out.index_src = nullptr;
    out.index16 = false;
    out.draw_count = 0;
    out.index_count = 0;
    out.base_vertex = 0;
}

// the draw as Assemble got it, plus the vertex range it reads
struct DrawRange {
    MeshPrimitive prim = MeshPrimitive::Triangles;
    uint32_t start = 0;
    uint32_t count = 0;
    const uint8_t* ip = nullptr;
    uint32_t first = 0;         // lowest index
    uint32_t first_vertex = 0;  // first vertex read, base vertex applied
    uint32_t span = 0;
};

struct IndexBounds {
    uint32_t first = 0;
    uint32_t last = 0;
};

// the declaration's register layout, or the one an FVF handle stands for, built into fvf_layout
const VertexShader* PickLayout(const State& s, VertexShader& fvf_layout) {
    if (!(s.vs_handle & 1)) {
        FvfInputs(s.vs_handle, fvf_layout);
        return &fvf_layout;
    }
    return s.vs.get();
}

// D3DFVF: an FVF handle with position XYZRHW
bool Pretransformed(const State& s) {
    return !(s.vs_handle & 1) && (s.vs_handle & 0xE) == 0x4;
}

IndexBounds IndexRange(const uint8_t* ip, uint32_t count) {
    uint16_t lo16 = 0xFFFF;
    uint16_t hi16 = 0;
    for (uint32_t i = 0; i < count; i++) {
        uint16_t v;
        std::memcpy(&v, ip + i * 2, 2);
        lo16 = std::min(lo16, v);
        hi16 = std::max(hi16, v);
    }
    return {lo16, hi16};
}

// logical vertex numbers in draw order
uint32_t DrawVertex(const NativeMesh& mesh, const DrawRange& d, uint32_t i) {
    if (!d.ip) return d.start + i;
    uint16_t v;
    std::memcpy(&v, d.ip + i * 2, 2);
    return v + mesh.base_vertex;
}

// Converted attributes use float4s, so only raw attributes have to satisfy
// the input assembler's stride, alignment and 16-bit layout constraints.
bool RawReadable(const HostElement& format, uint32_t stride, uint32_t offset) {
    return format.format && stride && stride % 4 == 0 && offset < 0x10000 &&
           offset % std::min<uint32_t>(format.bytes, 4) == 0;
}

// sparse indices: the vertices they read, copied in draw order
void GatherVertices(const NativeMesh& mesh, const DrawRange& d, const uint8_t* data, uint32_t stride,
                    std::vector<uint8_t>& g) {
    g.resize(size_t(d.count) * stride);
    for (uint32_t i = 0; i < d.count; i++) {
        std::memcpy(&g[size_t(i) * stride], data + size_t(DrawVertex(mesh, d, i)) * stride, stride);
    }
}

// Native points, lists and strips are submitted without index expansion.
bool NativePrimitive(MeshPrimitive prim) {
    return prim == MeshPrimitive::Points || prim == MeshPrimitive::Lines || prim == MeshPrimitive::LineStrip ||
           prim == MeshPrimitive::Triangles || prim == MeshPrimitive::TriangleStrip;
}

bool DrawNative(const DrawRange& d, bool dense, Assembled& out) {
    out.strip = d.prim == MeshPrimitive::LineStrip || d.prim == MeshPrimitive::TriangleStrip;
    if (d.prim == MeshPrimitive::Points) out.topology = Topology::Points;
    else if (d.prim == MeshPrimitive::Lines || d.prim == MeshPrimitive::LineStrip) out.topology = Topology::Lines;
    else out.topology = Topology::Triangles;
    if (d.ip && dense) {
        out.index_src = d.ip;
        out.index16 = true;
        out.index_count = d.count;
        out.base_vertex = -int32_t(d.first);
    } else {
        out.draw_count = d.count;
    }
    const auto minimum = out.topology == Topology::Points ? 1u : out.topology == Topology::Lines ? 2u : 3u;
    return d.count >= minimum;
}

bool UseIndexList(Assembled& out) {
    out.index_src = out.indices.data();
    out.index_count = uint32_t(out.indices.size());
    return out.index_count != 0;
}

// a vertex range at most this far over the draw's count is read in place, a sparser one gathered
constexpr uint64_t kDenseSpanPerVertex = 4;
constexpr uint64_t kDenseSpanSlack = 1024;

bool AssembleRaw(const NativeMesh& mesh, const DrawRange& d, Assembled& out) {
    const bool dense = uint64_t(d.span) <= uint64_t(d.count) * kDenseSpanPerVertex + kDenseSpanSlack;
    out.buffer_count = mesh.stream_count;
    for (uint32_t slot = 0; slot < mesh.stream_count; ++slot) {
        const auto& stream = mesh.streams[slot];
        const uint32_t stride = stream.stride;
        if (dense) {
            out.buffers[slot] = {stream.data + size_t(d.first_vertex) * stride, d.span * stride, stride};
        } else {
            auto& g = out.gathered[slot];
            GatherVertices(mesh, d, stream.data, stride, g);
            out.buffers[slot] = {g.data(), d.count * stride, stride};
        }
    }
    for (uint32_t bits = mesh.regs; bits; bits &= bits - 1) {
        const auto r = std::countr_zero(bits);
        const auto& attribute = mesh.attributes[r];
        out.elements[r] = {attribute.format, attribute.slot, uint16_t(attribute.offset)};
    }
    out.decode = mesh.decode;
    out.vertex_count = dense ? d.span : d.count;
    if (NativePrimitive(d.prim)) return DrawNative(d, dense, out);
    auto local = [&](uint32_t i) { return dense ? DrawVertex(mesh, d, i) - d.first_vertex : i; };
    ListIndices(d.prim, d.count, local, out.indices, out.topology);
    return UseIndexList(out);
}

// a vertex range at most this far over the draw's count is converted whole, in range order
constexpr uint64_t kRangedSpanPerVertex = 2;
constexpr uint64_t kRangedSpanSlack = 64;

// converted on the CPU: each element to a float4, vertices in range order when the indices are dense
bool AssembleConverted(const NativeMesh& mesh, const DrawRange& d, Assembled& out) {
    const uint32_t nregs = std::popcount(mesh.regs);
    std::vector<uint32_t> seq(d.count);
    for (uint32_t i = 0; i < d.count; i++) seq[i] = DrawVertex(mesh, d, i);
    bool ranged = uint64_t(d.span) <= uint64_t(d.count) * kRangedSpanPerVertex + kRangedSpanSlack;
    uint32_t n = ranged ? d.span : d.count;
    out.vertex_count = n;
    out.vertices.resize(size_t(n) * nregs * 4);
    uint32_t k = 0;
    for (uint32_t bits = mesh.regs; bits; bits &= bits - 1, ++k) {
        const auto r = std::countr_zero(bits);
        const auto& attribute = mesh.attributes[r];
        const auto& stream = mesh.streams[attribute.slot];
        const uint8_t* src = stream.data + attribute.offset;
        for (uint32_t v = 0; v < n; v++) {
            uint32_t id = ranged ? d.first_vertex + v : seq[v];
            Convert(attribute, src + size_t(id) * stream.stride, &out.vertices[(size_t(v) * nregs + k) * 4]);
        }
        out.elements[r] = {DXGI_FORMAT_R32G32B32A32_FLOAT, 0, uint16_t(k * 16)};
    }
    out.buffer_count = 1;
    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(out.vertices.data());
    out.buffers[0] = {bytes, uint32_t(out.vertices.size() * 4), uint32_t(nregs * 16)};
    auto local = [&](uint32_t i) { return ranged ? seq[i] - d.first_vertex : i; };
    ListIndices(d.prim, d.count, local, out.indices, out.topology);
    return UseIndexList(out);
}

}  // namespace

void FvfInputs(uint32_t fvf, VertexShader& vs) {
    vs.inputs.fill({});
    uint32_t off = 0;
    auto add = [&](int reg, uint32_t type) {
        vs.inputs[size_t(reg)] = {0, off, type};
        off += TypeBytes(type);
    };
    // D3DFVF: position 0xE, normal 0x10, point size 0x20, diffuse 0x40, specular 0x80, texture count bits 8 to 11,
    // sizes from bit 16
    switch (fvf & 0xE) {
        case 0x2: add(0, 0x32); break;
        case 0x4: add(0, 0x42); break;
        case 0x6: case 0x8: case 0xA: case 0xC: {
            add(0, 0x32);
            uint32_t weights = ((fvf & 0xE) - 0x4) / 2;
            add(1, 0x02 | (weights << 4));
            break;
        }
        default: break;
    }
    if (fvf & 0x10) add(2, 0x32);
    if (fvf & 0x20) add(6, 0x12);
    if (fvf & 0x40) add(3, 0x40);
    if (fvf & 0x80) add(4, 0x40);
    uint32_t tex = (fvf >> 8) & 15;
    static const uint32_t kTexType[4] = {0x22, 0x32, 0x42, 0x12};
    for (uint32_t i = 0; i < tex && i < 4; i++) add(int(9 + i), kTexType[(fvf >> (16 + i * 2)) & 3]);
    vs.stream_stride.fill(0);
    vs.stream_stride[0] = off;
}

bool CaptureNativeMesh(const State& s, uint32_t prim, uint32_t first, uint32_t count, NativeMesh& mesh) {
    if (!count || prim < 1 || prim > 10) return false;
    VertexShader fvf_layout;
    const VertexShader* layout = PickLayout(s, fvf_layout);
    if (!layout) return false;

    mesh.primitive = MeshPrimitive(prim);
    mesh.first = first;
    mesh.count = count;
    mesh.base_vertex = s.base_vertex;
    mesh.pretransformed = Pretransformed(s);
    mesh.countSamples = s.simple[kMCountEnable >> 2] != 0;
    mesh.stream_count = 0;
    mesh.regs = 0;
    mesh.decode = 0;
    mesh.convert = false;

    // Slots are assigned by the first active register that reads each stream.
    // A vertex buffer header can sit on the final 12 bytes of a committed page.
    // Capture only its data word. Buffer locks and the UP fences protect the
    // payload until the worker has consumed it.
    uint8_t slots[16]{};
    for (unsigned r = 0; r < layout->inputs.size(); ++r) {
        const auto& in = layout->inputs[r];
        if (in.stream < 0 || !in.type || in.type == kTypeNone) continue;
        const auto index = size_t(in.stream);
        if (index >= s.streams.size()) return false;
        const auto& binding = s.streams[index];
        if (!binding.vb) continue;
        if (!slots[index]) {
            const uint32_t data = mem::VirtualFromPhysical(kernel::R32(binding.vb + kResData));
            const auto stride = binding.stride ? binding.stride : layout->stream_stride[index];
            mesh.streams[mesh.stream_count] = {static_cast<const uint8_t*>(kernel::HostPtr(data)), stride};
            slots[index] = ++mesh.stream_count;
        }
        const uint8_t slot = slots[index] - 1;
        const auto format = HostFormat(in.type);
        const auto stride = mesh.streams[slot].stride;
        if (!mesh.convert && !RawReadable(format, stride, in.offset)) {
            LOG_FIRST(32, "vertex: converted on the CPU: v%u type %02X offset %u stride %u", r, in.type,
                      in.offset, stride);
            mesh.convert = true;
        }
        mesh.regs |= uint16_t(1u << r);
        mesh.decode |= uint64_t(format.decode) << (r * 4);
        mesh.attributes[r] = {in.offset, slot, format.format, Encoding::Unknown, 0};
    }
    if (mesh.convert) {
        for (uint32_t bits = mesh.regs; bits; bits &= bits - 1) {
            const auto r = std::countr_zero(bits);
            const auto type = layout->inputs[r].type;
            mesh.attributes[r].encoding = AttributeEncoding(type);
            mesh.attributes[r].components = uint8_t(std::min((type >> 4) & 15u, 4u));
        }
    }
    return mesh.regs != 0;
}

bool Assemble(const NativeMesh& mesh, const uint8_t* ip, Assembled& out) {
    ResetAssembled(out);
    out.pretransformed = mesh.pretransformed;
    out.regs = mesh.regs;
    if (!mesh.count || !mesh.regs || !mesh.stream_count) return false;
    IndexBounds bounds = {0, mesh.count - 1};
    if (ip) bounds = IndexRange(ip, mesh.count);
    DrawRange d;
    d.prim = mesh.primitive;
    d.start = mesh.first;
    d.count = mesh.count;
    d.ip = ip;
    d.first = bounds.first;
    d.first_vertex = ip ? bounds.first + mesh.base_vertex : mesh.first;
    d.span = bounds.last - bounds.first + 1;
    return mesh.convert ? AssembleConverted(mesh, d, out) : AssembleRaw(mesh, d, out);
}

// Legacy backends and immediate callers retain their State-based entry.
bool Assemble(const State& s, uint32_t prim, uint32_t start, uint32_t count, const uint8_t* ip, Assembled& out) {
    NativeMesh mesh;
    if (!CaptureNativeMesh(s, prim, start, count, mesh)) {
        ResetAssembled(out);
        out.pretransformed = Pretransformed(s);
        return false;
    }
    return Assemble(mesh, ip, out);
}

}  // namespace gpu
