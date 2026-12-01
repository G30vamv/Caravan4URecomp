// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors
#include "swapchain/fsr_frame_generation.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <string_view>
#include <vector>

#include "gpu/backend/vulkan_access.h"
#include "mh4n/log.h"

#include <ffx_api/ffx_api_loader.h>
#include <ffx_api/ffx_framegeneration.h>
#include <ffx_api/vk/ffx_api_vk.h>

namespace mh4n::swapchain::detail {
namespace rhi = gpu::rhi;
namespace {

constexpr const char* kLog = "FSR frame generation";
constexpr VkImageSubresourceRange kColorRange{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
constexpr VkImageUsageFlags kSampled = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                                        VK_IMAGE_USAGE_TRANSFER_SRC_BIT;

// SDK 1.1.4 queries the legacy extension name. The required command is core in Vulkan 1.1.
// Its descriptor pool also omits the STORAGE_BUFFER entry used by the optical-flow pipeline.
VkResult VKAPI_CALL CreateDescriptorPool(VkDevice device, const VkDescriptorPoolCreateInfo* info,
                                         const VkAllocationCallbacks* allocator, VkDescriptorPool* pool) {
    std::vector<VkDescriptorPoolSize> sizes(info->pPoolSizes, info->pPoolSizes + info->poolSizeCount);
    if (std::none_of(sizes.begin(), sizes.end(), [](const auto& size) {
            return size.type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        })) {
        sizes.push_back({VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, info->maxSets});
    }
    auto corrected = *info;
    corrected.poolSizeCount = static_cast<u32>(sizes.size());
    corrected.pPoolSizes = sizes.data();
    return vkCreateDescriptorPool(device, &corrected, allocator, pool);
}

PFN_vkVoidFunction VKAPI_CALL GetProcAddr(VkDevice device, const char* name) {
    const std::string_view proc(name);
    if (proc == "vkCreateDescriptorPool") return reinterpret_cast<PFN_vkVoidFunction>(CreateDescriptorPool);
    if (proc == "vkGetBufferMemoryRequirements2KHR") name = "vkGetBufferMemoryRequirements2";
    return vkGetDeviceProcAddr(device, name);
}

struct Texture {
    VkDevice device = VK_NULL_HANDLE;
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageCreateInfo info{};

    ~Texture() {
        if (image) vkDestroyImage(device, image, nullptr);
        if (memory) vkFreeMemory(device, memory, nullptr);
    }

    bool Create(const rhi::VulkanHandles& handles, const VkPhysicalDeviceMemoryProperties& properties,
                VkExtent2D size, VkFormat format, VkImageUsageFlags usage) {
        device = handles.device;
        info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = format;
        info.extent = {size.width, size.height, 1};
        info.mipLevels = info.arrayLayers = 1;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.usage = usage;
        if (vkCreateImage(device, &info, nullptr, &image) != VK_SUCCESS) return false;
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device, image, &requirements);
        for (u32 i = 0; i < properties.memoryTypeCount; ++i) {
            if ((requirements.memoryTypeBits & (1u << i)) == 0 ||
                (properties.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) == 0) continue;
            VkMemoryAllocateInfo alloc{};
            alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
            alloc.allocationSize = requirements.size;
            alloc.memoryTypeIndex = i;
            return vkAllocateMemory(device, &alloc, nullptr, &memory) == VK_SUCCESS &&
                   vkBindImageMemory(device, image, memory, 0) == VK_SUCCESS;
        }
        return false;
    }

    FfxApiResource Resource() const {
        return ffxApiGetResourceVK(reinterpret_cast<void*>(image), ffxApiGetImageResourceDescriptionVK(image, info, 0),
                                   FFX_API_RESOURCE_STATE_COMMON);
    }
};

void ClearInput(VkCommandBuffer cmd, const Texture& texture, VkClearColorValue value) {
    VkImageMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    barrier.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = texture.image;
    barrier.subresourceRange = kColorRange;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0,
                         nullptr, 1, &barrier);
    vkCmdClearColorImage(cmd, texture.image, VK_IMAGE_LAYOUT_GENERAL, &value, 1, &kColorRange);
}

void FrameBarrier(VkCommandBuffer cmd) {
    VkMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
    barrier.srcAccessMask = barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &barrier,
                         0, nullptr, 0, nullptr);
}

struct Context {
    Context(ffxFunctions& functions, VkExtent2D extent) : fx(functions), size(extent) {}

    ffxFunctions& fx;
    VkExtent2D size;
    ffxContext handle{};
    Texture output, depth, motion;
    std::shared_ptr<rhi::Image> input_image;
    std::shared_ptr<rhi::Image> output_image;
    u64 frame_id = 0;
    rhi::TimelineValue last_dispatch = 0;

    ~Context() {
        if (handle) fx.DestroyContext(&handle, nullptr);
    }

    FfxApiResource InputResource() const {
        const VkImage input = rhi::NativeImage(*input_image);
        auto info = output.info;
        info.usage = kSampled | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        return ffxApiGetResourceVK(reinterpret_cast<void*>(input), ffxApiGetImageResourceDescriptionVK(input, info, 0),
                                   FFX_API_RESOURCE_STATE_COMMON);
    }
};

} // namespace

struct FsrFrameGeneration::State {
    rhi::Backend& backend;
    present::Compositor& compositor;
    rhi::VulkanHandles handles;
    HMODULE library = nullptr;
    ffxFunctions fx{};
    std::unique_ptr<Context> context;
    bool failed = false;

    State(rhi::Backend& b, present::Compositor& c) : backend(b), compositor(c), handles(rhi::Handles(b)) {}

    ~State() {
        Reset();
        if (library) FreeLibrary(library);
    }

    void Reset() {
        if (!context) return;
        backend.WaitIdle();
        context.reset();
    }

    bool Load() {
        if (library) return true;
        std::array<wchar_t, 32768> exe{};
        const DWORD length = GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size()));
        if (!length || length >= exe.size()) return false;
        const auto path = std::filesystem::path(exe.data()).parent_path() / L"amd_fidelityfx_vk.dll";
        library = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!library) return false;
        ffxLoadFunctions(&fx, library);
        return fx.CreateContext && fx.DestroyContext && fx.Configure && fx.Dispatch && fx.Query;
    }

    bool MakeContext(VkExtent2D size) {
        Reset();
        if (!Load()) return false;
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(handles.physical_device, &properties);
        if (properties.apiVersion < VK_API_VERSION_1_2) return false;
        VkPhysicalDeviceFeatures features{};
        vkGetPhysicalDeviceFeatures(handles.physical_device, &features);
        if (!features.shaderStorageImageReadWithoutFormat || !features.shaderStorageImageWriteWithoutFormat) return false;
        VkPhysicalDeviceMemoryProperties memory{};
        vkGetPhysicalDeviceMemoryProperties(handles.physical_device, &memory);
        auto next = std::make_unique<Context>(fx, size);
        if (!next->output.Create(handles, memory, size, VK_FORMAT_R8G8B8A8_UNORM,
                                 kSampled | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) ||
            !next->depth.Create(handles, memory, size, VK_FORMAT_R32_SFLOAT, kSampled) ||
            !next->motion.Create(handles, memory, size, VK_FORMAT_R16G16_SFLOAT, kSampled)) return false;
        rhi::ImageDesc desc{};
        desc.format = rhi::Format::Rgba8Unorm;
        desc.width = size.width;
        desc.height = size.height;
        desc.name = "FSR frame generation input";
        auto input = backend.CreateImage(desc);
        auto output = rhi::WrapExternalImage(backend, next->output.image, desc.format, size.width, size.height);
        if (!input.ok() || !output.ok()) return false;
        next->input_image = std::move(*input);
        next->output_image = std::move(*output);
        ffxCreateBackendVKDesc vk{{FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK, nullptr}, handles.device,
                                  handles.physical_device, GetProcAddr};
        ffxCreateContextDescFrameGeneration create{};
        create.header = {FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION, &vk.header};
        create.displaySize = create.maxRenderSize = {size.width, size.height};
        create.backBufferFormat = FFX_API_SURFACE_FORMAT_R8G8B8A8_UNORM;
        if (fx.CreateContext(&next->handle, &create.header, nullptr) != FFX_API_RETURN_OK) return false;
        ffxQueryGetProviderVersion version{};
        version.header.type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;
        fx.Query(&next->handle, &version.header);
        MH4N_LOG(Info, kLog, "FidelityFX {} active at {}x{} (optical flow experiment)",
                 version.versionName ? version.versionName : "3.1.4", size.width, size.height);
        context = std::move(next);
        return true;
    }
};

FsrFrameGeneration::FsrFrameGeneration(rhi::Backend& backend, present::Compositor& compositor)
    : state_(std::make_unique<State>(backend, compositor)) {}
FsrFrameGeneration::~FsrFrameGeneration() = default;

std::optional<present::ScreenImage> FsrFrameGeneration::Interpolate(const present::ScreenImage& top, u32 target_width,
                                                                   u32 target_height, float elapsed_ms, bool reset) {
    State& s = *state_;
    if (s.failed || !top.IsBackendImage() || !top.Valid()) return std::nullopt;
    const VkExtent2D size{target_width, target_height};
    if (size.width < 256 || size.height < 128) return std::nullopt;
    if ((!s.context || s.context->size.width != size.width || s.context->size.height != size.height) && !s.MakeContext(size)) {
        MH4N_LOG(Warning, kLog, "FidelityFX initialization failed. Check the AMD 1.1.4 Vulkan DLL and device support.");
        s.failed = true;
        return std::nullopt;
    }
    Context& c = *s.context;
    const bool first = c.frame_id == 0;
    reset |= first;
    // The SDK recycles its Vulkan image views during dispatch. Retire the previous dispatch first.
    s.backend.WaitIdle(c.last_dispatch);

    present::DisplayFrame color;
    color.top = top;
    screen_layout::Layout layout{};
    layout.width = size.width;
    layout.height = size.height;
    layout.top_shown = true;
    layout.top = {0, 0, size.width, size.height};
    auto recorder = s.backend.BeginRecording();
    present::ComposeOptions options{};
    options.linear_filter = true;
    auto composed = s.compositor.Compose(recorder, *c.input_image, color, layout, options);
    if (first) recorder.CopyImage(*c.input_image, *c.output_image, {});
    else recorder.CopyImage(*c.input_image, *c.input_image, {});
    const VkCommandBuffer cmd = rhi::CommandBuffer(recorder);
    if (first) {
        // The recompiled game supplies a final color image. Constant depth and zero game vectors are
        // neutral inputs to this experiment, which relies on the SDK's image-based optical flow.
        ClearInput(cmd, c.depth, VkClearColorValue{{0.5f, 0.f, 0.f, 0.f}});
        ClearInput(cmd, c.motion, VkClearColorValue{});
    }
    FrameBarrier(cmd);
    ffxConfigureDescFrameGeneration config{};
    config.header.type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;
    config.flags = FFX_FRAMEGENERATION_FLAG_NO_SWAPCHAIN_CONTEXT_NOTIFY;
    config.frameGenerationEnabled = true;
    config.frameID = c.frame_id;
    config.generationRect = {0, 0, static_cast<s32>(size.width), static_cast<s32>(size.height)};
    ffxDispatchDescFrameGenerationPrepareCameraInfo camera{};
    camera.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE_CAMERAINFO;
    camera.cameraUp[1] = camera.cameraRight[0] = camera.cameraForward[2] = 1.f;
    ffxDispatchDescFrameGenerationPrepare prepare{};
    prepare.header = {FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE, &camera.header};
    prepare.frameID = c.frame_id;
    prepare.commandList = cmd;
    prepare.renderSize = {size.width, size.height};
    prepare.motionVectorScale = {1, 1};
    prepare.frameTimeDelta = elapsed_ms;
    prepare.cameraNear = 0.1f;
    prepare.cameraFar = 100.f;
    prepare.cameraFovAngleVertical = prepare.viewSpaceToMetersFactor = 1.f;
    prepare.depth = c.depth.Resource();
    prepare.motionVectors = c.motion.Resource();
    ffxDispatchDescFrameGeneration gen{};
    gen.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION;
    gen.commandList = cmd;
    gen.presentColor = c.InputResource();
    gen.outputs[0] = c.output.Resource();
    gen.numGeneratedFrames = 1;
    gen.reset = reset;
    gen.backbufferTransferFunction = FFX_API_BACKBUFFER_TRANSFER_FUNCTION_SRGB;
    gen.generationRect = config.generationRect;
    gen.frameID = c.frame_id++;
    const auto configure = s.fx.Configure(&c.handle, &config.header);
    const auto prep = configure == FFX_API_RETURN_OK ? s.fx.Dispatch(&c.handle, &prepare.header) : configure;
    const auto generated = prep == FFX_API_RETURN_OK ? s.fx.Dispatch(&c.handle, &gen.header) : prep;
    FrameBarrier(cmd);
    c.last_dispatch = s.compositor.Submit(std::move(recorder), std::move(composed));
    if (generated != FFX_API_RETURN_OK) {
        MH4N_LOG(Warning, kLog, "FidelityFX dispatch failed ({}), falling back to rendered frames", generated);
        s.failed = true;
        return std::nullopt;
    }
    if (reset || gen.numGeneratedFrames == 0) return std::nullopt;
    present::ScreenImage result;
    result.image = c.output_image;
    result.region = {0, 0, size.width, size.height};
    result.width = size.width;
    result.height = size.height;
    result.timeline_value = c.last_dispatch;
    return result;
}

} // namespace mh4n::swapchain::detail
