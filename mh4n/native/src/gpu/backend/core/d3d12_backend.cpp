// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors
#include "gpu/backend/core/d3d12_backend.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <limits>

#include "gpu/backend/core/impl.h"
#include "gpu/backend/d3d12_access.h"
#ifdef C4U_D3D12_SHADER_COMPILER
#include "gpu/backend/core/d3d12_shader_compiler.h"
#endif
#include "mh4n/log.h"

namespace mh4n::gpu::rhi::d3d12 {
namespace {

enum class QueueCall { FenceWait, Submit };

class QueueCallTimer {
    using Clock = std::chrono::steady_clock;
    struct Total {
        u64 calls = 0;
        Clock::duration time{};
    };
    struct Window {
        Clock::time_point start = Clock::now();
        Total wait;
        Total submit;
    };

public:
    explicit QueueCallTimer(QueueCall call) : call_(call) {
        static const bool enabled = std::getenv("MH4N_QUEUE_STATS") != nullptr;
        if (enabled) start_ = Clock::now();
    }

    ~QueueCallTimer() {
        if (start_ == Clock::time_point{}) return;
        static thread_local Window window;
        const auto now = Clock::now();
        auto& total = call_ == QueueCall::FenceWait ? window.wait : window.submit;
        ++total.calls;
        total.time += now - start_;
        if (now - window.start < std::chrono::seconds(5)) return;
        using Ms = std::chrono::duration<double, std::milli>;
        MH4N_LOG(Info, "RHI", "D3D12 thread {} in {:.2f} s: {} fence waits ({:.1f} ms), {} submissions ({:.1f} ms)",
                 GetCurrentThreadId(), std::chrono::duration<double>(now - window.start).count(), window.wait.calls,
                 Ms(window.wait.time).count(), window.submit.calls, Ms(window.submit.time).count());
        window = {now, {}, {}};
    }

private:
    QueueCall call_;
    Clock::time_point start_{};
};

std::string Lower(std::string_view name) {
    std::string result(name);
    std::ranges::transform(result, result.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return result;
}

bool Supports(ID3D12Device& device, DXGI_FORMAT format, D3D12_FORMAT_SUPPORT1 support) {
    D3D12_FEATURE_DATA_FORMAT_SUPPORT query{};
    query.Format = format;
    return SUCCEEDED(device.CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &query, sizeof(query))) &&
           (query.Support1 & support) == support;
}

DXGI_FORMAT ImageFormat(Format format) {
    switch (format) {
    case Format::Rgb8:
    case Format::Rgba8Unorm: return DXGI_FORMAT_R8G8B8A8_UNORM;
    case Format::Rgba8Snorm: return DXGI_FORMAT_R8G8B8A8_SNORM;
    case Format::Bgra8Unorm: return DXGI_FORMAT_B8G8R8A8_UNORM;
    case Format::R8Unorm: return DXGI_FORMAT_R8_UNORM;
    case Format::Rg8Unorm: return DXGI_FORMAT_R8G8_UNORM;
    case Format::R32Uint: return DXGI_FORMAT_R32_UINT;
    case Format::Rgba16Float: return DXGI_FORMAT_R16G16B16A16_FLOAT;
    case Format::Bc1Unorm: return DXGI_FORMAT_BC1_UNORM;
    case Format::Bc3Unorm: return DXGI_FORMAT_BC3_UNORM;
    case Format::Bc5Unorm: return DXGI_FORMAT_BC5_UNORM;
    case Format::Bc7Unorm: return DXGI_FORMAT_BC7_UNORM;
    case Format::D16Unorm: return DXGI_FORMAT_D16_UNORM;
    case Format::D24S8: return DXGI_FORMAT_D24_UNORM_S8_UINT;
    case Format::D32Float: return DXGI_FORMAT_D32_FLOAT;
    case Format::D32S8: return DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    default: return DXGI_FORMAT_UNKNOWN;
    }
}

void TransitionPair(ID3D12GraphicsCommandList& commands, plume::D3D12Buffer* first,
                    D3D12_RESOURCE_STATES first_from, D3D12_RESOURCE_STATES first_to, plume::D3D12Buffer* second,
                    D3D12_RESOURCE_STATES second_from, D3D12_RESOURCE_STATES second_to) {
    D3D12_RESOURCE_BARRIER barriers[2]{};
    UINT count = 0;
    if (first && first_from != first_to) {
        barriers[count].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barriers[count++].Transition = {first->d3d, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, first_from, first_to};
    }
    if (second && second_from != second_to) {
        barriers[count].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barriers[count++].Transition = {second->d3d, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, second_from, second_to};
    }
    if (count) commands.ResourceBarrier(count, barriers);
}

} // namespace

Result<std::shared_ptr<Backend>> CreateBackend(std::string_view preferred_device,
                                                const std::filesystem::path& shader_directory) {
    auto state = std::make_unique<DeviceState>();
    if (!shader_directory.empty()) {
#ifdef C4U_D3D12_SHADER_COMPILER
        auto shaders = ShaderCompiler::Load(shader_directory);
        if (!shaders.ok()) return Error{shaders.error()};
        state->shaders = std::move(*shaders);
#else
        return Error{"D3D12 shader compilation was not enabled at build time"};
#endif
    }
    auto instance = std::make_unique<Instance::Impl>();
    auto render_interface = std::make_unique<plume::D3D12Interface>();
    if (!render_interface->isValid()) return Error{"could not create the D3D12 interface"};
    instance->render_interface = std::move(render_interface);
    std::string name;
    if (!preferred_device.empty()) {
        const auto wanted = Lower(preferred_device);
        const auto& names = instance->render_interface->getDeviceNames();
        const auto found = std::ranges::find_if(names, [&](const auto& item) {
            return Lower(item).find(wanted) != std::string::npos;
        });
        if (found == names.end()) return Error{"the requested D3D12 adapter was not found"};
        name = *found;
    }
    auto backend = std::make_shared<Backend::Impl>();
    backend->device_owner = instance->render_interface->createDevice(name);
    if (!backend->device_owner) return Error{"could not create a D3D12 device"};
    auto* device = static_cast<plume::D3D12Device*>(backend->device_owner.get());
    if (!device->isValid() || (!name.empty() && device->getDescription().name != name)) {
        return Error{"could not use the requested D3D12 device"};
    }
    backend->instance = std::make_shared<Instance>(std::move(instance));
    backend->queue_owner = device->createCommandQueue(plume::RenderCommandListType::DIRECT);
    auto* queue = static_cast<plume::D3D12CommandQueue*>(backend->queue_owner.get());
    if (!queue || !queue->d3d) return Error{"could not create a D3D12 direct queue"};
    auto timeline = device->createCommandSemaphore();
    if (!timeline || !static_cast<plume::D3D12CommandSemaphore*>(timeline.get())->d3d) {
        return Error{"could not create the D3D12 fence"};
    }
    state->device = device;
    state->queue = queue;
    state->timeline = std::move(timeline);
    D3D12_FEATURE_DATA_D3D12_OPTIONS13 copy_options{};
    state->unrestricted_texture_copy = SUCCEEDED(device->d3d->CheckFeatureSupport(
        D3D12_FEATURE_D3D12_OPTIONS13, &copy_options, sizeof(copy_options))) && copy_options.UnrestrictedBufferTextureCopyPitchSupported;
    backend->queue_mutex = &state->queue_mutex;
    backend->d3d12 = std::move(state);

    auto& caps = backend->caps;
    caps.device_name = device->getDescription().name;
    DXGI_ADAPTER_DESC1 adapter{};
    D3D12_FEATURE_DATA_ARCHITECTURE1 architecture{};
    D3D12_FEATURE_DATA_D3D12_OPTIONS options{};
    if (SUCCEEDED(device->adapter->GetDesc1(&adapter))) caps.vendor_id = adapter.VendorId;
    if (SUCCEEDED(device->d3d->CheckFeatureSupport(D3D12_FEATURE_ARCHITECTURE1, &architecture, sizeof(architecture)))) {
        caps.integrated_gpu = architecture.UMA != FALSE;
    }
    if (SUCCEEDED(device->d3d->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options)))) {
        caps.interlock = options.ROVsSupported != FALSE;
        caps.logic_op = options.OutputMergerLogicOp != FALSE;
    }
    D3D12_FEATURE_DATA_FORMAT_SUPPORT shadow{};
    shadow.Format = DXGI_FORMAT_R8G8B8A8_UINT;
    constexpr auto shadow_uav = D3D12_FORMAT_SUPPORT2_UAV_TYPED_LOAD | D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE;
    caps.shadow_rgba8_uint = caps.interlock &&
        SUCCEEDED(device->d3d->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &shadow, sizeof(shadow))) &&
        (shadow.Support2 & shadow_uav) == shadow_uav;
    caps.d24s8 = QueryImageFormat(*device->d3d, Format::D24S8).attachment;
    caps.bc7 = Supports(*device->d3d, DXGI_FORMAT_BC7_UNORM, D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE);
    caps.timeline = true;
    caps.dynamic_stencil_masks = false;
    caps.geometry_shader = true;
    caps.geometry_flips_clip_y = true;
    caps.custom_border_color = true;
    caps.clip_distance = true;
    for (auto& limit : backend->limits.maxComputeWorkGroupCount) limit = D3D12_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION;
    caps.uniform_buffer_offset_alignment = D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT;
    caps.max_uniform_buffer_range = D3D12_REQ_CONSTANT_BUFFER_ELEMENT_COUNT * 16;
    caps.max_storage_buffer_range = std::numeric_limits<u32>::max();
    UINT64 frequency = 0;
    if (SUCCEEDED(queue->d3d->GetTimestampFrequency(&frequency)) && frequency != 0) {
        caps.timestamp_period = static_cast<float>(1'000'000'000.0 / frequency);
    }
    return core::AdoptBackend(std::move(backend));
}

Handles NativeHandles(const Backend& backend) {
    const auto& state = backend.impl().d3d12;
    return state ? Handles{state->device->d3d, state->queue->d3d} : Handles{};
}

ID3D12GraphicsCommandList* CommandList(Recorder& recorder) {
    auto& impl = recorder.impl();
    if (!impl.backend->d3d12 || !impl.list) return nullptr;
    auto* native = static_cast<plume::D3D12CommandList*>(impl.list.get());
    native->notifyDescriptorHeapWasChangedExternally();
    impl.pipeline = nullptr;
    impl.d3d12_bindings = {};
    impl.viewport_known = impl.scissor_known = false;
    return native->d3d;
}

HRESULT DeviceState::Wait(TimelineValue value) const {
    const UINT64 complete = Fence().GetCompletedValue();
    if (complete == UINT64_MAX) return DXGI_ERROR_DEVICE_REMOVED;
    if (complete >= value) return S_OK;
    const QueueCallTimer timer(QueueCall::FenceWait);
    // A null event asks D3D12 to wait on the calling thread.
    return Fence().SetEventOnCompletion(value, nullptr);
}

HRESULT DeviceState::Submit(const plume::RenderCommandList* const* lists, u32 count, TimelineValue value) {
    const QueueCallTimer timer(QueueCall::Submit);
    std::array<ID3D12CommandList*, 2> commands{};
    for (u32 i = 0; i < count; ++i) {
        commands[i] = static_cast<const plume::D3D12CommandList*>(lists[i])->d3d;
    }
    std::lock_guard lock(queue_mutex);
    queue->d3d->ExecuteCommandLists(count, commands.data());
    return queue->d3d->Signal(&Fence(), value);
}

SamplerTable::~SamplerTable() {
    allocator->free(offset, count);
}

void SamplerTable::UsedBy(TimelineValue value) {
    auto last = last_use.load(std::memory_order_relaxed);
    while (last < value && !last_use.compare_exchange_weak(last, value, std::memory_order_relaxed)) {}
}

std::shared_ptr<SamplerTable> DeviceState::Samplers(std::span<const D3D12_SAMPLER_DESC> descriptors) {
    static_assert(sizeof(D3D12_SAMPLER_DESC) == 13 * sizeof(u32));
    std::vector<u32> key(descriptors.size_bytes() / sizeof(u32));
    std::memcpy(key.data(), descriptors.data(), descriptors.size_bytes());
    std::lock_guard lock(sampler_mutex);
    if (const auto found = sampler_tables.find(key); found != sampler_tables.end()) return found->second;
    auto* allocator = device->samplerHeapAllocator.get();
    const u32 count = static_cast<u32>(descriptors.size());
    u32 offset = allocator->allocate(count);
    if (offset == plume::D3D12DescriptorHeapAllocator::INVALID_OFFSET) {
        const auto completed = Fence().GetCompletedValue();
        for (auto it = sampler_tables.begin(); it != sampler_tables.end();) {
            const auto& table = it->second;
            if (table.use_count() == 1 && table->last_use.load(std::memory_order_relaxed) <= completed) {
                it = sampler_tables.erase(it);
                offset = allocator->allocate(count);
                if (offset != plume::D3D12DescriptorHeapAllocator::INVALID_OFFSET) break;
            } else {
                ++it;
            }
        }
        if (offset == plume::D3D12DescriptorHeapAllocator::INVALID_OFFSET) return {};
    }
    auto table = std::make_shared<SamplerTable>();
    table->allocator = allocator;
    table->offset = offset;
    table->count = count;
    for (u32 i = 0; i < count; ++i) device->d3d->CreateSampler(&descriptors[i], allocator->getCPUHandleAt(offset + i));
    sampler_tables.emplace(std::move(key), table);
    return table;
}

void CopyBuffer(plume::RenderCommandList& list, plume::RenderBuffer& destination, u64 destination_offset,
                plume::RenderBuffer& source, u64 source_offset, u64 size) {
    auto& commands = *static_cast<plume::D3D12CommandList&>(list).d3d;
    auto& src = static_cast<plume::D3D12Buffer&>(source);
    auto& dst = static_cast<plume::D3D12Buffer&>(destination);
    const auto source_state = src.resourceStates;
    const auto dest_state = dst.resourceStates;
    plume::D3D12Buffer* const src_ptr = src.desc.heapType == plume::RenderHeapType::UPLOAD ? nullptr : &src;
    TransitionPair(commands, src_ptr, source_state, D3D12_RESOURCE_STATE_COPY_SOURCE, &dst, dest_state,
                   D3D12_RESOURCE_STATE_COPY_DEST);
    commands.CopyBufferRegion(dst.d3d, destination_offset, src.d3d, source_offset, size);
    TransitionPair(commands, &dst, D3D12_RESOURCE_STATE_COPY_DEST, dest_state, src_ptr,
                   D3D12_RESOURCE_STATE_COPY_SOURCE, source_state);
}

void UavBarrier(plume::RenderCommandList& list) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    static_cast<plume::D3D12CommandList&>(list).d3d->ResourceBarrier(1, &barrier);
}

FormatSupport QueryImageFormat(ID3D12Device& device, Format format) {
    const DXGI_FORMAT dxgi = ImageFormat(format);
    if (dxgi == DXGI_FORMAT_UNKNOWN) return {};
    D3D12_FEATURE_DATA_FORMAT_SUPPORT features{};
    features.Format = dxgi;
    if (FAILED(device.CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &features, sizeof(features)))) return {};
    const bool depth = (features.Support1 & D3D12_FORMAT_SUPPORT1_DEPTH_STENCIL) != 0;
    DXGI_FORMAT depth_view = DXGI_FORMAT_UNKNOWN;
    if (dxgi == DXGI_FORMAT_D16_UNORM) depth_view = DXGI_FORMAT_R16_UNORM;
    if (dxgi == DXGI_FORMAT_D24_UNORM_S8_UINT) depth_view = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
    if (dxgi == DXGI_FORMAT_D32_FLOAT) depth_view = DXGI_FORMAT_R32_FLOAT;
    if (dxgi == DXGI_FORMAT_D32_FLOAT_S8X24_UINT) depth_view = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
    return {
        .attachment = depth || (features.Support1 & D3D12_FORMAT_SUPPORT1_RENDER_TARGET) != 0,
        .sampled = depth_view != DXGI_FORMAT_UNKNOWN
            ? Supports(device, depth_view, D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE)
            : (features.Support1 & (D3D12_FORMAT_SUPPORT1_SHADER_LOAD | D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE)) != 0,
        .storage = (features.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE) != 0,
    };
}

} // namespace mh4n::gpu::rhi::d3d12
