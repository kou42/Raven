cmake_minimum_required(VERSION 3.24)
project(RavenStandalone VERSION 0.1.0 LANGUAGES NONE)

# 従来の Root.sln とは別の、CPU のみのソース利用入口。
option(RAVEN_BUILD_PHYSICS_STANDALONE "Build the Raven CPU physics static library" OFF)
option(RAVEN_PHYSICS_ENABLE_JOBS "Enable Raven Jobs and JobGraph execution" ON)
option(RAVEN_PHYSICS_USE_RAVEN_HEAP "Use Raven HeapAllocator for the default sparse grid index" ON)
# GPUは既定で無効。無効なら、GPUのソース、Graphics SDK、Shaderの道具を一切探さない。
option(RAVEN_PHYSICS_ENABLE_GPU "Build the optional Raven::PhysicsGPU library (no graphics SDK required)" OFF)
option(RAVEN_PHYSICS_ENABLE_GPU_OPENGL "Build the optional Raven::PhysicsGPUOpenGL backend (requires GLFW 3)" OFF)
option(RAVEN_PHYSICS_ENABLE_GPU_VULKAN "Build the optional Raven::PhysicsGPUVulkan backend (requires the Vulkan SDK, no window)" OFF)
option(RAVEN_PHYSICS_ENABLE_GPU_DX12 "Build the optional Raven::PhysicsGPUDX12 backend (Windows only, requires the Windows SDK, no window)" OFF)
# コンパイル済みShaderのビルド。VulkanとDirectX 12は、Backendを有効にすると既定で作る。自分で用意する場合はOFFにできる。
option(RAVEN_PHYSICS_BUILD_VULKAN_SHADERS "Compile the GPU physics shaders to SPIR-V (requires glslc)" ${RAVEN_PHYSICS_ENABLE_GPU_VULKAN})
option(RAVEN_PHYSICS_BUILD_DX12_SHADERS "Compile the GPU physics shaders to DXIL (requires dxc)" ${RAVEN_PHYSICS_ENABLE_GPU_DX12})
option(RAVEN_PHYSICS_BUILD_TESTS "Build physics standalone regression tests" OFF)
# add_subdirectoryで取り込んだ場合は、利用側のインストールへRavenのファイルを混ぜない。
option(RAVEN_PHYSICS_INSTALL "Generate install rules and the RavenPhysics CMake package" ${PROJECT_IS_TOP_LEVEL})
# ANS07: Scene、Physics、Renderer、Jobsを使わないAnimation。Physicsのライブラリとは独立に選択できる。
option(RAVEN_BUILD_ANIMATION_STANDALONE "Build the Raven CPU animation static library" OFF)
option(RAVEN_ANIMATION_BUILD_TESTS "Build animation standalone regression tests" OFF)
option(RAVEN_ANIMATION_INSTALL "Generate install rules and the RavenAnimation CMake package" ${PROJECT_IS_TOP_LEVEL})

if(RAVEN_ANIMATION_BUILD_TESTS AND NOT RAVEN_BUILD_ANIMATION_STANDALONE)
    message(FATAL_ERROR "RAVEN_ANIMATION_BUILD_TESTS requires RAVEN_BUILD_ANIMATION_STANDALONE")
endif()

if(RAVEN_PHYSICS_BUILD_TESTS AND NOT RAVEN_BUILD_PHYSICS_STANDALONE)
    message(FATAL_ERROR "RAVEN_PHYSICS_BUILD_TESTS requires RAVEN_BUILD_PHYSICS_STANDALONE")
endif()
if(RAVEN_PHYSICS_ENABLE_GPU AND NOT RAVEN_BUILD_PHYSICS_STANDALONE)
    message(FATAL_ERROR "RAVEN_PHYSICS_ENABLE_GPU requires RAVEN_BUILD_PHYSICS_STANDALONE")
endif()
if(RAVEN_PHYSICS_ENABLE_GPU_OPENGL AND NOT RAVEN_PHYSICS_ENABLE_GPU)
    message(FATAL_ERROR "RAVEN_PHYSICS_ENABLE_GPU_OPENGL requires RAVEN_PHYSICS_ENABLE_GPU")
endif()
foreach(gpu_option ENABLE_GPU_VULKAN ENABLE_GPU_DX12 BUILD_VULKAN_SHADERS BUILD_DX12_SHADERS)
    if(RAVEN_PHYSICS_${gpu_option} AND NOT RAVEN_PHYSICS_ENABLE_GPU)
        message(FATAL_ERROR "RAVEN_PHYSICS_${gpu_option} requires RAVEN_PHYSICS_ENABLE_GPU")
    endif()
endforeach()
if(RAVEN_PHYSICS_ENABLE_GPU_DX12 AND NOT WIN32)
    message(FATAL_ERROR "RAVEN_PHYSICS_ENABLE_GPU_DX12 is only available on Windows")
endif()

if(RAVEN_BUILD_PHYSICS_STANDALONE)
    enable_language(CXX)
    include(cmake/RavenPhysicsSources.cmake)

    set(raven_include_root "${CMAKE_CURRENT_SOURCE_DIR}/Root/Root")
    set(raven_physics_sources)
    foreach(source IN LISTS RAVEN_PHYSICS_STANDALONE_SOURCES)
        if(NOT RAVEN_PHYSICS_ENABLE_JOBS AND source MATCHES "^(Core/Jobs/|Graph/)")
            continue()
        endif()
        if(NOT RAVEN_PHYSICS_USE_RAVEN_HEAP AND source STREQUAL "Core/Memory/HeapAllocator.cpp")
            continue()
        endif()
        list(APPEND raven_physics_sources "${raven_include_root}/Raven/${source}")
    endforeach()

    # 既定はPHS01の33 cpp、PHS03のField / Grid / SDF 7 cpp、PHS04A/04Bの衝突形状・候補11 cpp、PHS05A/05Bの剛体10 cpp、PHS06A/06Bの各Domain 63 cpp、PHS07の連成・固定Step 7 cpp、PHS09のJobGroup 1 cpp。Jobs/GraphとHeapAllocatorは独立に選択できる。
    add_library(RavenPhysicsCPU STATIC ${raven_physics_sources})
    add_library(Raven::PhysicsCPU ALIAS RavenPhysicsCPU)
    target_compile_features(RavenPhysicsCPU PUBLIC cxx_std_23)
    set_target_properties(RavenPhysicsCPU PROPERTIES
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
    )
    target_include_directories(RavenPhysicsCPU PUBLIC "$<BUILD_INTERFACE:${raven_include_root}>")
    target_compile_definitions(RavenPhysicsCPU PUBLIC
        RAVEN_PHYSICS_ENABLE_JOBS=$<BOOL:${RAVEN_PHYSICS_ENABLE_JOBS}>
        RAVEN_PHYSICS_USE_RAVEN_HEAP=$<BOOL:${RAVEN_PHYSICS_USE_RAVEN_HEAP}>
        RAVEN_PHYSICS_ENABLE_MEASUREMENTS=0
    )
    if(RAVEN_PHYSICS_ENABLE_JOBS)
        find_package(Threads REQUIRED)
        target_link_libraries(RavenPhysicsCPU PUBLIC Threads::Threads)
    endif()
    if(MSVC)
        # 既存 Raven.Common.props と同じ文字コード・標準ライブラリ設定を利用側にも適用。
        target_compile_options(RavenPhysicsCPU PUBLIC /utf-8)
        target_compile_definitions(RavenPhysicsCPU PUBLIC NOMINMAX _ENABLE_EXTENDED_ALIGNED_STORAGE)
    endif()

    if(RAVEN_PHYSICS_ENABLE_GPU)
        include(cmake/RavenPhysicsGPU.cmake)
    endif()

    if(RAVEN_PHYSICS_INSTALL)
        include(cmake/RavenPhysicsInstall.cmake)
    endif()

    if(RAVEN_PHYSICS_BUILD_TESTS)
        enable_testing()
        add_subdirectory(Root/Tests/PhysicsStandalone)
    endif()
endif()

if(RAVEN_BUILD_ANIMATION_STANDALONE)
    enable_language(CXX)
    include(cmake/RavenAnimationStandalone.cmake)
    if(RAVEN_ANIMATION_BUILD_TESTS)
        enable_testing()
        add_subdirectory(Root/Tests/AnimationStandalone)
    endif()
endif()
