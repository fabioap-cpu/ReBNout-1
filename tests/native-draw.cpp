// Compare the native draw packet with the renderer's state-based path.
// All input is synthetic. No GPU device, game files or shader bank are used.
#include "gpu/burnout/NativeDraw.h"
#include "kernel/kernel.h"

#include <array>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <set>
#include <thread>
#include <vector>

// The SDK reads vertex streams, image headers and palettes from this small
// address space. A request to create a device or read settings is a test bug.
[[noreturn]] void unexpected(const char* operation) {
    std::fprintf(stderr, "Unexpected test dependency: %s\n", operation);
    std::exit(1);
}
namespace kernel {
alignas(64) uint8_t ram[65536]{};
uint8_t* g_base = ram;
}
namespace mem {
uint32_t VirtualFromPhysical(uint32_t address) {
    if (address >= sizeof(kernel::ram)) unexpected("address outside synthetic RAM");
    return address;
}
}
namespace logx {
void Write(Level level, const char* message, ...) {
    if (level == Level::Error) unexpected(message);
}
}
namespace app {
Settings& Get() { unexpected(__func__); }
std::filesystem::path ExeDir() { unexpected(__func__); }
}
namespace gpu {
std::unique_ptr<Backend> CreateBackend() { unexpected(__func__); }
std::unique_ptr<Backend> CreateD3D11Backend() { unexpected(__func__); }
std::unique_ptr<Backend> CreateVulkanBackend() { unexpected(__func__); }
}

namespace {
using namespace gpu;
#define CHECK(test) do { if (!(test)) { \
    std::fprintf(stderr, "native-draw.cpp:%d draw %u: %s\n", __LINE__, drawIndex, #test); \
    std::exit(1); } } while (false)
unsigned drawIndex = 0;

enum Layout { World, Converted, Screen, Program, ProgramQuad, Sprite, ProgramSprite };
struct Example {
    Example(Layout type) : layout(type) {}
    Layout layout;
    NativeDrawPacket packet;
    std::weak_ptr<VertexShader> vs;
    std::weak_ptr<PixelShader> ps;
    DrawShaders vertex;
    DrawConstants constants{};
    std::vector<PixelKey> pixels;
};

// Two bits per stage cover absent, 2D, volume and cube bindings. Repeat with
// depth and linear textures to exercise late choices independent of capture.
constexpr unsigned bindings = 512;
StageInfo textures(unsigned code) {
    StageInfo result{};
    for (unsigned i = 0; i < 4; ++i) {
        auto& t = result.info[i];
        t.kind = (code >> (2 * i)) & 3;
        if (t.kind == kTex2D) {
            t.rect = code >= 256;
            t.shadow = t.rect ? 1 + (i & 1) : 0;
            t.flags = i == 0 ? kTexTarget : kTexWide;
            result.rt[i] = i == 0;
        }
    }
    return result;
}

void setup(State& s, Layout layout) {
    kernel::W32(0x1004, 0x2000);
    s.streams[0] = {0x1000, layout == Converted ? 63u : 64u};
    s.vs_handle = layout == Screen ? 0x1c4 : 0x12001;
    if (layout != Screen) {
        s.vs = std::make_shared<VertexShader>();
        s.vs->inputs[0] = {0, 0, 0x32};
        s.vs->inputs[2] = {0, 12, 0x16};
        s.vs->inputs[3] = {0, 16, 0x40};
        s.vs->inputs[9] = {0, 20, 0x22};
        s.vs->stream_stride[0] = 28;
        if (layout >= Program)
            s.vs->program = {0, (layout == Program ? 58u : 59u) << 13, 3u << 26, 0};
    }
    if (layout == Program || layout == ProgramQuad || layout == ProgramSprite) {
        s.ps = std::make_shared<PixelShader>();
        for (unsigned i = 0; i < std::size(s.ps->def); ++i) s.ps->def[i] = 0x01020304u * (i + 1);
        s.ps->def[53] = 8;
        s.rs[kRsPsTextureModes] = 1 | (3 << 5) | (13 << 10) | (4 << 15);
        for (unsigned i : {1, 3, 4}) s.simple[(kMPsConstant0 >> 2) + i] = 0x11223344u * i;
        s.simple[kMPsFinalConstant0 >> 2] = 0x87654321;
    }
    s.rs[kRsPointSpriteEnable] = layout == Sprite || layout == ProgramSprite;
    s.rs[kRsZEnable] = layout != Screen && layout != ProgramQuad;
    s.rs[kRsShadowFunc] = 0x203;
    s.rs[kRsFogEnable] = 1;
    s.rs[kRsFogColor] = 0x07aaccee;
    s.viewport = {4, 8, 320, 240};
    // View, projection and world each contribute to the fixed transform.
    for (auto index : {2, 3, 256}) {
        auto& m = s.transforms[index];
        m[0] = m[5] = m[10] = m[15] = 1;
        m[12] = float(index) / 32;
    }
    s.rs[kRsTwoSidedLighting] = layout == Converted;
    s.simple[kMShadeMode >> 2] = 0x1d00;
    s.simple[kMAlphaTestEnable >> 2] = 1;
    s.simple[kMAlphaRef >> 2] = 0x1ad;
    for (unsigned i = 0; i != 4; ++i) {
        auto& t = s.tss[i];
        t[kTssTexCoordIndex] = i;
        t[kTssColorOp] = 4;
        t[kTssColorArg1] = 2;
        t[kTssColorArg2] = 1;
        t[kTssAlphaOp] = 2;
        t[kTssAlphaArg1] = (i & 1) ? 2 : 1;
        t[kTssAlphaKill] = (i & 1) ? 4 : 0;
        t[kTssAddressU] = 1;
        t[kTssAddressV] = 4;
        t[kTssBorderColor] = 0x80ff3300 | i;
        t[kTssMinFilter] = t[kTssMipFilter] = 2;
        t[kTssMipLodBias] = std::bit_cast<uint32_t>(-float(i));
    }
    if (layout == Converted) s.tss[0][kTssTextureTransformFlags] = 0x102;

    // 16x16 RGBA and P8 headers. SpriteStageZero must bring the palette,
    // pixel operators and sampler across together with the stage-three image.
    s.textures[0] = 0x3000;
    s.textures[3] = 0x3100;
    for (auto header : {0x3000u, 0x3100u}) {
        kernel::W32(header, 0x40000);
        kernel::W32(header + 4, header + 0x1000);
        kernel::W32(header + 12, 0x04410020 | (header == 0x3000 ? 0x600 : 0xb00));
    }
    s.palettes[3] = 0x3200;
    kernel::W32(0x3200, 3u << 30); // 32 entries
    kernel::W32(0x3204, 0x5000);
    kernel::W32(0x5000 + 31 * 4, 0xff000000u | layout);
}

constexpr GuestExtent size{640,480};
constexpr float scale = 2.5f;

void capture(Example& example) {
    State s;
    setup(s, example.layout);
    example.vs = s.vs;
    example.ps = s.ps;
    const bool points = s.rs[kRsPointSpriteEnable] != 0;
    const auto primitive = uint32_t(points ? MeshPrimitive::Points : MeshPrimitive::Triangles);
    const unsigned count = s.rs[kRsZEnable] ? 9 : 6;
    NativeMesh mesh;
    Assembled assembled;
    CHECK(CaptureNativeMesh(s, primitive, 0, count, mesh));
    CHECK(Assemble(s, primitive, 0, count, nullptr, assembled));
    CHECK(mesh.convert == (example.layout == Converted));

    // The Original path owns this lazy cache. The producer must neither
    // borrow it as an identity nor overwrite it while capturing the packet.
    if (s.vs) s.vs->hash = 123;
    CaptureNativeDraw(s, mesh, example.packet);
    if (s.vs) {
        CHECK(s.vs->hash == 123);
        s.vs->hash = 0;
    }
    if (SpriteOnStage3(s, primitive)) s = SpriteStageZero(s);
    auto& sh = example.vertex;
    sh = ClassifyShaders(s, assembled, count);
    if (sh.prog) EnsureProgramHash(s);
    sh.vkey = VertexKey(s, assembled, sh);
    for (unsigned i = 0; i < bindings; ++i)
        example.pixels.push_back(MakePixelKey(s, textures(i).info));

    TextureDesc image;
    CHECK(Describe(s.textures[0], image));
    PsoKey pipeline{};
    pipeline.topo = uint32_t(assembled.topology);
    auto& c = example.constants;
    FillSurfaceConstants(s, size, c);
    FillFogConstants(s, sh.prog, c);
    FillDepthConstants(s, sh, pipeline, c);
    if (points) c.surf[3] = scale;
    FillRemasterConstants(s, sh, size, textures(1), image, RenderTargetShift(s, sh, scale), c);
}

void samplers(const NativeSamplers& samplers, unsigned source, bool transformed) {
    const auto regular = ResolveNativeSampler(samplers, 0, 4, false, false, true, true, 32);
    CHECK(regular.Filter == D3D12_FILTER_ANISOTROPIC && regular.MaxAnisotropy == 16);
    CHECK(regular.AddressU == (transformed ? D3D12_TEXTURE_ADDRESS_MODE_WRAP : D3D12_TEXTURE_ADDRESS_MODE_CLAMP));
    CHECK(regular.AddressV == D3D12_TEXTURE_ADDRESS_MODE_BORDER);
    CHECK(regular.BorderColor[0] == 1 && regular.BorderColor[1] == 51.f / 255);
    CHECK(regular.BorderColor[2] == source / 255.f && regular.BorderColor[3] == 128.f / 255);
    CHECK(regular.MipLODBias == -float(source));
    const auto hud = ResolveNativeSampler(samplers, 0, 1, false, true, true, false, 16);
    CHECK(hud.Filter == D3D12_FILTER_MIN_MAG_MIP_LINEAR && hud.MipLODBias == -.42f);
    CHECK(hud.MinLOD == 0 && hud.MaxLOD == 2);
    const auto depth = ResolveNativeSampler(samplers, 0, 4, true, true, true, false, 16);
    CHECK(depth.Filter == D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT);
    CHECK(depth.ComparisonFunc == D3D12_COMPARISON_FUNC_LESS_EQUAL && depth.MaxAnisotropy == 0);
}

void resolve(const Example& example) {
    CHECK(example.vs.expired() && example.ps.expired());
    const auto& p = example.packet;
    CHECK(p.vertex.valid && p.vertex.world == (example.layout == World));
    const auto sh = ResolveNativeVertexStage(p.vertex, false);
    const auto& old = example.vertex;
    CHECK(sh.vkey == old.vkey && sh.prog == old.prog && sh.sprite == old.sprite);
    CHECK(sh.quad == old.quad && sh.fixed_transform == old.fixed_transform);
    CHECK(sh.quad == (example.layout == Screen || example.layout == ProgramQuad));
    CHECK(sh.sprite == (example.layout == Sprite || example.layout == ProgramSprite));
    CHECK(!std::memcmp(&sh.fk, &old.fk, sizeof(FixedKey)));
    CHECK(ResolveNativeVertexStage(p.vertex, true).vkey == (p.vertex.world ? 0x2a6fc11689ef8b52ull : old.vkey));

    const bool moved = example.layout == Sprite;
    CHECK(p.images[0] && p.images[0].desc.data == (moved ? 0x4100u : 0x4000u));
    CHECK(p.images[0].desc.width == 16 && p.images[0].desc.height == 16);
    CHECK(bool(p.images[3]) == !moved && p.colours);
    const auto& palette = (*p.colours)[moved ? 0 : 3];
    CHECK(palette.colours[31] == (0xff000000u | example.layout) && palette.colours[32] == 0);
    samplers(p.samplers, moved ? 3 : 0, example.layout == Converted);

    DrawConstants c{};
    FillNativeUniforms(p.uniforms, sh, size, textures(1), p.images[0].desc, scale, c);
    CHECK(!std::memcmp(&example.constants, &c, sizeof(c)));
    for (unsigned i = 0; i < bindings; ++i) {
        auto key = ResolveNativePixelStage(p.pixel, textures(i).info);
        const auto& expected = example.pixels[i];
        CHECK(!std::memcmp(&key, &expected, sizeof(key)));
        CHECK(key.quad == 0 && key.mask == PixelKey::Mask::Dynamic);
        // Independent checks for the texture-mode helpers shared by both paths.
        if (key.programmable && i == 0) CHECK(key.tex_modes == (4 << 15));
        if (key.programmable && i == 3) CHECK((key.tex_modes & 31) == 3);
        if (!key.programmable && i == 0) CHECK(key.ff[0][0] == 2 && key.ff[0][1] == 1);
    }
}

// Mask selection belongs to D3D12 after binding. Verify the five choices
// form different cache entries and actually select different shader bodies.
void masks(const Example& example) {
    std::set<uint64_t> keys;
    std::set<std::string> bodies;
    using Mask = PixelKey::Mask;
    for (auto mask : {Mask::Dynamic, Mask::Original, Mask::Soft, Mask::Disabled, Mask::Composite}) {
        auto key = ResolveNativePixelStage(example.packet.pixel, textures(1).info);
        key.mask = mask;
        CHECK(keys.insert(Hash(&key, sizeof(key))).second);
        const auto source = PixelHlsl(key);
        CHECK(bodies.insert(source).second);
        const bool softened = source.find("tex0.SampleLevel") != std::string::npos;
        CHECK(softened == (mask == Mask::Dynamic || mask == Mask::Soft));
    }
}
} // namespace

int main() {
    std::array<Example, 7> examples{World, Converted, Screen, Program, ProgramQuad, Sprite, ProgramSprite};
    // A real producer has a thread-local program identity cache. Joining
    // releases those references as well as each temporary State.
    std::thread producer([&] {
        for (auto& e : examples) {
            drawIndex = e.layout;
            capture(e);
        }
    });
    producer.join();
    std::memset(kernel::ram, 0, sizeof(kernel::ram));
    for (const auto& e : examples) {
        drawIndex = e.layout;
        resolve(e);
    }
    drawIndex = World;
    masks(examples[World]);
    std::printf("PASS: %zu draw packets, %zu pixel keys, 5 masks, uniforms, palettes and samplers\n",
                examples.size(), examples.size() * bindings);
}
