// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors
#include "swapchain/fsr_frame_generation_d3d12.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d12.h>
#include <windows.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>

#include <ffx_api/dx12/ffx_api_dx12.h>
#include <ffx_api/ffx_api_loader.h>
#include <ffx_api/ffx_framegeneration.h>

namespace mh4n::swapchain::detail {
namespace {

struct ReleaseResource {
    void operator()(ID3D12Resource* resource) const { resource->Release(); }
};
using Resource = std::unique_ptr<ID3D12Resource, ReleaseResource>;

Resource Allocate(ID3D12Device& device, const D3D12_RESOURCE_DESC& desc, D3D12_HEAP_TYPE heap,
                  D3D12_RESOURCE_STATES state) {
    D3D12_HEAP_PROPERTIES properties{};
    properties.Type = heap;
    properties.CreationNodeMask = properties.VisibleNodeMask = 1;
    ID3D12Resource* resource = nullptr;
    if (FAILED(device.CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state,
                                              nullptr, IID_PPV_ARGS(&resource)))) return {};
    return Resource(resource);
}

D3D12_RESOURCE_DESC Texture(std::uint32_t width, std::uint32_t height, DXGI_FORMAT format) {
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = width;
    desc.Height = height;
    desc.DepthOrArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
    desc.Format = format;
    return desc;
}

HMODULE LoadFidelityFx() {
    std::array<wchar_t, 32768> exe{};
    const DWORD length = GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size()));
    if (!length || length >= exe.size()) return nullptr;
    const auto path = std::filesystem::path(exe.data()).parent_path() / L"amd_fidelityfx_dx12.dll";
    return LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
}

void PrepareNeutralInput(ID3D12GraphicsCommandList& list, ID3D12Resource& upload, ID3D12Resource& dest,
                         const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& footprint) {
    D3D12_TEXTURE_COPY_LOCATION source{};
    source.pResource = &upload;
    source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    source.PlacedFootprint = footprint;
    D3D12_TEXTURE_COPY_LOCATION target{};
    target.pResource = &dest;
    target.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    list.CopyTextureRegion(&target, 0, 0, 0, &source, nullptr);
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {&dest, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                          D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};
    list.ResourceBarrier(1, &barrier);
}

} // namespace

struct FsrFrameGenerationD3D12::State {
    HMODULE library = nullptr;
    ffxFunctions api{};
    ffxContext context{};
    std::uint32_t width, height;
    Resource depth, motion, upload;
    std::array<Resource, FsrFrameGenerationD3D12::OutputCount> outputs;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT depth_footprint{}, motion_footprint{};
    std::uint64_t frame = 0;
    bool failed = false;

    State(std::uint32_t w, std::uint32_t h) : width(w), height(h) {}

    ~State() {
        if (context) api.DestroyContext(&context, nullptr);
        if (library) FreeLibrary(library);
    }

    bool Initialize(ID3D12Device& device) {
        library = LoadFidelityFx();
        if (!library) return false;
        ffxLoadFunctions(&api, library);
        if (!api.CreateContext || !api.DestroyContext || !api.Configure || !api.Dispatch) return false;

        auto output_desc = Texture(width, height, DXGI_FORMAT_R8G8B8A8_UNORM);
        output_desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        for (auto& out : outputs) {
            out = Allocate(device, output_desc, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON);
            if (!out) return false;
        }
        const auto depth_desc = Texture(width, height, DXGI_FORMAT_R32_FLOAT);
        const auto motion_desc = Texture(width, height, DXGI_FORMAT_R16G16_FLOAT);
        depth = Allocate(device, depth_desc, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST);
        motion = Allocate(device, motion_desc, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST);
        if (!depth || !motion) return false;

        UINT64 depth_bytes = 0, motion_bytes = 0;
        device.GetCopyableFootprints(&depth_desc, 0, 1, 0, &depth_footprint, nullptr, nullptr, &depth_bytes);
        const UINT64 alignment = D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT;
        const UINT64 motion_start = (depth_bytes + alignment - 1) & ~(alignment - 1);
        device.GetCopyableFootprints(&motion_desc, 0, 1, 0,
                                     &motion_footprint, nullptr, nullptr, &motion_bytes);
        motion_footprint.Offset = motion_start;
        D3D12_RESOURCE_DESC upload_desc{};
        upload_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        upload_desc.Width = motion_start + motion_bytes;
        upload_desc.Height = upload_desc.DepthOrArraySize = upload_desc.MipLevels = upload_desc.SampleDesc.Count = 1;
        upload_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        upload = Allocate(device, upload_desc, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
        if (!upload) return false;
        const D3D12_RANGE no_reads{0, 0};
        void* mapped = nullptr;
        if (FAILED(upload->Map(0, &no_reads, &mapped))) return false;
        auto* bytes = static_cast<unsigned char*>(mapped);
        std::memset(bytes + motion_footprint.Offset, 0, static_cast<std::size_t>(motion_bytes));
        for (std::uint32_t y = 0; y < height; ++y) {
            auto* row = reinterpret_cast<float*>(bytes + depth_footprint.Offset +
                                                static_cast<UINT64>(y) * depth_footprint.Footprint.RowPitch);
            std::fill_n(row, width, 0.5f);
        }
        upload->Unmap(0, nullptr);

        ffxCreateBackendDX12Desc backend{{FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12, nullptr}, &device};
        ffxCreateContextDescFrameGeneration create{};
        create.header = {FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION, &backend.header};
        create.displaySize = create.maxRenderSize = {width, height};
        create.backBufferFormat = FFX_API_SURFACE_FORMAT_R8G8B8A8_UNORM;
        return api.CreateContext(&context, &create.header, nullptr) == FFX_API_RETURN_OK;
    }
};

FsrFrameGenerationD3D12::FsrFrameGenerationD3D12(std::unique_ptr<State> state) : state_(std::move(state)) {}
FsrFrameGenerationD3D12::~FsrFrameGenerationD3D12() = default;

std::unique_ptr<FsrFrameGenerationD3D12> FsrFrameGenerationD3D12::Create(ID3D12Device& device,
                                                                        std::uint32_t width,
                                                                        std::uint32_t height) {
    if (width < 256 || height < 128 || width > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
        height > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION) return {};
    auto state = std::make_unique<State>(width, height);
    if (!state->Initialize(device)) return {};
    return std::unique_ptr<FsrFrameGenerationD3D12>(new FsrFrameGenerationD3D12(std::move(state)));
}

FsrFrameGenerationD3D12::Result FsrFrameGenerationD3D12::Record(ID3D12GraphicsCommandList& commands,
                                                               ID3D12Resource& input, std::size_t output_index,
                                                               float elapsed_ms, bool reset) {
    State& s = *state_;
    const auto desc = input.GetDesc();
    if (s.failed || output_index >= s.outputs.size() || desc.Width != s.width || desc.Height != s.height ||
        desc.Format != DXGI_FORMAT_R8G8B8A8_UNORM || desc.SampleDesc.Count != 1) return Result::Failed;
    if (!s.frame) {
        PrepareNeutralInput(commands, *s.upload, *s.depth, s.depth_footprint);
        PrepareNeutralInput(commands, *s.upload, *s.motion, s.motion_footprint);
        reset = true;
    } else if (s.frame >= 4) {
        // After a full swapchain/FG ring cycle, the frame-0 copies of the neutral inputs have retired.
        s.upload.reset();
    }

    ffxConfigureDescFrameGeneration config{};
    config.header.type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;
    config.flags = FFX_FRAMEGENERATION_FLAG_NO_SWAPCHAIN_CONTEXT_NOTIFY;
    config.frameGenerationEnabled = true;
    config.frameID = s.frame;
    config.generationRect = {0, 0, static_cast<int>(s.width), static_cast<int>(s.height)};
    ffxDispatchDescFrameGenerationPrepareCameraInfo camera{};
    camera.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE_CAMERAINFO;
    camera.cameraUp[1] = camera.cameraRight[0] = camera.cameraForward[2] = 1.f;
    ffxDispatchDescFrameGenerationPrepare prepare{};
    prepare.header = {FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE, &camera.header};
    prepare.frameID = s.frame;
    prepare.commandList = &commands;
    prepare.renderSize = {s.width, s.height};
    prepare.motionVectorScale = {1, 1};
    prepare.frameTimeDelta = elapsed_ms;
    prepare.cameraNear = 0.1f;
    prepare.cameraFar = 100.f;
    prepare.cameraFovAngleVertical = prepare.viewSpaceToMetersFactor = 1.f;
    prepare.depth = ffxApiGetResourceDX12(s.depth.get());
    prepare.motionVectors = ffxApiGetResourceDX12(s.motion.get());
    ffxDispatchDescFrameGeneration dispatch{};
    dispatch.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION;
    dispatch.commandList = &commands;
    dispatch.presentColor = ffxApiGetResourceDX12(&input);
    dispatch.outputs[0] = ffxApiGetResourceDX12(s.outputs[output_index].get(), FFX_API_RESOURCE_STATE_COMMON);
    dispatch.numGeneratedFrames = 1;
    dispatch.reset = reset;
    dispatch.backbufferTransferFunction = FFX_API_BACKBUFFER_TRANSFER_FUNCTION_SRGB;
    dispatch.generationRect = config.generationRect;
    dispatch.frameID = s.frame++;
    if (s.api.Configure(&s.context, &config.header) != FFX_API_RETURN_OK ||
        s.api.Dispatch(&s.context, &prepare.header) != FFX_API_RETURN_OK ||
        s.api.Dispatch(&s.context, &dispatch.header) != FFX_API_RETURN_OK) {
        s.failed = true;
        return Result::Failed;
    }
    return reset || !dispatch.numGeneratedFrames ? Result::History : Result::Generated;
}

ID3D12Resource& FsrFrameGenerationD3D12::Output(std::size_t output_index) const {
    return *state_->outputs[output_index];
}

} // namespace mh4n::swapchain::detail
