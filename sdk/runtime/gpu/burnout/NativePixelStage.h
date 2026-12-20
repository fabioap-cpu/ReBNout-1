#pragma once

#include "gpu/shaders.h"
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace gpu {

namespace pixel_stage {

// D3DTOP and D3DTA values PixelKey::ff holds
constexpr uint32_t kTopSelectArg1 = 2;
constexpr uint32_t kTopSelectArg2 = 3;
constexpr uint32_t kTopBlendTextureAlpha = 14;
constexpr uint32_t kTopBlendTextureAlphaPm = 16;
constexpr uint32_t kTopModulateAlphaAddColor = 18;
constexpr uint32_t kTopModulateInvColorAddAlpha = 21;
constexpr uint32_t kTopMultiplyAdd = 23;
constexpr uint32_t kTopLerp = 24;
constexpr uint32_t kTaCurrent = 1;
constexpr uint32_t kTaTexture = 2;

// args in PixelKey::ff order: arg1, arg2, arg0
inline bool ReadsTexture(uint32_t op, const uint32_t* args, bool alpha) {
    if (op == kTopBlendTextureAlpha || op == kTopBlendTextureAlphaPm) return true;
    bool alpha_arg1_only = alpha && op >= kTopModulateAlphaAddColor && op <= kTopModulateInvColorAddAlpha;
    bool uses_arg1 = op != kTopSelectArg2;
    bool uses_arg2 = op != kTopSelectArg1 && !alpha_arg1_only;
    bool uses_arg0 = op == kTopMultiplyAdd || op == kTopLerp;
    auto texture = [](uint32_t a) { return (a & 0xF) == kTaTexture; };
    return (uses_arg1 && texture(args[0])) || (uses_arg2 && texture(args[1])) || (uses_arg0 && texture(args[2]));
}

// Work out the two independent fallbacks at submission. The consumer only
// needs the resulting two bits if the texture turned out to be missing.
enum : uint8_t { PassColour = 1, PassAlpha = 2 };

inline uint8_t MissingChannels(const uint32_t* f) {
    uint8_t channels = 0;
    if (f[0] > 1 && ReadsTexture(f[0], f + 1, false)) channels |= PassColour;
    if (f[4] > 1 && ReadsTexture(f[4], f + 5, true)) channels |= PassAlpha;
    return channels;
}

inline void PassMissingTexture(uint32_t* f, uint8_t channels) {
    if (channels & PassColour) {
        f[0] = kTopSelectArg1;
        f[1] = kTaCurrent;
    }
    if (channels & PassAlpha) {
        f[4] = kTopSelectArg1;
        f[5] = kTaCurrent;
    }
}

inline void PassMissingTexture(uint32_t* f) {
    PassMissingTexture(f, MissingChannels(f));
}

// Some modes run without a bound image. For dimensional sampling, the
// resource actually bound by the backend determines the final mode.
inline uint32_t TextureModes(uint32_t modes, const TexInfo tex[4]) {
    uint32_t result = 0;
    for (int i = 0; i < 4; i++) {
        uint32_t m = (modes >> (i * 5)) & 0x1F;
        const TexInfo& t = tex[i];
        if (!t.kind && m != 4 && m != 5 && m != 0xA && m != 0x11) m = 0;
        else if (m >= 1 && m <= 3) m = t.kind == kTexCube ? 3 : (t.kind == kTex3D || t.shadow) ? 2 : 1;
        else if (m == 0xD || m == 0xE) m = t.kind == kTexCube ? 0xE : 0xD;
        result |= m << (i * 5);
    }
    return result;
}

} // namespace pixel_stage

// A draw owns one of these by value. No shader handles, guest addresses,
// resource references or borrowed state cross the queue in this payload.
// Both alternatives retain complete 32-bit operands, including unused lanes
// within an enabled combiner, because the shader cache compares every byte.
struct NativePixelStage {
    struct Program {
        uint32_t count;
        uint32_t rgbIn[8], rgbOut[8], alphaIn[8], alphaOut[8];
        uint32_t finalABCD, finalEFG;
        uint32_t modes, dotMapping, inputTexture, compareMode;
    };
    struct Fixed {
        uint32_t ops[4][9];
        uint8_t ifUnbound[4];
    };
    enum : uint8_t { Flat = 1, TwoSided = 2, AlphaTest = 4 };

    bool programmable = false;
    uint8_t alphaKill = 0;
    uint8_t projected = 0;
    uint8_t flags = 0;
    union {
        Fixed fixed{};
        Program program;
    };
};
static_assert(std::is_trivially_copyable_v<NativePixelStage>);
static_assert(sizeof(NativePixelStage) == 160);

inline NativePixelStage CaptureNativePixelStage(const State& s) {
    NativePixelStage stage{};
    for (unsigned i = 0; i < 4; ++i) {
        if (s.tss[i][kTssAlphaKill] == 4) stage.alphaKill |= uint8_t(1u << i);
    }
    if (s.simple[kMShadeMode >> 2] == 0x1D00) stage.flags |= NativePixelStage::Flat;
    if (s.rs[kRsTwoSidedLighting]) stage.flags |= NativePixelStage::TwoSided;
    if (s.simple[kMAlphaTestEnable >> 2]) stage.flags |= NativePixelStage::AlphaTest;

    if (s.ps) {
        // Decode the four combiner banks and the final combiner here. The
        // live texture mode register overrides the shader's initial modes.
        stage.programmable = true;
        stage.program = {};
        auto& p = stage.program;
        const auto& d = s.ps->def;
        p.count = d[53];
        std::memcpy(p.alphaIn, d, sizeof(p.alphaIn));
        std::memcpy(p.alphaOut, d + 26, sizeof(p.alphaOut));
        std::memcpy(p.rgbIn, d + 34, sizeof(p.rgbIn));
        std::memcpy(p.rgbOut, d + 45, sizeof(p.rgbOut));
        p.finalABCD = d[8];
        p.finalEFG = d[9];
        p.modes = s.rs[kRsPsTextureModes];
        p.dotMapping = d[55];
        p.inputTexture = d[56];
        p.compareMode = d[42];
    } else {
        const bool vertexProgram = (s.vs_handle & 1u) && s.vs && !s.vs->program.empty();
        for (unsigned i = 0; i < 4; ++i) {
            const auto& t = s.tss[i];
            const uint32_t ops[] = {
                t[kTssColorOp], t[kTssColorArg1], t[kTssColorArg2], t[kTssColorArg0],
                t[kTssAlphaOp], t[kTssAlphaArg1], t[kTssAlphaArg2], t[kTssAlphaArg0], t[kTssResultArg]
            };
            std::memcpy(stage.fixed.ops[i], ops, sizeof(ops));
            stage.fixed.ifUnbound[i] = pixel_stage::MissingChannels(ops);
            if (vertexProgram || (t[kTssTextureTransformFlags] & 0x100u)) stage.projected |= uint8_t(1u << i);
            // The terminating stage itself is part of the key.
            if (ops[0] <= 1) break;
        }
    }
    return stage;
}

inline PixelKey ResolveNativePixelStage(const NativePixelStage& stage, const TexInfo tex[4]) {
    static_assert(std::is_trivially_copyable_v<PixelKey>);
    PixelKey key;
    std::memset(static_cast<void*>(&key), 0, sizeof(key));
    std::memcpy(key.tex, tex, sizeof(key.tex));
    key.alphakill = stage.alphaKill;
    key.flat = (stage.flags & NativePixelStage::Flat) != 0;
    key.two_sided = (stage.flags & NativePixelStage::TwoSided) != 0;
    key.alphatest = (stage.flags & NativePixelStage::AlphaTest) != 0;

    if (stage.programmable) {
        const auto& p = stage.program;
        key.programmable = 1;
        key.count = p.count;
        std::memcpy(key.rgb_in, p.rgbIn, sizeof(key.rgb_in));
        std::memcpy(key.rgb_out, p.rgbOut, sizeof(key.rgb_out));
        std::memcpy(key.a_in, p.alphaIn, sizeof(key.a_in));
        std::memcpy(key.a_out, p.alphaOut, sizeof(key.a_out));
        key.final_abcd = p.finalABCD;
        key.final_efg = p.finalEFG;
        key.tex_modes = pixel_stage::TextureModes(p.modes, tex);
        key.dot_mapping = p.dotMapping;
        key.input_texture = p.inputTexture;
        key.compare_mode = p.compareMode;
    } else {
        std::memcpy(key.ff, stage.fixed.ops, sizeof(key.ff));
        key.proj = stage.projected;
        for (unsigned i = 0; i < 4; ++i) {
            if (!tex[i].kind) pixel_stage::PassMissingTexture(key.ff[i], stage.fixed.ifUnbound[i]);
        }
    }
    // The backend selects quad and mask after binding.
    return key;
}

} // namespace gpu
