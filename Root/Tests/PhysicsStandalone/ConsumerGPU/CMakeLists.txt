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

add_executable(RavenPhysicsExternalGPUConsumer ExternalGPUConsumerSmoke.cpp)
target_link_libraries(RavenPhysicsExternalGPUConsumer PRIVATE Raven::PhysicsGPU)
if(RAVEN_PHYSICS_ENABLE_GPU_OPENGL)
    target_link_libraries(RavenPhysicsExternalGPUConsumer PRIVATE Raven::PhysicsGPUOpenGL)
    target_compile_definitions(RavenPhysicsExternalGPUConsumer PRIVATE CONSUMER_USES_OPENGL=1)
endif()
if(RAVEN_PHYSICS_ENABLE_GPU_VULKAN)
    target_link_libraries(RavenPhysicsExternalGPUConsumer PRIVATE Raven::PhysicsGPUVulkan)
    # コンパイル済みのShaderは、Ravenのビルドがこのフォルダへ作る。
    target_compile_definitions(RavenPhysicsExternalGPUConsumer PRIVATE CONSUMER_USES_VULKAN=1
        CONSUMER_SHADER_BINARY_DIRECTORY="${RAVEN_PHYSICS_GPU_SHADER_BINARY_DIRECTORY}")
endif()
if(RAVEN_PHYSICS_ENABLE_GPU_DX12)
    target_link_libraries(RavenPhysicsExternalGPUConsumer PRIVATE Raven::PhysicsGPUDX12)
    target_compile_definitions(RavenPhysicsExternalGPUConsumer PRIVATE CONSUMER_USES_DX12=1
        CONSUMER_SHADER_BINARY_DIRECTORY="${RAVEN_PHYSICS_GPU_SHADER_BINARY_DIRECTORY}")
endif()
set_target_properties(RavenPhysicsExternalGPUConsumer PROPERTIES CXX_EXTENSIONS OFF)
enable_testing()
# Shaderの場所は実行時に明示する。Ravenは既定の場所を持たない。
add_test(NAME RavenPhysicsExternalGPUConsumer
    COMMAND RavenPhysicsExternalGPUConsumer "${RAVEN_SOURCE_DIR}/Root/Root/Raven/Assets/Shaders")
set_tests_properties(RavenPhysicsExternalGPUConsumer PROPERTIES TIMEOUT 120)
