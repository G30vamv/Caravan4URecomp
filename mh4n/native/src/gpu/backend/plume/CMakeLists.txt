# mh4n_gpu_backend_plume (N2-25): plume's Vulkan backend, patched (native/third_party/rhi/plume/patched), with
# volk and VulkanMemoryAllocator (patched too: native/third_party/rhi/vma/patched), as the static library
# mh4n_rhi_plume. The wrapper above it (N2-26 to N2-28) and the tests link it through this module.
#
# plume's own CMakeLists.txt picks its backends by platform, so the Vulkan backend's files are listed here by
# hand. plume_vulkan.cpp is the one translation unit that defines VOLK_IMPLEMENTATION and VMA_IMPLEMENTATION
# (it includes volk.c); nothing else in native/ may. PLUME_EXTERNAL_SURFACE_ONLY (patch 08) compiles plume's
# window-surface code and window types out, so no build needs X11, Win32 window or Cocoa headers: surfaces
# come from the caller as a VkSurfaceKHR. The Vulkan headers are the tree's one copy, native/third_party/vulkan
# (no VK_USE_PLATFORM_* is defined). Nothing here runs at static initialisation, and nothing loads Vulkan until
# an instance is created (volkInitialize).
set(MH4N_RHI_DIR "${MH4N_ROOT}/third_party/rhi")
set(C4U_PLUME_D3D12_DIR "" CACHE PATH "Directory containing the pinned Plume D3D12 and D3D12MA sources")

add_library(mh4n_rhi_plume STATIC "${MH4N_RHI_DIR}/plume/patched/plume_vulkan.cpp")
set_target_properties(mh4n_rhi_plume PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(mh4n_rhi_plume SYSTEM PUBLIC
    "${MH4N_RHI_DIR}/plume/patched"
    "${MH4N_RHI_DIR}/volk"
    "${MH4N_RHI_DIR}/vma/patched"
    "${MH4N_ROOT}/third_party/vulkan/include")
target_compile_definitions(mh4n_rhi_plume PUBLIC PLUME_EXTERNAL_SURFACE_ONLY)
target_compile_definitions(mh4n_rhi_plume PRIVATE $<$<BOOL:${WIN32}>:NOMINMAX>)
# Third-party code: no warnings of ours (mh4n_warnings is not linked).
target_compile_options(mh4n_rhi_plume PRIVATE $<IF:$<BOOL:${MSVC}>,/w,-w>)
target_link_libraries(mh4n_rhi_plume PUBLIC Threads::Threads ${CMAKE_DL_LIBS})

if (WIN32 AND C4U_PLUME_D3D12_DIR)
    set(d3d12_sources "")
    foreach (name plume_d3d12.cpp D3D12MemAlloc.cpp)
        set(input "${C4U_PLUME_D3D12_DIR}/${name}")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${input}")
        file(READ "${input}" source)
        if (MINGW)
            # llvm-mingw provides the DXGI GUIDs through its DXGI headers and omits the GPU_UPLOAD enum name.
            string(REPLACE "#include <dxguids.h>" "#include <dxgi1_4.h>" source "${source}")
            string(REPLACE "return D3D12_HEAP_TYPE_GPU_UPLOAD;" "return static_cast<D3D12_HEAP_TYPE>(5);" source "${source}")
        endif()
        if (name STREQUAL "plume_d3d12.cpp")
            # A sampleable 24-bit PICA depth surface uses a typeless resource with typed views.
            string(REPLACE "case RenderFormat::D32_FLOAT_S8_UINT:"
                   "case RenderFormat::D24_UNORM_S8_UINT: return DXGI_FORMAT_R24G8_TYPELESS;\n        case RenderFormat::D32_FLOAT_S8_UINT:"
                   source "${source}")
            string(REPLACE "static DXGI_FORMAT toDXGITextureView(RenderFormat format) {"
                   "static DXGI_FORMAT toDXGITextureView(RenderFormat format) {\n        if (format == RenderFormat::D24_UNORM_S8_UINT) return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;"
                   source "${source}")
            string(REPLACE "static DXGI_FORMAT toDXGIDepthStencilView(RenderFormat format) {"
                   "static DXGI_FORMAT toDXGIDepthStencilView(RenderFormat format) {\n        if (format == RenderFormat::D24_UNORM_S8_UINT) return DXGI_FORMAT_D24_UNORM_S8_UINT;"
                   source "${source}")
        endif()
        set(output "${CMAKE_CURRENT_BINARY_DIR}/${name}")
        file(CONFIGURE OUTPUT "${output}" CONTENT "${source}" @ONLY)
        list(APPEND d3d12_sources "${output}")
    endforeach()
    target_sources(mh4n_rhi_plume PRIVATE ${d3d12_sources})
    target_compile_definitions(mh4n_rhi_plume PUBLIC C4U_D3D12_RHI PRIVATE WINVER=0x0a00 STRICT)
    target_include_directories(mh4n_rhi_plume SYSTEM PUBLIC "${C4U_PLUME_D3D12_DIR}")
    target_link_libraries(mh4n_rhi_plume PUBLIC d3d12 dxgi dxguid)
endif()

mh4n_module(
    SOURCES
        vendor_info.cpp
    THIRD_PARTY
        mh4n_rhi_plume
)
# The headers are included as "gpu/backend/plume/<name>.h".
target_include_directories(mh4n_gpu_backend_plume PUBLIC "${MH4N_SRC_DIR}")
