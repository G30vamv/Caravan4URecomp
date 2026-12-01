// Derived from Azahar src/video_core/shader/generator/glsl_fs_shader_gen.cpp (the fragment uniform block fs_data at
// binding 2; DefineBindingsVK: the three texel buffers at set 0 bindings 3, 4 and 5, the shadow image at set 2 binding 0) at
// 5f3306d13cab40bbd5cf38f2cf3ae8b6e6eedca6 (GPL-3.0-or-later: the file says "Licensed under GPLv3 or any later
// version"). The rest of the layout (the texture and sampler slots, tex_color at set 1 binding 8) is ours.
// Copyright 2023-2026 Citra Emulator Project / Azahar Emulator Project (glsl_fs_shader_gen.cpp)
//
// The one pipeline layout of the fragment pipeline (N2-33; docs/native/gpu-fragment-design.md 5.6 and 5.10).
//
// ONE layout for every module, the superset of 5.6 and 5.10: the specialised shaders and the ubershaders use the
// same sets, so a switch from one to the other never changes a binding. A shader declares the bindings it uses with
// the numbers below (`layout(set = S, binding = B)`); the ones it does not use stay bound to neutral resources.
//
//   set 0  uniforms and tables (the three uniform buffers are dynamic: their ring offsets are given when the set is
//          bound, so one set serves every draw of a recording while the rings and the tables stay the same)
//     0  uniform buffer   PicaUniformData (1,616 bytes)   the vertex stage's (N2-06)
//     1  uniform buffer   VertexUniformData (32 bytes)    the vertex stage's (N2-06)
//     2  uniform buffer   the fragment block (FragmentBlock: uniforms, cfg, gas), Azahar's binding for it
//     3  texel buffer     lut_lf    R32G32_SFLOAT       lighting and fog tables
//     4  texel buffer     lut_rg    R32G32_SFLOAT       procedural noise, colour map, alpha map
//     5  texel buffer     lut_rgba  R32G32B32A32_SFLOAT procedural colour table and difference table
//     6  storage buffer   pull_words                     the vertex data, for a vertex stage that reads its own
//                                                         (the lighting fix-up without a geometry stage, vertex_shader.h)
//   set 1  textures (per draw)
//     0  sampled image    tex0 (2D)         unit 0 as texture2D (also projection)
//     1  sampled image    tex0_cube         unit 0 as textureCube
//     2  sampled image    tex0_shadow       unit 0 as the shadow map's R32_UINT view (utexture2D; texelFetch only)
//     3  sampler          samp0             unit 0's sampler (2D and cube; the shadow class has none)
//     4  sampled image    tex1              unit 1
//     5  sampler          samp1
//     6  sampled image    tex2              unit 2
//     7  sampler          samp2
//     8  sampled image    tex_color         the destination copy (FeedbackCopy's twin; texelFetch only)
//   set 2  the shadow write
//     0  storage image    shadow_out        the shadow source's R32_UINT view
//
// Unit 0's three classes are separate bindings; the draw binds a one-texel dummy for the classes it does not use,
// so one module serves every texture-0 type (design 4.4.1). A feature that samples reads through the prototype block
// `vec4 sampleTexUnit0()` .. `3`, never these names directly.
#pragma once

#include <vector>

#include "gpu/backend/rhi.h"
#include "gpu/shader/vertex_shader.h"

namespace mh4n::gpu::native {

namespace set {
inline constexpr u32 kUniforms = 0;
inline constexpr u32 kTextures = 1;
inline constexpr u32 kShadow = 2;
}  // namespace set

namespace binding {
// set 0
inline constexpr u32 kVsPicaUniforms = 0;
inline constexpr u32 kVsUniforms = 1;
inline constexpr u32 kFragmentBlock = 2;
inline constexpr u32 kLutLf = 3;
inline constexpr u32 kLutRg = 4;
inline constexpr u32 kLutRgba = 5;
inline constexpr u32 kPullWords = 6;
// set 1
inline constexpr u32 kTex0 = 0;
inline constexpr u32 kTex0Cube = 1;
inline constexpr u32 kTex0Shadow = 2;
inline constexpr u32 kSampler0 = 3;
inline constexpr u32 kTex1 = 4;
inline constexpr u32 kSampler1 = 5;
inline constexpr u32 kTex2 = 6;
inline constexpr u32 kSampler2 = 7;
inline constexpr u32 kTexColor = 8;
// set 2
inline constexpr u32 kShadowOut = 0;
}  // namespace binding

// The three set shapes, in set order (what `GraphicsPipelineDesc::sets` holds).
inline const std::vector<rhi::BindingSetDesc>& PipelineLayoutSets() {
    static const std::vector<rhi::BindingSetDesc> sets = {
        rhi::BindingSetDesc{{
            {binding::kVsPicaUniforms, rhi::BindingType::UniformBufferDynamic},
            {binding::kVsUniforms, rhi::BindingType::UniformBufferDynamic},
            {binding::kFragmentBlock, rhi::BindingType::UniformBufferDynamic},
            {binding::kLutLf, rhi::BindingType::StorageBuffer, true},
            {binding::kLutRg, rhi::BindingType::StorageBuffer, true},
            {binding::kLutRgba, rhi::BindingType::StorageBuffer, true},
            {binding::kPullWords, rhi::BindingType::StorageBuffer, true},
        }},
        rhi::BindingSetDesc{{
            {binding::kTex0, rhi::BindingType::SampledImage},
            {binding::kTex0Cube, rhi::BindingType::SampledImage},
            {binding::kTex0Shadow, rhi::BindingType::SampledImage},
            {binding::kSampler0, rhi::BindingType::Sampler},
            {binding::kTex1, rhi::BindingType::SampledImage},
            {binding::kSampler1, rhi::BindingType::Sampler},
            {binding::kTex2, rhi::BindingType::SampledImage},
            {binding::kSampler2, rhi::BindingType::Sampler},
            {binding::kTexColor, rhi::BindingType::SampledImage},
        }},
        rhi::BindingSetDesc{{
            {binding::kShadowOut, rhi::BindingType::StorageImage},
        }},
    };
    return sets;
}

// The one set of the lighting fix-up's compute passes (shader/vertex_shader.h, `pull_fixup`): the vertex-stage uniform
// ring and the vertex ring as words, and the dispatch's parameters.
inline const std::vector<rhi::BindingSetDesc>& FixupPassSets() {
    static const std::vector<rhi::BindingSetDesc> sets = {
        rhi::BindingSetDesc{{
            {shader::kBindingPassUniformWords, rhi::BindingType::StorageBuffer, true},
            {shader::kBindingPassParams, rhi::BindingType::UniformBufferDynamic},
            {binding::kPullWords, rhi::BindingType::StorageBuffer},
        }},
    };
    return sets;
}

}  // namespace mh4n::gpu::native
