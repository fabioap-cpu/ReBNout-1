#include "gpu/burnout/remaster/ShadowMap.h"
#include "core/log.h"
#include <algorithm>
#include <utility>

namespace gpu::remaster {
namespace {
struct CasterProgram {
    uint64_t key;
    D3D12_SHADER_BYTECODE vertex;
};
#include "remaster_shadow.inc"
} // namespace

bool ShadowMap::prepare(ID3D12Device& device) {
    using Microsoft::WRL::ComPtr;
    D3D12_DESCRIPTOR_HEAP_DESC heap{};
    heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
    heap.NumDescriptors = ShadowViews::layers;
    stride_ = device.GetDescriptorHandleIncrementSize(heap.Type);
    if (FAILED(device.CreateDescriptorHeap(&heap, IID_PPV_ARGS(&dsv_)))) return false;
    D3D12_DESCRIPTOR_RANGE ranges[] = {
        {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0},
        {D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, 1, 0, 0, 0}
    };
    D3D12_ROOT_PARAMETER params[5]{};
    for (unsigned i = 0; i < 2; ++i) {
        params[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        params[i].Descriptor.ShaderRegister = i;
        params[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
        params[2+i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[2+i].DescriptorTable = {1, &ranges[i]};
        params[2+i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    }
    params[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[4].Constants = {2, 0, 16};
    params[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    D3D12_ROOT_SIGNATURE_DESC layout{5, params, 0, nullptr,
        D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
    ComPtr<ID3DBlob> blob, errors;
    if (FAILED(D3D12SerializeRootSignature(&layout, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &errors))) return false;
    return SUCCEEDED(device.CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
                                                IID_PPV_ARGS(&root_)));
}

bool ShadowMap::allocate(ID3D12Device& device) {
    if (depth_) return true;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC resource{};
    resource.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    resource.Width = resource.Height = ShadowViews::size;
    resource.DepthOrArraySize = ShadowViews::layers;
    resource.MipLevels = resource.SampleDesc.Count = 1;
    resource.Format = DXGI_FORMAT_R32_TYPELESS;
    resource.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    D3D12_CLEAR_VALUE clear{};
    clear.Format = DXGI_FORMAT_D32_FLOAT;
    clear.DepthStencil.Depth = 1;
    state_ = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    if (FAILED(device.CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &resource, state_, &clear,
                                              IID_PPV_ARGS(&depth_)))) return false;
    D3D12_DEPTH_STENCIL_VIEW_DESC view{};
    view.Format = clear.Format;
    view.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DARRAY;
    view.Texture2DArray.ArraySize = 1;
    depth_->SetName(L"BO2 Cascaded sunlight and vehicle clearance");
    auto handle = dsv_->GetCPUDescriptorHandleForHeapStart();
    for (unsigned i = 0; i < ShadowViews::layers; ++i) {
        view.Texture2DArray.FirstArraySlice = i;
        device.CreateDepthStencilView(depth_.Get(), &view, handle);
        handle.ptr += stride_;
    }
    return true;
}

void ShadowMap::release(Context& context) {
    if (depth_) context.Release(std::move(depth_));
    begin();
}

void ShadowMap::begin() {
    commands_.clear();
    drawn_ = wheels_ = vehicles_ = 0;
    cleared_ = false;
}

void ShadowMap::addPipeline(ID3D12Device& device, ID3D12PipelineState* geometry, uint64_t vertex,
                            D3D12_INPUT_LAYOUT_DESC inputs, bool alpha) {
    if (!geometry || pipelines_.contains(geometry)) return;
    auto match = std::find_if(std::begin(casters), std::end(casters),
                              [vertex](auto& p) { return p.key == vertex; });
    if (match == std::end(casters)) {
        LOGR("Remaster unknown caster %016llx", (unsigned long long)vertex);
        return;
    }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pso{};
    pso.pRootSignature = root_.Get();
    pso.VS = match->vertex;
    if (alpha) pso.PS = {cutout, sizeof(cutout)};
    pso.InputLayout = inputs;
    pso.SampleMask = UINT_MAX;
    pso.SampleDesc.Count = 1;
    pso.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pso.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pso.RasterizerState.DepthClipEnable = TRUE;
    pso.RasterizerState.DepthBias = 32;
    pso.RasterizerState.SlopeScaledDepthBias = 0.65f;
    pso.RasterizerState.DepthBiasClamp = 0.00015f;
    pso.DepthStencilState.DepthEnable = TRUE;
    pso.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    pso.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
    pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pso.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    Pipeline pipeline;
    auto hr = device.CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(&pipeline));
    if (FAILED(hr)) {
        LOGR("Remaster caster creation failed %016llx: %08x", (unsigned long long)vertex, unsigned(hr));
        return;
    }
    pipelines_.emplace(geometry, std::move(pipeline));
}

void ShadowMap::record(ID3D12PipelineState* geometry, const D3D12_VERTEX_BUFFER_VIEW* vertices, uint32_t streams,
                       D3D12_INDEX_BUFFER_VIEW indices, D3D_PRIMITIVE_TOPOLOGY topology, uint32_t count,
                       int32_t base, D3D12_GPU_VIRTUAL_ADDRESS vertexConstants, D3D12_GPU_VIRTUAL_ADDRESS materialConstants,
                       D3D12_GPU_DESCRIPTOR_HANDLE textures, D3D12_GPU_DESCRIPTOR_HANDLE samplers,
                       bool vehicle, bool wheel) {
    auto entry = pipelines_.find(geometry);
    if (entry == pipelines_.end() || streams > 16 || !streams || !count) return;
    auto& draw = commands_.emplace_back();
    draw.pipeline = entry->second.Get();
    draw.vertexConstants = vertexConstants;
    draw.materialConstants = materialConstants;
    draw.textures = textures;
    draw.samplers = samplers;
    std::copy_n(vertices, streams, draw.vertices.begin());
    draw.indices = indices;
    draw.topology = topology;
    draw.streams = streams;
    draw.count = count;
    draw.base = base;
    draw.vehicle = vehicle;
    vehicles_ += vehicle;
    wheels_ += wheel;
}

void ShadowMap::render(Context& context, const ShadowViews& light) {
    auto* list = context.List();
    context.Transition(depth_.Get(), state_, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    auto depth = dsv_->GetCPUDescriptorHandleForHeapStart();
    constexpr unsigned size = ShadowViews::size;
    const D3D12_VIEWPORT viewport{0, 0, float(size), float(size), 0, 1};
    const D3D12_RECT rect{0, 0, LONG(size), LONG(size)};
    if (pending()) {
        list->SetGraphicsRootSignature(root_.Get());
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &rect);
    }
    // A command list may be flushed in the middle of a frame. Append to
    // every layer in that case, without losing previously recorded casters.
    for (unsigned layer = 0; layer < ShadowViews::layers; ++layer, depth.ptr += stride_) {
        if (!cleared_) list->ClearDepthStencilView(depth, D3D12_CLEAR_FLAG_DEPTH, 1, 0, 0, nullptr);
        if (!pending() || (layer == ShadowViews::contact && !vehicles_)) continue;
        list->SetGraphicsRoot32BitConstants(4, 16, &light.views[layer], 0);
        list->OMSetRenderTargets(0, nullptr, FALSE, &depth);
        ID3D12PipelineState* last = nullptr;
        for (const auto& draw : commands_) {
            if (layer == ShadowViews::contact && !draw.vehicle) continue;
            if (last != draw.pipeline) list->SetPipelineState(draw.pipeline);
            last = draw.pipeline;
            list->SetGraphicsRootConstantBufferView(0, draw.vertexConstants);
            list->SetGraphicsRootConstantBufferView(1, draw.materialConstants);
            list->SetGraphicsRootDescriptorTable(2, draw.textures);
            list->SetGraphicsRootDescriptorTable(3, draw.samplers);
            list->IASetPrimitiveTopology(draw.topology);
            list->IASetVertexBuffers(0, draw.streams, draw.vertices.data());
            if (draw.indices.BufferLocation) {
                list->IASetIndexBuffer(&draw.indices);
                list->DrawIndexedInstanced(draw.count, 1, 0, draw.base, 0);
            } else {
                list->DrawInstanced(draw.count, 1, 0, 0);
            }
        }
    }
    cleared_ = true;
    drawn_ += unsigned(commands_.size());
    commands_.clear();
}

void ShadowMap::publish(Context& context, D3D12_CPU_DESCRIPTOR_HANDLE view) {
    context.Transition(depth_.Get(), state_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
    desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    desc.Format = DXGI_FORMAT_R32_FLOAT;
    desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
    desc.Texture2DArray.MipLevels = 1;
    desc.Texture2DArray.ArraySize = ShadowViews::layers;
    context.Device()->CreateShaderResourceView(depth_.Get(), &desc, view);
}
} // namespace gpu::remaster
