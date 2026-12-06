// Submission, the owner-rule checks and ReadBuffer (N2-26).
#include <algorithm>
#include <cstdlib>
#include <cstring>

#include <fmt/format.h>

#include "gpu/backend/core/impl.h"
#ifdef C4U_D3D12_RHI
#include "gpu/backend/core/d3d12_backend.h"
#endif
#include "gpu/backend/driver_hooks.h"
#include "mh4n/assert.h"
#include "mh4n/log.h"

namespace mh4n::gpu::rhi {

// ---- The owner-rule handler ----------------------------------------------------------------------

namespace {

struct HandlerSlot {
    std::mutex mutex;
    OwnerRuleHandler handler;
};

HandlerSlot& TheHandler() {
    static HandlerSlot slot;
    return slot;
}

const char* RuleName(OwnerRule rule) {
    switch (rule) {
    case OwnerRule::OneOpenRecorder: return "one open recorder per thread";
    case OwnerRule::SubmissionOrder: return "recorders are submitted in the order they were begun";
    case OwnerRule::RequiredWait: return "a hand-over is covered by a wait";
    case OwnerRule::ForeignThread: return "an image is recorded on by its owning thread";
    case OwnerRule::HandOver: return "a hand-over of an image that can be handed over";
    case OwnerRule::WrongThread: return "a call runs on its own thread";
    }
    return "?";
}

} // namespace

OwnerRuleHandler SetOwnerRuleHandler(OwnerRuleHandler handler) {
    HandlerSlot& slot = TheHandler();
    std::lock_guard lock(slot.mutex);
    std::swap(slot.handler, handler);
    return handler;
}

void ReportOwnerRuleBreach(OwnerRule rule, std::string message) {
    OwnerRuleHandler handler;
    {
        HandlerSlot& slot = TheHandler();
        std::lock_guard lock(slot.mutex);
        handler = slot.handler;
    }
    if (handler) {
        OwnerRuleBreach breach;
        breach.rule = rule;
        breach.message = std::move(message);
        handler(breach);
        return;
    }
    MH4N_LOG(Critical, "RHI", "owner rule breached ({}): {}", RuleName(rule), message);
    std::abort();
}

// ---- a lost device ---------------------------------------------------------------------------------

// VK_ERROR_DEVICE_LOST from a submission, a fence or a wait: the GPU stopped (a fault or a hang the driver gave up on),
// and nothing submitted runs any more. Before, the submissions after it failed one by one and a wait for one of them
// (the fences of a Vulkan 1.1 driver: never signalled) went on for ever: the game froze on its last picture with 0 FPS
// and had to be closed by hand (4u-native #47, an Adreno 610 on Vulkan 1.1.128). Now it is said once in the log, with
// where and what came last, the host is told (driver_hooks.h device_lost: the Android app ends the game with its error
// screen, as MHGU for Android does), and every wait returns at once.
void Backend::Impl::DeviceLost(const char* where, int result) {
    if (device_lost.exchange(true)) return;
    const auto completed = fault_report && timeline ? observed_completed.load() : fence_completed.load();
    const std::string text = fmt::format("{} ({}) after submission {} of {}", where, result, completed, last_submitted.load());
    MH4N_LOG(Critical, "RHI", "rhi: the device is lost: {}", text);
    if (fault_report) ReportVulkanFault(where);
    core::HostDeviceLost(text);
}

void TraceSwapchainError(Backend& backend, const char* call, VkResult result) {
    if (result == VK_ERROR_DEVICE_LOST && backend.impl().fault_report) backend.impl().DeviceLost(call, result);
}

void Backend::Impl::ReportVulkanFault(const char* where) {
    const auto completed = timeline ? observed_completed.load() : fence_completed.load();
    fault_report(fmt::format("VK_ERROR_DEVICE_LOST at {}; GPU {}; driver {}; last attempted submission {}; "
                             "last observed completion {}; synchronization {}",
                             where, caps.device_name, caps.driver_name, last_submitted.load(), completed,
                             timeline ? "timeline" : "fences"));
    for (auto& slot : trace_waits) {
        if (auto value = slot.load()) fault_report(fmt::format("Active GPU wait for submission {}", value));
    }
    for (const auto& entry : recent_batches) {
        const auto batch = entry.load();
        if (batch) fault_report(fmt::format("Recent command batch {}: {}, compute prelude {}",
            batch >> 2, (batch & 2) ? "internal" : "renderer", bool(batch & 1)));
    }
    if (mapped_markers) {
        fault_report(fmt::format("AMD marker memory after loss (best effort): batch begin {}, end {}",
                                 mapped_markers[0], mapped_markers[1]));
    }
    if (get_checkpoints) {
        uint32_t count = 0;
        get_checkpoints(vk_queue, &count, nullptr);
        std::vector<VkCheckpointDataNV> points(std::min(count, 64u));
        for (auto& point : points) point.sType = VK_STRUCTURE_TYPE_CHECKPOINT_DATA_NV;
        count = static_cast<uint32_t>(points.size());
        if (count) get_checkpoints(vk_queue, &count, points.data());
        for (size_t i = 0; i < count && i < points.size(); ++i) {
            const auto token = reinterpret_cast<uintptr_t>(points[i].pCheckpointMarker);
            fault_report(fmt::format("GPU stage {:#x}: command batch {}, {}", static_cast<unsigned>(points[i].stage),
                                     token >> 1, token & 1 ? "end" : "begin"));
        }
    }
    if (!get_fault) {
        fault_report("Driver fault details unavailable");
        return;
    }
    VkDeviceFaultCountsEXT counts{};
    counts.sType = VK_STRUCTURE_TYPE_DEVICE_FAULT_COUNTS_EXT;
    auto result = get_fault(device->vk, &counts, nullptr);
    if (result != VK_SUCCESS) {
        fault_report(fmt::format("Fault count query returned {}", static_cast<int>(result)));
        return;
    }
    counts.addressInfoCount = std::min(counts.addressInfoCount, 64u);
    counts.vendorInfoCount = std::min(counts.vendorInfoCount, 64u);
    counts.vendorBinarySize = 0;
    std::vector<VkDeviceFaultAddressInfoEXT> addresses(counts.addressInfoCount);
    std::vector<VkDeviceFaultVendorInfoEXT> vendors(counts.vendorInfoCount);
    VkDeviceFaultInfoEXT info{};
    info.sType = VK_STRUCTURE_TYPE_DEVICE_FAULT_INFO_EXT;
    info.pAddressInfos = addresses.data();
    info.pVendorInfos = vendors.data();
    result = get_fault(device->vk, &counts, &info);
    fault_report(fmt::format("Driver fault query {}: {}", static_cast<int>(result), info.description));
    if (result != VK_SUCCESS && result != VK_INCOMPLETE) return;
    for (size_t i = 0; i < std::min<size_t>(counts.addressInfoCount, addresses.size()); ++i) {
        const auto& a = addresses[i];
        fault_report(fmt::format("GPU address {:#x}, precision {}, type {}", a.reportedAddress, a.addressPrecision,
                                 static_cast<int>(a.addressType)));
    }
    for (size_t i = 0; i < std::min<size_t>(counts.vendorInfoCount, vendors.size()); ++i) {
        const auto& v = vendors[i];
        fault_report(fmt::format("Vendor {}: code {:#x}, data {:#x}", v.description, v.vendorFaultCode, v.vendorFaultData));
    }
}

void Backend::Impl::Mark(VkCommandBuffer commands, uintptr_t token) {
    if (set_checkpoint) set_checkpoint(commands, reinterpret_cast<void*>(token));
    else if (write_marker) {
        const bool end = token & 1;
        write_marker(commands, end ? VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                     marker_buffer, end ? sizeof(uint32_t) : 0, static_cast<uint32_t>(token >> 1));
    }
}

void Backend::Impl::TraceCompletion(TimelineValue value) {
    auto old = observed_completed.load(std::memory_order_relaxed);
    while (old < value && !observed_completed.compare_exchange_weak(old, value, std::memory_order_relaxed)) {}
}

// ---- Completed value and waiting -----------------------------------------------------------------

TimelineValue Backend::Impl::Completed() {
#ifdef C4U_D3D12_RHI
    if (d3d12) {
        const auto value = d3d12->Fence().GetCompletedValue();
        if (value == UINT64_MAX) {
            DeviceLost("the D3D12 fence's value", DXGI_ERROR_DEVICE_REMOVED);
            return fence_completed.load();
        }
        return value;
    }
#endif
    if (timeline != VK_NULL_HANDLE) {
        u64 value = 0;
        if (const VkResult r = vkGetSemaphoreCounterValue(device->vk, timeline, &value); r != VK_SUCCESS) {
            if (r == VK_ERROR_DEVICE_LOST) DeviceLost("the timeline's value", r);
            return fence_completed.load();
        }
        if (fault_report) TraceCompletion(value);
        return value;
    }
    std::lock_guard lock(fence_mutex);
    while (!pending_fences.empty()) {
        PendingFence& front = pending_fences.front();
        const VkResult status = vkGetFenceStatus(device->vk, static_cast<::plume::VulkanCommandFence*>(front.fence.get())->vk);
        if (status != VK_SUCCESS) {
            if (status == VK_ERROR_DEVICE_LOST) DeviceLost("a fence's status", status);
            break;
        }
        fence_completed = front.value;
        vkResetFences(device->vk, 1, &static_cast<::plume::VulkanCommandFence*>(front.fence.get())->vk);
        free_fences.push_back(std::move(front.fence));
        pending_fences.pop_front();
    }
    return fence_completed.load();
}

void Backend::Impl::WaitFor(TimelineValue value) {
    if (value == 0) {
        return;
    }
    if (value > last_submitted.load()) {
        MH4N_LOG(Error, "RHI", "rhi: waiting for value {}, but only {} has been issued", value, last_submitted.load());
        return;
    }
#ifdef C4U_D3D12_RHI
    if (d3d12) {
        if (device_lost.load()) return;
        if (const HRESULT result = d3d12->Wait(value); FAILED(result)) DeviceLost("a D3D12 wait", result);
        return;
    }
#endif
    struct ActiveWait {
        std::atomic<TimelineValue>* slot = nullptr;
        ~ActiveWait() { if (slot) slot->store(0); }
    } wait;
    if (fault_report) {
        for (auto& slot : trace_waits) {
            TimelineValue empty = 0;
            if (slot.compare_exchange_strong(empty, value)) { wait.slot = &slot; break; }
        }
    }
    if (timeline != VK_NULL_HANDLE) {
        VkSemaphoreWaitInfo info = {};
        info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
        info.semaphoreCount = 1;
        info.pSemaphores = &timeline;
        info.pValues = &value;
        const VkResult result = device_lost.load() ? VK_ERROR_DEVICE_LOST : vkWaitSemaphores(device->vk, &info, UINT64_MAX);
        if (result == VK_ERROR_DEVICE_LOST) {
            DeviceLost("a wait", result);
        } else if (result != VK_SUCCESS) {
            MH4N_LOG(Error, "RHI", "rhi: vkWaitSemaphores failed with {}", static_cast<int>(result));
        } else if (fault_report) TraceCompletion(value);
        return;
    }
    // Fences, in submission order. The wait runs in short slices under the fence mutex so that no
    // other thread resets a fence being waited for. (A lost device: no more, DeviceLost)
    while (!device_lost.load() && Completed() < value) {
        std::lock_guard lock(fence_mutex);
        if (pending_fences.empty()) {
            continue;
        }
        VkFence fence = static_cast<::plume::VulkanCommandFence*>(pending_fences.front().fence.get())->vk;
        if (const VkResult r = vkWaitForFences(device->vk, 1, &fence, VK_TRUE, 2'000'000); r == VK_ERROR_DEVICE_LOST) {
            DeviceLost("a fence's wait", r);
        }
    }
}

TimelineValue Backend::CompletedValue() const {
    return impl_->Completed();
}
TimelineValue Backend::LastSubmittedValue() const {
    return impl_->last_submitted.load();
}
void Backend::WaitIdle(TimelineValue value) {
    impl_->WaitFor(value);
}
void Backend::WaitIdle() {
    impl_->WaitFor(impl_->last_submitted.load());
}

// ---- Recorders -----------------------------------------------------------------------------------

namespace core {

std::unique_ptr<::plume::RenderCommandList> TakeCommandList(Backend::Impl& backend) {
    std::unique_ptr<::plume::RenderCommandList> list;
    const TimelineValue completed = backend.Completed();
    {
        std::lock_guard lock(backend.list_mutex);
        while (!backend.in_flight_lists.empty() && backend.in_flight_lists.front().value <= completed) {
            backend.free_lists.push_back(std::move(backend.in_flight_lists.front().list));
            backend.in_flight_lists.pop_front();
        }
        if (!backend.free_lists.empty()) {
            list = std::move(backend.free_lists.back());
            backend.free_lists.pop_back();
        }
    }
    if (list == nullptr) {
        list = backend.queue_owner->createCommandList();
#ifdef C4U_D3D12_RHI
        if (backend.d3d12) {
            MH4N_ASSERT(list && static_cast<plume::D3D12CommandList*>(list.get())->d3d != nullptr,
                        "the D3D12 command list could not be made");
        } else
#endif
        MH4N_ASSERT(list != nullptr && static_cast<::plume::VulkanCommandList*>(list.get())->vk != VK_NULL_HANDLE,
                    "the command list could not be made");
    }
    list->begin();
    return list;
}

Recorder MakeRecorder(const std::shared_ptr<Backend::Impl>& backend, bool internal) {
    auto impl = std::make_unique<Recorder::Impl>();
    impl->backend = backend;
    impl->thread = std::this_thread::get_id();
    impl->internal = internal;
    impl->list = TakeCommandList(*backend);
    if (backend->fault_report) {
        impl->trace_marker = (++backend->next_marker) << 1;
        backend->Mark(impl->vulkan_list()->vk, impl->trace_marker);
    }

    bool second_open = false;
    if (!internal) {
        std::lock_guard lock(backend->thread_mutex);
        ThreadState& state = backend->threads[impl->thread];
        second_open = state.open_count > 0;
        ++state.open_count;
        impl->sequence = ++state.next_sequence;
        state.open = impl.get();
        impl->counted = true;
    }
#if MH4N_RHI_CHECKS
    if (second_open) {
        ReportOwnerRuleBreach(OwnerRule::OneOpenRecorder,
                              "a thread began a recorder while it had another one open: submit or drop the first");
    }
#else
    (void)second_open;
#endif
    return Recorder(std::move(impl));
}

TimelineValue SubmitRecorder(Backend::Impl& backend, Recorder&& recorder, std::span<const Wait> waits) {
    Recorder::Impl& r = recorder.impl();
    MH4N_ASSERT(r.list != nullptr, "a recorder that was already submitted (or moved from) was submitted");

    // The owner rule: the order of the thread's recorders, and the waits the recorder requires.
    bool out_of_order = false;
    if (r.counted) {
        std::lock_guard lock(backend.thread_mutex);
        ThreadState& state = backend.threads[r.thread];
        out_of_order = r.sequence < state.last_submitted_sequence;
        state.last_submitted_sequence = std::max(state.last_submitted_sequence, r.sequence);
        if (state.open_count > 0) {
            --state.open_count;
        }
        if (state.open == &r) {
            state.open = nullptr;
        }
        r.counted = false;
    }
#if MH4N_RHI_CHECKS
    if (out_of_order) {
        ReportOwnerRuleBreach(OwnerRule::SubmissionOrder,
                              fmt::format("recorder {} of a thread was submitted after a later one", r.sequence));
    }
    for (const Wait& required : r.required_waits) {
        const bool covered = std::any_of(waits.begin(), waits.end(), [&](const Wait& wait) {
            return wait.stage == required.stage && wait.value >= required.value;
        });
        if (!covered) {
            ReportOwnerRuleBreach(OwnerRule::RequiredWait,
                                  fmt::format("a submission lacks the wait for value {} at stage {} that covers an "
                                              "image handed over to its thread",
                                              required.value, static_cast<int>(required.stage)));
        }
    }
#else
    (void)out_of_order;
#endif

    MH4N_ASSERT(!r.in_prelude, "a recorder was submitted between BeginPrelude and EndPrelude");
    if (r.trace_marker) backend.Mark(r.vulkan_list()->vk, r.trace_marker | 1);
    r.list->end();
    // The prelude first, ended by its barrier: what its compute work wrote is visible to every graphics stage after it
    // (the index and vertex reads, the shaders' reads).
    const ::plume::RenderCommandList* lists[2] = {r.list.get(), nullptr};
    u32 list_count = 1;
    if (r.has_prelude) {
#ifdef C4U_D3D12_RHI
        if (backend.d3d12) d3d12::UavBarrier(*r.other);
        else
#endif
        {
        auto* prelude = static_cast<::plume::VulkanCommandList*>(r.other.get());
        VkMemoryBarrier barrier = {};
        barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
        barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_UNIFORM_READ_BIT | VK_ACCESS_INDEX_READ_BIT |
                                VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT;
        vkCmdPipelineBarrier(prelude->vk, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT, 0, 1, &barrier,
                             0, nullptr, 0, nullptr);
        }
        r.other->end();
        lists[0] = r.other.get();
        lists[1] = r.list.get();
        list_count = 2;
    }
    const ::plume::RenderCommandList** list = lists;

    TimelineValue value = 0;
    {
        std::lock_guard submit_lock(backend.submit_mutex);
        value = ++backend.last_submitted;
        if (r.trace_marker) backend.recent_batches[value % backend.recent_batches.size()].store(
            (uint64_t(r.trace_marker) << 1) | (r.internal ? 2u : 0u) | (r.has_prelude ? 1u : 0u));
        std::vector<::plume::RenderCommandSemaphore*> wait_semaphores;
        std::vector<::plume::RenderBarrierStages> wait_stages;
        std::vector<uint64_t> wait_values;
#ifdef C4U_D3D12_RHI
        if (backend.d3d12) {
            if (!backend.device_lost.load()) {
                const HRESULT hr = backend.d3d12->Submit(list, list_count, value);
                if (FAILED(hr)) backend.DeviceLost("a D3D12 submission", hr);
            }
        } else
#endif
        if (backend.timeline != VK_NULL_HANDLE) {
            for (const Wait& wait : waits) {
                wait_semaphores.push_back(backend.timeline_owner.get());
                wait_stages.push_back(core::ToPlumeStages(wait.stage));
                wait_values.push_back(wait.value);
            }
            ::plume::RenderCommandSemaphore* signal = backend.timeline_owner.get();
            backend.queue->executeCommandListsEx(list, list_count, wait_semaphores.data(),
                                                 static_cast<uint32_t>(wait_semaphores.size()), wait_stages.data(),
                                                 wait_values.data(), &signal, 1, &value, nullptr);
            if (backend.queue->lastSubmitResult == VK_ERROR_DEVICE_LOST) {  // (plume patch 23)
                backend.DeviceLost("a submission", backend.queue->lastSubmitResult);
            }
        } else {
            std::unique_ptr<::plume::RenderCommandFence> fence;
            {
                std::lock_guard lock(backend.fence_mutex);
                if (!backend.free_fences.empty()) {
                    fence = std::move(backend.free_fences.back());
                    backend.free_fences.pop_back();
                }
            }
            if (fence == nullptr) {
                fence = backend.device_owner->createCommandFence();
            }
            ::plume::RenderCommandFence* raw = fence.get();
            {
                std::lock_guard lock(backend.fence_mutex);
                backend.pending_fences.push_back(PendingFence{value, std::move(fence)});
            }
            backend.queue->executeCommandLists(list, list_count, nullptr, 0, nullptr, 0, raw);
            if (backend.queue->lastSubmitResult == VK_ERROR_DEVICE_LOST) {  // (plume patch 23)
                backend.DeviceLost("a submission", backend.queue->lastSubmitResult);
            }
        }
    }

    {
        std::lock_guard lock(backend.list_mutex);
        backend.in_flight_lists.push_back(InFlightList{value, std::move(r.list)});
        if (r.has_prelude) {
            backend.in_flight_lists.push_back(InFlightList{value, std::move(r.other)});
            r.has_prelude = false;
        }
    }
#ifdef C4U_D3D12_RHI
    for (const auto& table : r.d3d12_sampler_tables) {
        table->UsedBy(value);
    }
    r.d3d12_sampler_tables.clear();
#endif
    std::vector<std::function<void(TimelineValue)>> hooks = std::move(r.on_submit);
    r.on_submit.clear();
    for (auto& hook : hooks) {
        hook(value);
    }
    r.targets.reset(); // the per-recorder state of the other modules ends with the recorder's use
    r.state.reset();
    return value;
}

} // namespace core

Recorder Backend::BeginRecording() {
    return core::MakeRecorder(impl_, false);
}

TimelineValue Backend::Submit(Recorder&& recorder) {
    return core::SubmitRecorder(*impl_, std::move(recorder), {});
}

// ---- ReadBuffer ----------------------------------------------------------------------------------

Result<void> Backend::ReadBuffer(const Buffer& buffer, u64 offset, std::span<u8> out, TimelineValue after) {
    if (offset + out.size() > buffer.Size()) {
        return Error{fmt::format("ReadBuffer: [{}, {}) is outside the buffer of {} bytes", offset, offset + out.size(),
                                 buffer.Size())};
    }
    if (after > impl_->last_submitted.load()) {
        return Error{fmt::format("ReadBuffer: it was asked to wait for value {}, but only {} has been issued", after,
                                 impl_->last_submitted.load())};
    }
    if (out.empty()) {
        return Result<void>{};
    }
    impl_->WaitFor(after);

    if (buffer.GetHeap() != Heap::Device) {
        buffer.Invalidate(offset, out.size());
        std::memcpy(out.data(), buffer.Mapped().data() + offset, out.size());
        return Result<void>{};
    }

    BufferDesc staging_desc;
    staging_desc.size = out.size();
    staging_desc.heap = Heap::Readback;
    staging_desc.usage = BufferUsage::Transfer;
    staging_desc.name = "ReadBuffer staging";
    Result<std::shared_ptr<Buffer>> staging = CreateBuffer(staging_desc);
    if (!staging.ok()) {
        return Error{staging.error()};
    }
    if (!HasUsage(buffer.Usage(), BufferUsage::Transfer)) {
        return Error{"ReadBuffer: a buffer in the Device heap needs Transfer usage"};
    }

    Recorder recorder = core::MakeRecorder(impl_, true);
#ifdef C4U_D3D12_RHI
    if (impl_->d3d12) {
        recorder.CopyBuffer(**staging, 0, buffer, offset, out.size());
        const auto value = core::SubmitRecorder(*impl_, std::move(recorder), {});
        impl_->WaitFor(value);
        if (impl_->device_lost.load()) return Error{"the D3D12 device was lost during a readback"};
        std::memcpy(out.data(), (*staging)->Mapped().data(), out.size());
        return {};
    }
#endif
    VkCommandBuffer commands = recorder.impl().vulkan_list()->vk;
    // What earlier submissions wrote is visible to the copy ...
    VkMemoryBarrier before = {};
    before.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
    before.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    before.dstAccessMask =
        VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT; // the staging memory may be reused
    vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &before, 0,
                         nullptr, 0, nullptr);
    recorder.CopyBuffer(**staging, 0, buffer, offset, out.size());
    // ... and the copy's writes are visible to the host once the submission has completed.
    VkMemoryBarrier after_copy = {};
    after_copy.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
    after_copy.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    after_copy.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &after_copy, 0,
                         nullptr, 0, nullptr);
    const TimelineValue value = core::SubmitRecorder(*impl_, std::move(recorder), {});
    impl_->WaitFor(value);
    (*staging)->Invalidate(0, out.size());
    std::memcpy(out.data(), (*staging)->Mapped().data(), out.size());
    return Result<void>{};
}

} // namespace mh4n::gpu::rhi
