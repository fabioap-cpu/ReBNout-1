// The queue and all conversion code come from the SDK. No GPU device,
// game module, external bytecode, ROM, capture or copyrighted assets are used.
#include "gpu/burnout/NativeDraw.h"
#include "gpu/simple_dirty.h"
#include "kernel/kernel.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string_view>
#include <vector>

#if !defined(BO2_NATIVE_RENDERER) || !defined(BO2_LOCAL_STAGES)
#error Both native queue switches must be enabled.
#endif

#define CHECK(expression) do { if (!(expression)) { \
    std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expression); std::abort(); \
} } while (false)

// Only the application and graphics devices are replaced. Link the actual
// renderer selection helpers and fail if a test asks for a real backend.
namespace kernel { uint8_t* g_base = nullptr; }
namespace logx {
void Write(Level level, const char*, ...) { CHECK(level != Level::Error); }
}
namespace app {
Renderer DefaultRenderer() { return Renderer::D3D12; }
Settings& Get() { static Settings settings; return settings; }
std::filesystem::path ExeDir() { std::abort(); }
void Save() { std::abort(); }
}
namespace gpu {
std::unique_ptr<Backend> CreateD3D11Backend() { std::abort(); }
std::unique_ptr<Backend> CreateVulkanBackend() { std::abort(); }
std::unique_ptr<Backend> CreateBackend() { std::abort(); }
}

namespace {
using namespace gpu;
constexpr uint32_t triangle = uint32_t(MeshPrimitive::Triangles);
constexpr uint32_t point = uint32_t(MeshPrimitive::Points);
constexpr uint32_t fvf = 0x142;  // position, diffuse colour and a float2 UV
constexpr uint32_t vertexStride = 24;
constexpr uint32_t bufferBytes = 0x10000;
constexpr uint32_t fogMask = 0x99210418;
constexpr uint32_t paletteMask = 0xdead2004;
constexpr uint32_t clipMask = 0x00e32c82;
constexpr unsigned lastLane = 191;

enum class Op { Begin, Packet, Mesh, Fallback, ClearPacket, Clear, Present };
struct Observation {
    Op op;
    bool native;
    uint32_t stamp;
    uint32_t constant = 0;
    uintptr_t slot = 0;
    uint64_t vertexKey = 0;
    bool program = false, pixel = false, sprite = false;
};

struct Counters {
    unsigned begin = 0, packet = 0, mesh = 0, fallback = 0, clearPacket = 0, clear = 0, present = 0;
};

uint32_t surfaceSize(unsigned w, unsigned h) { return (w - 1) | ((h - 1) << 12) | 0x3f000000; }
unsigned frameWidth(unsigned stamp) { return 600 + stamp % 301; }
uint32_t vertexAddress(uint32_t base, unsigned stamp) { return base + 4096 + (stamp & 1) * 1024; }
uint32_t colourAddress(uint32_t base, unsigned stamp) { return base + 8192 + (stamp % 3) * 4096; }
uint32_t texelAddress(uint32_t base, unsigned stamp) { return base + 32768 + (stamp % 4) * 2048; }

void image(uint32_t header, unsigned type, unsigned data, unsigned format, unsigned size = 0) {
    kernel::W32(header, type | 1);
    kernel::W32(header + 4, data);
    kernel::W32(header + 8, 0);
    kernel::W32(header + 12, format);
    kernel::W32(header + 16, size);
}

uint32_t word(float value) { return std::bit_cast<uint32_t>(value); }

void verifySurface(const Surface& surface, unsigned stamp, bool depth) {
    CHECK(surface.header != 0);
    CHECK(surface.queuedExtent.width == frameWidth(stamp));
    CHECK(surface.queuedExtent.height == (depth ? 256 : 480));
    CHECK(surface.data == (depth ? 0x280000u : 0x100000u) + stamp * 16);
    CHECK(kernel::R32(surface.header + 4) == surface.data);
    CHECK(kernel::R32(surface.header + 16) == surface.size);
}

void verifyIndices(const uint8_t* indices, unsigned stamp) {
    CHECK(bool(indices) == bool(stamp & 1));
    if (!indices) return;
    uint16_t values[3];
    std::memcpy(values, indices, sizeof(values));
    CHECK(values[0] == 2 && values[1] == (stamp % 2) && values[2] == 0);
}

class Recorder final : public Backend {
    uint32_t base_;
    bool native_ = false;
    bool afterPresent_ = false;
    bool started_ = false;

    void verifyState(const State& s, unsigned stamp, bool legacy) const {
        CHECK(s.rs[kRsFogColor] == (stamp ^ fogMask));
        CHECK(s.simple[kMStencilRef >> 2] == (stamp | 0x7700));
        CHECK(s.simple[(kMCountEnable >> 2) - 1] == (stamp ^ clipMask));
        CHECK(s.simple[(kMCountEnable >> 2) + 1] == ~stamp);
        if (legacy) CHECK(s.simple[kMCountEnable >> 2] == (stamp & 1));
        CHECK(s.viewport.w == frameWidth(stamp) && s.transforms[256][3] == float(stamp));
        CHECK(s.scissors[2] == stamp + 500);
        CHECK(s.tss[0][kTssBorderColor] == (stamp ^ 0x3344aa11));
        CHECK(kernel::R32(s.textures[0] + 4) == texelAddress(base_, stamp));
        CHECK(kernel::R32(s.palettes[0] + 4) == colourAddress(base_, stamp));
        verifySurface(s.rt, stamp, false);
        verifySurface(s.zs, stamp, true);
    }

    void verifyMesh(const NativeMesh& mesh, const uint8_t* indices, unsigned stamp) const {
        CHECK(mesh.stream_count == 1 && mesh.regs == 0x209);
        CHECK(mesh.streams[0].data == kernel::HostPtr(vertexAddress(base_, stamp)));
        CHECK(mesh.streams[0].stride == vertexStride);
        CHECK(mesh.count == 3 && mesh.first == 0 && mesh.countSamples == bool(stamp & 1));
        verifyIndices(indices, stamp);
        Assembled geometry;
        CHECK(Assemble(mesh, indices, geometry));
        CHECK(geometry.regs == mesh.regs && geometry.vertex_count == 3 && geometry.buffer_count == 1);
        CHECK(geometry.topology == (mesh.primitive == MeshPrimitive::Points ? Topology::Points : Topology::Triangles));
        CHECK(geometry.elements[3].offset == 12 && geometry.elements[9].offset == 16);
        CHECK(geometry.buffers[0].src == mesh.streams[0].data && geometry.buffers[0].bytes == vertexStride * 3);
        if (indices) CHECK(geometry.index_src == indices && geometry.index16 && geometry.index_count == 3);
        else CHECK(!geometry.index_count && geometry.draw_count == 3);
    }

    void verifyClear(const Surface& rt, const Surface& zs, const Viewport& vp, uint32_t count,
                     const uint8_t* rects, uint32_t flags, unsigned stamp, float z, uint32_t stencil) const {
        verifySurface(rt, stamp, false);
        verifySurface(zs, stamp, true);
        CHECK(vp.w == frameWidth(stamp) && vp.h == 480);
        CHECK(flags == (kClearTarget | kClearZ | kClearStencil));
        CHECK(count == stamp % 3 && bool(rects) == bool(count));
        CHECK(z == 0.75f && stencil == (stamp & 255));
        for (unsigned i = 0; i < count * 4; ++i) {
            uint32_t v;
            std::memcpy(&v, rects + i * 4, 4);
            CHECK(v == stamp * 10 + i);
        }
    }

public:
    // Only the producer accesses settings. The worker receives the latched
    // mode through BeginPacketFrame, including transitions inside a batch.
    std::atomic<bool> hold{false};
    bool acceptMeshes = true;
    std::vector<Observation> events;
    struct LegacyDraw { uint32_t primitive, count; bool hasStream, hasVS, hasPS; };
    std::vector<LegacyDraw> fallbackCalls;
    Counters counts;
    explicit Recorder(uint32_t base) : base_(base) {}
    bool Init(uint32_t, uint32_t) override { return true; }
    bool AcceptsNativeMeshes() const override { return acceptMeshes; }
    bool WantsDrawPackets() const override { return app::Get().visual_style == app::VisualStyle::Remaster; }
    void BeginPacketFrame(bool enabled) override {
        CHECK(!started_ || afterPresent_);
        started_ = true;
        afterPresent_ = false;
        native_ = enabled;
        ++counts.begin;
        events.push_back({Op::Begin, native_, 0});
    }
    void Present(const Surface& front) override {
        CHECK(started_ && !afterPresent_ && front.header);
        verifySurface(front, (front.data - 0x100000) / 16, false);
        afterPresent_ = true;
        ++counts.present;
        events.push_back({Op::Present, native_, 0});
    }
    void DrawPacket(const NativeDrawPacket& packet, const VertexConstants& constants,
                    const NativeMesh& mesh, const uint8_t* indices) override {
        hold.wait(true);
        CHECK(native_ && started_ && !afterPresent_);
        const unsigned stamp = packet.blendColour;
        verifyMesh(mesh, indices, stamp);
        verifySurface(packet.rt, stamp, false);
        verifySurface(packet.zs, stamp, true);
        CHECK(packet.viewport.w == frameWidth(stamp) && packet.viewport.h == 480);
        CHECK(packet.scissor_count == 1 && packet.scissors[2] == stamp + 500);
        CHECK(packet.stencilReference == (stamp & 255) && packet.depthWrite);
        CHECK(packet.vertex.valid && packet.vertex.key != 0);
        CHECK(packet.uniforms.fogColour == (stamp ^ fogMask));
        CHECK(packet.vertex.fixed_transform == bool(packet.uniforms.position));
        if (packet.uniforms.position)
            CHECK(packet.uniforms.position->world[3] == float(stamp));
        CHECK(packet.pixel.programmable == bool(packet.uniforms.vehicle));
        if (packet.pixel.programmable) {
            CHECK(packet.pixel.program.count == 3 && packet.pixel.program.rgbIn[0] == 0x7102abcd);
            CHECK(packet.uniforms.vehicle->tint == (stamp ^ 0x3377));
        }
        CHECK(packet.pipeline.blend && packet.pipeline.src == 0x302 && packet.pipeline.dst == 0x303);
        CHECK(packet.pipeline.wmask == 15 && packet.pipeline.zen && packet.pipeline.zwrite);
        CHECK(packet.pipeline.sten && packet.pipeline.smask == 0x57);
        TargetBase depth;
        depth.w = 1280;
        depth.gw = 640;
        PsoKey out;
        ResolveNativeOutput(packet, &depth, out);
        CHECK(out.zslope == (mesh.primitive == MeshPrimitive::Triangles ? -3.0f : 0.0f));
        ResolveNativeOutput(packet, nullptr, out);
        CHECK(!out.zen && !out.sten && !out.zwrite && out.zslope == 0);

        const auto& images = packet.images;
        CHECK(images[0] && !images[2]);
        if (packet.vertex.sprite) {
            CHECK(!images[1] && !images[3] && !packet.colours);
            CHECK(images[0].format->host == Host::BC3);
            CHECK(images[0].desc.data == base_ + 49152);
            CHECK(!packet.samplers.wraps && !packet.vertex.stage3);
        } else {
            CHECK(images[0].desc.format == 0x0b && images[0].desc.data == texelAddress(base_, stamp));
            CHECK(images[1] && images[1].format->host == Host::BC1 && images[1].desc.width == 16);
            CHECK(images[3] && images[3].format->host == Host::BC3);
            CHECK(packet.colours && (*packet.colours)[0].va == colourAddress(base_, stamp));
            const auto& palette = (*packet.colours)[0];
            CHECK(palette.colours[17] == (stamp ^ paletteMask));
            CHECK(palette.hash == Hash(palette.colours, sizeof(palette.colours)));
            CHECK((*packet.colours)[1].va == 0 && packet.samplers.wraps);
            const auto sampler = ResolveNativeSampler(packet.samplers, 0, 3, false, false, true, false, 8);
            CHECK(sampler.AddressU == D3D12_TEXTURE_ADDRESS_MODE_CLAMP);
            CHECK(sampler.MaxAnisotropy == 8);
        }
        CHECK(word(constants[0][0]) == 0x42c80000 && word(constants[96][2]) == 0xc2340000);
        ++counts.packet;
        events.push_back({Op::Packet, native_, stamp, word(constants[lastLane][3]),
                          reinterpret_cast<uintptr_t>(&constants), packet.vertex.key,
                          packet.vertex.prog, packet.pixel.programmable, packet.vertex.sprite});
    }
    void DrawMesh(const State& s, const NativeMesh& mesh, const uint8_t* indices) override {
        CHECK(started_ && !native_ && !afterPresent_);
        const unsigned stamp = s.simple[kMBlendColor >> 2];
        verifyState(s, stamp, false);
        verifyMesh(mesh, indices, stamp);
        ++counts.mesh;
        events.push_back({Op::Mesh, native_, stamp, word(s.vsc[lastLane][3])});
    }
    void Draw(const State& s, uint32_t primitive, uint32_t first, uint32_t count, const uint8_t* indices) override {
        const unsigned stamp = s.simple[kMBlendColor >> 2];
        CHECK(started_ && !afterPresent_ && first == 0);
        verifyState(s, stamp, true);
        if (count) verifyIndices(indices, stamp);
        if (s.streams[0].vb)
            CHECK(kernel::R32(s.streams[0].vb + 4) == vertexAddress(base_, stamp));
        fallbackCalls.push_back({primitive, count, s.streams[0].vb != 0, bool(s.vs), bool(s.ps)});
        ++counts.fallback;
        events.push_back({Op::Fallback, native_, stamp, word(s.vsc[lastLane][3])});
    }
    void ClearPacket(const ClearView& clear, uint32_t n, const uint8_t* rects, uint32_t flags,
                     uint32_t colour, float depth, uint32_t stencil) override {
        CHECK(started_ && native_ && !afterPresent_);
        verifyClear(clear.rt, clear.zs, clear.viewport, n, rects, flags, colour, depth, stencil);
        ++counts.clearPacket;
        events.push_back({Op::ClearPacket, native_, colour});
    }
    void Clear(const State& s, uint32_t n, const uint8_t* rects, uint32_t flags,
               uint32_t colour, float depth, uint32_t stencil) override {
        CHECK(started_ && !native_ && !afterPresent_);
        verifyState(s, colour, true);
        verifyClear(s.rt, s.zs, s.viewport, n, rects, flags, colour, depth, stencil);
        ++counts.clear;
        events.push_back({Op::Clear, native_, colour});
    }
    void Copy(const Surface&, const Surface&, uint32_t, uint32_t, uint32_t, float, float) override { std::abort(); }
    void Sync(uint32_t, uint32_t) override { std::abort(); }
    void SyncLate(uint32_t) override { std::abort(); }
    void Flush() override {}
    void SetGamma(const uint8_t*) override { std::abort(); }
};

void request(bool native) {
    app::Get().visual_style = native ? app::VisualStyle::Remaster : app::VisualStyle::Original;
}

struct Fixture {
    const uint32_t base = mem::AllocSystem(bufferBytes);
    State state;
    Recorder* recorder = nullptr;
    std::unique_ptr<Backend> queue;

    explicit Fixture(bool native = true) {
        CHECK(base);
        request(native);
        MarkAllSimple();
        g_simple_tracked = true;
        auto backend = std::make_unique<Recorder>(base);
        recorder = backend.get();
        queue = CreateThreadedBackend(std::move(backend));
        CHECK(queue->Init(640, 480));
        state.vs_handle = fvf;
        state.vsc[0][0] = 100.0f;
        state.vsc[96][2] = -45.0f;
        state.rs[kRsZEnable] = 1;
        state.rs[kRsStencilEnable] = 1;
        state.simple[kMStencilMask >> 2] = 0x157;
        state.simple[kMZWriteEnable >> 2] = 1;
        state.simple[kMBlendEnable >> 2] = 1;
        state.simple[kMSrcBlend >> 2] = 0x302;
        state.simple[kMDestBlend >> 2] = 0x303;
        state.simple[kMColorWriteEnable >> 2] = 0x01010101;
        state.simple[kMSolidOffsetEnable >> 2] = 1;
        state.simple[kMSlopeScale >> 2] = word(1.5f);
        state.tss[0][kTssAddressU] = 1;
        state.tss[0][kTssMinFilter] = 2;
        state.tss[0][kTssMipFilter] = 2;
        state.tss[0][kTssColorOp] = 2;
        state.tss[3][kTssColorOp] = 2;
        state.tss[3][kTssAddressU] = 3;
    }
    ~Fixture() {
        queue.reset();
        mem::FreeSystem(base);
        g_simple_tracked = false;
    }

    void mark(unsigned method, uint32_t value) {
        state.simple[method >> 2] = value;
        MarkSimple(method >> 2);
    }
    void prepare(unsigned stamp, uint32_t constant) {
        auto& s = state;
        mark(kMBlendColor, stamp);
        mark(kMStencilRef, stamp | 0x7700);
        mark(kMCountEnable - 4, stamp ^ clipMask);
        mark(kMCountEnable, stamp & 1);
        mark(kMCountEnable + 4, ~stamp);
        mark(kMPsConstant0 + 4, stamp ^ 0x3377);
        s.vsc[lastLane][3] = std::bit_cast<float>(constant);
        s.rs[kRsFogColor] = stamp ^ fogMask;
        s.transforms[256][3] = float(stamp);
        s.scissor_count = 1;
        s.scissors[2] = stamp + 500;
        s.viewport = {0, 0, frameWidth(stamp), 480, 0, 1};
        s.tss[0][kTssBorderColor] = stamp ^ 0x3344aa11;
        s.streams[0] = {base, vertexStride};
        kernel::W32(base, 1);
        kernel::W32(base + 4, vertexAddress(base, stamp));
        s.textures = {base + 32, base + 64, 0, base + 96};
        s.palettes[0] = base + 128;
        image(base + 32, 0x40000, texelAddress(base, stamp), 0x04410b20);
        image(base + 64, 0x40000, base + 46080, 0x04410c20);
        image(base + 96, 0x40000, base + 49152, 0x04410f20);
        kernel::W32(base + 128, 0x30001);
        kernel::W32(base + 132, colourAddress(base, stamp));
        kernel::W32(colourAddress(base, stamp) + 17 * 4, stamp ^ paletteMask);
        s.rt = {base + 160, 0x100000 + stamp * 16, 0x01220, surfaceSize(frameWidth(stamp), 480)};
        s.zs = {base + 192, 0x280000 + stamp * 16, 0x03020, surfaceSize(frameWidth(stamp), 256)};
        image(s.rt.header, 0x50000, s.rt.data, s.rt.format, s.rt.size);
        image(s.zs.header, 0x50000, s.zs.data, s.zs.format, s.zs.size);
    }
    void program(bool pixel) {
        state.vs_handle = 0x1001;
        state.vs = std::make_shared<VertexShader>();
        FvfInputs(fvf, *state.vs);
        state.vs->program = {0x44444444, 0, 0, 0, 0x11111111, 0, 0, 0};
        if (pixel) {
            state.ps = std::make_shared<PixelShader>();
            state.ps->def[53] = 3;
            state.ps->def[34] = 0x7102abcd;
        }
    }
    void submit(unsigned primitive = triangle, unsigned count = 3) {
        const auto stamp = state.simple[kMBlendColor >> 2];
        uint16_t indices[3] = {2, uint16_t(stamp & 1), 0};
        queue->Draw(state, primitive, 0, count, (stamp & 1) && count ? reinterpret_cast<uint8_t*>(indices) : nullptr);
        std::fill_n(indices, 3, 0xffff);
    }
    void draw(unsigned stamp, uint32_t constant) {
        prepare(stamp, constant);
        submit();
    }
    void clear(unsigned stamp) {
        prepare(stamp, stamp);
        std::array<uint32_t, 8> rects;
        for (unsigned i = 0; i < rects.size(); ++i) rects[i] = stamp * 10 + i;
        queue->Clear(state, stamp % 3, reinterpret_cast<uint8_t*>(rects.data()),
                     kClearTarget | kClearZ | kClearStencil, stamp, .75f, stamp & 255);
        rects.fill(0xffffffff);
    }
    void present() { queue->Present(state.rt); }

    // Payload bytes remain fenced; only the producer's headers, palette and
    // register values can be reused before the recorder sees this batch.
    void poison() {
        std::memset(kernel::HostPtr(base), 0xff, 256);
        std::memset(kernel::HostPtr(base + 8192), 0x44, 3 * 4096);
        state = {};
        MarkAllSimple();
    }
    void report(std::string_view test) const {
        const auto& c = recorder->counts;
        std::printf("PASS %.*s BeginPacketFrame=%u DrawPacket=%u ClearPacket=%u DrawMesh=%u "
                    "DrawFallback=%u Clear=%u Present=%u\n", int(test.size()), test.data(),
                    c.begin, c.packet, c.clearPacket, c.mesh, c.fallback, c.clear, c.present);
    }
};

void core() {
    Fixture f;
    f.program(true);
    f.prepare(1, 0x80000000u);
    NativeMesh mesh{};
    CHECK(CaptureNativeMesh(f.state, triangle, 0, 3, mesh));
    // The producer caches shader identities. Warm that cache before checking
    // that no additional shader owners are kept alive by queued commands.
    const auto vertex = CaptureNativeVertexStage(f.state, mesh);
    const auto vsOwners = f.state.vs.use_count(), psOwners = f.state.ps.use_count();
    std::weak_ptr<PixelShader> pixel = f.state.ps;
    f.submit();
    f.draw(2, 0x80000000u);
    f.draw(3, 0);
    f.draw(4, 0x80000000u);
    CHECK(f.state.vs.use_count() == vsOwners && f.state.ps.use_count() == psOwners);
    f.state.vs->program.clear();
    std::fill_n(f.state.ps->def, std::size(f.state.ps->def), 0);
    f.state.ps.reset();
    CHECK(pixel.expired());
    f.state.vs.reset();
    f.state.vs_handle = fvf;
    f.draw(5, 0x7fc12345);
    f.program(false);
    f.state.rs[kRsPointSpriteEnable] = 1;
    f.prepare(6, 0x7fc12345);
    f.submit(point);
    f.clear(7);
    f.clear(8);
    f.clear(9);
    f.poison();
    f.queue->Flush();

    const auto& e = f.recorder->events;
    CHECK(e.size() == 10 && e[0].op == Op::Begin && e[0].native);
    for (unsigned i = 1; i < e.size(); ++i) {
        CHECK(e[i].stamp == i);
        CHECK(e[i].op == (i <= 6 ? Op::Packet : Op::ClearPacket));
        if (i <= 4) CHECK(e[i].program && e[i].pixel && e[i].vertexKey == vertex.key);
    }
    CHECK(!e[5].program && !e[5].pixel);
    CHECK(e[6].program && !e[6].pixel && e[6].sprite);
    // Compare slots only within one batch. Bitwise equality deliberately
    // distinguishes signed zero and permits identical NaN payloads to share.
    CHECK(e[1].constant == 0x80000000u && e[1].slot == e[2].slot);
    CHECK(e[3].constant == 0 && e[3].slot != e[2].slot);
    CHECK(e[4].constant == 0x80000000u && e[4].slot != e[3].slot && e[4].slot != e[1].slot);
    CHECK(e[5].constant == 0x7fc12345 && e[5].slot == e[6].slot);
    f.report("Core");
}

void drawFallback() {
    Fixture f;
    f.draw(1, 1);
    f.prepare(2, 2);
    f.state.streams[0].vb = 0;
    f.submit();
    f.prepare(3, 3);
    f.submit(0);
    f.prepare(4, 4);
    f.submit(11);
    f.prepare(5, 5);
    f.submit(triangle, 0);
    f.state.vs_handle = 1;
    f.draw(6, 6);
    f.program(false);
    f.state.vs->inputs[0].stream = 16;
    f.draw(7, 7);
    f.state.vs.reset();
    f.state.vs_handle = fvf;
    f.recorder->acceptMeshes = false;
    f.draw(8, 8);
    f.recorder->acceptMeshes = true;
    f.draw(9, 9);
    f.queue->Flush();
    const auto& e = f.recorder->events;
    CHECK(e.size() == 10 && e[0].op == Op::Begin && e[0].native);
    for (unsigned i = 1; i < e.size(); ++i) {
        CHECK(e[i].native && e[i].stamp == i && e[i].constant == i);
        CHECK(e[i].op == (i == 1 || i == 9 ? Op::Packet : Op::Fallback));
    }
    const auto& calls = f.recorder->fallbackCalls;
    CHECK(calls.size() == 7 && !calls[0].hasStream && calls[0].count == 3);
    CHECK(calls[1].primitive == 0 && calls[2].primitive == 11 && calls[3].count == 0);
    CHECK(!calls[4].hasVS && calls[5].hasVS && calls[6].hasStream);
    f.report("DrawFallback");
}

void styleSwitch() {
    Fixture f;
    f.draw(21, 21);
    request(false);
    f.draw(22, 22);
    f.clear(23);
    f.present();
    f.draw(24, 24);
    f.clear(25);
    request(true);
    f.draw(26, 26);
    f.present();
    f.program(true);
    f.draw(27, 27);
    f.present();
    f.draw(28, 28);
    request(false);
    f.present();
    // Keep the state from the last packet. The original renderer must get
    // all updates made while the delta stream was idle, including VS / PS.
    f.submit();
    // The last legacy Clear saw count=1. The next fallback must see count=0
    // even though only DrawMesh carried the change, with no later write.
    f.state.streams[0].vb = 0;
    f.submit();
    f.clear(29);
    f.queue->Flush();

    const auto& e = f.recorder->events;
    using enum Op;
    constexpr Observation expected[] = {
        {Begin, true, 0}, {Packet, true, 21}, {Packet, true, 22}, {ClearPacket, true, 23},
        {Present, true, 0}, {Begin, false, 0}, {Mesh, false, 24}, {Clear, false, 25},
        {Mesh, false, 26}, {Present, false, 0}, {Begin, true, 0}, {Packet, true, 27},
        {Present, true, 0}, {Begin, true, 0}, {Packet, true, 28}, {Present, true, 0},
        {Begin, false, 0}, {Mesh, false, 28}, {Fallback, false, 28}, {Clear, false, 29}
    };
    CHECK(e.size() == std::size(expected));
    for (unsigned i = 0; i < e.size(); ++i) {
        CHECK(e[i].op == expected[i].op && e[i].native == expected[i].native);
        CHECK(e[i].stamp == expected[i].stamp);
        if (e[i].op == Packet || e[i].op == Mesh || e[i].op == Fallback)
            CHECK(e[i].constant == expected[i].stamp);
    }
    const auto& calls = f.recorder->fallbackCalls;
    CHECK(calls.size() == 1 && calls[0].hasVS && calls[0].hasPS && !calls[0].hasStream);
    f.report("StyleSwitch");
}

void batchGrowth() {
    Fixture f;
    auto& gate = f.recorder->hold;
    const auto& events = f.recorder->events;
    unsigned stamp = 0;
    for (unsigned n : {1025, 1, 2, 3, 7, 15, 16, 31, 32, 63, 64, 65, 127, 128, 129, 257}) {
        const auto first = events.size();
        const auto prev = stamp;
        const auto fence = f.queue->Fence();
        gate.store(true);
        for (unsigned i = 0; i < n; ++i) f.draw(++stamp, 0x3f800000 + i / 2);
        // Keep the worker behind the first draw so the producer can grow
        // and queue many more batches while reusing its own headers.
        CHECK(f.queue->FencePending(fence));
        for (uint32_t off : {0, 32, 64, 96, 128, 160, 192}) CHECK(f.queue->Busy(f.base + off));
        std::memset(kernel::HostPtr(f.base), 0xff, 256);
        std::memset(kernel::HostPtr(f.base + 8192), 0x44, 3 * 4096);
        gate.store(false);
        gate.notify_all();
        f.queue->Flush();
        CHECK(!f.queue->FencePending(fence) && !f.queue->Busy(f.base));
        CHECK(events.size() - first == n);
        for (unsigned i = 0; i < n; ++i) {
            const auto& draw = events[first + i];
            CHECK(draw.op == Op::Packet && draw.stamp == prev + 1 + i);
            CHECK(draw.constant == 0x3f800000 + i / 2);
            if (i % 64) CHECK((draw.slot == events[first + i - 1].slot) == bool(i & 1));
        }
    }
    const auto first = events.size();
    const auto prev = stamp;
    for (unsigned i = 0; i < 131; ++i) f.clear(++stamp);
    f.poison();
    f.queue->Flush();
    CHECK(events.size() - first == 131);
    for (unsigned i = 0; i < 131; ++i) {
        const auto& cmd = events[first + i];
        CHECK(cmd.op == Op::ClearPacket && cmd.stamp == prev + 1 + i);
    }
    f.report("BatchGrowth");
}
} // namespace

int main(int argc, char** argv) {
    CHECK(mem::Init());
    kernel::g_base = mem::Base();
    struct Test { std::string_view name; void (*run)(); };
    const Test tests[] = {
        {"Core", core}, {"DrawFallback", drawFallback},
        {"StyleSwitch", styleSwitch}, {"BatchGrowth", batchGrowth}
    };
    bool ran = false;
    for (const auto& test : tests) {
        if (argc == 1 || (argc == 2 && test.name == argv[1])) {
            test.run();
            ran = true;
        }
    }
    if (!ran) std::fprintf(stderr, "Expected Core, DrawFallback, StyleSwitch or BatchGrowth\n");
    return ran ? 0 : 1;
}
