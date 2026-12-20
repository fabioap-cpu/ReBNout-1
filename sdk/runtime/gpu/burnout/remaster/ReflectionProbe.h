#pragma once
#include "gpu/ext.h"
#include <array>

namespace gpu::remaster {

// The six local views are rendered independently. Assemble a shader-readable
// cube on the graphics queue, without mapping any of its pixels to the CPU.
class ReflectionProbe {
public:
    using Faces = std::array<Target*,6>;
    void release(Context& context);
    void publish(Context& context, D3D12_CPU_DESCRIPTOR_HANDLE view) const;
    void modified() { dirty_ = true; }
    ID3D12Resource* bind(Context& context, const Faces& faces, D3D12_SHADER_RESOURCE_VIEW_DESC& view);
private:
    Microsoft::WRL::ComPtr<ID3D12Resource> cube_;
    D3D12_RESOURCE_STATES state_ = D3D12_RESOURCE_STATE_COMMON;
    uint32_t base_ = 0;
    DXGI_FORMAT format_ = DXGI_FORMAT_R8G8B8A8_UNORM;
    bool dirty_ = true;
};

} // namespace gpu::remaster
