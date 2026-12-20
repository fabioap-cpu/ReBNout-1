#pragma once

// The producer owns all title-specific state conversion. A queued draw has
// no shader handles, declaration pointers, stream headers or register file.
// The only external storage is immutable or fenced for the owning batch.
#include "gpu/burnout/NativeVertexStage.h"
#include "gpu/burnout/NativePixelStage.h"
#include "gpu/burnout/NativeSamplers.h"
#include "gpu/burnout/NativeUniforms.h"

#include <array>
#include <cstring>
#include <memory>

namespace gpu {

struct NativeDrawPacket {
    NativeVertexStage vertex;
    NativePixelStage pixel;
    NativeSamplers samplers;
    NativeUniforms uniforms;
    PsoKey pipeline{};
    DrawTextureBindings images;
    std::unique_ptr<std::array<StagePalette, 4>> colours;
    Surface rt, zs;
    Viewport viewport;
    uint32_t scissor_count = 0;
    std::array<uint32_t, 4> scissors{};
    uint32_t blendColour = 0, stencilReference = 0;
    bool depthWrite = false;
};

inline Topology MeshTopology(MeshPrimitive p) {
    switch (p) {
        case MeshPrimitive::Points: return Topology::Points;
        case MeshPrimitive::Lines:
        case MeshPrimitive::LineLoop:
        case MeshPrimitive::LineStrip: return Topology::Lines;
        default: return Topology::Triangles;
    }
}

inline void CaptureNativeDraw(const State& s, const NativeMesh& mesh, NativeDrawPacket& packet) {
    packet.vertex = CaptureNativeVertexStage(s, mesh);
    if (packet.vertex.stage3) {
        // Point sprites use layer three in the frontend and layer zero in
        // the D3D12 shaders. Normalize all bindings before packing them.
        CaptureNativeDraw(SpriteStageZero(s), mesh, packet);
        return;
    }
    packet.pixel = CaptureNativePixelStage(s);
    packet.samplers = CaptureNativeSamplers(s);
    packet.viewport = s.viewport;
    packet.scissor_count = s.scissor_count;
    if (s.scissor_count) std::memcpy(packet.scissors.data(), s.scissors.data(), sizeof(packet.scissors));
    packet.blendColour = SimpleState(s, kMBlendColor);
    packet.stencilReference = SimpleState(s, kMStencilRef) & 255;
    packet.depthWrite = SimpleState(s, kMZWriteEnable) != 0;

    // The pixel size of a host depth buffer is resolved on the consumer,
    // so the slope here is for a unit scale. No output target is retained.
    const auto topology = MeshTopology(mesh.primitive);
    KeyBlend(s, packet.pipeline);
    KeyDepthStencil(s, topology, nullptr, packet.pipeline);
    KeyRasterizer(s, topology, packet.pipeline);
    packet.uniforms = CaptureNativeUniforms(s, ResolveNativeVertexStage(packet.vertex, true),
                                            topology, packet.vertex.viewportOffset);
    for (unsigned i = 0; i != 4; ++i) {
        const auto& view = packet.images.resolve(i, s.textures[i]);
        if (view && s.palettes[i] && view.desc.format == 0x0b) {
            if (!packet.colours) packet.colours = std::make_unique<std::array<StagePalette, 4>>();
            ReadStagePalette(s, i, view.desc, (*packet.colours)[i]);
        }
    }
}

inline void ResolveNativeOutput(const NativeDrawPacket& packet, const TargetBase* depth, PsoKey& output) {
    output = packet.pipeline;
    if (!depth) {
        output.zen = output.zwrite = output.zfunc = output.sten = 0;
        output.sfunc = output.smask = output.swmask = 0;
        output.sfail = output.szfail = output.spass = 0;
        output.zslope = 0;
    } else {
        output.zslope *= float(depth->w) / depth->gw;
    }
}

}  // namespace gpu
