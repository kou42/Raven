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
