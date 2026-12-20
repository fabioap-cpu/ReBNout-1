#pragma once

#include "gpu/burnout/remaster/Materials.h"
#include "gpu/burnout/remaster/LocalLights.h"
#include "gpu/burnout/remaster/ShadowMap.h"
#include "gpu/burnout/remaster/ReflectionProbe.h"
#include "gpu/ext.h"

#include <array>
#include <cstdint>

namespace gpu::remaster {

// One linear span from the host's per-frame descriptor arena. The host
// fences its reuse. All render targets and pass pipelines belong to the scene.
struct Views {
    D3D12_CPU_DESCRIPTOR_HANDLE cpu;
    D3D12_GPU_DESCRIPTOR_HANDLE gpu;
    uint32_t stride;
    D3D12_GPU_VIRTUAL_ADDRESS lights;
};

class Renderer {
public:
    static constexpr DXGI_FORMAT colourFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
    static constexpr DXGI_FORMAT materialFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
    static constexpr DXGI_FORMAT attributeFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
    static constexpr DXGI_FORMAT particleFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
    static constexpr unsigned descriptors = 6 * 8;

    bool begin(Context& context, Target& output, const float clear[4], const Row& viewport);
    void bind(Context& context, const D3D12_CPU_DESCRIPTOR_HANDLE* depth, bool writesMaterial, bool particles, bool roadPaint);
    void finish(Context& context, Views views);
    void releaseImages(Context& context);
    void skipShadow(bool projection) { ++(projection ? skippedProjections_ : skippedMasks_); }
    static constexpr unsigned lastDebugView = 30;
    void inspect(unsigned view) { if (trace_ && view <= lastDebugView) debugView_ = view; }
    bool active() const { return output_ != nullptr; }
    bool failed() const { return failed_; }
    bool owns(const Target* target) const { return active() && output_ == target; }
    bool ownsAddress(uint32_t address) const { return active() && output_->data == address; }
    static bool isSkyDome(uint64_t vertexKey, const Registers& constants, bool reflection = false);
    bool isRoadPaint(uint32_t image, uint32_t width, uint32_t height) const;
    static void skyParameters(const TrackLibrary* track, float constants[4]);
    void observeCamera(uint64_t vertexKey, const Registers& constants, const float* fog);
    float night() const { return track_ ? track_->night : 0.f; }
    void collectFlares(const Assembled& batch) { lights_.observeFlares(batch); }
    LightList selectLights() {
        auto list = lights_.select(camera_);
        list.viewport = camera_.viewport;
        lastLighting_ = list.environment;
        return list;
    }
    ShadowMap& shadows() { return shadows_; }
    ReflectionProbe& probe() { return probe_; }
    bool casts(float kind) const {
        auto type = static_cast<Surface>(unsigned(kind));
        if (!camera_.measured || type == Surface::Gate || type == Surface::Sky ||
            type == Surface::Landscape || type == Surface::LightSprite || type == Surface::Water)
            return false;
        return allowVehicleShadow_ || (type != Surface::Paint && type != Surface::VehiclePart);
    }
    void flushGeometry(Context&);
    void parameters(uint64_t vertexKey, uint32_t image, uint32_t width, uint32_t height,
                    float constants[4]);
    static void enableMaterialTarget(D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc);
private:
    using Resource = Microsoft::WRL::ComPtr<ID3D12Resource>;
    using Pipeline = Microsoft::WRL::ComPtr<ID3D12PipelineState>;
    enum Buffer { Radiance, Surfaces, Normals, Albedo, Particles, Visibility, Lighting, Bloom, Blur, Count };
    enum Pass { Occlusion, Illuminate, Extract, Horizontal, Vertical, PresentScene, PassCount };
    struct Image {
        Resource texture;
        D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
        D3D12_CPU_DESCRIPTOR_HANDLE view{};
        DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
        uint32_t w = 0, h = 0;
    };
    bool prepare(ID3D12Device& device);
    bool allocate(Context&, uint32_t width, uint32_t height);
    void draw(Context&, Views& views, Pass pass, Image& dest, std::array<Buffer,4> sources);
    std::array<Image, Count> images_{};
    std::array<Pipeline, PassCount> pipes_{};
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvs_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    std::shared_ptr<const TrackLibrary> track_;
    Target* output_ = nullptr;
    Camera camera_{};
    LocalLights lights_;
    Row lastLighting_{};
    ShadowMap shadows_;
    ReflectionProbe probe_;
    bool skyDome_ = false;
    bool failed_ = false, trace_ = false, allowVehicleShadow_ = true;
    unsigned debugView_ = 0;
    uint32_t rendered_ = 0, skippedMasks_ = 0, skippedProjections_ = 0;
    std::array<uint32_t, size_t(Surface::Count)> materials_{};
};

} // namespace gpu::remaster
