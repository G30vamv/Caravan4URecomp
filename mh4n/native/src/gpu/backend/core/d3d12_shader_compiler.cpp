// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors
#include "gpu/backend/core/d3d12_shader_compiler.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <mutex>
#include <type_traits>
#include <unordered_map>

#include <windows.h>
#include <dxc/dxcapi.h>
#include <spirv_cross/spirv_cross_c.h>

namespace mh4n::gpu::rhi::d3d12 {
namespace {

struct FreeModule {
    void operator()(HMODULE module) const { FreeLibrary(module); }
};
using Module = std::unique_ptr<std::remove_pointer_t<HMODULE>, FreeModule>;

struct ReleaseCom {
    void operator()(IUnknown* object) const { object->Release(); }
};
template<class T>
using Com = std::unique_ptr<T, ReleaseCom>;

struct StageProfile {
    SpvExecutionModel model;
    const wchar_t* target;
};

// The DXC SDK uses __declspec(uuid) for these IIDs, which llvm-mingw's headers do not provide.
constexpr IID kDxcCompiler3{0x228b4687, 0x5a6a, 0x4730, {0x90, 0x0c, 0x97, 0x02, 0xb2, 0x20, 0x3f, 0x54}};
constexpr IID kDxcResult{0x58346cda, 0xdde7, 0x4497, {0x94, 0x61, 0x6f, 0x87, 0xaf, 0x5e, 0x06, 0x59}};

StageProfile Profile(ShaderStage stage) {
    switch (stage) {
    case ShaderStage::Vertex: return {SpvExecutionModelVertex, L"vs_6_0"};
    case ShaderStage::Fragment: return {SpvExecutionModelFragment, L"ps_6_0"};
    case ShaderStage::Geometry: return {SpvExecutionModelGeometry, L"gs_6_0"};
    case ShaderStage::Compute: return {SpvExecutionModelGLCompute, L"cs_6_0"};
    }
    return {SpvExecutionModelMax, nullptr};
}

Module LoadFrom(const std::filesystem::path& directory, const wchar_t* file) {
    return Module(LoadLibraryExW((directory / file).c_str(), nullptr,
                                 LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32));
}

} // namespace

#define C4U_SPVC_FUNCTIONS(X) \
    X(spvc_context_create) \
    X(spvc_context_destroy) \
    X(spvc_context_get_last_error_string) \
    X(spvc_context_parse_spirv) \
    X(spvc_context_create_compiler) \
    X(spvc_compiler_set_entry_point) \
    X(spvc_compiler_create_compiler_options) \
    X(spvc_compiler_options_set_uint) \
    X(spvc_compiler_options_set_bool) \
    X(spvc_compiler_install_compiler_options) \
    X(spvc_compiler_get_specialization_constants) \
    X(spvc_compiler_get_constant_handle) \
    X(spvc_constant_get_type) \
    X(spvc_compiler_get_type_handle) \
    X(spvc_type_get_basetype) \
    X(spvc_constant_set_scalar_u32) \
    X(spvc_constant_set_scalar_i32) \
    X(spvc_constant_set_scalar_fp32) \
    X(spvc_compiler_compile)

struct ShaderCompiler::State {
    Module cross;
    Module dxc;
    DxcCreateInstanceProc create_dxc = nullptr;
    struct CachedShader {
        std::once_flag ready;
        std::optional<Result<std::vector<u8>>> bytecode;
    };
    std::mutex cache_mutex;
    std::unordered_map<std::string, std::shared_ptr<CachedShader>> cache;
#define DECLARE(name) decltype(&::name) name = nullptr;
    C4U_SPVC_FUNCTIONS(DECLARE)
#undef DECLARE

    Result<void> Specialize(spvc_compiler compiler, std::span<const SpecConstant> specialization) const {
        if (specialization.empty()) return {};
        const spvc_specialization_constant* constants = nullptr;
        size_t count = 0;
        if (spvc_compiler_get_specialization_constants(compiler, &constants, &count) != SPVC_SUCCESS) {
            return Error{"could not list SPIR-V specialization constants"};
        }
        for (size_t i = 0; i < count; ++i) {
            const auto found = std::ranges::find(specialization, constants[i].constant_id, &SpecConstant::id);
            if (found == specialization.end()) continue;
            const auto constant = spvc_compiler_get_constant_handle(compiler, constants[i].id);
            const auto type = spvc_compiler_get_type_handle(compiler, spvc_constant_get_type(constant));
            switch (spvc_type_get_basetype(type)) {
            case SPVC_BASETYPE_BOOLEAN:
            case SPVC_BASETYPE_UINT32: spvc_constant_set_scalar_u32(constant, 0, 0, found->value); break;
            case SPVC_BASETYPE_INT32: spvc_constant_set_scalar_i32(constant, 0, 0, std::bit_cast<s32>(found->value)); break;
            case SPVC_BASETYPE_FP32: spvc_constant_set_scalar_fp32(constant, 0, 0, std::bit_cast<float>(found->value)); break;
            default: return Error{"unsupported SPIR-V specialization constant type"};
            }
        }
        return {};
    }
};

ShaderCompiler::ShaderCompiler(std::unique_ptr<State> state) : state_(std::move(state)) {}
ShaderCompiler::~ShaderCompiler() = default;

Result<std::unique_ptr<ShaderCompiler>> ShaderCompiler::Load(const std::filesystem::path& directory) {
    auto state = std::make_unique<State>();
    const auto path = std::filesystem::absolute(directory);
    state->cross = LoadFrom(path, L"spirv-cross-c-shared.dll");
    if (!state->cross) return Error{"could not load spirv-cross-c-shared.dll"};
    state->dxc = LoadFrom(path, L"dxcompiler.dll");
    if (!state->dxc) return Error{"could not load dxcompiler.dll"};
#define LOAD(name) \
    state->name = reinterpret_cast<decltype(state->name)>(GetProcAddress(state->cross.get(), #name)); \
    if (!state->name) return Error{"SPIRV-Cross is missing " #name};
    C4U_SPVC_FUNCTIONS(LOAD)
#undef LOAD
    state->create_dxc = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(state->dxc.get(), "DxcCreateInstance"));
    if (!state->create_dxc) return Error{"DXC is missing DxcCreateInstance"};
    return std::unique_ptr<ShaderCompiler>(new ShaderCompiler(std::move(state)));
}

#undef C4U_SPVC_FUNCTIONS

Result<std::vector<u8>> ShaderCompiler::Compile(const ShaderCode& shader, ShaderStage stage,
                                                std::span<const SpecConstant> specialization) const {
    if (shader.spirv.size() < 5 || shader.spirv.front() != 0x07230203u) return Error{"invalid SPIR-V shader"};
    std::string key;
    key.reserve(2 + shader.entry.size() + shader.spirv.size_bytes() + specialization.size_bytes());
    key.push_back(static_cast<char>(stage));
    key.append(shader.entry);
    key.push_back('\0');
    const std::size_t words = shader.spirv.size();
    key.append(reinterpret_cast<const char*>(&words), sizeof(words));
    key.append(reinterpret_cast<const char*>(shader.spirv.data()), shader.spirv.size_bytes());
    for (const auto& value : specialization) {
        key.append(reinterpret_cast<const char*>(&value.id), sizeof(value.id));
        key.append(reinterpret_cast<const char*>(&value.value), sizeof(value.value));
    }
    std::shared_ptr<State::CachedShader> cached;
    {
        std::lock_guard lock(state_->cache_mutex);
        auto& cache = state_->cache;
        if (const auto found = cache.find(key); found != cache.end()) {
            cached = found->second;
        } else {
            constexpr std::size_t limit = 1024;
            if (cache.size() >= limit) {
                const auto unused = std::ranges::find_if(cache, [](const auto& entry) { return entry.second.use_count() == 1; });
                if (unused != cache.end()) cache.erase(unused);
            }
            cached = std::make_shared<State::CachedShader>();
            cache.emplace(std::move(key), cached);
        }
    }
    std::call_once(cached->ready, [&] { cached->bytecode = CompileUncached(shader, stage, specialization); });
    return *cached->bytecode;
}

Result<std::vector<u8>> ShaderCompiler::CompileUncached(const ShaderCode& shader, ShaderStage stage,
                                                        std::span<const SpecConstant> specialization) const {
    const auto profile = Profile(stage);
    if (shader.spirv.size() < 5 || shader.spirv.front() != 0x07230203u || !profile.target) {
        return Error{"invalid SPIR-V shader or stage"};
    }
    const State& s = *state_;
    spvc_context raw_context = nullptr;
    if (s.spvc_context_create(&raw_context) != SPVC_SUCCESS) return Error{"could not create SPIRV-Cross context"};
    std::unique_ptr<std::remove_pointer_t<spvc_context>, decltype(s.spvc_context_destroy)>
        context(raw_context, s.spvc_context_destroy);
    spvc_parsed_ir ir = nullptr;
    spvc_compiler compiler = nullptr;
    spvc_compiler_options options = nullptr;
    if (s.spvc_context_parse_spirv(context.get(), shader.spirv.data(), shader.spirv.size(), &ir) != SPVC_SUCCESS ||
        s.spvc_context_create_compiler(context.get(), SPVC_BACKEND_HLSL, ir, SPVC_CAPTURE_MODE_TAKE_OWNERSHIP,
                                       &compiler) != SPVC_SUCCESS ||
        s.spvc_compiler_set_entry_point(compiler, shader.entry.c_str(), profile.model) != SPVC_SUCCESS ||
        s.spvc_compiler_create_compiler_options(compiler, &options) != SPVC_SUCCESS ||
        s.spvc_compiler_options_set_uint(options, SPVC_COMPILER_OPTION_HLSL_SHADER_MODEL, 60) != SPVC_SUCCESS ||
        s.spvc_compiler_options_set_bool(options, SPVC_COMPILER_OPTION_FLIP_VERTEX_Y,
                                         stage == ShaderStage::Vertex) != SPVC_SUCCESS ||
        s.spvc_compiler_options_set_bool(options, SPVC_COMPILER_OPTION_HLSL_SUPPORT_NONZERO_BASE_VERTEX_BASE_INSTANCE,
                                         stage == ShaderStage::Vertex) != SPVC_SUCCESS ||
        s.spvc_compiler_install_compiler_options(compiler, options) != SPVC_SUCCESS) {
        return Error{s.spvc_context_get_last_error_string(context.get())};
    }
    if (auto result = s.Specialize(compiler, specialization); !result.ok()) return Error{result.error()};
    const char* hlsl = nullptr;
    if (s.spvc_compiler_compile(compiler, &hlsl) != SPVC_SUCCESS || !hlsl) {
        return Error{s.spvc_context_get_last_error_string(context.get())};
    }
    std::string hlsl_source;
    const bool needs_umul = std::strstr(hlsl, "umulExtended(") != nullptr;
    constexpr std::string_view kVertexInfo = "cbuffer SPIRV_Cross_VertexInfo";
    const char* vertex_info = stage == ShaderStage::Vertex ? std::strstr(hlsl, kVertexInfo.data()) : nullptr;
    if (needs_umul || vertex_info != nullptr) {
        if (needs_umul) {
            // SPIRV-Cross emits GLSL's umulExtended directly in HLSL SM 6.0; supply exact 32x32->64 polyfill.
            hlsl_source =
                "void umulExtended(uint x, uint y, out uint msb, out uint lsb) {\n"
                "    uint x0 = x & 0xffffu, x1 = x >> 16;\n"
                "    uint y0 = y & 0xffffu, y1 = y >> 16;\n"
                "    uint p00 = x0 * y0, p01 = x0 * y1, p10 = x1 * y0, p11 = x1 * y1;\n"
                "    uint mid = (p00 >> 16) + (p01 & 0xffffu) + (p10 & 0xffffu);\n"
                "    lsb = (mid << 16) | (p00 & 0xffffu);\n"
                "    msb = p11 + (p01 >> 16) + (p10 >> 16) + (mid >> 16);\n"
                "}\n";
        }
        if (vertex_info != nullptr) {
            const size_t prefix = static_cast<size_t>(vertex_info - hlsl) + kVertexInfo.size();
            hlsl_source.append(hlsl, prefix);
            hlsl_source += " : register(b0, space15)";
            hlsl_source += hlsl + prefix;
        } else {
            hlsl_source += hlsl;
        }
        hlsl = hlsl_source.c_str();
    }
    IDxcCompiler3* compiler_raw = nullptr;
    if (FAILED(s.create_dxc(CLSID_DxcCompiler, kDxcCompiler3, reinterpret_cast<void**>(&compiler_raw)))) {
        return Error{"could not create the DirectX shader compiler"};
    }
    Com<IDxcCompiler3> dxc(compiler_raw);
    DxcBuffer source{hlsl, hlsl_source.empty() ? std::strlen(hlsl) : hlsl_source.size(), DXC_CP_UTF8};
    const wchar_t* arguments[]{L"-E", L"main", L"-T", profile.target, L"-O3"};
    IDxcResult* result_raw = nullptr;
    if (FAILED(dxc->Compile(&source, arguments, static_cast<UINT32>(std::size(arguments)),
                            nullptr, kDxcResult, reinterpret_cast<void**>(&result_raw)))) {
        return Error{"DXC could not compile the translated shader"};
    }
    Com<IDxcResult> result(result_raw);
    HRESULT status = E_FAIL;
    if (FAILED(result->GetStatus(&status)) || FAILED(status)) {
        IDxcBlobEncoding* error_raw = nullptr;
        result->GetErrorBuffer(&error_raw);
        Com<IDxcBlobEncoding> error(error_raw);
        return Error{error && error->GetBufferSize()
            ? std::string(static_cast<const char*>(error->GetBufferPointer()), error->GetBufferSize())
            : "DXC rejected the translated shader"};
    }
    IDxcBlob* bytecode_raw = nullptr;
    if (FAILED(result->GetResult(&bytecode_raw))) return Error{"DXC returned no bytecode"};
    Com<IDxcBlob> bytecode(bytecode_raw);
    const auto* data = static_cast<const u8*>(bytecode->GetBufferPointer());
    return std::vector<u8>(data, data + bytecode->GetBufferSize());
}

} // namespace mh4n::gpu::rhi::d3d12
