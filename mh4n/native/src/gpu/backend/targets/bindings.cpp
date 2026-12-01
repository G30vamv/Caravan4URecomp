// Image, sampler and texel-buffer bindings, and the per-draw binding arena (N2-27, X5 and X5b).
//
// The vendored backend binds a descriptor with a plain vkUpdateDescriptorSets on a set that no submission in
// flight uses (no dynamic offsets; rhi.md "Binding a buffer at an offset"), and a set object makes its own layout
// and pool (plume_vulkan.cpp:1885-1944). So a draw gets a set from a free list of the arena, one list per set
// shape, and the set goes back to its list once the GPU has passed the value of the submission that used it:
// after the first frames no set is made.
#include <algorithm>
#include <array>

#include <fmt/format.h>

#include "gpu/backend/targets/impl.h"

namespace mh4n::gpu::rhi {

// The texel-buffer views of one arena set (the only sets that carry texel buffers). The vendored backend's own
// view type needs its buffer alive when it is destroyed; a VkBufferView of ours does not.
struct SetExtras {
    VkDevice device = VK_NULL_HANDLE;
    std::vector<VkBufferView> texel_views;  // by slot index
    ~SetExtras() {
        for (VkBufferView view : texel_views) {
            if (view != VK_NULL_HANDLE) vkDestroyBufferView(device, view, nullptr);
        }
    }
};

namespace {

using namespace targets;

int FindSlot(const BindingSet::Impl& set, u32 binding) {
    for (size_t i = 0; i < set.desc.slots.size(); ++i) {
        if (set.desc.slots[i].binding == binding) return static_cast<int>(i);
    }
    return -1;
}

Result<int> CheckSlot(const BindingSet::Impl& set, u32 binding, BindingType type, const char* what) {
    const int slot = FindSlot(set, binding);
    if (slot < 0) return Error{fmt::format("the set has no binding {}", binding)};
    if (set.desc.slots[slot].type != type) return Error{fmt::format("binding {} is not a {}", binding, what)};
    return slot;
}

// What recording a use of `image` by a binding of the calling thread owes (see rhi.h: HandOver). The owner's
// recorder gets the barrier that brings the image to GENERAL with its writes visible; a thread that does not own
// the image only samples it (after a wait on the value that produced it, which is the caller's).
Result<void> PrepareUse(Image::Impl& image, [[maybe_unused]] bool storage = false) {
    Backend::Impl& backend = *image.backend;
    const std::thread::id thread = std::this_thread::get_id();
    Recorder::Impl* recorder = OpenRecorder(backend, thread);
    if (image.open_pass_in != nullptr && image.open_pass_in == recorder) {
        if (recorder->in_pass) {
            return Error{"the image is an attachment of the open pass: sample the twin FeedbackCopy returns"};
        }
        // The pass it was an attachment of was ended by Recorder::EndPass, which leaves the module's pass to settle on its next
        // operation: settle it now (N2-12: a shadow map drawn by an ordinary draw, then bound as the shadow-write pass's storage).
        Settle(*recorder);
    }
    bool mine = false;
    {
        std::lock_guard lock(image.owner_mutex);
        mine = image.owner == thread || (image.handover_pending && image.handover_thread == thread);
    }
    if (mine) {
        if (recorder != nullptr) {
            Acquire(*recorder, image);  // takes over a handed-over image and adds its wait to the recorder
#ifdef C4U_D3D12_RHI
            if (backend.d3d12) {
                const auto& texture = *static_cast<::plume::D3D12Texture*>(image.texture.get());
                const auto layout = storage ? ::plume::RenderTextureLayout::GENERAL
                                            : ::plume::RenderTextureLayout::SHADER_READ;
                if (texture.layout != layout || image.dirty) {
                    Transition(*recorder, image, layout);
                }
                return {};
            }
#endif
            Normalize(*recorder, image);
        }
        return Result<void>{};
    }
#if MH4N_RHI_CHECKS
    if (image.open_pass_in != nullptr) {
        ReportOwnerRuleBreach(OwnerRule::ForeignThread, "a thread sampled an image that is an attachment of an open pass");
    } else if (
#ifdef C4U_D3D12_RHI
        !backend.d3d12 &&
#endif
        image.vulkan()->textureLayout != ::plume::RenderTextureLayout::GENERAL) {
        ReportOwnerRuleBreach(OwnerRule::ForeignThread,
                              "a thread sampled an image that its owner has not settled in GENERAL (a pass left open at "
                              "Submit, a depth target): touch it on the owning thread first");
    }
#endif
    return Result<void>{};
}

::plume::VulkanDescriptorSet* Plume(BindingSet::Impl& set) {
    return static_cast<::plume::VulkanDescriptorSet*>(set.set.get());
}

#ifdef C4U_D3D12_RHI
Result<void> SetD3D12SampledImage(BindingSet::Impl& bindings, u32 slot, Image::Impl& image, ImageView view,
                                 bool prepare = true) {
    const bool depth = IsDepth(image);
    const bool stencil = view == ImageView::Stencil;
    const bool shadow = view == ImageView::ShadowStorage;
    if ((shadow && !image.shadow_source) || (view == ImageView::Depth && !depth) || (stencil && !HasStencil(image))) {
        return Error{"the D3D12 image has no such view"};
    }
    if (prepare) {
        if (auto prepared = PrepareUse(image); !prepared.ok()) return prepared;
    }
    const u32 index = bindings.descriptor_indices[slot];
    auto& set = *static_cast<::plume::D3D12DescriptorSet*>(bindings.set.get());
    auto& texture = *static_cast<::plume::D3D12Texture*>(image.texture.get());
    if (depth || shadow) {
        D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
        desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        desc.Shader4ComponentMapping = stencil
            ? D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(1, 0, 2, 3) : D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        if (shadow) desc.Format = DXGI_FORMAT_R8G8B8A8_UINT;
        else if (stencil) desc.Format = image.format == Format::D24S8 ? DXGI_FORMAT_X24_TYPELESS_G8_UINT
                                                                    : DXGI_FORMAT_X32_TYPELESS_G8X24_UINT;
        else if (image.format == Format::D24S8) desc.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
        else if (image.format == Format::D16Unorm) desc.Format = DXGI_FORMAT_R16_UNORM;
        else if (image.format == Format::D32Float) desc.Format = DXGI_FORMAT_R32_FLOAT;
        else desc.Format = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
        desc.Texture2D.MipLevels = image.mip_levels;
        desc.Texture2D.PlaneSlice = stencil ? 1 : 0;
        set.setSRV(index, texture.d3d, &desc);
        return {};
    }
    auto* native_view = image.d3d12_sampled_view_ptr.load(std::memory_order_acquire);
    if (!native_view) {
        std::lock_guard lock(image.view_mutex);
        if (!image.d3d12_sampled_view) {
            auto desc = image.cube ? ::plume::RenderTextureViewDesc::TextureCube(texture.desc.format)
                                   : ::plume::RenderTextureViewDesc::Texture2D(texture.desc.format);
            desc.arraySize = image.layers;
            desc.mipLevels = image.mip_levels;
            image.d3d12_sampled_view = texture.createTextureView(desc);
        }
        native_view = image.d3d12_sampled_view.get();
        image.d3d12_sampled_view_ptr.store(native_view, std::memory_order_release);
    }
    if (!native_view) return Error{"the D3D12 sampled view could not be made"};
    set.setTexture(index, &texture, ::plume::RenderTextureLayout::SHADER_READ, native_view);
    return {};
}
#endif

}  // namespace

#ifdef C4U_D3D12_RHI
Result<void> SetD3D12ReadbackView(BindingSet& set, u32 binding, Image::Impl& image, ImageView view) {
    auto slot = CheckSlot(set.impl(), binding, BindingType::SampledImage, "sampled image");
    if (!slot.ok()) return Error{slot.error()};
    return SetD3D12SampledImage(set.impl(), static_cast<u32>(*slot), image, view, false);
}
#endif

Result<void> PrepareSampledImage(const Image& image) {
    return PrepareUse(image.impl());
}

Result<void> BindingSet::SetSampledImage(u32 binding, const Image& image, ImageView view) {
    Result<int> slot = CheckSlot(*impl_, binding, BindingType::SampledImage, "sampled image");
    if (!slot.ok()) return Error{slot.error()};
    Image::Impl& img = image.impl();
#ifdef C4U_D3D12_RHI
    if (impl_->backend->d3d12) return SetD3D12SampledImage(*impl_, static_cast<u32>(*slot), img, view);
#endif
    const VkImageView vk_view = GetView(img, view);
    if (vk_view == VK_NULL_HANDLE) return Error{fmt::format("binding {}: the image has no such view", binding)};
    if (Result<void> use = PrepareUse(img); !use.ok()) return use;
    VkDescriptorImageInfo info = {};
    info.imageView = vk_view;
    info.imageLayout = VK_IMAGE_LAYOUT_GENERAL;  // every image lives in GENERAL outside a pass
    Plume(*impl_)->setDescriptor(static_cast<u32>(*slot), nullptr, &info, nullptr, nullptr);
    return Result<void>{};
}

Result<void> BindingSet::SetStorageImage(u32 binding, const Image& image, ImageView view) {
    Result<int> slot = CheckSlot(*impl_, binding, BindingType::StorageImage, "storage image");
    if (!slot.ok()) return Error{slot.error()};
    Image::Impl& img = image.impl();
    if (view != ImageView::ShadowStorage || !img.HasStorageUsage()) {
        return Error{fmt::format("binding {}: only a shadow source's ShadowStorage view is a storage image", binding)};
    }
#ifdef C4U_D3D12_RHI
    if (impl_->backend->d3d12) {
        if (auto prepared = PrepareUse(img, true); !prepared.ok()) return prepared;
        auto& set = *static_cast<::plume::D3D12DescriptorSet*>(impl_->set.get());
        auto& texture = *static_cast<::plume::D3D12Texture*>(img.texture.get());
        D3D12_UNORDERED_ACCESS_VIEW_DESC desc{};
        desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UINT;
        set.setUAV(impl_->descriptor_indices[*slot], texture.d3d, &desc);
        return {};
    }
#endif
    const VkImageView vk_view = GetView(img, view);
    if (vk_view == VK_NULL_HANDLE) return Error{fmt::format("binding {}: the storage view could not be made", binding)};
    if (Result<void> use = PrepareUse(img); !use.ok()) return use;
    VkDescriptorImageInfo info = {};
    info.imageView = vk_view;
    info.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
    Plume(*impl_)->setDescriptor(static_cast<u32>(*slot), nullptr, &info, nullptr, nullptr);
    return Result<void>{};
}

Result<void> BindingSet::SetImagesAndSamplers(std::span<const ImageWrite> images, std::span<const SamplerWrite> samplers) {
    constexpr size_t kMax = 16;
    if (images.size() + samplers.size() > kMax) return Error{"SetImagesAndSamplers: more than 16 bindings"};
#ifdef C4U_D3D12_RHI
    if (impl_->backend->d3d12) {
        for (const auto& write : images) {
            if (auto result = SetSampledImage(write.binding, *write.image, write.view); !result.ok()) return result;
        }
        for (const auto& write : samplers) {
            if (auto result = SetSampler(write.binding, *write.sampler); !result.ok()) return result;
        }
        return {};
    }
#endif
    ::plume::VulkanDescriptorSet* set = Plume(*impl_);
    std::array<VkDescriptorImageInfo, kMax> infos{};
    std::array<VkWriteDescriptorSet, kMax> writes{};
    u32 n = 0;
    // (as plume's setDescriptor builds its one write: the slot's index in the layout, a range of one each)
    auto add = [&](u32 binding, BindingType type, const char* what, const VkDescriptorImageInfo& info) -> Result<void> {
        Result<int> slot = CheckSlot(*impl_, binding, type, what);
        if (!slot.ok()) return Error{slot.error()};
        const u32 index = static_cast<u32>(*slot);
        const u32 base = set->setLayout->descriptorIndexBases[index];
        const VkDescriptorSetLayoutBinding& layout = set->setLayout->setBindings[set->setLayout->descriptorBindingIndices[index]];
        infos[n] = info;
        VkWriteDescriptorSet& w = writes[n];
        w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w.dstSet = set->vk;
        w.dstBinding = layout.binding;
        w.dstArrayElement = index - base;
        w.descriptorCount = 1;
        w.descriptorType = layout.descriptorType;
        w.pImageInfo = &infos[n];
        ++n;
        return Result<void>{};
    };
    for (const ImageWrite& write : images) {
        Image::Impl& img = write.image->impl();
        const VkImageView vk_view = GetView(img, write.view);
        if (vk_view == VK_NULL_HANDLE) return Error{fmt::format("binding {}: the image has no such view", write.binding)};
        if (Result<void> use = PrepareUse(img); !use.ok()) return use;
        VkDescriptorImageInfo info = {};
        info.imageView = vk_view;
        info.imageLayout = VK_IMAGE_LAYOUT_GENERAL;  // every image lives in GENERAL outside a pass
        if (Result<void> r = add(write.binding, BindingType::SampledImage, "sampled image", info); !r.ok()) return r;
    }
    for (const SamplerWrite& write : samplers) {
        VkDescriptorImageInfo info = {};
        info.sampler = write.sampler->impl().vulkan()->vk;
        if (Result<void> r = add(write.binding, BindingType::Sampler, "sampler", info); !r.ok()) return r;
    }
    if (n != 0) vkUpdateDescriptorSets(set->device->vk, n, writes.data(), 0, nullptr);
    return Result<void>{};
}

Result<std::shared_ptr<BindingSet>> MakeKeptBindingSet(Backend& backend, const BindingSetDesc& desc) {
    return core::MakeBindingSet(backend.impl().shared_from_this(), desc, false);
}

Result<void> BindingSet::SetSampler(u32 binding, const Sampler& sampler) {
    Result<int> slot = CheckSlot(*impl_, binding, BindingType::Sampler, "sampler");
    if (!slot.ok()) return Error{slot.error()};
#ifdef C4U_D3D12_RHI
    if (impl_->backend->d3d12) {
        const auto& dx = *static_cast<const ::plume::D3D12Sampler*>(sampler.impl().sampler.get());
        impl_->samplers->descriptors[impl_->descriptor_indices[*slot]] = dx.samplerDesc;
        impl_->samplers->table.reset();
        ++impl_->d3d12_binding_revision;
        return {};
    }
#endif
    Plume(*impl_)->setSampler(static_cast<u32>(*slot), sampler.impl().sampler.get());
    return Result<void>{};
}

Result<void> BindingSet::SetTexelBuffer(u32 binding, const Buffer& buffer, Format format) {
    Result<int> slot = CheckSlot(*impl_, binding, BindingType::TexelBuffer, "texel buffer");
    if (!slot.ok()) return Error{slot.error()};
    if (!HasUsage(buffer.Usage(), BufferUsage::Texel)) {
        return Error{fmt::format("binding {}: the buffer was made without Texel usage", binding)};
    }
    const u32 texel = TexelBytes(format);
    if (texel == 0) return Error{fmt::format("binding {}: {} is not a texel-buffer format", binding, static_cast<int>(format))};
    if (buffer.Size() / texel > impl_->backend->caps.max_texel_buffer_elements) {
        return Error{fmt::format("binding {}: {} elements are above the device's limit {}", binding, buffer.Size() / texel,
                                 impl_->backend->caps.max_texel_buffer_elements)};
    }
#ifdef C4U_D3D12_RHI
    if (impl_->backend->d3d12) {
        auto& native = *static_cast<::plume::D3D12Buffer*>(buffer.impl().buffer.get());
        const auto native_view = native.createBufferFormattedView(core::ToPlumeFormat(format));
        impl_->set->setBuffer(impl_->descriptor_indices[*slot], &native, buffer.Size(), nullptr, native_view.get());
        return {};
    }
#endif
    SetExtras* extras = nullptr;
    {
        TargetsData& data = Data(*impl_->backend);
        std::lock_guard lock(data.registry_mutex);
        const auto it = data.set_extras.find(impl_.get());
        if (it != data.set_extras.end()) extras = it->second;
    }
    if (extras == nullptr) {
        return Error{"SetTexelBuffer: a texel-buffer set comes from a BindingArena"};
    }
    VkBufferViewCreateInfo info = {};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO;
    info.buffer = buffer.impl().vulkan()->vk;
    info.format = ToVkFormat(format);
    info.offset = 0;
    info.range = VK_WHOLE_SIZE;
    VkBufferView view = VK_NULL_HANDLE;
    if (vkCreateBufferView(extras->device, &info, nullptr, &view) != VK_SUCCESS) {
        return Error{fmt::format("binding {}: the texel-buffer view could not be made", binding)};
    }
    if (extras->texel_views.size() <= static_cast<size_t>(*slot)) extras->texel_views.resize(*slot + 1, VK_NULL_HANDLE);
    if (extras->texel_views[*slot] != VK_NULL_HANDLE) {
        // The set is acquired for this recorder (no submission in flight uses it), so the old view is free.
        vkDestroyBufferView(extras->device, extras->texel_views[*slot], nullptr);
    }
    extras->texel_views[*slot] = view;
    Plume(*impl_)->setDescriptor(static_cast<u32>(*slot), nullptr, nullptr, &view, nullptr);
    return Result<void>{};
}

// ---- The arena ------------------------------------------------------------------------------------

namespace {

struct ArenaEntry {
    std::shared_ptr<BindingSet> set;
    std::unique_ptr<SetExtras> extras;
    bool pending = false;   // acquired for a recorder that has not been submitted
    bool stamped = false;   // submitted: `value` says when it is free again
    TimelineValue value = 0;
};

// One list per set shape. Sets come back in about the order they went out (submissions finish in order), so the
// search for a free one starts where the last one was found instead of at the front: with hundreds of sets in
// flight every frame, a search from the front was a walk over all of them at every draw.
struct ArenaList {
    std::vector<std::unique_ptr<ArenaEntry>> entries;
    size_t cursor = 0;
};

struct ArenaState {
    std::mutex mutex;
    std::shared_ptr<Backend> backend;
    std::map<std::vector<u32>, ArenaList> lists;
    // The lists by their description, compared slot by slot: no key vector built at every acquire.
    std::vector<std::pair<BindingSetDesc, ArenaList*>> by_desc;
};

std::vector<u32> KeyOf(const BindingSetDesc& desc) {
    std::vector<u32> key;
    for (const BindingSlot& slot : desc.slots) {
        key.push_back(slot.binding);
        key.push_back(static_cast<u32>(slot.type));
    }
    return key;
}

} // namespace

struct BindingArena::Impl {
    std::shared_ptr<ArenaState> state;
};

BindingArena::BindingArena(std::shared_ptr<Backend> backend) : impl_(std::make_unique<Impl>()) {
    impl_->state = std::make_shared<ArenaState>();
    impl_->state->backend = std::move(backend);
}

BindingArena::~BindingArena() {
    if (impl_ == nullptr || impl_->state == nullptr) return;
    ArenaState& state = *impl_->state;
    TargetsData& data = Data(state.backend->impl());
    std::lock_guard lock(state.mutex);
    std::lock_guard registry(data.registry_mutex);
    for (auto& list : state.lists) {
        for (auto& entry : list.second.entries) {
            data.set_extras.erase(&entry->set->impl());
        }
    }
}

Result<BindingSet*> BindingArena::Acquire(const BindingSetDesc& desc) {
    ArenaState& state = *impl_->state;
    Backend::Impl& backend = state.backend->impl();
    Recorder::Impl* recorder = OpenRecorder(backend, std::this_thread::get_id());
    if (recorder == nullptr) {
        return Error{"BindingArena::Acquire: the calling thread has no open recorder to attach the set to"};
    }
    const TimelineValue completed = backend.Completed();
    ArenaEntry* chosen = nullptr;
    {
        std::lock_guard lock(state.mutex);
        ArenaList* found = nullptr;
        for (const auto& [d, l] : state.by_desc) {
            if (d == desc) {
                found = l;
                break;
            }
        }
        if (found == nullptr) {
            found = &state.lists[KeyOf(desc)];
            state.by_desc.emplace_back(desc, found);
        }
        ArenaList& arena_list = *found;
        std::vector<std::unique_ptr<ArenaEntry>>& list = arena_list.entries;
        const size_t n = list.size();
        for (size_t k = 0; k < n; ++k) {
            const size_t i = (arena_list.cursor + k) % n;
            ArenaEntry& entry = *list[i];
            if (!entry.pending && (!entry.stamped || entry.value <= completed)) {
                chosen = &entry;
                arena_list.cursor = (i + 1) % n;
                break;
            }
        }
        if (chosen == nullptr) {
            Result<std::shared_ptr<BindingSet>> made = core::MakeBindingSet(backend.shared_from_this(), desc, false);
            if (!made.ok()) return Error{made.error()};
            auto entry = std::make_unique<ArenaEntry>();
            entry->set = *made;
            entry->extras = std::make_unique<SetExtras>();
            if (backend.device) entry->extras->device = backend.device->vk;
            {
                TargetsData& data = Data(backend);
                std::lock_guard registry(data.registry_mutex);
                data.set_extras[&entry->set->impl()] = entry->extras.get();
            }
            chosen = entry.get();
            list.push_back(std::move(entry));
        }
        chosen->pending = true;
        chosen->stamped = false;
    }
    recorder->on_submit.push_back([weak = std::weak_ptr<ArenaState>(impl_->state), chosen](TimelineValue value) {
        if (std::shared_ptr<ArenaState> state = weak.lock()) {
            std::lock_guard lock(state->mutex);
            chosen->pending = false;
            chosen->stamped = value != 0;  // dropped (0): free at once
            chosen->value = value;
        }
    });
    return chosen->set.get();
}

} // namespace mh4n::gpu::rhi
