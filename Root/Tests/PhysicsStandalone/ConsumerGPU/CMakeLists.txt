cmake_minimum_required(VERSION 3.24)
project(RavenPhysicsExternalGPUConsumer LANGUAGES C CXX)

# このディレクトリは Raven の checkout 外へコピーして利用できる。GPUを使わない場合は、隣のConsumerを参照。
set(RAVEN_SOURCE_DIR "" CACHE PATH "Path to the Raven repository")
if(NOT EXISTS "${RAVEN_SOURCE_DIR}/cmake/RavenPhysicsGPU.cmake")
    message(FATAL_ERROR "Set RAVEN_SOURCE_DIR to the Raven repository root")
endif()
set(RAVEN_BUILD_PHYSICS_STANDALONE ON)
set(RAVEN_PHYSICS_ENABLE_GPU ON)
# OpenGLのBackendを使わず、自分のRHIComputeCommandEncoderを渡す場合はOFFのままにする。その場合GLFWは不要。
option(RAVEN_PHYSICS_ENABLE_GPU_OPENGL "Use the OpenGL backend (requires GLFW 3)" OFF)
# Vulkanはウィンドウを必要としない。Vulkan SDK（ヘッダー、Loader、glslc）が必要。
option(RAVEN_PHYSICS_ENABLE_GPU_VULKAN "Use the Vulkan backend (requires the Vulkan SDK)" OFF)
# DirectX 12もウィンドウを必要としない。Windowsだけで使え、Windows SDK（dxcを含む）が必要。
option(RAVEN_PHYSICS_ENABLE_GPU_DX12 "Use the DirectX 12 backend (Windows only)" OFF)
set(RAVEN_PHYSICS_BUILD_TESTS OFF)
add_subdirectory("${RAVEN_SOURCE_DIR}" raven-physics)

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
        "${RAVEN_SOURCE_DIR}/Root/Root/Raven/Assets/Shaders")
endif()
# VulkanとDirectX 12のコンパイル済みのShaderは、Ravenのビルドがこのフォルダへ作る。
if(RAVEN_PHYSICS_ENABLE_GPU_VULKAN)
    add_example(RavenPhysicsExampleVulkan VulkanExample.cpp Raven::PhysicsGPUVulkan "${RAVEN_PHYSICS_GPU_SHADER_BINARY_DIRECTORY}")
endif()
if(RAVEN_PHYSICS_ENABLE_GPU_DX12)
    add_example(RavenPhysicsExampleDX12 DX12Example.cpp Raven::PhysicsGPUDX12 "${RAVEN_PHYSICS_GPU_SHADER_BINARY_DIRECTORY}")
endif()
