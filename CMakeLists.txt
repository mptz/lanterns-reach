cmake_minimum_required(VERSION 3.25)  # add_subdirectory(... SYSTEM)
# deps/toolchain: Clang is the only supported compiler. It is the default
# here; a caller's CC/CXX or -DCMAKE_CXX_COMPILER must also be Clang.
if(NOT DEFINED CMAKE_CXX_COMPILER AND NOT DEFINED ENV{CXX})
  set(CMAKE_C_COMPILER clang)
  set(CMAKE_CXX_COMPILER clang++)
endif()
# The one version label: the window title and Vulkan app name come from
# PROJECT_VERSION (BEACON_VERSION below).
project(beacon VERSION 0.2.25 LANGUAGES C CXX)

# Beacon, the Lantern's Reach engine (versions.md): the engine, its CPU-only core
# and the tests.
# Compiling needs no display; running needs a GPU + window system.

if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  message(FATAL_ERROR "Clang is required (deps/toolchain); found ${CMAKE_CXX_COMPILER_ID}. "
                      "Use a fresh build directory with CC=clang CXX=clang++.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Debug CACHE STRING "" FORCE)
endif()

find_package(Vulkan 1.3 REQUIRED)
find_package(Threads REQUIRED)
find_program(GLSLC glslc HINTS "$ENV{VULKAN_SDK}/bin" REQUIRED)

# ---------------------------------------------------------------------------
# Third-party sources, vendored under third_party/ (deps/acquisition): the build needs
# no network. third_party/vendor.json records each library's upstream repository, full
# commit SHA, tag and the files kept; tools/vendor.py imports and verifies them.
# Bump deliberately; record breakage in releases.md.
#   GLFW          3.5.1
#   GLM           1.0.3
#   VMA           v3.5.0
#   vk-bootstrap  v1.3.275  (chosen for Vulkan headers 1.3.275; see attic/build-notes-v0.1.md)
#   stb           003501f6d7a8668ce8b6d875e34dd97ad0d5d5b5 (stb_image only)
#   Dear ImGui    v1.93.0  (core + imgui_impl_glfw + imgui_impl_vulkan)
#   nlohmann/json v3.12.0  (v0.1.3 block definitions; temporary until the grammar)
#   BLAKE3        1.8.8    (state hashes, deps/hashing; portable C, no assembly)
#   Tracy         v0.14.0  (the profiler's client, deps/profiling; v0.2.7)
#   utf8proc      v2.12.0  (Unicode 18: seed-string normalisation, worldgen/seed-keys)
#   FastNoise2    v1.1.1   (deps/noise; v0.2.15 step e2) and FastSIMD at the commit it pins
# Only GLFW's and FastNoise2's own CMake run (GLFW's platform detection and
# Wayland protocol generation; FastSIMD's per-feature-set dispatch sources);
# the others get the targets their upstream CMake would define, made here
# from the kept sources.
# ---------------------------------------------------------------------------
set(THIRD_PARTY_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party)

set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(${THIRD_PARTY_DIR}/glfw ${CMAKE_CURRENT_BINARY_DIR}/third_party/glfw SYSTEM)

# FastNoise2 with exact floating point (owner, 2026-12-05): every SIMD level
# gives the same bits (no fast-math, no FMA). Its CPM fetch of FastSIMD is
# pointed at the vendored copy, so configuring needs no network. At -O2 in
# Debug, as the rest of generation.
set(FASTNOISE2_TOOLS OFF CACHE BOOL "" FORCE)
set(FASTNOISE2_TESTS OFF CACHE BOOL "" FORCE)
set(FASTNOISE2_UTILITY OFF CACHE BOOL "" FORCE)
set(FASTNOISE2_STRICT_FP ON CACHE BOOL "FastNoise2: the same bits at every SIMD level (owner, 2026-12-05)")
set(CPM_FastSIMD_SOURCE ${THIRD_PARTY_DIR}/fastsimd CACHE PATH "" FORCE)
add_subdirectory(${THIRD_PARTY_DIR}/fastnoise2 ${CMAKE_CURRENT_BINARY_DIR}/third_party/fastnoise2 SYSTEM)
foreach(t FastNoise FastSIMD FastSIMD_FastNoise)
  target_compile_options(${t} PRIVATE $<$<CONFIG:Debug>:-O2>)
endforeach()

add_library(glm INTERFACE)
add_library(glm::glm ALIAS glm)
target_include_directories(glm SYSTEM INTERFACE ${THIRD_PARTY_DIR}/glm)

add_library(VulkanMemoryAllocator INTERFACE)
add_library(GPUOpen::VulkanMemoryAllocator ALIAS VulkanMemoryAllocator)
target_include_directories(VulkanMemoryAllocator SYSTEM INTERFACE ${THIRD_PARTY_DIR}/vma/include)

add_library(vk-bootstrap STATIC ${THIRD_PARTY_DIR}/vk-bootstrap/src/VkBootstrap.cpp)
add_library(vk-bootstrap::vk-bootstrap ALIAS vk-bootstrap)
target_include_directories(vk-bootstrap SYSTEM PUBLIC ${THIRD_PARTY_DIR}/vk-bootstrap/src)
target_link_libraries(vk-bootstrap PUBLIC Vulkan::Headers PRIVATE ${CMAKE_DL_LIBS})

add_library(nlohmann_json INTERFACE)
add_library(nlohmann_json::nlohmann_json ALIAS nlohmann_json)
target_include_directories(nlohmann_json SYSTEM INTERFACE ${THIRD_PARTY_DIR}/json/include)

set(stb_SOURCE_DIR ${THIRD_PARTY_DIR}/stb)
set(imgui_SOURCE_DIR ${THIRD_PARTY_DIR}/imgui)
set(blake3_SOURCE_DIR ${THIRD_PARTY_DIR}/blake3)
set(utf8proc_SOURCE_DIR ${THIRD_PARTY_DIR}/utf8proc)

# ---------------------------------------------------------------------------
# Shaders: GLSL -> SPIR-V offline, emitted as C initializer lists
# (glslc -mfmt=num) and #included, so the binary carries its own SPIR-V.
# ---------------------------------------------------------------------------
set(SHADER_SOURCES
  shaders/gbuffer.vert
  shaders/gbuffer.frag
  shaders/gbuffer_cutout.frag
  shaders/fullscreen.vert
  shaders/lighting.frag
  shaders/present.frag
  shaders/blur_down.frag
  shaders/blur_up.frag
  shaders/lines.vert
  shaders/lines.frag
  shaders/translucent.vert
  shaders/ghost.vert
  shaders/quad_lines.vert
  shaders/surface.vert
  shaders/surface.frag
  shaders/surface_lines.vert
  shaders/quad_check.comp
  shaders/draw_list.comp
  shaders/hiz.comp
  shaders/occlusion.comp
  shaders/absorbance.frag
  shaders/translucent.frag)
set(SHADER_OUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/shaders)
file(MAKE_DIRECTORY ${SHADER_OUT_DIR})
set(SHADER_OUTPUTS)
foreach(src ${SHADER_SOURCES})
  get_filename_component(name ${src} NAME)
  set(out ${SHADER_OUT_DIR}/${name}.spv.inc)
  add_custom_command(
    OUTPUT ${out}
    COMMAND ${GLSLC} --target-env=vulkan1.3 -Werror -O -mfmt=num
            -I ${CMAKE_CURRENT_SOURCE_DIR}/shaders
            -o ${out} ${CMAKE_CURRENT_SOURCE_DIR}/${src}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${src} ${CMAKE_CURRENT_SOURCE_DIR}/shaders/common.glsl
            ${CMAKE_CURRENT_SOURCE_DIR}/shaders/pbr.glsl ${CMAKE_CURRENT_SOURCE_DIR}/shaders/oit.glsl
            ${CMAKE_CURRENT_SOURCE_DIR}/shaders/translucent_common.glsl
            ${CMAKE_CURRENT_SOURCE_DIR}/shaders/material.glsl
            ${CMAKE_CURRENT_SOURCE_DIR}/shaders/variants.glsl ${CMAKE_CURRENT_SOURCE_DIR}/shaders/block_texture.glsl
            ${CMAKE_CURRENT_SOURCE_DIR}/shaders/translucent_surface.glsl ${CMAKE_CURRENT_SOURCE_DIR}/shaders/heat.glsl
            ${CMAKE_CURRENT_SOURCE_DIR}/shaders/quad.glsl ${CMAKE_CURRENT_SOURCE_DIR}/shaders/gbuffer_body.glsl
            ${CMAKE_CURRENT_SOURCE_DIR}/shaders/surface.glsl ${CMAKE_CURRENT_SOURCE_DIR}/shaders/item_table.glsl
            ${CMAKE_CURRENT_SOURCE_DIR}/shaders/hiz_footprint.glsl
    COMMENT "glslc ${name}"
    VERBATIM)
  list(APPEND SHADER_OUTPUTS ${out})
endforeach()
add_custom_target(shaders DEPENDS ${SHADER_OUTPUTS})

# ---------------------------------------------------------------------------
# Third-party implementation TU (warnings off; not our code).
# ---------------------------------------------------------------------------
add_library(thirdparty_impl STATIC src/thirdparty_impl.cpp)
target_link_libraries(thirdparty_impl PUBLIC Vulkan::Vulkan GPUOpen::VulkanMemoryAllocator beacon_log)
add_library(stb_impl STATIC src/stb_impl.cpp)
target_include_directories(stb_impl SYSTEM PUBLIC ${stb_SOURCE_DIR})

# BLAKE3 (deps/hashing): the portable C implementation only. Hashing is not on
# a hot path, so the SIMD variants and their assembly are compiled out.
add_library(blake3 STATIC
  ${blake3_SOURCE_DIR}/c/blake3.c
  ${blake3_SOURCE_DIR}/c/blake3_dispatch.c
  ${blake3_SOURCE_DIR}/c/blake3_portable.c)
target_include_directories(blake3 SYSTEM PUBLIC ${blake3_SOURCE_DIR}/c)
target_compile_definitions(blake3 PRIVATE BLAKE3_NO_SSE2 BLAKE3_NO_SSE41 BLAKE3_NO_AVX2 BLAKE3_NO_AVX512 BLAKE3_USE_NEON=0)

# utf8proc (worldgen/seed-keys): NFC and the character properties for seed
# strings. Its Unicode version is the seed format's, so bumping it is a
# deliberate change (see the notes in cartographer/seed_keys.cpp).
# utf8proc.c includes utf8proc_data.c itself.
add_library(utf8proc STATIC ${utf8proc_SOURCE_DIR}/utf8proc.c)
target_include_directories(utf8proc SYSTEM PUBLIC ${utf8proc_SOURCE_DIR})
target_compile_definitions(utf8proc PUBLIC UTF8PROC_STATIC)

# Dear ImGui (developer UI, render/dev-ui): core + GLFW/Vulkan backends.
add_library(imgui STATIC
  ${imgui_SOURCE_DIR}/imgui.cpp
  ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp
  ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp)
target_include_directories(imgui SYSTEM PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
# IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS: compiles out ImGui's default
# "open in shell" handler (fork + execvp("xdg-open")), the only
# process-spawning path in the third-party code we build (flagged in the
# v0.1.5 dependency review, attic/build-notes-v0.1.md). We have no link widgets.
target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS
                                        GLFW_INCLUDE_NONE)
target_link_libraries(imgui PUBLIC Vulkan::Vulkan glfw)

# ---------------------------------------------------------------------------
# The v0.1.x harness.
# ---------------------------------------------------------------------------
# deps/toolchain: no fused multiply-add contraction, so float results don't depend on the target.
add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-ffp-contract=off>)
# Frame pointers in every build, so `perf record --call-graph fp` gives call
# graphs with no system setting (versions.md v0.2.4).
add_compile_options(-fno-omit-frame-pointer -mno-omit-leaf-frame-pointer)
set(BEACON_WARNINGS -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-missing-field-initializers -Werror)
# deps/toolchain: Clang, libstdc++, thread-safety analysis on (the annotations arrive with the concurrency work).
list(APPEND BEACON_WARNINGS -Wthread-safety)

# The device mesh pool's range bookkeeping (VMA virtual blocks: CPU only, no
# device), shared by the engine and its tests. Defined after the warnings and
# the compile options above, which apply only to targets defined after them.
add_library(mesh_pool STATIC src/mesh_pool.cpp)
target_include_directories(mesh_pool PUBLIC src)
target_compile_options(mesh_pool PRIVATE ${BEACON_WARNINGS})
target_link_libraries(mesh_pool PUBLIC thirdparty_impl)

# Tracy (deps/profiling, profiling.h): off by default. ON compiles its
# client in, with TRACY_ENABLE on every target that links the logger (so on
# all of ours, consistently); OFF leaves only its headers, whose macros are
# then empty.
# The option was SANDBOX_PROFILING before the engine was named Beacon
# (v0.2.8). Every older build directory has it cached: off, the default,
# it is dropped quietly; on, the build would otherwise lose Tracy and say
# nothing, so configuration stops and says how to carry it over.
if(DEFINED SANDBOX_PROFILING)
  if(SANDBOX_PROFILING)
    message(FATAL_ERROR "SANDBOX_PROFILING is now BEACON_PROFILING. Reconfigure this build directory with "
                        "-USANDBOX_PROFILING -DBEACON_PROFILING=ON")
  endif()
  unset(SANDBOX_PROFILING CACHE)
endif()
option(BEACON_PROFILING "Compile in the Tracy profiler's client" OFF)
# ThreadSanitizer (v0.2.23 g): a build of its own (build-tsan, `cmake -B
# build-tsan -DCMAKE_BUILD_TYPE=RelWithDebInfo -DBEACON_TSAN=ON`) for the
# headless tests that run on two threads (ctest -R tsan); not for the app,
# whose Vulkan driver and layers report races of their own.
option(BEACON_TSAN "Build with ThreadSanitizer" OFF)
if(BEACON_TSAN)
  add_compile_options(-fsanitize=thread -fno-omit-frame-pointer)
  add_link_options(-fsanitize=thread)
endif()
if(BEACON_PROFILING)
  add_library(tracy_client STATIC ${THIRD_PARTY_DIR}/tracy/public/TracyClient.cpp)
  target_compile_definitions(tracy_client PUBLIC TRACY_ENABLE TRACY_ON_DEMAND TRACY_ONLY_LOCALHOST)
  target_include_directories(tracy_client SYSTEM PUBLIC ${THIRD_PARTY_DIR}/tracy/public)
  target_link_libraries(tracy_client PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
  message(STATUS "BEACON_PROFILING: on (Tracy client v0.14.0)")
else()
  add_library(tracy_client INTERFACE)
  target_include_directories(tracy_client SYSTEM INTERFACE ${THIRD_PARTY_DIR}/tracy/public)
endif()

# The logger and the fatal-check report (log.h, fatal.h): everything that
# prints or checks links it.
add_library(beacon_log STATIC src/log.cpp)
target_include_directories(beacon_log PUBLIC src)
target_compile_options(beacon_log PRIVATE ${BEACON_WARNINGS})
target_link_libraries(beacon_log PUBLIC Threads::Threads tracy_client)

# The telemetry registry (telemetry.h): counters, gauges, log-linear
# histograms, merged once a frame; dumped as JSON.
add_library(beacon_telemetry STATIC src/telemetry.cpp)
target_include_directories(beacon_telemetry PUBLIC src)
target_compile_options(beacon_telemetry PRIVATE ${BEACON_WARNINGS})
target_link_libraries(beacon_telemetry PUBLIC beacon_log PRIVATE nlohmann_json::nlohmann_json)

# CPU-only core (no Vulkan): orientation group, block definitions, the
# WorldQuery chunk, placement rule, hands/hotbars, the intention layer and
# the free-fly camera.
# Shared by the engine and beacon_tests.
# ULIDs and BLAKE3 key derivation (uid.h): their own library, since both
# beacon_core and the Cartographer use them.
add_library(beacon_uid STATIC src/uid.cpp)
target_include_directories(beacon_uid PUBLIC src)
target_compile_options(beacon_uid PRIVATE ${BEACON_WARNINGS})
target_link_libraries(beacon_uid PUBLIC blake3)

# The noise (src/noise; versions.md v0.2.16 step d): one worldwide field per
# octave. Its kernels are a FastSIMD dispatch library of our own, compiled
# once per SIMD level with strict floating point (no FMA, no fast-math, as
# FastNoise2's: every level gives the same bits); the rest is ordinary code.
# Its own library, not the Cartographer's: noise may serve more than
# generation. Optimised in Debug, as generation is.
fastsimd_create_dispatch_library(BeaconNoiseSIMD SOURCES "src/noise/lattice_simd.inl")
target_include_directories(BeaconNoiseSIMD PRIVATE src)
target_compile_options(BeaconNoiseSIMD PRIVATE -ffp-contract=off $<$<CONFIG:Debug>:-O2>)
add_library(beacon_noise STATIC src/noise/lattice.cpp)
target_include_directories(beacon_noise PUBLIC src)
target_compile_options(beacon_noise PRIVATE ${BEACON_WARNINGS} -ffp-contract=off $<$<CONFIG:Debug>:-O2>)
target_link_libraries(beacon_noise PUBLIC glm::glm beacon_log PRIVATE FastSIMD BeaconNoiseSIMD)

# The Cartographer (worldgen/cartographer, versions.md v0.2.11): its own
# library, which may include only the headers tools/check_includes.py allows
# (the include_boundary test), so generation can't see the world. It doesn't
# link beacon_core; beacon_core links it.
add_library(beacon_cartographer STATIC
  src/cartographer/cartographer.cpp
  src/cartographer/seed_keys.cpp
  src/cartographer/key_cache.cpp
  src/cartographer/terra_toy.cpp
  src/cartographer/compose.cpp
  src/cartographer/terrain.cpp
  src/worker_marker.cpp)
target_include_directories(beacon_cartographer PUBLIC src)
# No fused multiply-adds: composition's sums must be the same expression in
# every grid (cartographer/compose.h), and the tests' reference recursion too.
target_compile_options(beacon_cartographer PRIVATE ${BEACON_WARNINGS} -ffp-contract=off)
# Optimised in Debug too (owner, 2026-12-04: Debug stays playable): a
# request is never cut short, so at -O0 each one stalls a frame for up to a
# second. Checks and debug info stay; without contraction the bits don't
# change (the composition tests compare with an unoptimised reference).
target_compile_options(beacon_cartographer PRIVATE $<$<CONFIG:Debug>:-O2>)
target_link_libraries(beacon_cartographer PUBLIC glm::glm blake3 beacon_uid beacon_log beacon_telemetry beacon_noise
  PRIVATE utf8proc)

add_library(beacon_core STATIC
  src/orientation.cpp
  src/worldgen_translation.cpp
  src/terrain_tree.cpp
  src/world_record.cpp
  src/terrain_source.cpp
  src/terrain_build.cpp
  src/surveyor.cpp
  src/terrain_mesh.cpp
  src/surface_mesh.cpp
  src/occupancy.cpp
  src/far_tolerance.cpp
  src/sun.cpp
  src/goal_source.cpp
  src/dispenser.cpp
  src/qsbr.cpp
  src/slope_normal.cpp
  src/surveyor_draw.cpp
  src/terrain_node_mesh.cpp
  src/sub_cubes.cpp
  src/blocks.cpp
  src/cube.cpp
  src/chunk.cpp
  src/state_table.cpp
  src/bitmask_mesh.cpp
  src/chunk_mesh.cpp
  src/chunk_world.cpp
  src/placement.cpp
  src/hands.cpp
  src/intentions.cpp
  src/bindings.cpp
  src/dev_views.cpp
  src/translucency.cpp
  src/staging.cpp
  src/png_write.cpp
  src/terrain_dump.cpp
  src/block_mesh.cpp
  src/camera.cpp
  src/scenario.cpp
  src/tools.cpp)
target_include_directories(beacon_core PUBLIC src)
# shaders/variants.glsl is also C++ (the mesher and ghosts pick variant-set tiles with it).
target_include_directories(beacon_core PRIVATE shaders)
# Key codes come from GLFW's header (bindings.cpp, tests); no GLFW linking.
target_include_directories(beacon_core SYSTEM PUBLIC $<TARGET_PROPERTY:glfw,INTERFACE_INCLUDE_DIRECTORIES>)
target_compile_definitions(beacon_core PUBLIC GLM_FORCE_DEPTH_ZERO_TO_ONE GLM_FORCE_RADIANS GLFW_INCLUDE_NONE)
target_compile_options(beacon_core PRIVATE ${BEACON_WARNINGS})
# The far surfaces' bisection and coarse slope normals optimised in Debug too (as the Cartographer,
# so Debug stays playable): at -O0 its error pass takes about 5 ms a node.
set_source_files_properties(src/surface_mesh.cpp src/slope_normal.cpp PROPERTIES COMPILE_OPTIONS "$<$<CONFIG:Debug>:-O2>")
target_link_libraries(beacon_core PUBLIC glm::glm nlohmann_json::nlohmann_json stb_impl blake3 beacon_log beacon_telemetry
  beacon_uid beacon_cartographer)

add_executable(beacon
  src/main.cpp
  src/app.cpp
  src/app_input.cpp
  src/dev_overlays.cpp
  src/game.cpp
  src/harness_checks.cpp
  src/quad_check.cpp
  src/alloc_count.cpp
  src/soak.cpp
  src/scene.cpp
  src/dev_ui.cpp
  src/vk_context.cpp
  src/renderer.cpp
  src/renderer_setup.cpp
  src/render_graph.cpp
  src/gbuffer.cpp
  src/texture.cpp)
add_dependencies(beacon shaders)
target_include_directories(beacon PRIVATE src shaders ${SHADER_OUT_DIR})  # shaders: heat.glsl is also C++
target_compile_definitions(beacon PRIVATE
  GLM_FORCE_DEPTH_ZERO_TO_ONE
  GLM_FORCE_RADIANS
  GLFW_INCLUDE_NONE
  VULKAN_HPP_NO_STRUCT_CONSTRUCTORS
  BEACON_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets"
  BEACON_SCENARIO_DIR="${CMAKE_CURRENT_SOURCE_DIR}/scenarios"
  BEACON_VERSION="v${PROJECT_VERSION}"
  BEACON_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
  BEACON_VERSION_MINOR=${PROJECT_VERSION_MINOR}
  BEACON_VERSION_PATCH=${PROJECT_VERSION_PATCH}
  $<$<CONFIG:Debug>:BEACON_VALIDATION=1>)
target_compile_options(beacon PRIVATE ${BEACON_WARNINGS})
target_link_libraries(beacon PRIVATE
  Vulkan::Vulkan glfw glm::glm GPUOpen::VulkanMemoryAllocator vk-bootstrap::vk-bootstrap
  thirdparty_impl mesh_pool imgui beacon_core)

# ---------------------------------------------------------------------------
# Tests (deps/testing): one executable with an in-house CHECK macro, plus
# Python tool checks. Pure logic only; `ctest --test-dir build` runs
# headlessly.
# ---------------------------------------------------------------------------
enable_testing()
find_package(Python3 REQUIRED COMPONENTS Interpreter)

add_executable(beacon_tests
  tests/beacon_tests.cpp
  tests/test_support.cpp
  tests/tests_coords.cpp
  tests/tests_frustum.cpp
  tests/tests_lattice_noise.cpp
  tests/tests_identity.cpp
  tests/tests_states.cpp
  tests/tests_chunk.cpp
  tests/tests_digest.cpp
  tests/tests_representation.cpp
  tests/tests_equivalence.cpp
  tests/tests_mesh_equivalence.cpp
  tests/tests_orientation.cpp
  tests/tests_blocks.cpp
  tests/tests_shading.cpp
  tests/tests_sun.cpp
  tests/tests_world.cpp
  tests/tests_meshing.cpp
  tests/tests_placement.cpp
  tests/tests_input.cpp
  tests/tests_translucency.cpp
  tests/tests_cutout.cpp
  tests/tests_release_queue.cpp
  tests/tests_goal_source.cpp
  tests/tests_qsbr.cpp
  tests/tests_log.cpp
  tests/tests_telemetry.cpp
  src/alloc_count.cpp  # the allocation counter (the logger's test)
  tests/tests_staging.cpp
  tests/tests_mesh_pool.cpp
  tests/tests_tools.cpp
  tests/tests_scenario.cpp
  tests/tests_cartographer.cpp
  tests/tests_terrain_tree.cpp
  tests/time_noise.cpp  # stock FastNoise2 as the reference (v0.2.16 step d, step 4)
  tests/measurements.cpp)
target_include_directories(beacon_tests PRIVATE tests shaders)  # tests include shaders/pbr.glsl as C++
target_compile_options(beacon_tests PRIVATE ${BEACON_WARNINGS} -ffp-contract=off)  # the reference recursion (tests_cartographer.cpp)
target_link_libraries(beacon_tests PRIVATE beacon_core beacon_noise FastNoise mesh_pool Threads::Threads)
target_compile_definitions(beacon_tests PRIVATE BEACON_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets"
                                               BEACON_SCENARIO_DIR="${CMAKE_CURRENT_SOURCE_DIR}/scenarios"
                                               BEACON_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests")
# The randomized equivalence test is the long pole: its own ctest entry, so it
# runs beside the rest under `ctest -j`.
add_test(NAME beacon_tests COMMAND beacon_tests --skip-equivalence)
add_test(NAME beacon_equivalence COMMAND beacon_tests --only-equivalence)
add_test(NAME cartographer_composition COMMAND beacon_tests --only-composition)
# In two parts each (v0.2.26), so ctest -j runs them side by side.
foreach(part 1 2)
  add_test(NAME terrain_tree_${part} COMMAND beacon_tests --only-terrain-tree=${part})
  add_test(NAME terrain_states_${part} COMMAND beacon_tests --only-terrain-states=${part})
endforeach()
# The classification under random tunings (v0.2.15 step i): checked against
# the generated data, whatever the tuning; one tuning a process.
foreach(n 1 2 3)
  add_test(NAME classification_tuning_${n} COMMAND beacon_tests --classification-tuning=${n})
endforeach()
# The mesh equivalence cases (versions.md v0.2.3 acceptance 3 and 4) one per
# entry, so `ctest -j` spreads them. A timeout on each: a hang fails, not waits.
set(MESH_EQUIVALENCE_CASES 1 2 3 4 5 6 7 8)
foreach(n ${MESH_EQUIVALENCE_CASES})
  add_test(NAME mesh_equivalence_${n} COMMAND beacon_tests --mesh-case=${n})
  set_tests_properties(mesh_equivalence_${n} PROPERTIES TIMEOUT 600)
endforeach()
set_tests_properties(beacon_tests beacon_equivalence cartographer_composition terrain_tree_1 terrain_tree_2 PROPERTIES TIMEOUT 600)

# Block definitions: the engine's --check-blocks is the one validator
# (v0.1.8), checking structure only. It accepts every shipped definition and
# rejects each negative fixture (tests/blocks_bad/) for the expected reason.
set(BLOCKS ${CMAKE_CURRENT_SOURCE_DIR}/assets/blocks)
set(BAD_BLOCKS ${CMAKE_CURRENT_SOURCE_DIR}/tests/blocks_bad)
set(EXPECT_FAIL ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/expect_failure.py)
add_test(NAME engine_loads_blocks COMMAND beacon --check-blocks --blocks ${BLOCKS})
# Negative fixtures: (name, reason).
set(BAD_FIXTURES
  "wrong_keys|do not match the orbit representatives"
  "not16|block textures are 16×16"
  "wrong_tiles|4 tiles of 16×16"
  "no_ulid|missing \"ulid\""
  "bad_ulid|is not 26 characters of Crockford base32"
  "dup_ulid|is also"
  "air_ulid|is air's"
  "reserved_property|\"orientation\" is reserved"
  "bad_domain|a mandatory one at least two"
  "no_initial|names each mandatory property's starting value"
  "too_many_states|has 1032 states"
  "cutout_translucent|\"cutout\" and \"translucency\" exclude each other")
foreach(entry ${BAD_FIXTURES})
  string(REPLACE "|" ";" parts "${entry}")
  list(GET parts 0 fixture)
  list(GET parts 1 why)
  add_test(NAME engine_rejects_${fixture}
    COMMAND ${EXPECT_FAIL} "${why}" $<TARGET_FILE:beacon> --check-blocks --blocks ${BAD_BLOCKS}/${fixture})
endforeach()
# The capture comparison's visible-difference gate (tools/imgdiff.py --tolerant).
add_test(NAME imgdiff_visible
  COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/imgdiff_selftest.py)
# The world comparer (tools/compare_worlds.py, v0.2.23 a) on records written
# by hand: compatible, a conflict, more detail, a certain node contradicted,
# bounds past the margin, headers that differ.
if(BEACON_TSAN)
  # What runs on two threads, under ThreadSanitizer: any report fails it.
  add_test(NAME tsan_concurrency COMMAND beacon_tests --only-concurrency)
  set_tests_properties(tsan_concurrency PROPERTIES ENVIRONMENT "TSAN_OPTIONS=halt_on_error=1 exitcode=66")
endif()
# The Dispenser's role headers (v0.2.23 f): each included only where its role is.
add_test(NAME dispenser_headers
  COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_dispenser_headers.py ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME compare_worlds_selftest
  COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/compare_worlds_selftest.py)
# Nothing in the engine prints except through the logger (v0.2.7 acceptance 7).
add_test(NAME no_direct_output
  COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/check_no_direct_output.py ${CMAKE_CURRENT_SOURCE_DIR}/src)
# The Cartographer's include boundary (versions.md v0.2.11 step a): its sources
# reach only the allowed headers, and a fixture that includes a world header fails.
add_test(NAME include_boundary
  COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_includes.py
          ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/src/cartographer)
add_test(NAME include_boundary_rejects_fixture
  COMMAND ${EXPECT_FAIL} "chunk_world.h"
          ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_includes.py
          ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/tests/include_fixture)
# The terrain dump (versions.md v0.2.11 step f, acceptance 8): runs headlessly
# and writes every file it lists.
add_test(NAME dump_terrain
  COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/check_dump_terrain.py
          $<TARGET_FILE:beacon> ${CMAKE_CURRENT_BINARY_DIR}/test_out/dump_terrain)
set_tests_properties(dump_terrain PROPERTIES TIMEOUT 600)
# The ULID minting tool: well formed, distinct, monotonic; --add only inserts.
add_test(NAME mint_ulid
  COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/check_mint_ulid.py
          ${CMAKE_CURRENT_SOURCE_DIR}/tools/mint_ulid.py ${CMAKE_CURRENT_BINARY_DIR}/test_out/mint_ulid)
# The texture generator creates its output directory and reproduces the
# committed assets byte for byte.
add_test(NAME gen_block_texture
  COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/check_gen_block_texture.py
          ${CMAKE_CURRENT_SOURCE_DIR}/tools/gen_block_texture.py ${BLOCKS}
          ${CMAKE_CURRENT_BINARY_DIR}/test_out/gen_block_texture)

# The gap signals go quiet (versions.md v0.2.13 acceptance 7): a short run
# under Xvfb on lavapipe, Release only (owner, 2026-12-04: in ctest if 20 s or
# less); skipped without Xvfb or lavapipe.
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  add_test(NAME seen_check
    COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/check_seen.py
            $<TARGET_FILE:beacon> ${CMAKE_CURRENT_SOURCE_DIR}/scenarios/terrain/seen.json)
  # Alone: lavapipe shares the CPU, and the check is timed.
  set_tests_properties(seen_check PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60 RUN_SERIAL TRUE)
endif()

# Debug builds request validation; with every layer disabled the binary must
# report `validation: off` and exit non-zero before it needs a display.
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  add_test(NAME validation_missing_fails
    COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/check_validation_missing.py
            $<TARGET_FILE:beacon> ${CMAKE_CURRENT_SOURCE_DIR}/scenarios/one-frame.json)
endif()
