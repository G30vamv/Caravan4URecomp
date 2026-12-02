// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors
#pragma once

#include <filesystem>

#include "gpu/backend/rhi.h"

struct ID3D12Device;
struct ID3D12CommandQueue;
struct ID3D12GraphicsCommandList;
struct ID3D12Resource;

namespace mh4n::gpu::rhi::d3d12 {

struct Handles {
    ID3D12Device* device;
    ID3D12CommandQueue* queue;
};

Result<std::shared_ptr<Backend>> CreateBackend(std::string_view preferred_device,
                                                const std::filesystem::path& shader_directory = {});
Handles NativeHandles(const Backend& backend);
ID3D12GraphicsCommandList* CommandList(Recorder& recorder);
ID3D12Resource* NativeImage(const Image& image);
Result<std::shared_ptr<Image>> WrapBackBuffer(Backend& backend, ID3D12Resource* resource);
Result<std::shared_ptr<Image>> WrapComputeOutput(Backend& backend, ID3D12Resource* resource);
void PrepareComputeInput(Recorder& recorder, Image& image);
void PrepareComputeOutput(Recorder& recorder, Image& image);
void MarkComputeOutputCommon(Image& image);

} // namespace mh4n::gpu::rhi::d3d12
