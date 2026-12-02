// Binding sets and pipelines (N2-26).
#include <algorithm>

#include <fmt/format.h>

#include "gpu/backend/core/impl.h"
#include "gpu/backend/core/to_plume.h"
#ifdef C4U_D3D12_RHI
#include "gpu/backend/core/d3d12_backend.h"
#include "gpu/backend/core/d3d12_shader_compiler.h"
#endif

namespace mh4n::gpu::rhi {

namespace core {

namespace {

::plume::RenderDescriptorRangeType ToRangeType(BindingType type) {
    switch (type) {
    case BindingType::UniformBuffer: return ::plume::RenderDescriptorRangeType::CONSTANT_BUFFER;
    case BindingType::StorageBuffer: return ::plume::RenderDescriptorRangeType::READ_WRITE_STRUCTURED_BUFFER;
    case BindingType::TexelBuffer: return ::plume::RenderDescriptorRangeType::FORMATTED_BUFFER;
    case BindingType::SampledImage: return ::plume::RenderDescriptorRangeType::TEXTURE;
    case BindingType::Sampler: return ::plume::RenderDescriptorRangeType::SAMPLER;
    case BindingType::StorageImage: return ::plume::RenderDescriptorRangeType::READ_WRITE_TEXTURE;
    case BindingType::UniformBufferDynamic: return ::plume::RenderDescriptorRangeType::DYNAMIC_CONSTANT_BUFFER;
    }
    return ::plume::RenderDescriptorRangeType::UNKNOWN;
}

::plume::RenderDescriptorRangeType ToRangeType(const Backend::Impl& backend, const BindingSlot& slot) {
#ifdef C4U_D3D12_RHI
    using Range = ::plume::RenderDescriptorRangeType;
    if (backend.d3d12) {
        if (slot.type == BindingType::StorageBuffer) {
            return slot.read_only ? Range::BYTE_ADDRESS_BUFFER : Range::READ_WRITE_BYTE_ADDRESS_BUFFER;
        }
    }
#else
    (void)backend;
#endif
    return ToRangeType(slot.type);
}

// The ranges of one set (one descriptor per slot, in slot order) and the set's description.
struct SetRanges {
    std::vector<::plume::RenderDescriptorRange> ranges;
};

#ifdef C4U_D3D12_RHI
std::vector<u32> DynamicSlots(const BindingSetDesc& set) {
    std::vector<u32> slots;
    for (u32 i = 0; i < set.slots.size(); ++i) {
        if (set.slots[i].type == BindingType::UniformBufferDynamic) slots.push_back(i);
    }
    std::ranges::sort(slots, {}, [&](u32 index) { return set.slots[index].binding; });
    return slots;
}
#endif

} // namespace

std::shared_ptr<::plume::RenderPipelineLayout> MakePipelineLayout(Backend::Impl& backend,
                                                                  const std::vector<BindingSetDesc>& sets) {
#ifdef C4U_D3D12_RHI
    std::unique_lock<std::mutex> cache_lock;
    if (backend.d3d12) {
        cache_lock = std::unique_lock(backend.d3d12->layout_mutex);
        auto& layouts = backend.d3d12->layouts;
        std::erase_if(layouts, [](const auto& entry) { return entry.second.expired(); });
        for (const auto& [shape, entry] : layouts) {
            if (shape == sets) {
                if (auto layout = entry.lock()) return layout;
            }
        }
    }
#endif
    std::vector<SetRanges> ranges(sets.size());
    std::vector<::plume::RenderDescriptorSetDesc> descs(sets.size());
#ifdef C4U_D3D12_RHI
    std::vector<::plume::RenderRootDescriptorDesc> roots;
#endif
    for (size_t i = 0; i < sets.size(); ++i) {
        for (const BindingSlot& slot : sets[i].slots) {
#ifdef C4U_D3D12_RHI
            if (backend.d3d12 && slot.type == BindingType::UniformBufferDynamic) continue;
#endif
            ranges[i].ranges.emplace_back(ToRangeType(backend, slot), slot.binding, 1u);
        }
#ifdef C4U_D3D12_RHI
        if (backend.d3d12) {
            for (u32 index : DynamicSlots(sets[i])) {
                roots.emplace_back(sets[i].slots[index].binding, static_cast<u32>(i),
                                   ::plume::RenderRootDescriptorType::CONSTANT_BUFFER);
            }
        }
#endif
        descs[i] =
            ::plume::RenderDescriptorSetDesc(ranges[i].ranges.data(), static_cast<uint32_t>(ranges[i].ranges.size()));
    }
    ::plume::RenderPipelineLayoutDesc layout_desc;
    layout_desc.descriptorSetDescs = descs.data();
    layout_desc.descriptorSetDescsCount = static_cast<uint32_t>(descs.size());
#ifdef C4U_D3D12_RHI
    const ::plume::RenderPushConstantRange vertex_info_range(0, 15, 0, sizeof(s32) * 2,
                                                             ::plume::RenderShaderStageFlag::VERTEX);
    if (backend.d3d12) {
        if (sets.size() > 15) return nullptr;
        layout_desc.pushConstantRanges = &vertex_info_range;
        layout_desc.pushConstantRangesCount = 1;
    }
    layout_desc.allowInputLayout = backend.d3d12 != nullptr;
    layout_desc.rootDescriptorDescs = roots.data();
    layout_desc.rootDescriptorDescsCount = static_cast<u32>(roots.size());
#endif
    std::shared_ptr<::plume::RenderPipelineLayout> layout = backend.device_owner->createPipelineLayout(layout_desc);
#ifdef C4U_D3D12_RHI
    if (backend.d3d12) {
        if (!layout || !static_cast<::plume::D3D12PipelineLayout*>(layout.get())->rootSignature) return nullptr;
        backend.d3d12->layouts.emplace_back(sets, layout);
        return layout;
    }
#endif
    if (layout != nullptr && static_cast<::plume::VulkanPipelineLayout*>(layout.get())->vk == VK_NULL_HANDLE) {
        return nullptr;
    }
    return layout;
}

Result<std::shared_ptr<BindingSet>> MakeBindingSet(const std::shared_ptr<Backend::Impl>& backend,
                                                   const BindingSetDesc& desc, bool buffers_only) {
    std::vector<::plume::RenderDescriptorRange> ranges;
    auto impl = std::make_unique<BindingSet::Impl>();
    for (size_t i = 0; i < desc.slots.size(); ++i) {
        const BindingSlot& slot = desc.slots[i];
        if (buffers_only && slot.type != BindingType::UniformBuffer && slot.type != BindingType::StorageBuffer &&
            slot.type != BindingType::UniformBufferDynamic) {
            return Error{fmt::format("binding {} is not a buffer: binding sets of images, samplers and texel buffers "
                                     "are the targets module's",
                                     slot.binding)};
        }
        for (size_t j = 0; j < i; ++j) {
            if (desc.slots[j].binding == slot.binding) {
                return Error{fmt::format("binding {} appears twice in the set", slot.binding)};
            }
        }
#ifdef C4U_D3D12_RHI
        if (backend->d3d12) {
            if (slot.type == BindingType::Sampler) {
                if (!impl->samplers) impl->samplers = std::make_shared<d3d12::SamplerSet>();
                impl->descriptor_indices.push_back(static_cast<u32>(impl->samplers->descriptors.size()));
                D3D12_SAMPLER_DESC sampler{};
                sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
                sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
                sampler.MaxAnisotropy = 1;
                sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
                sampler.MaxLOD = D3D12_FLOAT32_MAX;
                impl->samplers->descriptors.push_back(sampler);
                continue;
            }
            impl->descriptor_indices.push_back(static_cast<u32>(ranges.size()));
            if (slot.type == BindingType::UniformBufferDynamic) continue;
        }
#endif
        ranges.emplace_back(ToRangeType(*backend, slot), slot.binding, 1u);
    }
    if (desc.slots.empty()) {
        return Error{"a binding set has no slot"};
    }
    impl->backend = backend;
    impl->desc = desc;
    impl->set = backend->device_owner->createDescriptorSet(
        ::plume::RenderDescriptorSetDesc(ranges.data(), static_cast<uint32_t>(ranges.size())));
    if (!impl->set) return Error{"the binding set could not be made"};
#ifdef C4U_D3D12_RHI
    if (backend->d3d12) {
        const auto& set = *static_cast<::plume::D3D12DescriptorSet*>(impl->set.get());
        if (set.viewAllocation.count + set.samplerAllocation.count != ranges.size()) {
            return Error{"the D3D12 descriptor heap is full"};
        }
        impl->dynamic_slots = DynamicSlots(desc);
        if (!impl->dynamic_slots.empty()) impl->dynamic_buffers.resize(desc.slots.size());
    } else
#endif
    if (static_cast<::plume::VulkanDescriptorSet*>(impl->set.get())->vk == VK_NULL_HANDLE) {
        return Error{"the binding set could not be made"};
    }
    return std::make_shared<BindingSet>(std::move(impl));
}

} // namespace core

// ---- BindingSet ----------------------------------------------------------------------------------

BindingSet::BindingSet(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
BindingSet::~BindingSet() = default;

const BindingSetDesc& BindingSet::Desc() const {
    return impl_->desc;
}

namespace {

#ifdef C4U_D3D12_RHI
Result<void> SetD3D12Buffer(BindingSet::Impl& bindings, u32 slot, const Buffer& buffer, u64 offset, u64 size) {
    using ::plume::D3D12DescriptorSet;
    const auto& metadata = bindings.desc.slots[slot];
    if (metadata.type == BindingType::UniformBufferDynamic) {
        bindings.dynamic_buffers[slot] = {&buffer, offset, size};
        ++bindings.d3d12_binding_revision;
        return {};
    }
    auto& set = *static_cast<D3D12DescriptorSet*>(bindings.set.get());
    const auto& native = *static_cast<const ::plume::D3D12Buffer*>(buffer.impl().buffer.get());
    const u32 index = bindings.descriptor_indices[slot];
    if (metadata.type == BindingType::UniformBuffer) {
        constexpr u64 alignment = D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT;
        const auto aligned_size = static_cast<UINT>((size + alignment - 1) & ~(alignment - 1));
        const D3D12_CONSTANT_BUFFER_VIEW_DESC view{native.d3d->GetGPUVirtualAddress() + offset, aligned_size};
        const auto cpu = set.device->viewHeapAllocator->getCPUHandleAt(set.viewAllocation.offset + set.descriptorHeapIndices[index]);
        set.device->d3d->CreateConstantBufferView(&view, cpu);
    } else if ((size & 3) != 0) {
        return Error{"D3D12 byte-address buffers require a whole number of 32-bit words"};
    } else if (metadata.read_only) {
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = DXGI_FORMAT_R32_TYPELESS;
        view.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
        view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Buffer = {offset / 4, static_cast<u32>(size / 4), 0, D3D12_BUFFER_SRV_FLAG_RAW};
        set.setSRV(index, native.d3d, &view);
    } else {
        if (buffer.GetHeap() != Heap::Device) return Error{"a writable D3D12 buffer must be on the device heap"};
        D3D12_UNORDERED_ACCESS_VIEW_DESC view{};
        view.Format = DXGI_FORMAT_R32_TYPELESS;
        view.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
        view.Buffer = {offset / 4, static_cast<u32>(size / 4), 0, 0, D3D12_BUFFER_UAV_FLAG_RAW};
        set.setUAV(index, native.d3d, &view);
    }
    return {};
}
#endif

Result<void> SetBufferSlot(BindingSet::Impl& set, u32 binding, BindingType type, const Buffer& buffer, u64 offset,
                           u64 size) {
    int slot_index = -1;
    for (size_t i = 0; i < set.desc.slots.size(); ++i) {
        if (set.desc.slots[i].binding == binding) {
            slot_index = static_cast<int>(i);
        }
    }
    if (slot_index < 0) {
        return Error{fmt::format("the set has no binding {}", binding)};
    }
    const bool dynamic = type == BindingType::UniformBuffer && set.desc.slots[slot_index].type == BindingType::UniformBufferDynamic;
    if (set.desc.slots[slot_index].type != type && !dynamic) {
        return Error{fmt::format("binding {} is not a {} buffer", binding,
                                 type == BindingType::UniformBuffer ? "uniform" : "storage")};
    }
    const BufferUsage needed = type == BindingType::UniformBuffer ? BufferUsage::Uniform : BufferUsage::Storage;
    if (!HasUsage(buffer.Usage(), needed)) {
        return Error{fmt::format("binding {}: the buffer was made without {} usage", binding,
                                 type == BindingType::UniformBuffer ? "Uniform" : "Storage")};
    }
    const Capabilities& caps = set.backend->caps;
    const u64 alignment = type == BindingType::UniformBuffer ? caps.uniform_buffer_offset_alignment
                                                             : caps.storage_buffer_offset_alignment;
    const u64 max_range =
        type == BindingType::UniformBuffer ? caps.max_uniform_buffer_range : caps.max_storage_buffer_range;
    if (alignment > 0 && offset % alignment != 0) {
        return Error{fmt::format("binding {}: offset {} is not a multiple of the device's alignment {}", binding,
                                 offset, alignment)};
    }
    if (size == 0 || offset > buffer.Size() || size > buffer.Size() - offset) {
        return Error{fmt::format("binding {}: range [{}, {}) is outside the buffer of {} bytes", binding, offset,
                                 offset + size, buffer.Size())};
    }
    if (size > max_range) {
        return Error{fmt::format("binding {}: range {} is above the device's limit {}", binding, size, max_range)};
    }
    if (offset > 0xFFFFFFFFull) {
        return Error{fmt::format("binding {}: offset {} does not fit the binding call (4 GiB)", binding, offset)};
    }
#ifdef C4U_D3D12_RHI
    if (set.backend->d3d12) return SetD3D12Buffer(set, static_cast<u32>(slot_index), buffer, offset, size);
#endif
    // The vendored backend binds at an offset through a structured view of stride 1 (rhi.md, "Binding a
    // buffer at an offset").
    const ::plume::RenderBufferStructuredView view(1, static_cast<uint32_t>(offset));
    set.set->setBuffer(static_cast<uint32_t>(slot_index), buffer.impl().buffer.get(), size, &view);
    return Result<void>{};
}

} // namespace

Result<void> BindingSet::SetUniformBuffer(u32 binding, const Buffer& buffer, u64 offset, u64 size) {
    return SetBufferSlot(*impl_, binding, BindingType::UniformBuffer, buffer, offset, size);
}

Result<void> BindingSet::SetStorageBuffer(u32 binding, const Buffer& buffer, u64 offset, u64 size) {
    return SetBufferSlot(*impl_, binding, BindingType::StorageBuffer, buffer, offset, size);
}

Result<std::shared_ptr<BindingSet>> Backend::CreateBindingSet(const BindingSetDesc& desc) {
    return core::MakeBindingSet(impl_, desc, true);
}

// ---- Pipelines -----------------------------------------------------------------------------------

Pipeline::Pipeline(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Pipeline::~Pipeline() = default;

bool Pipeline::IsCompute() const {
    return impl_->compute;
}

namespace {

// What the driver returned when it refused a shader module or a pipeline (plume patch 22), for the error: its name where
// it is one a refusal gives, and its number (empty: no result, the object was not made for another reason).
std::string Refusal(VkResult result) {
    if (result == VK_SUCCESS) return std::string();
    const char* name = result == VK_ERROR_OUT_OF_HOST_MEMORY      ? "VK_ERROR_OUT_OF_HOST_MEMORY"
                       : result == VK_ERROR_OUT_OF_DEVICE_MEMORY  ? "VK_ERROR_OUT_OF_DEVICE_MEMORY"
                       : result == VK_ERROR_INITIALIZATION_FAILED ? "VK_ERROR_INITIALIZATION_FAILED"
                       : result == VK_ERROR_DEVICE_LOST           ? "VK_ERROR_DEVICE_LOST"
                       : result == VK_ERROR_UNKNOWN               ? "VK_ERROR_UNKNOWN"
                       : result == VK_ERROR_INVALID_SHADER_NV     ? "VK_ERROR_INVALID_SHADER_NV"
                       : result == VK_PIPELINE_COMPILE_REQUIRED   ? "VK_PIPELINE_COMPILE_REQUIRED"
                                                                  : "VkResult";
    return fmt::format(": {} ({})", name, static_cast<int>(result));
}

enum class ShaderKind { Vertex, Fragment, Geometry, Compute };

std::unique_ptr<::plume::RenderShader> MakeShader(Backend::Impl& backend, const ShaderCode& code, ShaderKind stage,
                                                 std::span<const SpecConstant> specialization, std::string* error) {
    constexpr const char* names[]{"vertex", "fragment", "geometry", "compute"};
    const char* what = names[static_cast<unsigned>(stage)];
    if (code.spirv.empty() || code.spirv[0] != 0x07230203u) {
        *error = fmt::format("the {} shader is not SPIR-V (empty, or no magic number)", what);
        return nullptr;
    }
#ifdef C4U_D3D12_RHI
    if (backend.d3d12) {
#ifdef C4U_D3D12_SHADER_COMPILER
        if (backend.d3d12->shaders) {
            using DxStage = d3d12::ShaderStage;
            constexpr DxStage stages[]{DxStage::Vertex, DxStage::Fragment, DxStage::Geometry, DxStage::Compute};
            const auto dxil = backend.d3d12->shaders->Compile(code, stages[static_cast<unsigned>(stage)], specialization);
            if (!dxil.ok()) {
                *error = fmt::format("the {} shader could not be compiled to DXIL: {}", what, dxil.error());
                return nullptr;
            }
            auto shader = backend.device_owner->createShader(dxil->data(), dxil->size(), "main",
                                                             ::plume::RenderShaderFormat::DXIL);
            if (!shader) *error = fmt::format("the {} DXIL shader could not be created", what);
            return shader;
        }
#endif
        *error = "D3D12 shader compilation is unavailable";
        return nullptr;
    }
#endif
    (void)specialization;
    std::unique_ptr<::plume::RenderShader> shader = backend.device_owner->createShader(
        code.spirv.data(), code.spirv.size_bytes(), code.entry.c_str(), ::plume::RenderShaderFormat::SPIRV);
    if (shader == nullptr || static_cast<::plume::VulkanShader*>(shader.get())->vk == VK_NULL_HANDLE) {
        *error = fmt::format("the {} shader module could not be made{}", what,
                             shader != nullptr ? Refusal(static_cast<::plume::VulkanShader*>(shader.get())->result)
                                               : std::string());
        return nullptr;
    }
    return shader;
}

template <typename VulkanPipeline, typename D3D12Pipeline>
std::string PipelineError(const Backend::Impl& backend, const ::plume::RenderPipeline* pipeline,
                          std::string_view kind) {
    const auto failure = [&] { return fmt::format("the {} pipeline could not be made", kind); };
    if (!pipeline) return failure();
#ifdef C4U_D3D12_RHI
    if (backend.d3d12) {
        return static_cast<const D3D12Pipeline*>(pipeline)->d3d ? std::string{} : failure();
    }
#else
    (void)backend;
#endif
    const auto& vk = *static_cast<const VulkanPipeline*>(pipeline);
    return vk.vk != VK_NULL_HANDLE ? std::string{} : failure() + Refusal(vk.result);
}

#ifdef C4U_D3D12_RHI
using DxGraphicsPipeline = ::plume::D3D12GraphicsPipeline;
using DxComputePipeline = ::plume::D3D12ComputePipeline;

void FillDynamicRootBases(Pipeline::Impl& pipeline) {
    u32 base = 0;
    for (const auto& set : pipeline.sets) {
        pipeline.dynamic_root_base.push_back(base);
        base += static_cast<u32>(std::ranges::count(set.slots, BindingType::UniformBufferDynamic, &BindingSlot::type));
    }
}
#else
using DxGraphicsPipeline = void;
using DxComputePipeline = void;
#endif

} // namespace

Result<std::shared_ptr<Pipeline>> Backend::CreateGraphicsPipeline(const GraphicsPipelineDesc& desc) {
    Backend::Impl& backend = *impl_;
    const Capabilities& caps = backend.caps;
    const std::string where = fmt::format("pipeline \"{}\": ", desc.name);

    if (desc.topology == Topology::TriangleFan && !caps.triangle_fans) {
        return Error{where + "triangle fans are not available on this device (or masked): rewrite them as lists"};
    }
    if (desc.state.logic_op_enabled && !caps.logic_op) {
        return Error{where +
                     "hardware logic ops are not available on this device (or masked): emulate them in the shader"};
    }
    if (desc.state.logic_op_enabled && desc.state.blend_enabled) {
        return Error{where + "a logic op and blending are exclusive"};
    }
    if (!desc.geometry.spirv.empty() && !caps.geometry_shader) {
        return Error{where + "geometry shaders are not available on this device"};
    }
    if (Result<void> checked = core::CheckSpecialization(desc.specialization); !checked.ok()) {
        return Error{where + checked.error()};
    }
    if (desc.vertex_layout.bindings.size() > kMaxVertexBindings ||
        desc.vertex_layout.attributes.size() > kMaxVertexAttributes) {
        return Error{where + fmt::format("{} vertex bindings and {} attributes: the limits are {} and {}",
                                         desc.vertex_layout.bindings.size(), desc.vertex_layout.attributes.size(),
                                         kMaxVertexBindings, kMaxVertexAttributes)};
    }
    for (const VertexBinding& binding : desc.vertex_layout.bindings) {
        if (binding.binding >= kMaxVertexBindings) {
            return Error{where + fmt::format("vertex binding {} is above the limit", binding.binding)};
        }
        if (caps.stride_alignment > 1 && binding.stride % caps.stride_alignment != 0) {
            return Error{where + fmt::format("the stride {} of vertex binding {} is not a multiple of the device's {}",
                                             binding.stride, binding.binding, caps.stride_alignment)};
        }
    }
    for (const VertexAttribute& attribute : desc.vertex_layout.attributes) {
        bool declared = false;
        for (const VertexBinding& binding : desc.vertex_layout.bindings) {
            declared = declared || binding.binding == attribute.binding;
        }
        if (!declared) {
            return Error{where + fmt::format("attribute {} uses vertex binding {}, which the layout does not declare",
                                             attribute.location, attribute.binding)};
        }
    }
    if (desc.color_format != Format::Undefined && core::IsDepthFormat(desc.color_format)) {
        return Error{where + "the colour format is a depth format"};
    }
    if (desc.depth_format != Format::Undefined && !core::IsDepthFormat(desc.depth_format)) {
        return Error{where + "the depth format is not a depth format"};
    }

    std::string failure;
    auto vertex = MakeShader(backend, desc.vertex, ShaderKind::Vertex, desc.specialization, &failure);
    if (vertex == nullptr) {
        return Error{where + failure};
    }
    std::unique_ptr<::plume::RenderShader> fragment;
    if (!desc.fragment.spirv.empty()) {
        fragment = MakeShader(backend, desc.fragment, ShaderKind::Fragment, desc.specialization, &failure);
        if (fragment == nullptr) {
            return Error{where + failure};
        }
    }
    std::unique_ptr<::plume::RenderShader> geometry;
    if (!desc.geometry.spirv.empty()) {
        geometry = MakeShader(backend, desc.geometry, ShaderKind::Geometry, desc.specialization, &failure);
        if (geometry == nullptr) {
            return Error{where + failure};
        }
    }

    auto impl = std::make_unique<Pipeline::Impl>();
    impl->backend = impl_->shared_from_this();
    impl->sets = desc.sets;
#ifdef C4U_D3D12_RHI
    if (backend.d3d12) FillDynamicRootBases(*impl);
#endif
    impl->layout = core::MakePipelineLayout(backend, desc.sets);
    if (impl->layout == nullptr) {
        return Error{where + "the pipeline layout could not be made"};
    }

    core::PlumeGraphicsDesc plume_desc;
    if (Result<void> translated =
            core::ToPlume(desc, vertex.get(), fragment.get(), geometry.get(), impl->layout.get(), &plume_desc);
        !translated.ok()) {
        return Error{where + translated.error()};
    }
#ifdef C4U_D3D12_RHI
    if (backend.d3d12) {
        for (auto& element : plume_desc.elements) element.semanticName = "TEXCOORD";
        plume_desc.desc.specConstants = nullptr;
        plume_desc.desc.specConstantsCount = 0;
        plume_desc.desc.stencilReadMask = desc.stencil_read_mask;
        plume_desc.desc.stencilWriteMask = desc.stencil_write_mask;
    }
#endif
    impl->pipeline = backend.device_owner->createGraphicsPipeline(plume_desc.desc);
    failure = PipelineError<::plume::VulkanGraphicsPipeline, DxGraphicsPipeline>(backend, impl->pipeline.get(), "graphics");
    if (!failure.empty()) {
        return Error{where + failure};
    }
    if (!desc.name.empty()) {
        impl->pipeline->setName(desc.name);
    }
    return std::make_shared<Pipeline>(std::move(impl));
}

Result<std::shared_ptr<Pipeline>> Backend::CreateComputePipeline(const ComputePipelineDesc& desc) {
    Backend::Impl& backend = *impl_;
    const std::string where = fmt::format("compute pipeline \"{}\": ", desc.name);
    std::string failure;
    auto shader = MakeShader(backend, desc.shader, ShaderKind::Compute, {}, &failure);
    if (shader == nullptr) {
        return Error{where + failure};
    }
    auto impl = std::make_unique<Pipeline::Impl>();
    impl->backend = impl_->shared_from_this();
    impl->compute = true;
    impl->sets = desc.sets;
#ifdef C4U_D3D12_RHI
    if (backend.d3d12) FillDynamicRootBases(*impl);
#endif
    impl->layout = core::MakePipelineLayout(backend, desc.sets);
    if (impl->layout == nullptr) {
        return Error{where + "the pipeline layout could not be made"};
    }
    // The thread group size is in the SPIR-V; the vendored backend only wants it non-zero.
    ::plume::RenderComputePipelineDesc plume_desc(impl->layout.get(), shader.get(), 1, 1, 1);
    impl->pipeline = backend.device_owner->createComputePipeline(plume_desc);
    failure = PipelineError<::plume::VulkanComputePipeline, DxComputePipeline>(backend, impl->pipeline.get(), "compute");
    if (!failure.empty()) {
        return Error{where + failure};
    }
    if (!desc.name.empty()) {
        impl->pipeline->setName(desc.name);
    }
    return std::make_shared<Pipeline>(std::move(impl));
}

} // namespace mh4n::gpu::rhi
