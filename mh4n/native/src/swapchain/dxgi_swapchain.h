// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors
#pragma once

#include <d3d12.h>
#include <dxgi1_6.h>

#include <memory>

namespace mh4n::swapchain::detail {

class DxgiSwapchain {
public:
    static constexpr unsigned BufferCount = 3;
    static constexpr DXGI_FORMAT Format = DXGI_FORMAT_R8G8B8A8_UNORM;

    // The queue must outlive the swapchain. The caller drains it before destroying or resizing the swapchain.
    static std::unique_ptr<DxgiSwapchain> Create(ID3D12CommandQueue& queue, HWND window, UINT width, UINT height,
                                                 HRESULT& status);
    ~DxgiSwapchain();

    ID3D12Resource* BackBuffer() const;
    UINT BackBufferIndex() const;
    HRESULT WaitForFrame(UINT timeout_ms) const;
    HRESULT Present(bool vsync);
    HRESULT Resize(UINT width, UINT height);

private:
    struct State;
    explicit DxgiSwapchain(std::unique_ptr<State> state);
    std::unique_ptr<State> state_;
};

} // namespace mh4n::swapchain::detail
