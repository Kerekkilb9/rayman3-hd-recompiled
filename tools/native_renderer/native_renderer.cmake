# Native renderer of the r3hd target.
#   Windows: tools/native_renderer/prepare.py includes this file from the generated private/work/rex/CMakeLists.txt when
#            R3HD_NATIVE_RENDERER=1 is set for the build. Direct3D 12, and Vulkan for tests (R3HD_NATIVE_API=vulkan). The
#            title's shaders are built in (Direct3D 12).
#   Linux:   tools/linux/game/CMakeLists.txt includes it with -DR3HD_NATIVE_RENDERER=ON. Vulkan. The program contains no
#            shader of the title; make_shader_pack.py makes them on the player's computer.
get_filename_component(R3NR "${CMAKE_CURRENT_LIST_DIR}" ABSOLUTE)
get_filename_component(R3NR_EXTERNAL "${R3NR}/../../external" ABSOLUTE)
if (WIN32)
  set(R3NR_GAME "${CMAKE_CURRENT_SOURCE_DIR}/generated/native_renderer")  # port_game_shaders.py: private data
endif ()
enable_language(C)  # compiled shaders are embedded as .c files

set(R3NR_SOURCES guest_hooks renderer texture_decode app_bridge baked_occlusion
  level_geometry occlusion_bake title_shaders gpu_vulkan)
if (WIN32)
  list(APPEND R3NR_SOURCES gpu_d3d12 platform_windows)
else ()
  list(APPEND R3NR_SOURCES platform_linux)
endif ()
list(TRANSFORM R3NR_SOURCES PREPEND "${R3NR}/src/")
list(TRANSFORM R3NR_SOURCES APPEND ".cpp")
target_sources(r3hd PRIVATE ${R3NR_SOURCES})
target_include_directories(r3hd PRIVATE "${R3NR}/src" "${R3NR_EXTERNAL}" ${R3NR_GAME})
target_compile_definitions(r3hd PRIVATE R3HD_NATIVE_RENDERER=1)
set_source_files_properties(${R3NR_SOURCES} PROPERTIES
  COMPILE_OPTIONS "-Wno-error;-Wno-unused-function" COMPILE_DEFINITIONS "NOMINMAX;WIN32_LEAN_AND_MEAN")
if (WIN32)
  set_property(SOURCE "${R3NR}/src/title_shaders.cpp" APPEND PROPERTY COMPILE_DEFINITIONS R3NR_EMBED_TITLE_SHADERS)
else ()
  set(PLUME_NATIVE_SURFACE_ENABLED ON)  # plume.patch: the XCB or Wayland window of the runtime
endif ()

# Faster translated code, for both renderers. OFF: the function name and the registers of the guest in crash reports.
option(R3HD_FAST_GUEST_CODE "Leave out M2Enter, inline the register helpers of the title" ON)
if (R3HD_FAST_GUEST_CODE)
  target_compile_definitions(r3hd_recomp PRIVATE R3HD_FAST_GUEST_CODE=1)
  target_include_directories(r3hd_recomp PRIVATE "${R3NR}/guest_code")
endif ()

add_subdirectory("${R3NR_EXTERNAL}/plume" plume EXCLUDE_FROM_ALL)
include("${R3NR_EXTERNAL}/plume/examples/cmake/PlumeShaders.cmake")
plume_shaders_init()
# Includes in the shaders are relative to this folder (shaders/...), external/ (smaa/...) or the generated folder.
set(PLUME_DXC_COMMON_OPTS "-I${R3NR};-I${R3NR_EXTERNAL}" CACHE INTERNAL "DXC common options")

if (WIN32)
  include("${R3NR_GAME}/game_shaders.cmake")
  foreach (NAME IN LISTS R3_GAME_VS)
    plume_compile_vertex_shader(r3hd "${R3NR_GAME}/game_vs/r3vs_${NAME}.hlsl" r3vs_${NAME} R3VSMain)
  endforeach ()
  foreach (NAME IN LISTS R3_GAME_PS)
    plume_compile_pixel_shader(r3hd "${R3NR_GAME}/game_ps/r3ps_${NAME}.hlsl" r3ps_${NAME} R3PSMain)
  endforeach ()
  plume_compile_pixel_shader(r3hd "${R3NR_GAME}/passes/r3_shadow_apply.hlsl" r3ShadowApply PSMain)
  plume_compile_pixel_shader(r3hd "${R3NR_GAME}/passes/r3_red.hlsl" r3RedPs PSMain)
endif ()

set(R3NR_HLSL "${R3NR}/shaders")
plume_compile_vertex_shader(r3hd "${R3NR_HLSL}/r3_fallback_vs.hlsl" r3vsFallback R3VSMain)
plume_compile_pixel_shader(r3hd "${R3NR_HLSL}/r3_generic_ps.hlsl" r3psGeneric PSMain)
plume_compile_vertex_shader(r3hd "${R3NR_HLSL}/r3_present.hlsl" r3PresentVert VSMain)
plume_compile_pixel_shader(r3hd "${R3NR_HLSL}/r3_present.hlsl" r3PresentFrag PSMain)
plume_compile_vertex_shader(r3hd "${R3NR_HLSL}/r3_bink.hlsl" r3BinkVs R3VSMain)
plume_compile_pixel_shader(r3hd "${R3NR_HLSL}/r3_bink.hlsl" r3BinkPs PSMain)
plume_compile_vertex_shader(r3hd "${R3NR_HLSL}/r3_imgui.hlsl" r3ImguiVs VSMain)
plume_compile_pixel_shader(r3hd "${R3NR_HLSL}/r3_imgui.hlsl" r3ImguiPs PSMain)
plume_compile_vertex_shader(r3hd "${R3NR_HLSL}/r3_depth_copy.hlsl" r3DepthCopyVs VSMain)
plume_compile_pixel_shader(r3hd "${R3NR_HLSL}/r3_depth_copy.hlsl" r3DepthCopyPs PSMain)
foreach (NAME Edge Weight Blend)
  plume_compile_vertex_shader(r3hd "${R3NR_HLSL}/r3_smaa.hlsl" r3Smaa${NAME}Vs ${NAME}VS)
  plume_compile_pixel_shader(r3hd "${R3NR_HLSL}/r3_smaa.hlsl" r3Smaa${NAME}Ps ${NAME}PS)
endforeach ()
plume_compile_vertex_shader(r3hd "${R3NR_HLSL}/r3_framegen.hlsl" r3FgFullVs FullVS)
foreach (NAME Luma Down Cut CutSum Match Smooth Synth)
  plume_compile_pixel_shader(r3hd "${R3NR_HLSL}/r3_framegen.hlsl" r3Fg${NAME}Ps ${NAME}PS)
endforeach ()
foreach (NAME Depth MainMedium MainHigh MainUltra Blur0 Blur1 Blur2 Blur3)
  plume_compile_compute_shader(r3hd "${R3NR_HLSL}/r3_gtao.hlsl" r3Gtao${NAME}Cs ${NAME}CS)
endforeach ()
plume_compile_vertex_shader(r3hd "${R3NR_HLSL}/r3_gtao.hlsl" r3GtaoApplyVs ApplyVS)
plume_compile_pixel_shader(r3hd "${R3NR_HLSL}/r3_gtao.hlsl" r3GtaoApplyPs ApplyPS)
plume_compile_vertex_shader(r3hd "${R3NR_HLSL}/r3_baked_ao.hlsl" r3BakedAoVs ApplyVS)
plume_compile_pixel_shader(r3hd "${R3NR_HLSL}/r3_baked_ao.hlsl" r3BakedAoPs ApplyPS)
target_link_libraries(r3hd PRIVATE plume)
if (WIN32)
  target_link_libraries(r3hd PRIVATE d3d12 dxgi)
endif ()
