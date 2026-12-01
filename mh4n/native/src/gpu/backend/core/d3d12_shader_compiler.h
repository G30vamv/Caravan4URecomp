// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors
#pragma once

#include <filesystem>
#include <memory>

#include "gpu/backend/rhi.h"

namespace mh4n::gpu::rhi::d3d12 {

enum class ShaderStage { Vertex, Fragment, Geometry, Compute };

class ShaderCompiler {
public:
    static Result<std::unique_ptr<ShaderCompiler>> Load(const std::filesystem::path& directory);
    ~ShaderCompiler();

    Result<std::vector<u8>> Compile(const ShaderCode& shader, ShaderStage stage,
                                    std::span<const SpecConstant> specialization = {}) const;

private:
    struct State;
    explicit ShaderCompiler(std::unique_ptr<State> state);
    Result<std::vector<u8>> CompileUncached(const ShaderCode& shader, ShaderStage stage,
                                            std::span<const SpecConstant> specialization) const;
    std::unique_ptr<State> state_;
};

} // namespace mh4n::gpu::rhi::d3d12
