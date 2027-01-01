# 既存テストは変更せず、実体を Raven::PhysicsCPU からリンクする。
function(raven_physics_test target)
    add_executable(${target} ${ARGN})
    target_link_libraries(${target} PRIVATE Raven::PhysicsCPU)
    set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF)
    add_test(NAME ${target} COMMAND ${target})
    set_tests_properties(${target} PROPERTIES TIMEOUT 120)
endfunction()

raven_physics_test(PhysicsStandaloneMassProperties
    MassPropertiesMain.cpp
    "${raven_include_root}/Raven/Physics/Tests/MassPropertiesSelfTests.cpp"
)
raven_physics_test(PhysicsStandaloneContinuumMaterial ../ContinuumMaterialTests.cpp)
raven_physics_test(PhysicsStandaloneConservationNumerical ../ConservationNumericalTests.cpp)

# 通常の static link で参照しない object の未解決記号も検出する。
add_executable(PhysicsStandaloneWholeArchive Consumer/ExternalConsumerSmoke.cpp)
target_link_libraries(PhysicsStandaloneWholeArchive PRIVATE
    "$<LINK_LIBRARY:WHOLE_ARCHIVE,Raven::PhysicsCPU>"
)
set_target_properties(PhysicsStandaloneWholeArchive PROPERTIES CXX_EXTENSIONS OFF)
add_test(NAME PhysicsStandaloneWholeArchive COMMAND PhysicsStandaloneWholeArchive)
set_tests_properties(PhysicsStandaloneWholeArchive PROPERTIES TIMEOUT 120)

# ヘッダーごとに別の翻訳単位を生成することで、他の include に偶然依存しないことを確認。
set(header_checks)
foreach(header IN LISTS RAVEN_PHYSICS_STANDALONE_HEADERS)
    string(REPLACE "/" "_" name "${header}")
    set(source "${CMAKE_CURRENT_BINARY_DIR}/headers/${name}.cpp")
    file(GENERATE OUTPUT "${source}" CONTENT "#include \"Raven/${header}\"\n")
    list(APPEND header_checks "${source}")
endforeach()
add_library(PhysicsStandaloneHeaderChecks OBJECT ${header_checks})
target_link_libraries(PhysicsStandaloneHeaderChecks PRIVATE Raven::PhysicsCPU)
set_target_properties(PhysicsStandaloneHeaderChecks PROPERTIES CXX_EXTENSIONS OFF)

# SPH、SoftBody、FrameAllocatorはPHS06Bで製品archiveへ加えたため、ここでは製品archiveだけをリンクする。
raven_physics_test(PhysicsStandalonePHS02 PHS02Tests.cpp)

# ODR: 同一実行ファイルに計測あり/なしの翻訳単位を混ぜない。
add_executable(PhysicsStandaloneMeasurement
    MeasurementTests.cpp
    "${raven_include_root}/Raven/Physics/Fluid/SPHSolver.cpp"
    "${raven_include_root}/Raven/Physics/Fluid/SPHKernel.cpp"
    "${raven_include_root}/Raven/Physics/Fluid/FluidSpatialHashGrid.cpp"
    "${raven_include_root}/Raven/Physics/Particle/ParticleSpatialHashGrid.cpp"
    "${raven_include_root}/Raven/Core/CPUProfiler.cpp"
    "${raven_include_root}/Raven/Diagnostics/DiagnosticAPI.cpp"
    "${raven_include_root}/Raven/Diagnostics/DiagnosticMeasurement.cpp"
    "${raven_include_root}/Raven/Diagnostics/DiagnosticCollector.cpp"
    "${raven_include_root}/Raven/Diagnostics/DiagnosticSink.cpp"
    "${raven_include_root}/Raven/Diagnostics/DiagnosticMetric.cpp"
    "${raven_include_root}/Raven/Diagnostics/DiagnosticMessage.cpp"
    "${raven_include_root}/Raven/Diagnostics/DiagnosticValidation.cpp"
    "${raven_include_root}/Raven/Diagnostics/Generated/MessageMetadata.generated.cpp"
    "${raven_include_root}/Raven/Diagnostics/EventBuffer.cpp"
    "${raven_include_root}/Raven/Diagnostics/MessageDictionary.cpp"
)
target_include_directories(PhysicsStandaloneMeasurement PRIVATE "${raven_include_root}")
target_compile_features(PhysicsStandaloneMeasurement PRIVATE cxx_std_23)
target_compile_definitions(PhysicsStandaloneMeasurement PRIVATE
    RAVEN_PHYSICS_ENABLE_JOBS=0
    RAVEN_PHYSICS_ENABLE_MEASUREMENTS=1
)
set_target_properties(PhysicsStandaloneMeasurement PROPERTIES CXX_EXTENSIONS OFF)
if(MSVC)
    target_compile_options(PhysicsStandaloneMeasurement PRIVATE /utf-8)
    target_compile_definitions(PhysicsStandaloneMeasurement PRIVATE NOMINMAX _ENABLE_EXTENDED_ALIGNED_STORAGE)
endif()
find_package(Threads REQUIRED)
target_link_libraries(PhysicsStandaloneMeasurement PRIVATE Threads::Threads)
add_test(NAME PhysicsStandaloneMeasurement COMMAND PhysicsStandaloneMeasurement)
set_tests_properties(PhysicsStandaloneMeasurement PROPERTIES TIMEOUT 120)

# PHS03: 製品archiveとCPU公開ヘッダーだけでField / Grid / SDFを評価する。
raven_physics_test(PhysicsStandalonePHS03 PHS03Tests.cpp)

# 従来のDenseSDF.h / SparseSDF.hのソース互換を、GPU実装をテスト専用に加えて確認する。
# GPU APIの宣言（RHICompute.h）だけを使い、Graphics SDKとBackendはリンクしない。製品archiveには追加しない。
raven_physics_test(PhysicsStandaloneSDFCompatibility
    SDFCompatibilityTests.cpp
    "${raven_include_root}/Raven/Physics/Field/DenseSDF.cpp"
    "${raven_include_root}/Raven/Physics/Field/SparseSDF.cpp"
)

# PHS04A / PHS04B: 製品archiveとCPU公開ヘッダーだけで衝突形状・接触と衝突候補を評価する。
raven_physics_test(PhysicsStandalonePHS04A PHS04ATests.cpp)
raven_physics_test(PhysicsStandalonePHS04B PHS04BTests.cpp)

# PHS05A / PHS05B: 製品archiveとCPU公開ヘッダーだけで剛体の計算と独立した剛体Worldを評価する。
raven_physics_test(PhysicsStandalonePHS05A PHS05ATests.cpp)
raven_physics_test(PhysicsStandalonePHS05B PHS05BTests.cpp)

# PHS06A / PHS06B: 製品archiveとCPU公開ヘッダーだけで、各Domainの計算を評価する。
raven_physics_test(PhysicsStandalonePHS06A PHS06ATests.cpp)
raven_physics_test(PhysicsStandalonePHS06B PHS06BTests.cpp)

# 既存の自己テストのうちSceneを使わないもの。assertで検査するため、ReleaseでもNDEBUGを定義しない。
raven_physics_test(PhysicsStandalonePHS06SelfTests
    PHS06SelfTestsMain.cpp
    "${raven_include_root}/Raven/Physics/Tests/ConservationLedgerSelfTests.cpp"
    "${raven_include_root}/Raven/Physics/Tests/ThermalConservationSelfTests.cpp"
    "${raven_include_root}/Raven/Physics/Tests/ElectromagneticConservationSelfTests.cpp"
    "${raven_include_root}/Raven/Physics/Tests/AstroConservationSelfTests.cpp"
    "${raven_include_root}/Raven/Physics/Tests/FluidConservationSelfTests.cpp"
    "${raven_include_root}/Raven/Physics/Tests/SoftBodyConservationSelfTests.cpp"
    "${raven_include_root}/Raven/Physics/Tests/ElectricPotentialFieldSelfTests.cpp"
    "${raven_include_root}/Raven/Physics/Tests/SoftBodySpatialHashSelfTests.cpp"
    "${raven_include_root}/Raven/Physics/Tests/SoftBodySelfCollisionSelfTests.cpp"
    "${raven_include_root}/Raven/Physics/Tests/SoftBodyParticleTriangleSelfCollisionSelfTests.cpp"
    "${raven_include_root}/Raven/Physics/Tests/SoftBodyVolumeConstraintSelfTests.cpp"
    "${raven_include_root}/Raven/Physics/Tests/SoftBodyIntegratedStepSelfTests.cpp"
    "${raven_include_root}/Raven/Physics/Tests/SoftBodyJellySelfTests.cpp"
)
target_compile_options(PhysicsStandalonePHS06SelfTests PRIVATE "$<IF:$<CXX_COMPILER_ID:MSVC>,/UNDEBUG,-UNDEBUG>")
raven_physics_test(PhysicsStandaloneContinuumAssembly ../ContinuumAssemblyTests.cpp)
raven_physics_test(PhysicsStandaloneContinuumConservation ../ContinuumConservationTests.cpp)
raven_physics_test(PhysicsStandaloneContinuumDynamics ../ContinuumDynamicsTests.cpp)
raven_physics_test(PhysicsStandaloneContinuumHyperelastic ../ContinuumHyperelasticTests.cpp)

# PHS07: 製品archiveとCPU公開ヘッダーだけで、連成、固定Step、保存量の台帳を評価する。
raven_physics_test(PhysicsStandalonePHS07 PHS07Tests.cpp)

# PHS08: 任意のGPU計算。GPUを無効にしたCPUだけの構成では、ここから下は何も作らない。
if(RAVEN_PHYSICS_ENABLE_GPU)
    set(raven_shader_directory "${raven_include_root}/Raven/Assets/Shaders")
    raven_physics_test(PhysicsStandalonePHS08 PHS08Tests.cpp)
    target_link_libraries(PhysicsStandalonePHS08 PRIVATE Raven::PhysicsGPU)
    target_compile_definitions(PhysicsStandalonePHS08 PRIVATE RAVEN_PHYSICS_SHADER_DIRECTORY="${raven_shader_directory}")

    # 参照しないobjectの未解決記号を検出する。GPU側のarchiveだけで閉じ、Backendを必要としないことを確認する。
    add_executable(PhysicsStandaloneGPUWholeArchive PHS08Tests.cpp)
    target_link_libraries(PhysicsStandaloneGPUWholeArchive PRIVATE
        "$<LINK_LIBRARY:WHOLE_ARCHIVE,Raven::PhysicsGPU>"
    )
    target_compile_definitions(PhysicsStandaloneGPUWholeArchive PRIVATE
        RAVEN_PHYSICS_SHADER_DIRECTORY="${raven_shader_directory}"
    )
    set_target_properties(PhysicsStandaloneGPUWholeArchive PROPERTIES CXX_EXTENSIONS OFF)
    add_test(NAME PhysicsStandaloneGPUWholeArchive COMMAND PhysicsStandaloneGPUWholeArchive)
    set_tests_properties(PhysicsStandaloneGPUWholeArchive PROPERTIES TIMEOUT 120)

    set(gpu_headers ${RAVEN_PHYSICS_GPU_HEADERS})
    set(gpu_header_libraries Raven::PhysicsGPU)

    raven_physics_test(PhysicsStandalonePGB02 PGB02ShaderTests.cpp)
    target_link_libraries(PhysicsStandalonePGB02 PRIVATE Raven::PhysicsGPU)
    string(SHA256 test_directory_hash "${CMAKE_CURRENT_BINARY_DIR}")
    target_compile_definitions(PhysicsStandalonePGB02 PRIVATE
        RAVEN_PHYSICS_SHADER_DIRECTORY="${raven_shader_directory}"
        RAVEN_PHYSICS_SHADER_BINARY_DIRECTORY="${RAVEN_PHYSICS_GPU_SHADER_BINARY_DIRECTORY}"
        # 複数の構成のテストを同時に実行しても、作業用のフォルダが重ならないようにする。
        RAVEN_PHYSICS_TEST_DIRECTORY_NAME="raven-pgb02-${test_directory_hash}-$<CONFIG>"
        RAVEN_PHYSICS_TEST_VULKAN_SHADERS=$<BOOL:${RAVEN_PHYSICS_BUILD_VULKAN_SHADERS}>
        RAVEN_PHYSICS_TEST_DX12_SHADERS=$<BOOL:${RAVEN_PHYSICS_BUILD_DX12_SHADERS}>
    )
    foreach(shader_target RavenPhysicsGPUShadersVulkan RavenPhysicsGPUShadersDX12)
        if(TARGET ${shader_target})
            add_dependencies(PhysicsStandalonePGB02 ${shader_target})
        endif()
    endforeach()
    if(RAVEN_PHYSICS_ENABLE_GPU_OPENGL)
        list(APPEND gpu_headers ${RAVEN_PHYSICS_GPU_OPENGL_HEADERS})
        list(APPEND gpu_header_libraries Raven::PhysicsGPUOpenGL)
        # OpenGL 4.3以上のContextを作れる環境でだけ実行できる。作れない場合は、成功扱いにせず失敗する。
        raven_physics_test(PhysicsStandalonePHS08OpenGL PHS08OpenGLTests.cpp GPUBackendComparison.cpp GPUBackendBenchmark.cpp)
        target_link_libraries(PhysicsStandalonePHS08OpenGL PRIVATE Raven::PhysicsGPUOpenGL)
        target_compile_definitions(PhysicsStandalonePHS08OpenGL PRIVATE
            RAVEN_PHYSICS_SHADER_DIRECTORY="${raven_shader_directory}"
        )
    endif()
    if(RAVEN_PHYSICS_ENABLE_GPU_VULKAN AND RAVEN_PHYSICS_BUILD_VULKAN_SHADERS)
        list(APPEND gpu_headers ${RAVEN_PHYSICS_GPU_VULKAN_HEADERS})
        list(APPEND gpu_header_libraries Raven::PhysicsGPUVulkan)
        # PGB03 / PGB04: ウィンドウは不要。計算に対応するVulkanのDeviceがない環境では、成功扱いにせず失敗する。
        raven_physics_test(PhysicsStandalonePGB03Vulkan PGB03VulkanTests.cpp GPUBackendComparison.cpp GPUBackendBenchmark.cpp)
        # テストは、送信の失敗を起こすために一部のVulkanの関数を置き換える。
        target_link_libraries(PhysicsStandalonePGB03Vulkan PRIVATE Raven::PhysicsGPUVulkan Vulkan::Vulkan)
        set(test_shader_directory "${CMAKE_CURRENT_BINARY_DIR}/test-shaders")
        file(MAKE_DIRECTORY "${test_shader_directory}")
        set(test_shader "${CMAKE_CURRENT_SOURCE_DIR}/PGB03Indirect.comp")
        add_custom_command(
            OUTPUT "${test_shader_directory}/PGB03IndirectWrite.spv" "${test_shader_directory}/PGB03IndirectCount.spv"
            COMMAND "${RAVEN_PHYSICS_GLSLC}" -DWRITE_ARGUMENTS "${test_shader}" -o "${test_shader_directory}/PGB03IndirectWrite.spv"
            COMMAND "${RAVEN_PHYSICS_GLSLC}" "${test_shader}" -o "${test_shader_directory}/PGB03IndirectCount.spv"
            DEPENDS "${test_shader}"
            VERBATIM
        )
        target_sources(PhysicsStandalonePGB03Vulkan PRIVATE
            "${test_shader_directory}/PGB03IndirectWrite.spv" "${test_shader_directory}/PGB03IndirectCount.spv"
        )
        target_compile_definitions(PhysicsStandalonePGB03Vulkan PRIVATE
            RAVEN_PHYSICS_SHADER_DIRECTORY="${raven_shader_directory}"
            RAVEN_PHYSICS_SHADER_BINARY_DIRECTORY="${RAVEN_PHYSICS_GPU_SHADER_BINARY_DIRECTORY}"
            RAVEN_PHYSICS_TEST_SHADER_DIRECTORY="${test_shader_directory}"
        )
    endif()
    if(RAVEN_PHYSICS_ENABLE_GPU_DX12 AND RAVEN_PHYSICS_BUILD_DX12_SHADERS)
        list(APPEND gpu_headers ${RAVEN_PHYSICS_GPU_DX12_HEADERS})
        list(APPEND gpu_header_libraries Raven::PhysicsGPUDX12)
        # PGB05 / PGB06: ウィンドウは不要。GPUがなければ、Windowsに含まれるWARPで実行する。
        raven_physics_test(PhysicsStandalonePGB05DX12 PGB05DX12Tests.cpp GPUBackendComparison.cpp GPUBackendBenchmark.cpp)
        target_link_libraries(PhysicsStandalonePGB05DX12 PRIVATE Raven::PhysicsGPUDX12 d3d12)
        set(test_shader_directory "${CMAKE_CURRENT_BINARY_DIR}/test-shaders")
        file(MAKE_DIRECTORY "${test_shader_directory}")
        set(test_shader "${CMAKE_CURRENT_SOURCE_DIR}/PGB03Indirect.hlsl")
        add_custom_command(
            OUTPUT "${test_shader_directory}/PGB03IndirectWrite.dxil" "${test_shader_directory}/PGB03IndirectCount.dxil"
            COMMAND "${RAVEN_PHYSICS_DXC}" -nologo -WX -T cs_6_0 -E CSMain -DWRITE_ARGUMENTS "${test_shader}"
                -Fo "${test_shader_directory}/PGB03IndirectWrite.dxil"
            COMMAND "${RAVEN_PHYSICS_DXC}" -nologo -WX -T cs_6_0 -E CSMain "${test_shader}"
                -Fo "${test_shader_directory}/PGB03IndirectCount.dxil"
            DEPENDS "${test_shader}"
            VERBATIM
        )
        target_sources(PhysicsStandalonePGB05DX12 PRIVATE
            "${test_shader_directory}/PGB03IndirectWrite.dxil" "${test_shader_directory}/PGB03IndirectCount.dxil"
        )
        target_compile_definitions(PhysicsStandalonePGB05DX12 PRIVATE
            RAVEN_PHYSICS_SHADER_DIRECTORY="${raven_shader_directory}"
            RAVEN_PHYSICS_SHADER_BINARY_DIRECTORY="${RAVEN_PHYSICS_GPU_SHADER_BINARY_DIRECTORY}"
            RAVEN_PHYSICS_TEST_SHADER_DIRECTORY="${test_shader_directory}"
        )
    endif()
    set(gpu_header_checks)
    foreach(header IN LISTS gpu_headers)
        string(REPLACE "/" "_" name "${header}")
        set(source "${CMAKE_CURRENT_BINARY_DIR}/gpu-headers/${name}.cpp")
        file(GENERATE OUTPUT "${source}" CONTENT "#include \"Raven/${header}\"\n")
        list(APPEND gpu_header_checks "${source}")
    endforeach()
    add_library(PhysicsStandaloneGPUHeaderChecks OBJECT ${gpu_header_checks})
    target_link_libraries(PhysicsStandaloneGPUHeaderChecks PRIVATE ${gpu_header_libraries})
    set_target_properties(PhysicsStandaloneGPUHeaderChecks PROPERTIES CXX_EXTENSIONS OFF)
endif()
