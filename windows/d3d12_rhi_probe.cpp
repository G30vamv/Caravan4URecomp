// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors
#include "gpu/backend/d3d12_access.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>

#include "gpu/native/bindings.h"

namespace rhi = mh4n::gpu::rhi;

namespace {

std::vector<mh4n::u32> ReadSpirv(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto size = static_cast<std::streamoff>(file.tellg());
    if (size <= 0 || size % sizeof(mh4n::u32) != 0) throw std::runtime_error("invalid " + path.string());
    std::vector<mh4n::u32> words(static_cast<std::size_t>(size) / sizeof(mh4n::u32));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(words.data()), size)) throw std::runtime_error("could not read " + path.string());
    return words;
}

void CheckPica(rhi::Backend& backend, const std::filesystem::path& fixtures) {
    const auto vertex = ReadSpirv(fixtures / "vs_0207874d38039990.spv");
    rhi::GraphicsPipelineDesc desc;
    desc.vertex = {vertex};
    desc.vertex_layout.bindings = {{0, 16, false}};
    desc.vertex_layout.attributes = {{0, 0, rhi::Format::Rgba32Float, 0}};
    desc.sets = mh4n::gpu::native::PipelineLayoutSets();
    const auto create = [&](std::string name, const char* path, rhi::Format format) {
        const auto pixel = ReadSpirv(fixtures / path);
        desc.fragment = {pixel};
        desc.color_format = format;
        desc.name = std::move(name);
        const auto pipeline = backend.CreateGraphicsPipeline(desc);
        if (!pipeline.ok()) throw std::runtime_error(pipeline.error());
        std::printf("D3D12 RHI pipeline passed: %s\n", desc.name.c_str());
    };
    create("PICA color", "fs_024be2b62ec36cf0.spv", rhi::Format::Rgba8Unorm);
    create("PICA shadow ROV", "fs_211577be600ae27e.spv", rhi::Format::Undefined);
}

void CheckDraw(rhi::Backend& backend, const std::filesystem::path& fixtures) {
    using mh4n::u8;
    constexpr mh4n::u32 width = 65, height = 37;
    constexpr std::size_t pixels = width * height;
    constexpr std::size_t offset = 12;
    const auto vertex = ReadSpirv(fixtures / "readback.vert.spv");
    const auto pixel = ReadSpirv(fixtures / "readback.frag.spv");
    rhi::GraphicsPipelineDesc desc;
    desc.vertex = {vertex};
    desc.fragment = {pixel};
    desc.vertex_layout.bindings = {{0, 16, false}};
    desc.vertex_layout.attributes = {{0, 0, rhi::Format::Rgba32Float, 0}};
    desc.color_format = rhi::Format::Rgba8Unorm;
    desc.sets = {{{{5, rhi::BindingType::UniformBufferDynamic},
                   {3, rhi::BindingType::StorageBuffer, true},
                   {6, rhi::BindingType::SampledImage},
                   {8, rhi::BindingType::Sampler},
                   {1, rhi::BindingType::UniformBufferDynamic}}}};
    auto pipeline = backend.CreateGraphicsPipeline(desc);
    auto image = backend.CreateImage({.format = desc.color_format, .width = width, .height = height, .name = "Probe image"});
    auto sampled = backend.CreateImage({.format = desc.color_format, .width = width, .height = height, .name = "Probe sampled image"});
    auto sampler = backend.CreateSampler({});
    const std::array<float, 12> triangle{-.8f, -.8f, .5f, 1, .8f, -.8f, .5f, 1, 0, .8f, .5f, 1};
    auto vertices = backend.CreateBuffer({sizeof(triangle), rhi::Heap::Upload, rhi::BufferUsage::Vertex, "Probe triangle"});
    auto upload = backend.CreateBuffer({pixels * 4 + offset, rhi::Heap::Upload, rhi::BufferUsage::Transfer, "Probe image upload"});
    auto readback = backend.CreateBuffer({pixels * 4 + offset, rhi::Heap::Readback, rhi::BufferUsage::Transfer, "Probe image readback"});
    auto constants = backend.CreateBuffer({1024, rhi::Heap::Upload, rhi::BufferUsage::Uniform, "Probe constants"});
    auto storage = backend.CreateBuffer({512, rhi::Heap::Upload, rhi::BufferUsage::Storage, "Probe storage"});
    auto bindings = rhi::MakeKeptBindingSet(backend, desc.sets.front());
    if (!pipeline.ok() || !image.ok() || !vertices.ok() || !upload.ok() || !readback.ok()) {
        throw std::runtime_error(!pipeline.ok() ? pipeline.error() : !image.ok() ? image.error() : "could not allocate probe buffers");
    }
    if (!constants.ok() || !storage.ok() || !bindings.ok() || !sampled.ok() || !sampler.ok() ||
        !(*bindings)->SetUniformBuffer(1, **constants, 0, 16).ok() ||
        !(*bindings)->SetUniformBuffer(5, **constants, 256, 16).ok() ||
        !(*bindings)->SetStorageBuffer(3, **storage, 256, 256).ok()) {
        throw std::runtime_error("could not bind probe constants and storage");
    }
    const std::array<float, 4> red_uniform{1, 0, 0, 1};
    const float weight = 0.5f;
    std::memcpy((*constants)->Mapped().data() + 256, red_uniform.data(), sizeof(red_uniform));
    std::memcpy((*constants)->Mapped().data() + 768, red_uniform.data(), sizeof(red_uniform));
    std::memcpy((*storage)->Mapped().data() + 256, &weight, sizeof(weight));
    std::memcpy((*vertices)->Mapped().data(), triangle.data(), sizeof(triangle));
    auto initial = (*upload)->Mapped().subspan(offset);
    constexpr std::array<u8, 4> blue{0, 0, 255, 255}, red{255, 0, 0, 255};
    for (std::size_t i = 0; i < pixels; ++i) std::ranges::copy(blue, initial.begin() + i * 4);
    const rhi::BufferImageRegion region{offset, 0, 0, {0, 0, width, height}};
    auto commands = backend.BeginRecording();
    commands.CopyBufferToImage(**upload, **image, std::span(&region, 1));
    rhi::ClearValue clear{};
    clear.color = {0.0f, 0.0f, 1.0f, 1.0f};
    commands.ClearImage(**sampled, clear);
    if (!(*bindings)->SetSampledImage(6, **sampled, rhi::ImageView::Sampled).ok() ||
        !(*bindings)->SetSampler(8, **sampler).ok()) {
        throw std::runtime_error("could not bind probe texture and sampler");
    }
    commands.BeginTargetPass({.color = image->get(), .area = {}});
    commands.SetPipeline(**pipeline);
    constexpr std::array<mh4n::u32, 2> uniforms{256, 512};
    commands.Bind(**bindings, 0, uniforms);
    const rhi::VertexBufferBinding stream{vertices->get(), 0};
    commands.SetVertexBuffers(0, std::span(&stream, 1));
    commands.Draw(3);
    auto& feedback = commands.FeedbackCopy(**image);
    commands.CopyImageToBuffer(feedback, **readback, std::span(&region, 1));
    const auto fence = backend.Submit(std::move(commands));
    backend.WaitIdle(fence);
    const auto result = (*readback)->Mapped().subspan(offset);
    const auto center = (height / 2 * width + width / 2) * 4;
    if (!std::ranges::equal(blue, result.first<4>()) || !std::ranges::equal(red, result.subspan(center, 4))) {
        throw std::runtime_error("DX12 draw/readback pixels differ");
    }
    std::printf("D3D12 RHI draw passed: %ux%u, RGBA8 upload, render and readback at offset %zu\n", width, height, offset);
}

void CheckShadow(rhi::Backend& backend, const std::filesystem::path& fixtures) {
    constexpr mh4n::u32 width = 64, height = 32;
    const auto vertex = ReadSpirv(fixtures / "readback.vert.spv");
    const auto pixel = ReadSpirv(fixtures / "shadow-rov.frag.spv");
    rhi::GraphicsPipelineDesc desc;
    desc.vertex = {vertex};
    desc.fragment = {pixel};
    desc.vertex_layout.bindings = {{0, 16, false}};
    desc.vertex_layout.attributes = {{0, 0, rhi::Format::Rgba32Float, 0}};
    desc.sets = {{{{0, rhi::BindingType::StorageImage}}}};
    auto pipeline = backend.CreateGraphicsPipeline(desc);
    auto image = backend.CreateImage({.format = rhi::Format::Rgba8Unorm, .width = width, .height = height,
                                      .shadow_source = true, .name = "Probe packed shadow"});
    const std::array<float, 12> triangle{-.8f, -.8f, .5f, 1, .8f, -.8f, .5f, 1, 0, .8f, .5f, 1};
    auto vertices = backend.CreateBuffer({sizeof(triangle), rhi::Heap::Upload, rhi::BufferUsage::Vertex, "Probe shadow triangle"});
    auto readback = backend.CreateBuffer({width * height * 4, rhi::Heap::Readback, rhi::BufferUsage::Transfer, "Probe shadow readback"});
    auto bindings = rhi::MakeKeptBindingSet(backend, desc.sets.front());
    if (!pipeline.ok() || !image.ok() || !vertices.ok() || !readback.ok() || !bindings.ok()) {
        throw std::runtime_error(!pipeline.ok() ? pipeline.error() : !image.ok() ? image.error() : "could not allocate shadow buffers");
    }
    std::memcpy((*vertices)->Mapped().data(), triangle.data(), sizeof(triangle));
    auto commands = backend.BeginRecording();
    commands.ClearImage(**image, {});
    if (const auto result = (*bindings)->SetStorageImage(0, **image, rhi::ImageView::ShadowStorage); !result.ok()) {
        throw std::runtime_error(result.error());
    }
    commands.BeginPass({width, height});
    commands.SetPipeline(**pipeline);
    commands.Bind(**bindings, 0);
    const rhi::VertexBufferBinding stream{vertices->get(), 0};
    commands.SetVertexBuffers(0, std::span(&stream, 1));
    commands.Draw(3);
    commands.Draw(3);
    commands.EndPass();
    const rhi::BufferImageRegion region{0, 0, 0, {0, 0, width, height}};
    commands.CopyImageToBuffer(**image, **readback, std::span(&region, 1));
    const auto fence = backend.Submit(std::move(commands));
    backend.WaitIdle(fence);
    constexpr std::array<mh4n::u8, 4> expected{2, 4, 6, 8};
    const auto actual = (*readback)->Mapped().subspan((height / 2 * width + width / 2) * 4, 4);
    if (!std::ranges::equal(actual, expected)) throw std::runtime_error("DX12 ROV writes differed");
    std::printf("D3D12 RHI shadow passed: ordered RGBA8 UINT writes returned %u,%u,%u,%u\n",
                actual[0], actual[1], actual[2], actual[3]);
}

} // namespace

int main(int argc, char** argv) {
    using mh4n::u8;
    const std::filesystem::path compiler_dir = argc > 3 ? argv[2] : "";
    auto backend = rhi::d3d12::CreateBackend(argc > 1 ? argv[1] : std::string_view{}, compiler_dir);
    if (!backend.ok()) {
        std::fprintf(stderr, "%s\n", backend.error().c_str());
        return 1;
    }
    const auto& caps = (*backend)->Caps();
    std::printf("D3D12 RHI on %s, integrated=%d, BC7=%d, ROV=%d\n",
                caps.device_name.c_str(), caps.integrated_gpu, caps.bc7, caps.interlock);
    std::array<u8, 4096> expected{}, actual{};
    for (std::size_t i = 0; i < expected.size(); ++i) expected[i] = static_cast<u8>(i * 19 + i / 256);
    rhi::BufferDesc desc{expected.size(), rhi::Heap::Upload, rhi::BufferUsage::Transfer, "D3D12 probe upload"};
    auto upload = (*backend)->CreateBuffer(desc);
    desc.heap = rhi::Heap::Device;
    desc.name = "D3D12 probe device";
    auto buffer = (*backend)->CreateBuffer(desc);
    if (!upload.ok() || !buffer.ok()) {
        std::fprintf(stderr, "%s\n", upload.ok() ? buffer.error().c_str() : upload.error().c_str());
        return 1;
    }
    std::ranges::copy(expected, (*upload)->Mapped().begin());
    (*upload)->Flush(0, expected.size());
    auto recorder = (*backend)->BeginRecording();
    recorder.MarkFrame(rhi::FrameMark::Begin);
    recorder.CopyBuffer(**buffer, 0, **upload, 0, expected.size());
    (*backend)->Submit(std::move(recorder));
    auto end = (*backend)->BeginRecording();
    end.MarkFrame(rhi::FrameMark::End);
    const auto fence = (*backend)->Submit(std::move(end));
    const auto read = (*backend)->ReadBuffer(**buffer, 0, actual, fence);
    if (!read.ok() || actual != expected || (*backend)->CompletedValue() < fence) {
        std::fprintf(stderr, "%s\n", read.ok() ? "D3D12 RHI transfer mismatch" : read.error().c_str());
        return 1;
    }
    std::printf("D3D12 RHI round trip passed: %zu bytes, fence %llu\n",
                expected.size(), static_cast<unsigned long long>(fence));
    if (const auto elapsed = (*backend)->FrameGpuTimeNs(); elapsed > 0) {
        std::printf("D3D12 RHI timestamps across submissions passed: %llu ns\n", static_cast<unsigned long long>(elapsed));
    } else {
        std::fprintf(stderr, "D3D12 timestamp pair could not be read\n");
        return 1;
    }
    if (argc > 3) {
        try {
            CheckPica(**backend, argv[3]);
            CheckDraw(**backend, argv[3]);
            CheckShadow(**backend, argv[3]);
        } catch (const std::exception& error) {
            std::fprintf(stderr, "%s\n", error.what());
            return 1;
        }
    }
    return 0;
}
