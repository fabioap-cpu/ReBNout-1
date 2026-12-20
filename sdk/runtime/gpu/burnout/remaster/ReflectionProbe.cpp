#include "gpu/burnout/remaster/ReflectionProbe.h"
#include "core/log.h"
#include <utility>
#include <cstdlib>

namespace gpu::remaster {
void ReflectionProbe::release(Context& context) {
    if (cube_) context.Release(std::move(cube_));
    base_ = 0;
    dirty_ = true;
}

ID3D12Resource* ReflectionProbe::bind(Context& context, const Faces& faces,
                                      D3D12_SHADER_RESOURCE_VIEW_DESC& view) {
    const auto* first = faces[0];
    if (!first || !first->res || first->w != first->h) return nullptr;
    for (auto* face : faces) {
        if (!face || !face->res || !face->drawn || face->depth || face->fmt != first->fmt ||
            face->w != first->w || face->h != first->h) return nullptr;
    }
    const auto source = first->res->GetDesc();
    if (cube_ && (cube_->GetDesc().Width != source.Width || cube_->GetDesc().Format != source.Format))
        release(context);
    if (!cube_) {
        auto desc = source;
        desc.DepthOrArraySize = 6;
        desc.MipLevels = 1;
        desc.Flags = D3D12_RESOURCE_FLAG_NONE;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        heap.CreationNodeMask = heap.VisibleNodeMask = 1;
        state_ = D3D12_RESOURCE_STATE_COPY_DEST;
        auto hr = context.Device()->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,state_,
                                                            nullptr,IID_PPV_ARGS(&cube_));
        if (FAILED(hr)) {
            LOG_FIRST(1, "Remaster reflection allocation error %08x", unsigned(hr));
            return nullptr;
        }
        cube_->SetName(L"BO2 Live vehicle environment");
        if (std::getenv("BO2_STYLE_TRACE"))
            LOGR("Remaster reflection probe %ux%u x6 at %08X",first->w,first->h,first->data);
    }
    if (dirty_ || base_ != first->data) {
        context.Transition(cube_.Get(),state_,D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_TEXTURE_COPY_LOCATION dst{};
        dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.pResource = cube_.Get();
        for (unsigned index = 0; index < faces.size(); ++index) {
            auto& target = *faces[index];
            context.Transition(target.res.Get(),target.state,D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_TEXTURE_COPY_LOCATION src{};
            src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            src.pResource = target.res.Get();
            dst.SubresourceIndex = index;
            context.List()->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
        }
        context.Transition(cube_.Get(),state_,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        dirty_ = false;
        base_ = first->data;
    }
    view = {};
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    format_ = first->fmt;
    view.Format = format_;
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
    view.TextureCube.MipLevels = 1;
    return cube_.Get();
}

void ReflectionProbe::publish(Context& context, D3D12_CPU_DESCRIPTOR_HANDLE view) const {
    D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
    desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    desc.Format = format_;
    desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
    desc.TextureCube.MipLevels = 1;
    auto* current = !dirty_ && state_ == D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE ? cube_.Get() : nullptr;
    context.Device()->CreateShaderResourceView(current,&desc,view);
}
} // namespace gpu::remaster
