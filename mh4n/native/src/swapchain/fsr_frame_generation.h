// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors
#pragma once

#include <memory>
#include <optional>

#include "present/compositor.h"

namespace mh4n::swapchain::detail {

class FsrFrameGeneration {
public:
    explicit FsrFrameGeneration(gpu::rhi::Backend& backend, present::Compositor& compositor);
    ~FsrFrameGeneration();

    std::optional<present::ScreenImage> Interpolate(const present::ScreenImage& top, u32 target_width,
                                                    u32 target_height, float elapsed_ms, bool reset);

private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace mh4n::swapchain::detail
