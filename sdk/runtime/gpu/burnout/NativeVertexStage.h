#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <type_traits>

#include "gpu/backend_common.h"

namespace gpu {

// All vertex-stage information the Remaster worker needs in addition to
// the typed mesh. This value owns no shader objects, code or device handles.
struct NativeVertexStage {
    uint64_t key = 0;
    FixedKey fk{};
    bool valid = false;
    bool prog = false;
    bool quad = false;
    bool fixed_transform = false;
    bool sprite = false;
    bool stage3 = false;
    bool viewportOffset = false;
    bool world = false;
};
static_assert(std::is_trivially_copyable_v<NativeVertexStage>);

namespace native_vertex_detail {

struct ProgramIdentity {
    uint64_t hash;
    bool viewportOffset;
};

// Creation, program selection and immediate-mode layout creation each
// finish the program before publishing the object. The Original worker may
// still be filling VertexShader::hash. Never read or write that field here.
// A strong reference prevents address reuse while an entry can match.
inline ProgramIdentity Identify(const std::shared_ptr<VertexShader>& shader) {
    struct Entry {
        std::shared_ptr<const VertexShader> owner;
        ProgramIdentity identity{};
    };
    struct Cache {
        std::array<Entry, 16> entries{};
        size_t last = 0;
        size_t next = 0;
    };
    static thread_local Cache cache;
    if (cache.entries[cache.last].owner.get() == shader.get())
        return cache.entries[cache.last].identity;
    for (size_t i = 0; i < cache.entries.size(); ++i) {
        if (cache.entries[i].owner.get() != shader.get()) continue;
        cache.last = i;
        return cache.entries[i].identity;
    }

    const auto& words = shader->program;
    ProgramIdentity result{Hash(words.data(), words.size() * sizeof(uint32_t)) | 1, ReadsViewportOffset(words)};
    cache.entries[cache.next] = {shader, result};
    cache.last = cache.next;
    cache.next = (cache.next + 1) % cache.entries.size();
    return result;
}

}  // namespace native_vertex_detail

// Called on the producer after CaptureNativeMesh succeeds, before remapping
// a point sprite's texture stages. A declaration without instructions uses
// the fixed-function key even when its handle has the program bit set.
inline NativeVertexStage CaptureNativeVertexStage(const State& s, const NativeMesh& mesh) {
    NativeVertexStage stage;
    if (!mesh.regs || !mesh.count) return stage;
    const bool points = mesh.primitive == MeshPrimitive::Points;
    stage.prog = (s.vs_handle & 1) && s.vs && !s.vs->program.empty();
    stage.quad = mesh.count <= kQuadVertices && !s.rs[kRsZEnable] && !points;
    stage.fixed_transform = !stage.prog && !mesh.pretransformed;
    stage.sprite = points && stage.prog && s.rs[kRsPointSpriteEnable];
    stage.stage3 = stage.sprite && SpriteOnStage3(s, uint32_t(mesh.primitive));

    // The bytecode bank is indexed by the same layout salts as VertexKey.
    // CPU conversion replaces every input by a float4, clearing all decodes.
    constexpr uint64_t declarationSalt = 0x10000, pretransformedSalt = 0x5a5a;
    constexpr uint64_t quadSalt = 0xc3c30000, spriteSalt = 0x3c3c0000;
    const uint64_t decode = mesh.convert ? 0 : mesh.decode;
    uint64_t seed;
    if (stage.prog) {
        const auto id = native_vertex_detail::Identify(s.vs);
        seed = id.hash ^ mesh.regs;
        stage.viewportOffset = id.viewportOffset;
    } else {
        seed = Hash(&s.vs_handle, sizeof(s.vs_handle), mesh.regs | declarationSalt);
        stage.viewportOffset = true;
        stage.fk = MakeFixedKey(s);
        constexpr uint32_t worldUv[] = {0x2000, 0x2001, 0x2002, 0x2003};
        stage.world = stage.fixed_transform && !stage.quad && mesh.regs == 0x20d && decode == 0x400 &&
                      !stage.fk.light && !stage.fk.types && !std::memcmp(stage.fk.tex, worldUv, sizeof(worldUv));
    }
    stage.key = Hash(&decode, sizeof(decode), seed);
    if (!stage.prog && mesh.pretransformed) stage.key ^= pretransformedSalt;
    if (stage.quad) stage.key ^= quadSalt;
    if (stage.sprite) stage.key ^= spriteSalt;
    if (!stage.prog) stage.key = Hash(&stage.fk, sizeof(stage.fk), stage.key);
    stage.valid = true;
    return stage;
}

// The consumer decides whether reversed depth and the current renderer
// allow the common world stage. The ordinary key remains available either way.
inline DrawShaders ResolveNativeVertexStage(const NativeVertexStage& stage, bool allowWorld) {
    DrawShaders sh;
    sh.prog = stage.prog;
    sh.quad = stage.quad;
    sh.fixed_transform = stage.fixed_transform;
    sh.sprite = stage.sprite;
    sh.fk = stage.fk;
    sh.vkey = allowWorld && stage.world ? 0x2a6fc11689ef8b52ull : stage.key;
    return sh;
}

}  // namespace gpu
