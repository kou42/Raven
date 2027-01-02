cmake_minimum_required(VERSION 3.24)
project(RavenPhysicsExternalGPUConsumer LANGUAGES C CXX)

# このディレクトリは Raven の checkout 外へコピーして利用できる。GPUを使わない場合は、隣のConsumerを参照。
# RAVEN_SOURCE_DIRを渡すとソースから一緒にビルドし、渡さなければインストール済みのRavenPhysicsを使う。
# インストール先は、CMAKE_PREFIX_PATHで渡す。
set(RAVEN_SOURCE_DIR "" CACHE PATH "Path to the Raven repository (empty: use the installed package)")
# OpenGLのBackendを使わず、自分のRHIComputeCommandEncoderを渡す場合はOFFのままにする。その場合GLFWは不要。
option(RAVEN_PHYSICS_ENABLE_GPU_OPENGL "Use the OpenGL backend (requires GLFW 3)" OFF)
# Vulkanはウィンドウを必要としない。Vulkan SDK（ヘッダー、Loader。ソースから使う場合はglslcも）が必要。
option(RAVEN_PHYSICS_ENABLE_GPU_VULKAN "Use the Vulkan backend (requires the Vulkan SDK)" OFF)
# DirectX 12もウィンドウを必要としない。Windowsだけで使え、Windows SDK（ソースから使う場合はdxcを含む）が必要。
option(RAVEN_PHYSICS_ENABLE_GPU_DX12 "Use the DirectX 12 backend (Windows only)" OFF)
if(RAVEN_SOURCE_DIR STREQUAL "")
    set(components GPU)
    if(RAVEN_PHYSICS_ENABLE_GPU_OPENGL)
        list(APPEND components GPUOpenGL)
    endif()
    if(RAVEN_PHYSICS_ENABLE_GPU_VULKAN)
        list(APPEND components GPUVulkan)
    endif()
    if(RAVEN_PHYSICS_ENABLE_GPU_DX12)
        list(APPEND components GPUDX12)
    endif()
    find_package(RavenPhysics 0.1 CONFIG REQUIRED COMPONENTS ${components})
    set(shader_source_directory "${RavenPhysics_SHADER_SOURCE_DIR}")
    set(shader_binary_directory "${RavenPhysics_SHADER_BINARY_DIR}")
elseif(EXISTS "${RAVEN_SOURCE_DIR}/cmake/RavenPhysicsGPU.cmake")
    set(RAVEN_BUILD_PHYSICS_STANDALONE ON)
    set(RAVEN_PHYSICS_ENABLE_GPU ON)
    set(RAVEN_PHYSICS_BUILD_TESTS OFF)
    add_subdirectory("${RAVEN_SOURCE_DIR}" raven-physics)
    set(shader_source_directory "${RAVEN_SOURCE_DIR}/Root/Root/Raven/Assets/Shaders")
    # VulkanとDirectX 12のコンパイル済みのShaderは、Ravenのビルドがこのフォルダへ作る。
    set(shader_binary_directory "${RAVEN_PHYSICS_GPU_SHADER_BINARY_DIRECTORY}")
else()
    message(FATAL_ERROR "RAVEN_SOURCE_DIR is not the Raven repository root")
endif()

enable_testing()

# 使うBackendの例だけを作る。1つのBackendだけを使うアプリは、その例のソースとリンクだけを写せばよい。
function(add_example name source library argument)
    add_executable(${name} ${source} ExampleSimulation.cpp)
    target_link_libraries(${name} PRIVATE ${library})
    set_target_properties(${name} PROPERTIES CXX_EXTENSIONS OFF)
    # Shaderの場所は実行時に明示する。Ravenは既定の場所を持たない。
    add_test(NAME ${name} COMMAND ${name} ${argument})
    set_tests_properties(${name} PROPERTIES TIMEOUT 120)
endfunction()

add_example(RavenPhysicsExampleCPU CpuFallbackExample.cpp Raven::PhysicsGPU "")
if(RAVEN_PHYSICS_ENABLE_GPU_OPENGL)
    add_example(RavenPhysicsExampleOpenGL OpenGLExample.cpp Raven::PhysicsGPUOpenGL
        "${shader_source_directory}")
endif()
if(RAVEN_PHYSICS_ENABLE_GPU_VULKAN)
    add_example(RavenPhysicsExampleVulkan VulkanExample.cpp Raven::PhysicsGPUVulkan "${shader_binary_directory}")
endif()
if(RAVEN_PHYSICS_ENABLE_GPU_DX12)
    add_example(RavenPhysicsExampleDX12 DX12Example.cpp Raven::PhysicsGPUDX12 "${shader_binary_directory}")
endif()
