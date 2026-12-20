#include "gpu/burnout/remaster/Renderer.h"

#include "core/log.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include "app/app.h"
#include <utility>

namespace gpu::remaster {
namespace program {
#include "remaster_frame.inc"
}

namespace {
template<size_t N>
D3D12_SHADER_BYTECODE code(const unsigned char (&bytes)[N]) {
    return {bytes, N};
}

D3D12_RENDER_TARGET_BLEND_DESC replaceColour() {
    D3D12_RENDER_TARGET_BLEND_DESC d{};
    d.SrcBlend = d.SrcBlendAlpha = D3D12_BLEND_ONE;
    d.DestBlend = d.DestBlendAlpha = D3D12_BLEND_ZERO;
    d.BlendOp = d.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    d.LogicOp = D3D12_LOGIC_OP_NOOP;
    d.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    return d;
}

constexpr DXGI_FORMAT outputFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
constexpr DXGI_FORMAT visibilityFormat = DXGI_FORMAT_R16G16_FLOAT;
constexpr DXGI_FORMAT lightingFormat = DXGI_FORMAT_R11G11B10_FLOAT;
constexpr unsigned frameWords = 60;
} // namespace

void Renderer::enableMaterialTarget(D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc) {
    desc.NumRenderTargets = 4;
    desc.RTVFormats[2] = desc.RTVFormats[3] = attributeFormat;
    desc.BlendState.RenderTarget[2] = desc.BlendState.RenderTarget[3] = replaceColour();
    desc.RTVFormats[1] = materialFormat;
    desc.BlendState.IndependentBlendEnable = TRUE;
    desc.BlendState.RenderTarget[1] = replaceColour();
}

bool Renderer::prepare(ID3D12Device& device) {
    using Microsoft::WRL::ComPtr;
    trace_ = std::getenv("BO2_STYLE_TRACE") != nullptr;
    if (trace_) {
        if (const char* view = std::getenv("BO2_SCENE_VIEW"))
            debugView_ = unsigned(std::clamp(std::atoi(view), 0, int(lastDebugView)));
    }
    if (!shadows_.prepare(device)) return false;
    D3D12_DESCRIPTOR_HEAP_DESC heap{};
    heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    heap.NumDescriptors = Count;
    if (FAILED(device.CreateDescriptorHeap(&heap, IID_PPV_ARGS(&rtvs_)))) return false;

    D3D12_DESCRIPTOR_RANGE textures{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 8, 0, 0, 0};
    D3D12_ROOT_PARAMETER parameters[3]{};
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[0].Constants = {0, 0, frameWords};
    parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[1].DescriptorTable = {1, &textures};
    parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    parameters[2].Descriptor = {1, 0};
    parameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    static_assert(frameWords + 1 + 2 <= 64);
    D3D12_STATIC_SAMPLER_DESC samplers[3]{};
    for (unsigned i = 0; i < 2; ++i) {
        auto& sampler = samplers[i];
        sampler.Filter = i ? D3D12_FILTER_MIN_MAG_MIP_POINT : D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.MaxAnisotropy = 1;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        sampler.MaxLOD = D3D12_FLOAT32_MAX;
        sampler.ShaderRegister = i;
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    }
    samplers[2] = samplers[0];
    samplers[2].Filter = D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    samplers[2].ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    samplers[2].ShaderRegister = 2;
    const D3D12_ROOT_SIGNATURE_DESC layout{3, parameters, 3, samplers, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob> blob, errors;
    if (FAILED(D3D12SerializeRootSignature(&layout, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &errors))) {
        if (errors) LOGR("Remaster root signature: %s", static_cast<const char*>(errors->GetBufferPointer()));
        return false;
    }
    if (FAILED(device.CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
                                          IID_PPV_ARGS(&root_)))) return false;

    const D3D12_SHADER_BYTECODE passes[] = {
        code(program::ambientVisibility), code(program::lightScene), code(program::lightSources),
        code(program::blurHorizontal), code(program::blurVertical), code(program::compositeScene)
    };
    static_assert(std::size(passes) == PassCount && descriptors == 8 * PassCount);
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pso{};
    pso.pRootSignature = root_.Get();
    pso.VS = code(program::fullscreen);
    pso.BlendState.RenderTarget[0] = replaceColour();
    pso.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pso.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pso.RasterizerState.DepthClipEnable = TRUE;
    pso.SampleMask = UINT_MAX;
    pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pso.NumRenderTargets = 1;
    pso.SampleDesc.Count = 1;
    for (unsigned pass = 0; pass < PassCount; ++pass) {
        pso.PS = passes[pass];
        pso.RTVFormats[0] = pass == PresentScene ? outputFormat :
                           pass == Occlusion ? visibilityFormat : lightingFormat;
        auto hr = device.CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(&pipes_[pass]));
        if (FAILED(hr)) {
            LOGR("Remaster pass %u failed to compile: %08x", pass, unsigned(hr));
            return false;
        }
    }
    return true;
}

void Renderer::releaseImages(Context& context) {
    // All draws are on the same graphics queue. Retire on the host's frame
    // fence so that a live resolution change needs no CPU/GPU round trip.
    for (auto& image : images_) {
        if (image.texture) context.Release(std::move(image.texture));
        image = {};
    }
    output_ = nullptr;
    track_.reset();
    shadows_.release(context);
    probe_.release(context);
    if (pipes_[PresentScene]) failed_ = false;
}

bool Renderer::allocate(Context& context, uint32_t width, uint32_t height) {
    if (images_[Radiance].w == width && images_[Radiance].h == height && images_[Blur].texture)
        return true;
    releaseImages(context);
    auto* device = context.Device();
    if (!shadows_.allocate(*device)) return false;
    auto view = rtvs_->GetCPUDescriptorHandleForHeapStart();
    auto stride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    struct Layout {
        DXGI_FORMAT format;
        unsigned divisor;
        const wchar_t* name;
    };
    const Layout layout[] = {
        {colourFormat, 1, L"BO2 Scene radiance"},
        {materialFormat, 1, L"BO2 Depth and material properties"},
        {attributeFormat, 1, L"BO2 View normals and surface family"},
        {attributeFormat, 1, L"BO2 Diffuse albedo and reference luminance"},
        {particleFormat, 1, L"BO2 Premultiplied spray and airborne particles"},
        {visibilityFormat, 2, L"BO2 Ambient visibility"},
        {lightingFormat, 1, L"BO2 Linear illumination"},
        {lightingFormat, 4, L"BO2 Bloom"},
        {lightingFormat, 4, L"BO2 Horizontal bloom"}
    };
    static_assert(std::size(layout) == Count);
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    for (unsigned i = 0; i < Count; ++i) {
        auto& image = images_[i];
        auto& spec = layout[i];
        image.w = (width + spec.divisor - 1) / spec.divisor;
        image.h = (height + spec.divisor - 1) / spec.divisor;
        image.format = spec.format;
        image.view = view;
        image.state = D3D12_RESOURCE_STATE_RENDER_TARGET;
        D3D12_RESOURCE_DESC resource{};
        resource.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        resource.Width = image.w;
        resource.Height = image.h;
        resource.DepthOrArraySize = resource.MipLevels = resource.SampleDesc.Count = 1;
        resource.Format = image.format;
        resource.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        auto hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &resource, image.state,
                                                   nullptr, IID_PPV_ARGS(&image.texture));
        if (FAILED(hr)) {
            LOGR("Remaster target %u failed at %ux%u: %08x", i, width, height, unsigned(hr));
            releaseImages(context);
            return false;
        }
        image.texture->SetName(spec.name);
        device->CreateRenderTargetView(image.texture.Get(), nullptr, view);
        view.ptr += stride;
    }
    if (trace_) LOGR("Remaster resources %ux%u, visibility %ux%u, bloom %ux%u", width, height,
                     images_[Visibility].w, images_[Visibility].h, images_[Bloom].w, images_[Bloom].h);
    return true;
}

bool Renderer::begin(Context& context, Target& output, const float clear[4], const Row& viewport) {
    if (failed_ || active() || output.depth || output.fmt != outputFormat || output.range != 1 ||
        !output.res || !output.w || !output.h) return false;
    if (!root_ && !prepare(*context.Device())) {
        failed_ = true;
        LOGR("Remaster initialization failed. Using original renderer.");
        return false;
    }
    if (!allocate(context, output.w, output.h)) {
        // Keep a failed allocation out of the hot path until the player
        // changes resolution or switches rendering mode.
        failed_ = true;
        LOGR("Remaster resources unavailable. Using original renderer.");
        return false;
    }
    output_ = &output;
    camera_ = {};
    camera_.viewport = viewport;
    skippedMasks_ = skippedProjections_ = 0;
    shadows_.begin();
    allowVehicleShadow_ = app::Get().car_shadows != 0;
    track_ = currentTrack();
    lights_.start(track_.get());
    if (trace_) materials_.fill(0);
    const float empty[4]{};
    for (Buffer layer : {Radiance, Surfaces, Normals, Albedo, Particles}) {
        auto& image = images_[layer];
        context.Transition(image.texture.Get(), image.state, D3D12_RESOURCE_STATE_RENDER_TARGET);
        context.List()->ClearRenderTargetView(image.view, layer == Radiance ? clear : empty, 0, nullptr);
    }
    return true;
}

void Renderer::bind(Context& context, const D3D12_CPU_DESCRIPTOR_HANDLE* depth, bool writesMaterial,
                    bool particles, bool roadPaint) {
    const auto target = particles ? Particles : roadPaint ? Albedo : Radiance;
    context.List()->OMSetRenderTargets(writesMaterial ? 4 : 1, &images_[target].view, TRUE, depth);
}

bool Renderer::isRoadPaint(uint32_t image, uint32_t width, uint32_t height) const {
    return track_ && image && track_->lookup(image, width, height).surface == Surface::Marking;
}

bool Renderer::isSkyDome(uint64_t vertexKey, const Registers& c, bool reflection) {
    // Match the dome by geometry, not by an ambiguous texture name.
    // In particular, the airport uses "sky" on building materials too.
    if (vertexKey != 0xa8ac86f9c503d765ull) return false;
    const auto& z = c[99];
    const float radius2 = z[0]*z[0] + z[1]*z[1] + z[2]*z[2];
    // The reflection views use a smaller camera-centred dome (radius ~284).
    const bool domeScale = reflection ? radius2 > 200*200 && radius2 < 400*400 : radius2 > 500*500;
    return domeScale && std::abs(z[3]) < 0.30f*std::sqrt(radius2);
}

void Renderer::skyParameters(const TrackLibrary* track, float constants[4]) {
    constants[0] = float(Surface::Sky);
    constants[1] = track ? track->night : 0;
    constants[2] = 1;
    constants[3] = track ? track->dusk : 0;
}

void Renderer::observeCamera(uint64_t vertexKey, const Registers& c, const float* fog) {
    if (vertexKey == 0x32fad479756827dcull || vertexKey == 0xa34866b637ed8041ull ||
        vertexKey == 0x1c05ba856c4327c1ull) lights_.observeCar(c);
    skyDome_ = isSkyDome(vertexKey, c);
    if (vertexKey == 0xa8ac86f9c503d765ull || vertexKey == 0xc7dedcbbe8d08b61ull)
        camera_.readWorld(c, fog, vertexKey == 0xc7dedcbbe8d08b61ull);
}

void Renderer::flushGeometry(Context& context) {
    if (active() && shadows_.pending()) shadows_.render(context, ShadowViews(camera_));
}

void Renderer::parameters(uint64_t vertexKey, uint32_t image, uint32_t width, uint32_t height,
                          float constants[4]) {
    Material surface;
    switch (vertexKey) {
    case 0x32fad479756827dcull:
    case 0xa34866b637ed8041ull:
    case 0x1c05ba856c4327c1ull:
        surface = properties(Surface::Paint);
        break;
    default:
        if (track_ && image) surface = track_->lookup(image, width, height);
        if (!image) surface = properties(Surface::Solid);
        else if (skyDome_) {
            skyParameters(track_.get(), constants);
            if (trace_) ++materials_[unsigned(Surface::Sky)];
            return;
        }
        if (vertexKey == 0xc7dedcbbe8d08b61ull &&
            (surface.surface == Surface::Masonry || surface.surface == Surface::Landscape ||
             surface.surface == Surface::Glass))
            surface = properties(Surface::GlazedFacade);
        if (surface.surface == Surface::Unknown && vertexKey == 0xb142b0bf736e5f18ull)
            surface = properties(Surface::VehiclePart);
    }
    constants[0] = float(surface.surface);
    constants[1] = surface.roughness;
    constants[2] = surface.specular;
    constants[3] = surface.emission;
    if (trace_) ++materials_[unsigned(surface.surface)];
}

void Renderer::draw(Context& context, Views& views, Pass pass, Image& dest,
                    std::array<Buffer, 4> sources) {
    auto* list = context.List();
    const auto table = views.gpu;
    context.Transition(dest.texture.Get(), dest.state, D3D12_RESOURCE_STATE_RENDER_TARGET);
    const Buffer inputs[] = {sources[0], sources[1], sources[2], sources[3],
                             pass == Illuminate || pass == Occlusion ? Normals : Count,
                             pass == Illuminate ? Albedo : Count};
    for (auto index : inputs) {
        auto* src = index == Count ? nullptr : &images_[index];
        if (src) context.Transition(src->texture.Get(), src->state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        // Bind a typed null descriptor at unused slots. A pass never reads
        // from the image it is writing, even via an unused table entry.
        D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
        desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        desc.Format = src ? src->format : colourFormat;
        desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        desc.Texture2D.MipLevels = 1;
        context.Device()->CreateShaderResourceView(src ? src->texture.Get() : nullptr, &desc, views.cpu);
        views.cpu.ptr += views.stride;
        views.gpu.ptr += views.stride;
    }

    shadows_.publish(context, views.cpu);
    views.cpu.ptr += views.stride;
    views.gpu.ptr += views.stride;
    probe_.publish(context, views.cpu);
    views.cpu.ptr += views.stride;
    views.gpu.ptr += views.stride;

    auto& input = images_[sources[0]];
    const ShadowViews sun(camera_);
    const float frame[]{
        1.0f / output_->w, 1.0f / output_->h,
        1.0f / input.w, 1.0f / input.h,
        camera_.halfWidth, camera_.halfHeight,
        1.0f / dest.w, 1.0f / dest.h,
        camera_.fogRed, camera_.fogGreen, camera_.fogBlue, 1.0f,
        camera_.right[0], camera_.right[1], camera_.right[2], camera_.eye[0],
        camera_.up[0], camera_.up[1], camera_.up[2], camera_.eye[1],
        camera_.forward[0], camera_.forward[1], camera_.forward[2], camera_.eye[2],
        camera_.sun[0], camera_.sun[1], camera_.sun[2], camera_.directional ? 1.0f : 0.0f,
        camera_.sunlight[0], camera_.sunlight[1], camera_.sunlight[2], float(debugView_),
        sun.side[0], sun.side[1], sun.side[2], sun.side[3],
        sun.vertical[0], sun.vertical[1], sun.vertical[2], sun.vertical[3],
        sun.depth[0], sun.depth[1], sun.depth[2], sun.depth[3],
        1.0f / ShadowViews::size, 1.0f / ShadowViews::depthRange, float(shadows_.count()), camera_.measured ? 1.0f : 0.0f,
        sun.cascade[0][0], sun.cascade[0][1], sun.cascade[0][2], sun.cascade[0][3],
        sun.cascade[1][0], sun.cascade[1][1], sun.cascade[1][2], sun.cascade[1][3],
        sun.cascade[2][0], sun.cascade[2][1], sun.cascade[2][2], sun.cascade[2][3]
    };
    static_assert(std::size(frame) == frameWords);
    const D3D12_VIEWPORT viewport{0, 0, float(dest.w), float(dest.h), 0, 1};
    // Geometry and G-buffer UVs are in whole-target coordinates. Scissor
    // every pass (including the final write) to the current player's view.
    const auto& r = camera_.viewport;
    auto edge = [](float t, uint32_t size) { return LONG(t * size + 0.5f); };
    const D3D12_RECT rect{edge(r[0], dest.w), edge(r[1], dest.h),
                          edge(r[0]+r[2], dest.w), edge(r[1]+r[3], dest.h)};
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &rect);
    list->OMSetRenderTargets(1, &dest.view, FALSE, nullptr);
    list->SetPipelineState(pipes_[pass].Get());
    list->SetGraphicsRoot32BitConstants(0, frameWords, frame, 0);
    list->SetGraphicsRootDescriptorTable(1, table);
    list->DrawInstanced(3, 1, 0, 0);
}

void Renderer::finish(Context& context, Views views) {
    if (!active()) return;
    shadows_.render(context, ShadowViews(camera_));
    auto* list = context.List();
    list->SetGraphicsRootSignature(root_.Get());
    list->SetGraphicsRootConstantBufferView(2, views.lights);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    draw(context, views, Occlusion, images_[Visibility], {Radiance, Surfaces, Count, Count});
    draw(context, views, Illuminate, images_[Lighting], {Radiance, Surfaces, Visibility, Particles});
    draw(context, views, Extract, images_[Bloom], {Lighting, Count, Count, Count});
    draw(context, views, Horizontal, images_[Blur], {Bloom, Count, Count, Count});
    draw(context, views, Vertical, images_[Bloom], {Blur, Count, Count, Count});
    Image dest{output_->res, output_->state, context.View(*output_), output_->fmt, output_->w, output_->h};
    draw(context, views, PresentScene, dest, {Lighting, Count, Radiance, Bloom});
    output_->state = dest.state;
    output_->drawn = true;
    ++rendered_;
    if (trace_ && (rendered_ <= 3 || rendered_ % 300 == 0)) {
        auto& m = materials_;
        LOGR("Remaster scene %u passes=7 casters=%u sun=%.2f,%.2f,%.2f textures=%zu half=%.3f,%.3f fog=%.3f,%.3f,%.3f "
             "skippedMasks=%u skippedProjections=%u unknown=%u masonry=%u road=%u wet=%u vegetation=%u ground=%u metal=%u glass=%u lights=%u paint=%u mixed=%u gate=%u parts=%u solid=%u cascades=%u vehicleCasters=%u wheelCasters=%u sky=%u edge=%u facade=%u night=%.0f emitters=%.0f poles=%.0f catalogue=%zu "
             "viewport=%.2f,%.2f,%.2f,%.2f",
             rendered_, shadows_.count(), camera_.sun[0], camera_.sun[1], camera_.sun[2], track_ ? track_->textures.size() : 0, camera_.halfWidth, camera_.halfHeight,
             camera_.fogRed, camera_.fogGreen, camera_.fogBlue,
             skippedMasks_, skippedProjections_, m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], m[9], m[28],m[32],m[30],m[31],
             ShadowViews::cascades, shadows_.vehicles(), shadows_.wheels(), m[unsigned(Surface::Sky)],
             m[unsigned(Surface::RoadEdge)], m[unsigned(Surface::GlazedFacade)],
             lastLighting_[0], lastLighting_[2], lastLighting_[3],
             track_ && track_->streetLights() ? track_->streetLights()->size() : size_t(0),
             camera_.viewport[0], camera_.viewport[1], camera_.viewport[2], camera_.viewport[3]);
    }
    output_ = nullptr;
    context.Unbind();
}

} // namespace gpu::remaster
