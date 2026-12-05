// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors.
#pragma once

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "gpu/backend/rhi.h"
#ifdef C4U_D3D12_RHI
#include "gpu/backend/d3d12_access.h"
#endif
#include "gpu/pipeline/caching_provider.h"
#include "mh4n/options.h"
#include "mh4n/present.h"
#include "mh4n/runtime.h"
#include "utf8_path.h"

namespace shader_preparation {
namespace fs = std::filesystem;
namespace pipeline = mh4n::gpu::pipeline;
namespace rhi = mh4n::gpu::rhi;

// Run the boot and the character selection screens without a presenter, network or player saves.
inline int Capture(const wchar_t* const* values) {
    const bool d3d12 = std::wstring_view(values[0]) == L"d3d12";
    const auto gpu = u8p::Utf8(values[1]);
    const auto work = fs::path(values[4]);
    std::shared_ptr<rhi::Backend> backend;
    if (d3d12) {
#ifdef C4U_D3D12_RHI
        const char* base = SDL_GetBasePath();
        auto made = rhi::d3d12::CreateBackend(gpu, u8p::PathOf(base ? base : "."));
        if (made.ok()) backend = std::move(*made);
        else std::fprintf(stderr, "shader capture: DX12 device: %s\n", made.error().c_str());
#endif
    } else if (auto instance = rhi::CreateInstance(); instance.ok()) {
        rhi::BackendOptions options;
        options.device = gpu;
        if (auto made = rhi::CreateBackend(*instance, options); made.ok()) backend = std::move(*made);
        else std::fprintf(stderr, "shader capture: Vulkan device: %s\n", made.error().c_str());
    } else {
        std::fprintf(stderr, "shader capture: Vulkan instance: %s\n", instance.error().c_str());
    }
    if (!backend) return 3;
    std::vector<std::string> args = {
        "shader-preparation", u8p::Utf8(values[2]), "--code", u8p::Utf8(values[3]),
        "--user", u8p::Utf8(work / L"profile"), "--pipeline-dir", u8p::Utf8(work / L"pipelines"),
        "--gpu", "native", "--no-ubershader", "--ms", "24000",
        "--input", "11000:A,13000:A,15000:A,17000:A,19000:A,21000:A,23000:A",
    };
    if (*values[5]) {
        args.emplace_back("--pipeline-seed-dir");
        args.push_back(u8p::Utf8(values[5]));
    }
    std::vector<const char*> argv;
    for (const auto& arg : args) argv.push_back(arg.c_str());
    const auto options = mh4n::ParseOptions("runner", static_cast<int>(argv.size()), argv.data());
    if (!options.ok()) return 2;
    mh4n::present::SetSharedBackend(backend);
    int status;
    {
        mh4n::Runtime runtime;
        status = runtime.Boot(options);
    }
    mh4n::present::SetSharedBackend({});
    return status;
}

inline std::wstring Quote(std::wstring_view arg) {
    std::wstring result(1, L'"');
    size_t slashes = 0;
    for (const wchar_t ch : arg) {
        if (ch == L'\\') {
            ++slashes;
            continue;
        }
        result.append(slashes * (ch == L'"' ? 2 : 1) + (ch == L'"'), L'\\');
        result += ch;
        slashes = 0;
    }
    result.append(slashes * 2, L'\\');
    return result + L'"';
}

inline bool Prepare(const fs::path& target, const fs::path& seed, bool d3d12, const std::wstring& gpu,
                    const fs::path& game, const fs::path& code, const std::atomic<bool>& cancelled) {
    if (cancelled.load()) return false;
    std::error_code ec;
    // The emulated SD-card layout adds long paths of its own. Keep the disposable profile out of the player's tree.
    const auto temp = fs::temp_directory_path(ec);
    if (ec || !temp.is_absolute()) return false;
    const auto work = temp / (L"c4u-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    if (!fs::create_directory(work, ec)) return false;
    struct Cleanup {
        const fs::path& work;
        ~Cleanup() {
            std::error_code ignored;
            fs::remove_all(work, ignored);
        }
    } cleanup{work};

    std::wstring exe(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size()));
    if (length == 0 || length == exe.size()) return false;
    exe.resize(length);
    std::wstring command = Quote(exe) + L" --shader-capture";
    for (const auto& arg : std::vector<std::wstring>{d3d12 ? L"d3d12" : L"vulkan", gpu, game.native(), code.native(),
                                                   work.native(), seed.native()}) {
        command += L' ' + Quote(arg);
    }
    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    const HANDLE log = CreateFileW((work / L"capture.log").c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit,
                                   CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (log == INVALID_HANDLE_VALUE) return false;
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdOutput = startup.hStdError = log;
    startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    PROCESS_INFORMATION process{};
    const bool started = CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                                        nullptr, nullptr, &startup, &process);
    CloseHandle(log);
    if (!started) return false;
    CloseHandle(process.hThread);
    const auto started_at = GetTickCount64();
    DWORD wait;
    do {
        wait = WaitForSingleObject(process.hProcess, 100);
    } while (wait == WAIT_TIMEOUT && !cancelled.load() && GetTickCount64() - started_at < 90000);
    if (wait != WAIT_OBJECT_0) {
        TerminateProcess(process.hProcess, 1);
        WaitForSingleObject(process.hProcess, INFINITE);
    }
    DWORD status = 1;
    GetExitCodeProcess(process.hProcess, &status);
    CloseHandle(process.hProcess);
    const auto captured = work / L"pipelines";
    if (wait != WAIT_OBJECT_0 || status != 0 || !pipeline::HasCompatiblePipelineList(captured)) {
        std::fprintf(stderr, "mh4u-win: shader catalogue collection did not finish (worker status %lu)\n", status);
        if (!cancelled.load()) {
            std::ifstream trace(work / L"capture.log", std::ios::binary | std::ios::ate);
            if (trace) {
                const auto size = static_cast<std::streamoff>(trace.tellg());
                trace.seekg(std::max<std::streamoff>(0, size - 4096));
                char tail[4097]{};
                trace.read(tail, sizeof(tail) - 1);
                std::fputs(tail, stderr);
            }
        }
        return false;
    }
    fs::create_directories(target, ec);
    if (ec) return false;
    for (const auto& file : fs::directory_iterator(captured, ec)) {
        const auto name = file.path().filename();
        if (name == L"vertex.bin" || name == L"spirv.bin" || name.native().starts_with(L"driver-")) {
            if (!MoveFileExW(file.path().c_str(), (target / name).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) {
                return false;
            }
        }
    }
    if (ec || !MoveFileExW((captured / L"keys.bin").c_str(), (target / L"keys.bin").c_str(),
                           MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) {
        return false;
    }
    std::fprintf(stderr, "mh4u-win: prepared local shader catalogue in %.2f s%s\n",
                 (GetTickCount64() - started_at) / 1000.0, seed.empty() ? "" : " using the other API's catalogue");
    return true;
}

}  // namespace shader_preparation
