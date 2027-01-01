# PHS08: 任意のGPU計算。CPUの一覧（RavenPhysicsSources.cmake）とは別に持ち、Raven::PhysicsCPUへは追加しない。
# Root/Root/Raven 相対。globは使用しない。
#
# Raven::PhysicsGPU。GPUを使う処理を抽象的なCompute命令（RHICompute.h）だけで書いた部分なので、
# Graphics SDK、ウィンドウ、特定のBackendを必要としない。Encoderは利用側が渡す。
set(RAVEN_PHYSICS_GPU_SOURCES
    Physics/Field/DenseSDF.cpp
    Physics/Field/SparseSDF.cpp
    Physics/Fluid/GPUGridFluid.cpp
    Physics/Fluid/GPUSPH.cpp
    Physics/Fluid/GPUSPHFallback.cpp
    Physics/Fluid/SPHExecution.cpp
    Physics/Numerical/Execution/GPUAMRDiffusion1D.cpp
    Physics/Numerical/Execution/GPUAMRGridResources.cpp
    Physics/Numerical/Execution/GPUGridPoisson.cpp
    Physics/Numerical/Execution/GPUSparseGridResources.cpp
    Physics/Standalone/GPUPhysicsShader.cpp
    Renderer/Compute/GPUComputeResources.cpp
    Renderer/Compute/GPUParallelReduction.cpp
    # 各Backendが共通で使う、Resourceの所属と記録単位の管理。複数のBackendを同時に使っても重複しないよう、ここに置く。
    Renderer/RHI/RHIExplicitComputeFrame.cpp
    Renderer/RHI/RHIResource.cpp
)

set(RAVEN_PHYSICS_GPU_HEADERS
    Physics/Field/DenseSDF.h
    Physics/Field/SparseSDF.h
    Physics/Fluid/GPUGridFluid.h
    Physics/Fluid/GPUSPH.h
    Physics/Fluid/GPUSPHFallback.h
    Physics/Fluid/SPHExecution.h
    Physics/Numerical/Execution/GPUAMRDiffusion1D.h
    Physics/Numerical/Execution/GPUAMRGridResources.h
    Physics/Numerical/Execution/GPUGridPoisson.h
    Physics/Numerical/Execution/GPUSparseGridResources.h
    Physics/Standalone/GPUPhysicsShader.h
    Renderer/Compute/GPUComputeResources.h
    Renderer/Compute/GPUParallelReduction.h
    Renderer/RHI/RHICompute.h
    Renderer/RHI/RHIExplicitComputeFrame.h
    Renderer/RHI/RHIResource.h
)

# Raven::PhysicsGPUOpenGL。OpenGLのEncoderと、ContextとResourceの所属の管理だけを含む。
# 描画用のDevice、Texture、Pipeline、Window、Sceneは含まない。gladはRoot/Root/src/glad.cを使う。
set(RAVEN_PHYSICS_GPU_OPENGL_SOURCES
    Platform/OpenGL/OpenGLContextRegistry.cpp
    Platform/OpenGL/RHI/OpenGLCompute.cpp
)

set(RAVEN_PHYSICS_GPU_OPENGL_HEADERS
    Platform/OpenGL/OpenGLContextRegistry.h
    Platform/OpenGL/RHI/OpenGLCompute.h
)

# Raven::PhysicsGPUVulkan。Scene描画と共通のEncoderと、ウィンドウを使わないContextだけを含む。
set(RAVEN_PHYSICS_GPU_VULKAN_SOURCES
    Platform/Vulkan/VulkanCompute.cpp
    Platform/Vulkan/VulkanComputeContext.cpp
)

# Vulkanの型を含むVulkanCompute.hは内部用で、利用側へは公開しない。
set(RAVEN_PHYSICS_GPU_VULKAN_HEADERS
    Platform/Vulkan/VulkanComputeContext.h
)

# Raven::PhysicsGPUDX12。Scene描画と共通のEncoderと、ウィンドウを使わないContextだけを含む。Windowsだけで使える。
set(RAVEN_PHYSICS_GPU_DX12_SOURCES
    Platform/DirectX12/DX12Compute.cpp
    Platform/DirectX12/DX12ComputeContext.cpp
)

# DirectX 12の型を含むDX12Compute.hは内部用で、利用側へは公開しない。
set(RAVEN_PHYSICS_GPU_DX12_HEADERS
    Platform/DirectX12/DX12ComputeContext.h
)
