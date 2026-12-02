// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors
#pragma once

#include <cstdint>
#include <memory>

struct ID3D12Device;
struct ID3D12GraphicsCommandList;
struct ID3D12Resource;

namespace mh4n::swapchain::detail {

// Records standalone FidelityFX interpolation on a D3D12 direct command list across a ring of outputs.
// The caller must retire the submission of a given output slot before reusing that slot.
class FsrFrameGenerationD3D12 {
public:
    static constexpr std::size_t OutputCount = 3;
    enum class Result { Failed, History, Generated };

    static std::unique_ptr<FsrFrameGenerationD3D12> Create(ID3D12Device& device, std::uint32_t width,
                                                           std::uint32_t height);
    ~FsrFrameGenerationD3D12();

    // The input is an RGBA8 texture at the context size, in NON_PIXEL_SHADER_RESOURCE state.
    // The selected output is expected and left in COMMON; it can be sampled in the same command list.
    Result Record(ID3D12GraphicsCommandList& commands, ID3D12Resource& input, std::size_t output_index, float elapsed_ms,
                  bool reset);
    ID3D12Resource& Output(std::size_t output_index = 0) const;

private:
    struct State;
    explicit FsrFrameGenerationD3D12(std::unique_ptr<State> state);
    std::unique_ptr<State> state_;
};

} // namespace mh4n::swapchain::detail
