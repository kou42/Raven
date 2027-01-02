# PHS09: インストールとfind_package(RavenPhysics)への対応。CMakeLists.txtから、RAVEN_PHYSICS_INSTALLが有効なときだけ読み込む。
include(CMakePackageConfigHelpers)
include(GNUInstallDirs)

# 公開ヘッダー（RavenPhysicsSources.cmakeのRAVEN_PHYSICS_STANDALONE_HEADERS）が読み込むヘッダー。
# 公開ヘッダーのコンパイルに必要なので配布する。直接includeして使うものとしては保証しない。Root/Root/Raven 相対。
# 過不足はscripts/test-physics-standalone.pyが、実際の依存とインストールした結果から検出する。
set(RAVEN_PHYSICS_STANDALONE_SUPPORT_HEADERS
    Core/Base.h
    Core/Memory/Allocator.h
    Core/Memory/HeapAllocator.h
    Math/Math.h
    Math/MathAngle.h
    Math/MathAngle.inl
    Math/MathBit.h
    Math/MathBit.inl
    Math/MathConstants.h
    Math/MathEasing.h
    Math/MathEasing.inl
    Math/MathExponential.h
    Math/MathExponential.inl
    Math/MathInterpolation.h
    Math/MathInterpolation.inl
    Math/MathMatrix.h
    Math/MathMatrix.inl
    Math/MathNumeric.h
    Math/MathNumeric.inl
    Math/MathQuatanion.h
    Math/MathQuaternion.h
    Math/MathQuaternion.inl
    Math/MathRounding.h
    Math/MathRounding.inl
    Math/MathScalar.h
    Math/MathScalar.inl
    Math/MathTrigonometry.h
    Math/MathTrigonometry.inl
    Math/MathUtility.h
    Math/MathVector.h
    Math/MathVector.inl
    Math/Numerical/LinearAlgebra/DenseIterativeSolver.h
    Math/Numerical/LinearAlgebra/DenseIterativeSolver.inl
    Math/Numerical/LinearAlgebra/DenseMatrix.h
    Math/Numerical/LinearAlgebra/DenseMatrix.inl
    Math/Numerical/LinearAlgebra/MatrixFreeSolver.h
    Math/Numerical/LinearAlgebra/MatrixFreeSolver.inl
    Math/Numerical/LinearAlgebra/SparseMatrix.h
    Math/Numerical/LinearAlgebra/SparseMatrix.inl
    Math/Numerical/Optimization/LargeScaleOptimization.h
    Math/Numerical/Optimization/LargeScaleOptimization.inl
    Math/Numerical/Optimization/PreconditionedTrustRegionNewtonCG.h
    Math/Numerical/Optimization/PreconditionedTrustRegionNewtonCG.inl
    Math/Numerical/Optimization/TrustRegionNewtonCG.h
    Math/Numerical/Optimization/TrustRegionNewtonCG.inl
    Math/Tensor/Tensor.h
    Math/Tensor/Tensor.inl
    Physics/Collision/Geometry/TriangleMeshView.inl
    Physics/Collision/ProxyBroadPhase.inl
    Physics/Conservation/Core/ConservationScope.h
    Physics/Conservation/Core/ConservationValidity.h
    Physics/Conservation/Core/ConservationVector3.h
    Physics/Conservation/Diagnostics/ConservationTolerance.h
    Physics/Conservation/MassProperties/MassProperties.h
    Physics/Continuum/ContinuumTypes.inl
    Physics/Coupling/FluidRigidBodyKernel.inl
    Physics/Electromagnetism/ElectricCharge.h
    Physics/Numerical/AMR/AMRHierarchy.h
    Physics/Numerical/AMR/AMRPatch.h
    Physics/Numerical/AMR/AMRTransfer.h
    Physics/Numerical/Boundary/GridBoundary.h
    Physics/Numerical/Core/NumericalConcepts.h
    Physics/Numerical/Grid/FieldView.inl
    Physics/Numerical/Grid/TileView.h
    Physics/Numerical/Linear/LinearOperatorConcept.h
    Physics/Numerical/Linear/LinearPreconditioner.h
    Physics/Numerical/Linear/LinearSolveTypes.h
    Physics/Numerical/Linear/LinearSolver.inl
    Physics/Numerical/Operators/GridDifferential.h
    Physics/RigidBody/ContactPersistence.inl
    Physics/RigidBody/RigidBodySleep.inl
)
# 利用側がJobsの実行に使う場合に、直接includeする。Jobsを無効にした構成では配布しない。
set(RAVEN_PHYSICS_STANDALONE_JOBS_HEADERS
    Core/Jobs/JobGroup.h
    Core/Jobs/JobSystem.h
    Core/Jobs/JobSystem.inl
)
# GPU計算がOpenGLで実行時に読むGLSL。Root/Root/Raven/Assets/Shaders 相対。
set(RAVEN_PHYSICS_GPU_SHADER_SOURCES
    Compute/AMRDiffusion1D.comp
    Compute/GridPoisson.comp
    Compute/Reduction.comp
    DenseSDF.comp
    DenseSDF.inc
    GPUGridFluid.comp
    GPUSPH.comp
    SparseSDF.comp
    SparseSDF.inc
)

set(raven_physics_package_directory "${CMAKE_INSTALL_LIBDIR}/cmake/RavenPhysics")
set(raven_physics_shader_source_install "${CMAKE_INSTALL_DATADIR}/RavenPhysics/shaders/source")
set(raven_physics_shader_binary_install "${CMAKE_INSTALL_DATADIR}/RavenPhysics/shaders/binary")

# 一覧のファイルを、フォルダの構成を保って配置する。
function(raven_physics_install_files source_root destination)
    foreach(file IN LISTS ARGN)
        get_filename_component(directory "${file}" DIRECTORY)
        install(FILES "${source_root}/${file}" DESTINATION "${destination}/${directory}")
    endforeach()
endfunction()

# 構成要素ごとに別のexportへ分ける。利用側がCPUだけを使うとき、GLFWやVulkan SDKを探さずに済む。
# 2番目以降の引数は、公開ヘッダーのフォルダである。
function(raven_physics_install_target component)
    set(target "RavenPhysics${component}")
    # DebugとReleaseを同じ場所へ配置できるように、Debugのファイル名を変える。
    set_target_properties(${target} PROPERTIES EXPORT_NAME "Physics${component}" DEBUG_POSTFIX d)
    install(TARGETS ${target} EXPORT ${target}Targets
        ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
        INCLUDES DESTINATION ${ARGN}
    )
    install(EXPORT ${target}Targets NAMESPACE Raven:: DESTINATION "${raven_physics_package_directory}")
    if(MSVC)
        # デバッグ情報は静的ライブラリの外にあるため、作られた場合は一緒に配置する。
        set(pdb_directory "${CMAKE_CURRENT_BINARY_DIR}/raven-physics-pdb/$<CONFIG>")
        set_target_properties(${target} PROPERTIES
            COMPILE_PDB_NAME "${target}"
            COMPILE_PDB_NAME_DEBUG "${target}d"
            COMPILE_PDB_OUTPUT_DIRECTORY "${pdb_directory}"
        )
        install(FILES "${pdb_directory}/${target}$<$<CONFIG:Debug>:d>.pdb"
            DESTINATION "${CMAKE_INSTALL_LIBDIR}" OPTIONAL)
    endif()
endfunction()

set(raven_physics_headers ${RAVEN_PHYSICS_STANDALONE_HEADERS} ${RAVEN_PHYSICS_STANDALONE_SUPPORT_HEADERS})
if(RAVEN_PHYSICS_ENABLE_JOBS)
    list(APPEND raven_physics_headers ${RAVEN_PHYSICS_STANDALONE_JOBS_HEADERS})
endif()
set(raven_physics_components CPU)
if(RAVEN_PHYSICS_ENABLE_GPU)
    list(APPEND raven_physics_components GPU)
    list(APPEND raven_physics_headers ${RAVEN_PHYSICS_GPU_HEADERS})
    raven_physics_install_files("${raven_include_root}/Raven/Assets/Shaders" "${raven_physics_shader_source_install}"
        ${RAVEN_PHYSICS_GPU_SHADER_SOURCES})
    # 変換に使ったソースの写し（.source）は、ソースのフォルダを渡さない読み込みでは不要なので配布しない。
    install(FILES ${raven_physics_spirv_outputs} ${raven_physics_dxil_outputs}
        DESTINATION "${raven_physics_shader_binary_install}")
endif()
if(RAVEN_PHYSICS_ENABLE_GPU_OPENGL)
    list(APPEND raven_physics_components GPUOpenGL)
    list(APPEND raven_physics_headers ${RAVEN_PHYSICS_GPU_OPENGL_HEADERS})
    # 利用側が別のgladを持つ場合と混ざらないように、専用のフォルダへ置く。
    raven_physics_install_files("${raven_include_root}/include" "${CMAKE_INSTALL_INCLUDEDIR}/RavenPhysicsGlad"
        glad/glad.h KHR/khrplatform.h)
endif()
if(RAVEN_PHYSICS_ENABLE_GPU_VULKAN)
    list(APPEND raven_physics_components GPUVulkan)
    list(APPEND raven_physics_headers ${RAVEN_PHYSICS_GPU_VULKAN_HEADERS})
endif()
if(RAVEN_PHYSICS_ENABLE_GPU_DX12)
    list(APPEND raven_physics_components GPUDX12)
    list(APPEND raven_physics_headers ${RAVEN_PHYSICS_GPU_DX12_HEADERS})
endif()
raven_physics_install_files("${raven_include_root}/Raven" "${CMAKE_INSTALL_INCLUDEDIR}/Raven" ${raven_physics_headers})
foreach(component IN LISTS raven_physics_components)
    set(include_directories "${CMAKE_INSTALL_INCLUDEDIR}")
    if(component STREQUAL "GPUOpenGL")
        list(APPEND include_directories "${CMAKE_INSTALL_INCLUDEDIR}/RavenPhysicsGlad")
    endif()
    raven_physics_install_target(${component} ${include_directories})
endforeach()

configure_package_config_file("${CMAKE_CURRENT_LIST_DIR}/RavenPhysicsConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/RavenPhysicsConfig.cmake"
    INSTALL_DESTINATION "${raven_physics_package_directory}"
    PATH_VARS raven_physics_shader_source_install raven_physics_shader_binary_install
)
# 1.0までは、2番目の数字が変わると互換を保証しない。
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/RavenPhysicsConfigVersion.cmake"
    VERSION "${PROJECT_VERSION}" COMPATIBILITY SameMinorVersion)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/RavenPhysicsConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/RavenPhysicsConfigVersion.cmake"
    DESTINATION "${raven_physics_package_directory}")
