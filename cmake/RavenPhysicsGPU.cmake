# PHS08: GPU計算の任意ターゲット。CMakeLists.txtから、RAVEN_PHYSICS_ENABLE_GPUが有効なときだけ読み込む。
include("${CMAKE_CURRENT_LIST_DIR}/RavenPhysicsGPUSources.cmake")

# GPU側からCPU側へだけ依存する。Raven::PhysicsCPUはGPU側を参照しない。
list(TRANSFORM RAVEN_PHYSICS_GPU_SOURCES PREPEND "${raven_include_root}/Raven/" OUTPUT_VARIABLE raven_physics_gpu_sources)
add_library(RavenPhysicsGPU STATIC ${raven_physics_gpu_sources})
add_library(Raven::PhysicsGPU ALIAS RavenPhysicsGPU)
set_target_properties(RavenPhysicsGPU PROPERTIES CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_link_libraries(RavenPhysicsGPU PUBLIC Raven::PhysicsCPU)

if(RAVEN_PHYSICS_ENABLE_GPU_OPENGL)
    enable_language(C)
    # 利用側が先にglfwを用意していれば、それを使う。無い場合だけ探す。取得はしない。
    if(NOT TARGET glfw)
        find_package(glfw3 3.3 REQUIRED)
    endif()
    list(TRANSFORM RAVEN_PHYSICS_GPU_OPENGL_SOURCES PREPEND "${raven_include_root}/Raven/"
        OUTPUT_VARIABLE raven_physics_gpu_opengl_sources)
    add_library(RavenPhysicsGPUOpenGL STATIC
        ${raven_physics_gpu_opengl_sources}
        "${raven_include_root}/src/glad.c"
    )
    add_library(Raven::PhysicsGPUOpenGL ALIAS RavenPhysicsGPUOpenGL)
    set_target_properties(RavenPhysicsGPUOpenGL PROPERTIES CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
    # glad.hは、ContextをCurrentにした後に関数を読み込む利用側にも必要。
    target_include_directories(RavenPhysicsGPUOpenGL PUBLIC "$<BUILD_INTERFACE:${raven_include_root}/include>")
    target_link_libraries(RavenPhysicsGPUOpenGL PUBLIC Raven::PhysicsGPU glfw ${CMAKE_DL_LIBS})
endif()

if(RAVEN_PHYSICS_BUILD_VULKAN_SHADERS OR RAVEN_PHYSICS_BUILD_DX12_SHADERS)
    include("${CMAKE_CURRENT_LIST_DIR}/RavenPhysicsGPUShaders.cmake")
endif()

if(RAVEN_PHYSICS_ENABLE_GPU_VULKAN)
    find_package(Vulkan REQUIRED)
    list(TRANSFORM RAVEN_PHYSICS_GPU_VULKAN_SOURCES PREPEND "${raven_include_root}/Raven/"
        OUTPUT_VARIABLE raven_physics_gpu_vulkan_sources)
    add_library(RavenPhysicsGPUVulkan STATIC ${raven_physics_gpu_vulkan_sources})
    add_library(Raven::PhysicsGPUVulkan ALIAS RavenPhysicsGPUVulkan)
    set_target_properties(RavenPhysicsGPUVulkan PROPERTIES CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
    # 公開ヘッダーはVulkanの型を含まない。利用側に必要なのは、Loaderのリンクだけである。
    target_link_libraries(RavenPhysicsGPUVulkan PUBLIC Raven::PhysicsGPU PRIVATE Vulkan::Vulkan)
    if(TARGET RavenPhysicsGPUShadersVulkan)
        add_dependencies(RavenPhysicsGPUVulkan RavenPhysicsGPUShadersVulkan)
    endif()
endif()

if(RAVEN_PHYSICS_ENABLE_GPU_DX12)
    list(TRANSFORM RAVEN_PHYSICS_GPU_DX12_SOURCES PREPEND "${raven_include_root}/Raven/"
        OUTPUT_VARIABLE raven_physics_gpu_dx12_sources)
    add_library(RavenPhysicsGPUDX12 STATIC ${raven_physics_gpu_dx12_sources})
    add_library(Raven::PhysicsGPUDX12 ALIAS RavenPhysicsGPUDX12)
    set_target_properties(RavenPhysicsGPUDX12 PROPERTIES CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
    # 公開ヘッダーはDirectX 12の型を含まない。ライブラリはWindows SDKに含まれる。
    target_link_libraries(RavenPhysicsGPUDX12 PUBLIC Raven::PhysicsGPU PRIVATE d3d12 dxgi)
    if(TARGET RavenPhysicsGPUShadersDX12)
        add_dependencies(RavenPhysicsGPUDX12 RavenPhysicsGPUShadersDX12)
    endif()
endif()
