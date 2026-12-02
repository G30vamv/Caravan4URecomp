// The image operations of Recorder (N2-27): copies, clears, blits, buffer<->image copies, passes with
// attachments, the feedback copy and the swapchain image's way to presentation. Every operation ends the open
// pass (the module's, through targets::Settle), takes the images it touches through the owner rule
// (targets::Acquire), moves them with plume's barrier call and puts them back to GENERAL.
#include <algorithm>

#include <fmt/format.h>

#include "gpu/backend/targets/impl.h"
#include "gpu/backend/targets/upload.h"
#ifdef C4U_D3D12_RHI
#include "gpu/backend/d3d12_access.h"
#endif

namespace mh4n::gpu::rhi {

namespace {

using ::plume::RenderTextureLayout;
using namespace targets;

VkImageAspectFlags AspectFor(ImageAspect aspect) {
    switch (aspect) {
    case ImageAspect::Color: return VK_IMAGE_ASPECT_COLOR_BIT;
    case ImageAspect::Depth: return VK_IMAGE_ASPECT_DEPTH_BIT;
    case ImageAspect::Stencil: return VK_IMAGE_ASPECT_STENCIL_BIT;
    }
    return VK_IMAGE_ASPECT_COLOR_BIT;
}

bool IsIntegerFormat(Format f) {
    switch (f) {
    case Format::R32Uint: case Format::R8Uint: case Format::R8Sint: case Format::Rg8Uint: case Format::Rg8Sint:
    case Format::Rgba8Uint: case Format::Rgba8Sint: case Format::R16Uint: case Format::R16Sint: case Format::Rg16Sint:
    case Format::Rgba16Sint: return true;
    default: return false;
    }
}

void CheckMip(const Image::Impl& image, u32 mip, u32 layer) {
    RHI_TARGETS_REQUIRE(mip < image.mip_levels && layer < image.layers, "mip {} / layer {} outside the image", mip, layer);
    (void)image; (void)mip; (void)layer;
}

} // namespace

// ---- Copies ---------------------------------------------------------------------------------------

void Recorder::CopyImage(const Image& src, Image& dst, std::span<const ImageCopyRegion> regions) {
    Impl& r = *impl_;
    Image::Impl& s = src.impl();
    Image::Impl& d = dst.impl();
    Settle(r);
    Acquire(r, s);
    if (&s != &d) Acquire(r, d);
    RHI_TARGETS_REQUIRE(s.format == d.format, "CopyImage needs two images of one format");
    const bool same = &s == &d;
    if (same) {
        Transition(r, s, RenderTextureLayout::GENERAL);
    } else {
        Transition(r, s, RenderTextureLayout::COPY_SOURCE);
        Transition(r, d, RenderTextureLayout::COPY_DEST);
    }
#ifdef C4U_D3D12_RHI
    if (r.backend->d3d12) {
        MH4N_ASSERT(CopyD3D12Images(r, s, d, regions), "D3D12 image copy failed");
        return;
    }
#endif
    std::vector<VkImageCopy> copies;
    for (const ImageCopyRegion& region : regions) {
        CheckMip(s, region.src_mip, region.src_layer);
        CheckMip(d, region.dst_mip, region.dst_layer);
        VkImageCopy copy = {};
        copy.srcSubresource = {AspectOf(s), region.src_mip, region.src_layer, 1};
        copy.dstSubresource = {AspectOf(d), region.dst_mip, region.dst_layer, 1};
        copy.srcOffset = {static_cast<s32>(region.src_x), static_cast<s32>(region.src_y), 0};
        copy.dstOffset = {static_cast<s32>(region.dst_x), static_cast<s32>(region.dst_y), 0};
        copy.extent = {region.width, region.height, 1};
        copies.push_back(copy);
    }
    if (!copies.empty()) {
        vkCmdCopyImage(r.vulkan_list()->vk, s.vulkan()->vk, same ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       d.vulkan()->vk, same ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       static_cast<u32>(copies.size()), copies.data());
    }
    Transition(r, s, RenderTextureLayout::GENERAL);
    if (!same) Transition(r, d, RenderTextureLayout::GENERAL);
}

void Recorder::CopyImages(std::span<const ImageCopyJob> jobs) {
    Impl& r = *impl_;
#ifdef C4U_D3D12_RHI
    if (r.backend->d3d12) {
        for (const auto& job : jobs) CopyImage(*job.src, *job.dst, job.regions);
        return;
    }
#endif
    Settle(r);
    std::vector<Image::Impl*> images;
    for (const ImageCopyJob& job : jobs) {
        Image::Impl& s = job.src->impl();
        Image::Impl& d = job.dst->impl();
        RHI_TARGETS_REQUIRE(&s != &d && s.format == d.format, "CopyImages needs two images of one format in each copy");
        for (Image::Impl* image : {&s, &d}) {
            if (std::find(images.begin(), images.end(), image) == images.end()) {
                Acquire(r, *image);
                images.push_back(image);
            }
        }
    }
    // Every earlier write of them visible to the copies, every copy visible to what follows: one barrier on each side.
    TransitionAll(r, images, RenderTextureLayout::GENERAL);
    std::vector<VkImageCopy> copies;
    for (const ImageCopyJob& job : jobs) {
        Image::Impl& s = job.src->impl();
        Image::Impl& d = job.dst->impl();
        copies.clear();
        for (const ImageCopyRegion& region : job.regions) {
            CheckMip(s, region.src_mip, region.src_layer);
            CheckMip(d, region.dst_mip, region.dst_layer);
            VkImageCopy copy = {};
            copy.srcSubresource = {AspectOf(s), region.src_mip, region.src_layer, 1};
            copy.dstSubresource = {AspectOf(d), region.dst_mip, region.dst_layer, 1};
            copy.srcOffset = {static_cast<s32>(region.src_x), static_cast<s32>(region.src_y), 0};
            copy.dstOffset = {static_cast<s32>(region.dst_x), static_cast<s32>(region.dst_y), 0};
            copy.extent = {region.width, region.height, 1};
            copies.push_back(copy);
        }
        if (!copies.empty()) {
            vkCmdCopyImage(r.vulkan_list()->vk, s.vulkan()->vk, VK_IMAGE_LAYOUT_GENERAL, d.vulkan()->vk, VK_IMAGE_LAYOUT_GENERAL,
                           static_cast<u32>(copies.size()), copies.data());
        }
    }
    TransitionAll(r, images, RenderTextureLayout::GENERAL);
}

void Recorder::Blit(const Image& src, Image& dst, std::span<const ImageBlitRegion> regions, bool linear) {
    Impl& r = *impl_;
    Image::Impl& s = src.impl();
    Image::Impl& d = dst.impl();
    Settle(r);
    Acquire(r, s);
    if (&s != &d) Acquire(r, d);
    const bool same = &s == &d;
    RHI_TARGETS_REQUIRE(IsDepth(s) == IsDepth(d), "Blit between a colour and a depth image");
    if (same) {
        Transition(r, s, RenderTextureLayout::GENERAL);
    } else {
        Transition(r, s, RenderTextureLayout::COPY_SOURCE);
        Transition(r, d, RenderTextureLayout::COPY_DEST);
    }
    std::vector<VkImageBlit> blits;
    for (const ImageBlitRegion& region : regions) {
        CheckMip(s, region.src_mip, region.layer);
        CheckMip(d, region.dst_mip, region.layer);
        VkImageBlit blit = {};
        blit.srcSubresource = {AspectOf(s), region.src_mip, region.layer, 1};
        blit.dstSubresource = {AspectOf(d), region.dst_mip, region.layer, 1};
        blit.srcOffsets[0] = {region.src.x, region.src.y, 0};
        blit.srcOffsets[1] = {region.src.x + static_cast<s32>(region.src.width), region.src.y + static_cast<s32>(region.src.height), 1};
        blit.dstOffsets[0] = {region.dst.x, region.dst.y, 0};
        blit.dstOffsets[1] = {region.dst.x + static_cast<s32>(region.dst.width), region.dst.y + static_cast<s32>(region.dst.height), 1};
        blits.push_back(blit);
    }
    if (!blits.empty()) {
        // A depth-stencil blit is nearest only.
        const VkFilter filter = (linear && !IsDepth(s)) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
        vkCmdBlitImage(r.vulkan_list()->vk, s.vulkan()->vk, same ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       d.vulkan()->vk, same ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       static_cast<u32>(blits.size()), blits.data(), filter);
    }
    Transition(r, s, RenderTextureLayout::GENERAL);
    if (!same) Transition(r, d, RenderTextureLayout::GENERAL);
}

void Recorder::ClearImage(Image& image, const ClearValue& value, u32 mip_level, u32 layer) {
    Impl& r = *impl_;
    Image::Impl& img = image.impl();
    Settle(r);
    Acquire(r, img);
    CheckMip(img, mip_level, layer);
#ifdef C4U_D3D12_RHI
    if (r.backend->d3d12) {
        Transition(r, img, IsDepth(img) ? RenderTextureLayout::DEPTH_WRITE : RenderTextureLayout::COLOR_WRITE);
        MH4N_ASSERT(ClearD3D12Image(r, img, value, mip_level, layer), "D3D12 image clear failed");
        return;
    }
#endif
    Transition(r, img, RenderTextureLayout::COPY_DEST);
    VkImageSubresourceRange range = {AspectOf(img), mip_level, 1, layer, 1};
    VkCommandBuffer commands = r.vulkan_list()->vk;
    if (IsDepth(img)) {
        VkClearDepthStencilValue clear = {value.depth, value.stencil};
        vkCmdClearDepthStencilImage(commands, img.vulkan()->vk, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &clear, 1, &range);
    } else {
        VkClearColorValue clear = {};
        if (IsIntegerFormat(img.format)) {
            for (int i = 0; i < 4; ++i) clear.uint32[i] = static_cast<u32>(value.color[i]);
        } else {
            for (int i = 0; i < 4; ++i) clear.float32[i] = value.color[i];
        }
        vkCmdClearColorImage(commands, img.vulkan()->vk, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &clear, 1, &range);
    }
    Transition(r, img, RenderTextureLayout::GENERAL);
}

void Recorder::CopyBufferToImage(const Buffer& src, Image& dst, std::span<const BufferImageRegion> regions) {
    Impl& r = *impl_;
    Image::Impl& img = dst.impl();
    Settle(r);
    Acquire(r, img);
    RHI_TARGETS_REQUIRE(HasUsage(src.Usage(), BufferUsage::Transfer), "CopyBufferToImage needs a buffer with Transfer usage");
    Transition(r, img, RenderTextureLayout::COPY_DEST);
#ifdef C4U_D3D12_RHI
    if (r.backend->d3d12) {
        for (const auto& region : regions) {
            CheckMip(img, region.mip_level, region.layer);
            MH4N_ASSERT(CopyD3D12ColorBufferImage(r, src, img, region, true), "D3D12 image upload failed");
        }
        return;
    }
#endif
    std::vector<VkBufferImageCopy> copies;
    for (const BufferImageRegion& region : regions) {
        CheckMip(img, region.mip_level, region.layer);
        VkBufferImageCopy copy = {};
        copy.bufferOffset = region.buffer_offset;  // rows and slices tightly packed
        copy.imageSubresource = {AspectFor(region.aspect), region.mip_level, region.layer, 1};
        copy.imageOffset = {region.image_rect.x, region.image_rect.y, 0};
        copy.imageExtent = {region.image_rect.width, region.image_rect.height, 1};
        copies.push_back(copy);
    }
    if (!copies.empty()) {
        vkCmdCopyBufferToImage(r.vulkan_list()->vk, src.impl().vulkan()->vk, img.vulkan()->vk,
                               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, static_cast<u32>(copies.size()), copies.data());
    }
    Transition(r, img, RenderTextureLayout::GENERAL);
}

void Recorder::CopyImageToBuffer(const Image& src, Buffer& dst, std::span<const BufferImageRegion> regions, bool keep_general) {
    Impl& r = *impl_;
    Image::Impl& img = src.impl();
    Settle(r);
    Acquire(r, img);
    RHI_TARGETS_REQUIRE(HasUsage(dst.Usage(), BufferUsage::Transfer) && dst.GetHeap() != Heap::Upload,
                        "CopyImageToBuffer needs a Transfer buffer that is not in the Upload heap");
#ifdef C4U_D3D12_RHI
    if (r.backend->d3d12) {
        Transition(r, img, RenderTextureLayout::COPY_SOURCE);
        for (const auto& region : regions) {
            CheckMip(img, region.mip_level, region.layer);
            MH4N_ASSERT(CopyD3D12ColorBufferImage(r, dst, img, region, false), "D3D12 image readback failed");
        }
        Transition(r, img, RenderTextureLayout::GENERAL);
        return;
    }
#endif
    if (!keep_general) Transition(r, img, RenderTextureLayout::COPY_SOURCE);
    std::vector<VkBufferImageCopy> copies;
    for (const BufferImageRegion& region : regions) {
        CheckMip(img, region.mip_level, region.layer);
        VkBufferImageCopy copy = {};
        copy.bufferOffset = region.buffer_offset;
        copy.imageSubresource = {AspectFor(region.aspect), region.mip_level, region.layer, 1};
        copy.imageOffset = {region.image_rect.x, region.image_rect.y, 0};
        copy.imageExtent = {region.image_rect.width, region.image_rect.height, 1};
        copies.push_back(copy);
    }
    VkCommandBuffer commands = r.vulkan_list()->vk;
    if (!copies.empty()) {
        // The buffer's memory may be a reused one (a destroyed readback buffer's): what earlier submissions did to
        // it is ordered before this copy's writes (core's ReadBuffer does the same for its staging buffer).
        VkMemoryBarrier reuse = {};
        reuse.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
        reuse.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
        reuse.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &reuse, 0,
                             nullptr, 0, nullptr);
        const auto layout = keep_general ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        vkCmdCopyImageToBuffer(commands, img.vulkan()->vk, layout, dst.impl().vulkan()->vk,
                               static_cast<u32>(copies.size()), copies.data());
        // The copy's writes are visible to the host once the submission has completed (as ReadBuffer does it).
        VkMemoryBarrier host = {};
        host.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
        host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, nullptr, 0,
                             nullptr);
    }
    if (!keep_general) Transition(r, img, RenderTextureLayout::GENERAL);
}

// ---- Passes ---------------------------------------------------------------------------------------

namespace {

void ClearAttachments(Recorder::Impl& r, const TargetPass& pass, const TargetPassDesc& desc) {
    const ::plume::RenderRect rect(pass.area.x, pass.area.y, pass.area.x + static_cast<s32>(pass.area.width),
                                   pass.area.y + static_cast<s32>(pass.area.height));
    if (pass.color != nullptr && desc.color_load == LoadOp::Clear) {
        ::plume::RenderColor color;
        for (int i = 0; i < 4; ++i) color.rgba[i] = desc.clear_color[i];
        r.list->clearColor(0, color, &rect, 1);
    }
    if (pass.depth != nullptr && desc.depth_load == LoadOp::Clear) {
        r.list->clearDepthStencil(true, HasStencil(*pass.depth), desc.clear_depth, desc.clear_stencil, &rect, 1);
    }
}

}  // namespace

void Recorder::BeginTargetPass(const TargetPassDesc& desc) {
    Impl& r = *impl_;
    RecorderTargetsData& data = Data(r);
    Image::Impl* color = desc.color != nullptr ? &desc.color->impl() : nullptr;
    Image::Impl* depth = desc.depth != nullptr ? &desc.depth->impl() : nullptr;
    RHI_TARGETS_REQUIRE(color != nullptr || depth != nullptr, "BeginTargetPass needs an attachment (BeginPass is the pass with none)");
    RHI_TARGETS_REQUIRE(color == nullptr || (!IsDepth(*color) && (color->plume_flags & ::plume::RenderTextureFlag::RENDER_TARGET)),
                        "the colour attachment is not a colour target");
    RHI_TARGETS_REQUIRE(depth == nullptr || IsDepth(*depth), "the depth attachment is not a depth image");
    RHI_TARGETS_REQUIRE((color == nullptr || (color->mip_levels == 1 && color->layers == 1)) &&
                            (depth == nullptr || (depth->mip_levels == 1 && depth->layers == 1)),
                        "an attachment has one level and one layer (a framebuffer view has a single level)");
    const Image::Impl& first = color != nullptr ? *color : *depth;
    TargetPass pass;
    pass.color = color;
    pass.depth = depth;
    pass.area = desc.area;
    if (pass.area.width == 0 || pass.area.height == 0) {
        pass.area = Rect{0, 0, first.width, first.height};
    }
    RHI_TARGETS_REQUIRE(pass.area.x >= 0 && pass.area.y >= 0 && pass.area.x + pass.area.width <= first.width &&
                            pass.area.y + pass.area.height <= first.height,
                        "the render area is outside the attachments");
    RHI_TARGETS_REQUIRE(color == nullptr || depth == nullptr || (color->width == depth->width && color->height == depth->height),
                        "the attachments differ in size");

    // The same attachments and area: the pass stays open and only the new clears are done (a pass break costs a
    // tile round trip on a tile-based GPU).
    if (data.pass_open && r.in_pass && data.pass.color == color && data.pass.depth == depth &&
        data.pass.area.x == pass.area.x && data.pass.area.y == pass.area.y && data.pass.area.width == pass.area.width &&
        data.pass.area.height == pass.area.height) {
        ClearAttachments(r, pass, desc);
        return;
    }
    Settle(r);
    if (color != nullptr) Acquire(r, *color);
    if (depth != nullptr) Acquire(r, *depth);
    pass.framebuffer = GetFramebuffer(*r.backend, color, depth);
    MH4N_ASSERT(pass.framebuffer != nullptr, "the framebuffer of a pass could not be made");
    // The attachments' layouts for the pass: colour stays in GENERAL (patch 04), depth is in plume's attachment layout.
    const auto color_layout =
#ifdef C4U_D3D12_RHI
        r.backend->d3d12 ? RenderTextureLayout::COLOR_WRITE :
#endif
        RenderTextureLayout::GENERAL;
    if (color != nullptr) Transition(r, *color, color_layout);
    if (depth != nullptr) Transition(r, *depth, RenderTextureLayout::DEPTH_WRITE);
    r.list->setFramebuffer(pass.framebuffer);
#ifdef C4U_D3D12_RHI
    if (!r.backend->d3d12)
#endif
    {
    // the render area (plume patch 15): a tile-based GPU loads and stores the attachments only there
    r.vulkan_list()->renderArea = VkRect2D{{pass.area.x, pass.area.y}, {pass.area.width, pass.area.height}};
    // the colour not loaded but cleared (plume patch 20): the pass's first draw writes all of the render area
    r.vulkan_list()->pendingColorClear = color != nullptr && desc.color_load == LoadOp::DontCare;
    }
    const ::plume::RenderViewport viewport(static_cast<float>(pass.area.x), static_cast<float>(pass.area.y),
                                           static_cast<float>(pass.area.width), static_cast<float>(pass.area.height));
    const ::plume::RenderRect scissor(pass.area.x, pass.area.y, pass.area.x + static_cast<s32>(pass.area.width),
                                      pass.area.y + static_cast<s32>(pass.area.height));
    r.list->setViewports(&viewport, 1);
    r.list->setScissors(&scissor, 1);
    r.viewport_known = r.scissor_known = false;  // (Recorder::SetViewport and SetScissor set them again)
    r.in_pass = true;
    data.pass_open = true;
    data.pass = pass;
    if (color != nullptr) { color->open_pass_in = &r; color->dirty = true; }
    if (depth != nullptr) { depth->open_pass_in = &r; depth->dirty = true; }
#ifdef C4U_D3D12_RHI
    if (r.backend->d3d12) {
        ClearAttachments(r, pass, desc);
        return;
    }
#endif
    if (depth != nullptr && desc.depth_load == LoadOp::Clear) {
        // A new pass's depth clear over its render area is its load op (plume patch 17): the old depth is neither read
        // nor cleared by a draw. The pass begins now, as the clear command would begin it.
        ::plume::VulkanCommandList* list = r.vulkan_list();
        list->pendingDepthClear = true;
        list->pendingDepthClearValue = VkClearDepthStencilValue{desc.clear_depth, desc.clear_stencil};
        list->checkActiveRenderPass();
        TargetPassDesc rest = desc;
        rest.depth_load = LoadOp::Load;
        ClearAttachments(r, pass, rest);
        return;
    }
    ClearAttachments(r, pass, desc);
}

void Recorder::ClearColorRects(std::span<const Rect> rectangles, const std::array<float, 4>& rgba) {
    if (rectangles.empty()) return;
    auto& data = Data(*impl_);
    RHI_TARGETS_REQUIRE(impl_->in_pass && data.pass_open && data.pass.color, "rectangle clear needs an open color pass");
    thread_local std::vector<::plume::RenderRect> clipped;
    clipped.clear();
    for (const auto& rect : rectangles) {
        clipped.emplace_back(rect.x, rect.y, rect.x + static_cast<s32>(rect.width), rect.y + static_cast<s32>(rect.height));
    }
    ::plume::RenderColor color;
    std::copy(rgba.begin(), rgba.end(), color.rgba);
#ifdef C4U_D3D12_RHI
    if (impl_->backend->d3d12) {
        // NVIDIA's D3D12 driver faults (__fastfail 0xC0000409) in ClearRenderTargetView on multi-rect batches.
        for (const auto& rect : clipped) {
            impl_->list->clearColor(0, color, &rect, 1);
        }
        return;
    }
#endif
    impl_->list->clearColor(0, color, clipped.data(), static_cast<u32>(clipped.size()));
}

// ---- The feedback copy ----------------------------------------------------------------------------

Image& Recorder::FeedbackCopy(Image& target) {
    Impl& r = *impl_;
    RecorderTargetsData& data = Data(r);
    Image::Impl& t = target.impl();
    // Remember the pass to resume: the next draw starts a new one with load.
    const bool resume = data.pass_open && (data.pass.color == &t || data.pass.depth == &t);
    const TargetPass resumed = data.pass;
    Settle(r);
    Acquire(r, t);
    if (t.feedback_twin == nullptr) {
        ImageDesc twin;
        twin.format = t.format;
        twin.width = t.width;
        twin.height = t.height;
        twin.mip_levels = t.mip_levels;
        twin.layers = t.layers;
        twin.cube = t.cube;
        twin.shadow_source = t.shadow_source;  // the twin inherits shadow_source
        twin.name = t.requested.name + " (feedback)";
        Result<std::shared_ptr<Image>> made = MakeImage(r.backend, twin);
        MH4N_ASSERT(made.ok(), "the feedback twin could not be made: {}", made.error());
        t.feedback_twin = *made;
    }
    Image::Impl& w = t.feedback_twin->impl();
#ifdef C4U_D3D12_RHI
    if (r.backend->d3d12) {
        std::vector<ImageCopyRegion> copies;
        for (u32 mip = 0; mip < t.mip_levels; ++mip) {
            for (u32 layer = 0; layer < t.layers; ++layer) {
                ImageCopyRegion copy{};
                copy.src_mip = copy.dst_mip = mip;
                copy.src_layer = copy.dst_layer = layer;
                copy.width = std::max(t.width >> mip, 1u);
                copy.height = std::max(t.height >> mip, 1u);
                copies.push_back(copy);
            }
        }
        CopyImage(target, *t.feedback_twin, copies);
        if (resume) {
            if (resumed.color) Transition(r, *resumed.color, RenderTextureLayout::COLOR_WRITE);
            if (resumed.depth) Transition(r, *resumed.depth, RenderTextureLayout::DEPTH_WRITE);
            r.list->setFramebuffer(resumed.framebuffer);
            r.in_pass = data.pass_open = true;
            data.pass = resumed;
            for (auto* attachment : {resumed.color, resumed.depth}) {
                if (!attachment) continue;
                attachment->open_pass_in = &r;
                attachment->dirty = true;
            }
        }
        return *t.feedback_twin;
    }
#endif
    Acquire(r, w);
    Transition(r, t, RenderTextureLayout::COPY_SOURCE);
    Transition(r, w, RenderTextureLayout::COPY_DEST);
    std::vector<VkImageCopy> copies;
    for (u32 mip = 0; mip < t.mip_levels; ++mip) {  // every mip level of the whole image
        VkImageCopy copy = {};
        copy.srcSubresource = {AspectOf(t), mip, 0, t.layers};
        copy.dstSubresource = {AspectOf(w), mip, 0, w.layers};
        copy.extent = {std::max(t.width >> mip, 1u), std::max(t.height >> mip, 1u), 1};
        copies.push_back(copy);
    }
    vkCmdCopyImage(r.vulkan_list()->vk, t.vulkan()->vk, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, w.vulkan()->vk,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, static_cast<u32>(copies.size()), copies.data());
    Transition(r, t, RenderTextureLayout::GENERAL);
    Transition(r, w, RenderTextureLayout::GENERAL);
    if (resume) {
        // Back into the pass the copy interrupted: same attachments, loaded (never cleared again).
        if (resumed.depth != nullptr) Transition(r, *resumed.depth, RenderTextureLayout::DEPTH_WRITE);
        r.vulkan_list()->setFramebuffer(resumed.framebuffer);
        r.vulkan_list()->renderArea = VkRect2D{{resumed.area.x, resumed.area.y}, {resumed.area.width, resumed.area.height}};
        r.in_pass = true;
        data.pass_open = true;
        data.pass = resumed;
        if (resumed.color != nullptr) { resumed.color->open_pass_in = &r; resumed.color->dirty = true; }
        if (resumed.depth != nullptr) { resumed.depth->open_pass_in = &r; resumed.depth->dirty = true; }
    }
    return *t.feedback_twin;
}

// ---- Presentation ---------------------------------------------------------------------------------

#ifdef C4U_D3D12_RHI
void d3d12::PrepareComputeInput(Recorder& recorder, Image& image) {
    auto& r = recorder.impl();
    auto& img = image.impl();
    Settle(r);
    Acquire(r, img);
    const ::plume::RenderTextureBarrier barrier(img.texture.get(), RenderTextureLayout::SHADER_READ);
    r.list->barriers(::plume::RenderBarrierStage::COMPUTE, nullptr, 0, &barrier, 1);
    // A later graphics sample must promote this compute-only read access to all shader stages.
    static_cast<::plume::D3D12Texture*>(img.texture.get())->layout = RenderTextureLayout::UNKNOWN;
    img.dirty = false;
}

void d3d12::PrepareComputeOutput(Recorder& recorder, Image& image) {
    auto& r = recorder.impl();
    auto& img = image.impl();
    Settle(r);
    Acquire(r, img);
    if (static_cast<::plume::D3D12Texture*>(img.texture.get())->layout != RenderTextureLayout::GENERAL || img.dirty) {
        Transition(r, img, RenderTextureLayout::GENERAL);
    }
}

void d3d12::MarkComputeOutputCommon(Image& image) {
    auto& img = image.impl();
    static_cast<::plume::D3D12Texture*>(img.texture.get())->layout = RenderTextureLayout::GENERAL;
    img.dirty = false;
}
#endif

void Recorder::PrepareForPresent(Image& image) {
    Impl& r = *impl_;
    Image::Impl& img = image.impl();
    RHI_TARGETS_REQUIRE(img.wrapped, "PrepareForPresent is for a wrapped swapchain image only");
    Settle(r);
    Acquire(r, img);
    Transition(r, img, RenderTextureLayout::PRESENT);
}

}  // namespace mh4n::gpu::rhi
