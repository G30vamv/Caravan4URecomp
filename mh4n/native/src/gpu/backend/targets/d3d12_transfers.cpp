// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors
#include "gpu/backend/targets/impl.h"

#include <algorithm>
#include <cstring>

namespace mh4n::gpu::rhi {
namespace {

using ::plume::D3D12Buffer;

void TransitionBuffer(ID3D12GraphicsCommandList& list, const D3D12Buffer& buffer,
                      D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    if (from == to) return;
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {buffer.d3d, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
    list.ResourceBarrier(1, &barrier);
}

std::shared_ptr<Buffer> MakeScratch(Recorder::Impl& recorder, Heap heap, u64 bytes) {
    Backend backend(recorder.backend);
    auto& targets = Data(*recorder.backend);
    const auto completed = backend.CompletedValue();
    {
        std::lock_guard lock(targets.staging_mutex);
        std::erase_if(targets.staging_pending, [completed](const auto& entry) { return entry.first <= completed; });
    }
    auto made = backend.CreateBuffer({bytes, heap, BufferUsage::Transfer, "D3D12 texture transfer"});
    if (!made.ok()) return {};
    Data(recorder).staging.push_back(*made);
    return std::move(*made);
}

void CopyBufferRows(ID3D12GraphicsCommandList& list, const D3D12Buffer& src, u64 src_offset, u64 src_pitch,
                    const D3D12Buffer& dst, u64 dst_offset, u64 dst_pitch, u64 row_bytes, u32 rows) {
    const auto source = src.desc.heapType == ::plume::RenderHeapType::UPLOAD ? src.resourceStates
                                                                           : D3D12_RESOURCE_STATE_COPY_SOURCE;
    TransitionBuffer(list, src, src.resourceStates, source);
    TransitionBuffer(list, dst, dst.resourceStates, D3D12_RESOURCE_STATE_COPY_DEST);
    for (u32 row = 0; row < rows; ++row) {
        list.CopyBufferRegion(dst.d3d, dst_offset + row * dst_pitch, src.d3d, src_offset + row * src_pitch, row_bytes);
    }
    TransitionBuffer(list, dst, D3D12_RESOURCE_STATE_COPY_DEST, dst.resourceStates);
    TransitionBuffer(list, src, source, src.resourceStates);
}

} // namespace

bool CopyD3D12Images(Recorder::Impl& recorder, Image::Impl& src, Image::Impl& dst,
                     std::span<const ImageCopyRegion> regions) {
    if (regions.empty()) return true;
    auto& source = *static_cast<::plume::D3D12Texture*>(src.texture.get());
    auto& destination = *static_cast<::plume::D3D12Texture*>(dst.texture.get());
    auto& list = *static_cast<::plume::D3D12CommandList*>(recorder.list.get())->d3d;
    const bool same = &src == &dst;
    const bool depth = targets::IsDepth(src);
    const u32 planes = targets::HasStencil(src) ? 2 : 1;
    for (const auto& region : regions) {
        if (region.src_mip >= src.mip_levels || region.dst_mip >= dst.mip_levels ||
            region.src_layer >= src.layers || region.dst_layer >= dst.layers) return false;
        const u32 sw = std::max(1u, src.width >> region.src_mip), sh = std::max(1u, src.height >> region.src_mip);
        const u32 dw = std::max(1u, dst.width >> region.dst_mip), dh = std::max(1u, dst.height >> region.dst_mip);
        if (region.src_x > sw || region.src_y > sh || region.dst_x > dw || region.dst_y > dh ||
            region.width > std::min(sw - region.src_x, dw - region.dst_x) ||
            region.height > std::min(sh - region.src_y, dh - region.dst_y)) return false;
        if (!region.width || !region.height) continue;
        if (depth && (region.src_x || region.src_y || region.dst_x || region.dst_y || region.width != sw ||
                      region.width != dw || region.height != sh || region.height != dh)) return false;
        const D3D12_BOX box{region.src_x, region.src_y, 0, region.src_x + region.width, region.src_y + region.height, 1};
        for (u32 plane = 0; plane < planes; ++plane) {
            D3D12_TEXTURE_COPY_LOCATION from{}, to{};
            from.pResource = source.d3d;
            to.pResource = destination.d3d;
            from.Type = to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            from.SubresourceIndex = region.src_mip + src.mip_levels * (region.src_layer + plane * src.layers);
            to.SubresourceIndex = region.dst_mip + dst.mip_levels * (region.dst_layer + plane * dst.layers);
            D3D12_RESOURCE_BARRIER barriers[2]{};
            if (same) {
                if (from.SubresourceIndex == to.SubresourceIndex) return false;
                barriers[0].Type = barriers[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                barriers[0].Transition = {source.d3d, from.SubresourceIndex, source.resourceStates, D3D12_RESOURCE_STATE_COPY_SOURCE};
                barriers[1].Transition = {destination.d3d, to.SubresourceIndex, destination.resourceStates, D3D12_RESOURCE_STATE_COPY_DEST};
                list.ResourceBarrier(2, barriers);
            }
            list.CopyTextureRegion(&to, region.dst_x, region.dst_y, 0, &from, depth ? nullptr : &box);
            if (same) {
                for (auto& barrier : barriers) std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
                list.ResourceBarrier(2, barriers);
            }
        }
    }
    return true;
}

bool ClearD3D12Image(Recorder::Impl& recorder, Image::Impl& image, const ClearValue& value, u32 mip, u32 layer) {
    const bool depth = targets::IsDepth(image);
    if (!depth && (image.plume_flags & ::plume::RenderTextureFlag::RENDER_TARGET) == 0) return false;
    const auto* texture = static_cast<const ::plume::D3D12Texture*>(image.texture.get());
    std::unique_ptr<::plume::RenderFramebuffer> temporary;
    ::plume::RenderFramebuffer* framebuffer = nullptr;
    if (image.mip_levels == 1 && image.layers == 1) {
        framebuffer = targets::GetFramebuffer(*recorder.backend, depth ? nullptr : &image, depth ? &image : nullptr);
    } else {
        auto desc = ::plume::RenderTextureViewDesc::Texture2D(texture->desc.format);
        desc.mipLevels = desc.arraySize = 1;
        desc.mipSlice = mip;
        desc.arrayIndex = layer;
        const auto view = texture->createTextureView(desc);
        const ::plume::RenderTextureView* attachment_view = view.get();
        ::plume::RenderFramebufferDesc target;
        if (depth) {
            target.depthAttachmentView = attachment_view;
        } else {
            target.colorAttachmentViews = &attachment_view;
            target.colorAttachmentsCount = 1;
        }
        temporary = recorder.backend->device_owner->createFramebuffer(target);
        framebuffer = temporary.get();
    }
    if (!framebuffer) return false;
    auto& native = *static_cast<::plume::D3D12Framebuffer*>(framebuffer);
    auto& list = *static_cast<::plume::D3D12CommandList*>(recorder.list.get())->d3d;
    if (depth) {
        if (!native.depthHandle.ptr) return false;
        auto flags = D3D12_CLEAR_FLAG_DEPTH;
        if (targets::HasStencil(image)) flags |= D3D12_CLEAR_FLAG_STENCIL;
        list.ClearDepthStencilView(native.depthHandle, flags, value.depth, value.stencil, 0, nullptr);
    } else {
        if (native.colorHandles.empty()) return false;
        list.ClearRenderTargetView(native.colorHandles.front(), value.color.data(), 0, nullptr);
    }
    return true;
}

bool CopyD3D12ColorBufferImage(Recorder::Impl& recorder, const Buffer& buffer, Image::Impl& image,
                              const BufferImageRegion& region, bool to_image) {
    if (region.aspect != ImageAspect::Color || core::IsDepthFormat(image.format)) return false;
    auto& texture = *static_cast<::plume::D3D12Texture*>(image.texture.get());
    auto& src_dst = *static_cast<D3D12Buffer*>(buffer.impl().buffer.get());
    auto& commands = *static_cast<::plume::D3D12CommandList*>(recorder.list.get())->d3d;
    const auto& rect = region.image_rect;
    if (rect.x < 0 || rect.y < 0 || !rect.width || !rect.height ||
        static_cast<u64>(rect.x) + rect.width > std::max(1u, image.width >> region.mip_level) ||
        static_cast<u64>(rect.y) + rect.height > std::max(1u, image.height >> region.mip_level)) return false;

    auto desc = texture.d3d->GetDesc();
    desc.Width = rect.width;
    desc.Height = rect.height;
    desc.MipLevels = desc.DepthOrArraySize = 1;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT rows = 0;
    UINT64 row_bytes = 0, size = 0;
    recorder.backend->d3d12->device->d3d->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, &rows, &row_bytes, &size);
    const u64 tight_size = row_bytes * rows;
    if (size == UINT64_MAX || region.buffer_offset > buffer.Size() || tight_size > buffer.Size() - region.buffer_offset) {
        return false;
    }

    D3D12Buffer* transfer = &src_dst;
    std::shared_ptr<Buffer> scratch;
    const u64 pitch = footprint.Footprint.RowPitch;
    const auto texel = targets::TexelBytes(image.format);
    const auto element_bytes = texel ? texel : row_bytes / ((rect.width + 3) / 4);
    if (recorder.backend->d3d12->unrestricted_texture_copy && element_bytes && region.buffer_offset % element_bytes == 0) {
        footprint.Offset = region.buffer_offset;
        footprint.Footprint.RowPitch = static_cast<UINT>(row_bytes);
    } else if (region.buffer_offset % D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT == 0 && (rows == 1 || row_bytes == pitch) &&
        size <= buffer.Size() - region.buffer_offset) {
        footprint.Offset = region.buffer_offset;
    } else {
        const bool mapped_upload = to_image && buffer.GetHeap() == Heap::Upload;
        scratch = MakeScratch(recorder, mapped_upload ? Heap::Upload : Heap::Device, size);
        if (!scratch) return false;
        transfer = static_cast<D3D12Buffer*>(scratch->impl().buffer.get());
        if (mapped_upload) {
            const auto* input = buffer.Mapped().data() + region.buffer_offset;
            auto* output = scratch->Mapped().data();
            for (u32 row = 0; row < rows; ++row) {
                std::memcpy(output + row * pitch, input + row * row_bytes, static_cast<size_t>(row_bytes));
            }
        } else if (to_image) {
            CopyBufferRows(commands, src_dst, region.buffer_offset, row_bytes, *transfer, 0, pitch, row_bytes, rows);
        }
    }

    D3D12_TEXTURE_COPY_LOCATION buffer_loc{};
    buffer_loc.pResource = transfer->d3d;
    buffer_loc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    buffer_loc.PlacedFootprint = footprint;
    D3D12_TEXTURE_COPY_LOCATION image_loc{};
    image_loc.pResource = texture.d3d;
    image_loc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    image_loc.SubresourceIndex = region.mip_level + region.layer * image.mip_levels;
    const auto transfer_state = to_image
        ? (transfer->desc.heapType == ::plume::RenderHeapType::UPLOAD ? transfer->resourceStates
                                                                    : D3D12_RESOURCE_STATE_COPY_SOURCE)
        : D3D12_RESOURCE_STATE_COPY_DEST;
    TransitionBuffer(commands, *transfer, transfer->resourceStates, transfer_state);
    if (to_image) {
        commands.CopyTextureRegion(&image_loc, rect.x, rect.y, 0, &buffer_loc, nullptr);
    } else {
        const D3D12_BOX box{static_cast<UINT>(rect.x), static_cast<UINT>(rect.y), 0,
                            static_cast<UINT>(rect.x) + rect.width, static_cast<UINT>(rect.y) + rect.height, 1};
        commands.CopyTextureRegion(&buffer_loc, 0, 0, 0, &image_loc, &box);
    }
    TransitionBuffer(commands, *transfer, transfer_state, transfer->resourceStates);
    if (scratch && !to_image) {
        CopyBufferRows(commands, *transfer, 0, pitch, src_dst, region.buffer_offset, row_bytes, row_bytes, rows);
    }
    return true;
}

} // namespace mh4n::gpu::rhi
