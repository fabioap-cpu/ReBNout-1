#pragma once
#include "gpu/burnout/remaster/Lighting.h"
#include "gpu/ext.h"

#include <array>
#include <unordered_map>
#include <vector>

namespace gpu::remaster {

// Commands borrow the upload buffers and the frame descriptor heap until
// the next submission. No CPU-side mesh copy or extra vertex upload.
struct ShadowDraw {
    ID3D12PipelineState* pipeline;
    D3D12_GPU_VIRTUAL_ADDRESS vertexConstants, materialConstants;
    D3D12_GPU_DESCRIPTOR_HANDLE textures, samplers;
    std::array<D3D12_VERTEX_BUFFER_VIEW, 16> vertices;
    D3D12_INDEX_BUFFER_VIEW indices;
    D3D_PRIMITIVE_TOPOLOGY topology;
    uint32_t streams, count;
    int32_t base;
    bool vehicle;
};

class ShadowMap {
public:
    bool prepare(ID3D12Device& device);
    bool allocate(ID3D12Device& device);
    void release(Context& context);
    void addPipeline(ID3D12Device& device, ID3D12PipelineState* geometry, uint64_t vertex,
                     D3D12_INPUT_LAYOUT_DESC inputs, bool cutout);
    void record(ID3D12PipelineState* geometry, const D3D12_VERTEX_BUFFER_VIEW* vertices, uint32_t streams,
                D3D12_INDEX_BUFFER_VIEW indices, D3D_PRIMITIVE_TOPOLOGY topology, uint32_t count,
                int32_t base, D3D12_GPU_VIRTUAL_ADDRESS vertexConstants, D3D12_GPU_VIRTUAL_ADDRESS materialConstants,
                D3D12_GPU_DESCRIPTOR_HANDLE textures, D3D12_GPU_DESCRIPTOR_HANDLE samplers,
                bool vehicle, bool wheel);
    void begin();
    void render(Context&, const ShadowViews&);
    void publish(Context&, D3D12_CPU_DESCRIPTOR_HANDLE view);
    unsigned count() const { return drawn_; }
    unsigned wheels() const { return wheels_; }
    unsigned vehicles() const { return vehicles_; }
    bool pending() const { return !commands_.empty(); }

private:
    using Pipeline = Microsoft::WRL::ComPtr<ID3D12PipelineState>;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> dsv_;
    Microsoft::WRL::ComPtr<ID3D12Resource> depth_;
    D3D12_RESOURCE_STATES state_ = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    std::unordered_map<ID3D12PipelineState*, Pipeline> pipelines_;
    std::vector<ShadowDraw> commands_;
    unsigned drawn_ = 0, wheels_ = 0, vehicles_ = 0;
    unsigned stride_ = 0;
    bool cleared_ = false;
};
} // namespace gpu::remaster
