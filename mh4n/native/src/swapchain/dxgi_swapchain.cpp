// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors
#include "swapchain/dxgi_swapchain.h"

#include <array>
#include <utility>

namespace mh4n::swapchain::detail {
namespace {

struct ReleaseCom {
    void operator()(IUnknown* object) const { object->Release(); }
};
template<class T>
using Com = std::unique_ptr<T, ReleaseCom>;

} // namespace

struct DxgiSwapchain::State {
    Com<IDXGISwapChain3> swapchain;
    std::array<Com<ID3D12Resource>, BufferCount> buffers;
    UINT width = 0;
    UINT height = 0;
    UINT flags = 0;
    HANDLE frame_ready = nullptr;

    ~State() { if (frame_ready) CloseHandle(frame_ready); }

    HRESULT GetBuffers() {
        std::array<Com<ID3D12Resource>, BufferCount> next;
        for (UINT i = 0; i < BufferCount; ++i) {
            ID3D12Resource* buffer = nullptr;
            const HRESULT result = swapchain->GetBuffer(i, IID_PPV_ARGS(&buffer));
            if (FAILED(result)) return result;
            next[i].reset(buffer);
        }
        buffers = std::move(next);
        return S_OK;
    }
};

DxgiSwapchain::DxgiSwapchain(std::unique_ptr<State> state) : state_(std::move(state)) {}
DxgiSwapchain::~DxgiSwapchain() = default;

std::unique_ptr<DxgiSwapchain> DxgiSwapchain::Create(ID3D12CommandQueue& queue, HWND window, UINT width,
                                                     UINT height, HRESULT& status) {
    if (!window || width == 0 || height == 0 || queue.GetDesc().Type != D3D12_COMMAND_LIST_TYPE_DIRECT) {
        status = E_INVALIDARG;
        return {};
    }
    IDXGIFactory4* factory_raw = nullptr;
    status = CreateDXGIFactory1(IID_PPV_ARGS(&factory_raw));
    if (FAILED(status)) return {};
    Com<IDXGIFactory4> factory(factory_raw);
    IDXGIFactory5* features_raw = nullptr;
    BOOL tearing = FALSE;
    if (SUCCEEDED(factory->QueryInterface(IID_PPV_ARGS(&features_raw)))) {
        Com<IDXGIFactory5> features(features_raw);
        if (FAILED(features->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing, sizeof(tearing)))) {
            tearing = FALSE;
        }
    }

    auto state = std::make_unique<State>();
    state->flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    if (tearing) state->flags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = width;
    desc.Height = height;
    desc.BufferCount = BufferCount;
    desc.Format = Format;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    desc.Flags = state->flags;
    IDXGISwapChain1* base_raw = nullptr;
    status = factory->CreateSwapChainForHwnd(&queue, window, &desc, nullptr, nullptr, &base_raw);
    if (FAILED(status)) return {};
    Com<IDXGISwapChain1> base(base_raw);
    status = factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER);
    if (FAILED(status)) return {};
    IDXGISwapChain3* swapchain_raw = nullptr;
    status = base->QueryInterface(IID_PPV_ARGS(&swapchain_raw));
    if (FAILED(status)) return {};
    state->swapchain.reset(swapchain_raw);
    if (SUCCEEDED(state->swapchain->SetMaximumFrameLatency(2))) {
        state->frame_ready = state->swapchain->GetFrameLatencyWaitableObject();
    }
    state->width = width;
    state->height = height;
    status = state->GetBuffers();
    if (FAILED(status)) return {};
    return std::unique_ptr<DxgiSwapchain>(new DxgiSwapchain(std::move(state)));
}

ID3D12Resource* DxgiSwapchain::BackBuffer() const {
    return state_->buffers[BackBufferIndex()].get();
}

UINT DxgiSwapchain::BackBufferIndex() const {
    return state_->swapchain->GetCurrentBackBufferIndex();
}

HRESULT DxgiSwapchain::WaitForFrame(UINT timeout_ms) const {
    if (!state_->frame_ready) return S_OK;
    const DWORD result = WaitForSingleObject(state_->frame_ready, timeout_ms);
    if (result == WAIT_OBJECT_0) return S_OK;
    return result == WAIT_TIMEOUT ? DXGI_ERROR_WAIT_TIMEOUT : HRESULT_FROM_WIN32(GetLastError());
}

HRESULT DxgiSwapchain::Present(bool vsync) {
    const UINT flags = !vsync && (state_->flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) ? DXGI_PRESENT_ALLOW_TEARING : 0;
    return state_->swapchain->Present(vsync ? 1u : 0u, flags);
}

HRESULT DxgiSwapchain::Resize(UINT width, UINT height) {
    if (!width || !height) return E_INVALIDARG;
    if (width == state_->width && height == state_->height) {
        return state_->buffers[0] ? S_OK : state_->GetBuffers();
    }
    for (auto& buffer : state_->buffers) buffer.reset();
    const HRESULT resize = state_->swapchain->ResizeBuffers(BufferCount, width, height, Format, state_->flags);
    if (FAILED(resize)) {
        state_->GetBuffers();
        return resize;
    }
    state_->width = width;
    state_->height = height;
    return state_->GetBuffers();
}

} // namespace mh4n::swapchain::detail
