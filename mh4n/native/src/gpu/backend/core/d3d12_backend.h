// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "plume_d3d12.h"

#include "gpu/backend/rhi.h"
#include <map>

namespace mh4n::gpu::rhi::d3d12 {

class ShaderCompiler;

struct SamplerTable {
    plume::D3D12DescriptorHeapAllocator* allocator = nullptr;
    u32 offset = 0;
    u32 count = 0;
    std::atomic<TimelineValue> last_use{0};

    ~SamplerTable();
    void UsedBy(TimelineValue value);
};

struct SamplerSet {
    std::vector<D3D12_SAMPLER_DESC> descriptors;
    std::weak_ptr<SamplerTable> table;
};

struct DeviceState {
    plume::D3D12Device* device = nullptr;
    plume::D3D12CommandQueue* queue = nullptr;
    std::unique_ptr<plume::RenderCommandSemaphore> timeline;
    std::shared_ptr<ShaderCompiler> shaders;
    std::mutex queue_mutex;
    std::mutex sampler_mutex;
    std::map<std::vector<u32>, std::shared_ptr<SamplerTable>> sampler_tables;
    std::atomic<bool> sampler_limit_reported{false};
    std::mutex layout_mutex;
    std::vector<std::pair<std::vector<BindingSetDesc>, std::weak_ptr<plume::RenderPipelineLayout>>> layouts;
    bool unrestricted_texture_copy = false;

    ID3D12Fence& Fence() const {
        return *static_cast<plume::D3D12CommandSemaphore*>(timeline.get())->d3d;
    }
    HRESULT Wait(TimelineValue value) const;
    HRESULT Submit(const plume::RenderCommandList* const* lists, u32 count, TimelineValue value);
    std::shared_ptr<SamplerTable> Samplers(std::span<const D3D12_SAMPLER_DESC> descriptors);
};

void CopyBuffer(plume::RenderCommandList& list, plume::RenderBuffer& destination, u64 destination_offset,
                plume::RenderBuffer& source, u64 source_offset, u64 size);
void UavBarrier(plume::RenderCommandList& list);
FormatSupport QueryImageFormat(ID3D12Device& device, Format format);

} // namespace mh4n::gpu::rhi::d3d12
