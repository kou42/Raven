# ANS07: インストールとfind_package(RavenAnimation)への対応。RAVEN_ANIMATION_INSTALLが有効なときだけ読み込む。
include(CMakePackageConfigHelpers)
include(GNUInstallDirs)

set(raven_animation_package_directory "${CMAKE_INSTALL_LIBDIR}/cmake/RavenAnimation")

# フォルダの構成を保って配置する。Core / Mathの一部はRavenPhysicsの配布物と同じファイルなので、
# 同じ版のRavenから作る限り、同じ場所へ両方をインストールできる。
foreach(header IN LISTS RAVEN_ANIMATION_STANDALONE_HEADERS RAVEN_ANIMATION_STANDALONE_SUPPORT_HEADERS)
    get_filename_component(directory "${header}" DIRECTORY)
    install(FILES "${raven_animation_include_root}/Raven/${header}"
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/Raven/${directory}")
endforeach()

# DebugとReleaseを同じ場所へ配置できるように、Debugのファイル名を変える。
set_target_properties(RavenAnimationCPU PROPERTIES EXPORT_NAME AnimationCPU DEBUG_POSTFIX d)
install(TARGETS RavenAnimationCPU EXPORT RavenAnimationTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    INCLUDES DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
)
install(EXPORT RavenAnimationTargets NAMESPACE Raven:: DESTINATION "${raven_animation_package_directory}")
if(MSVC)
    # デバッグ情報は静的ライブラリの外にあるため、作られた場合は一緒に配置する。
    set(raven_animation_pdb_directory "${CMAKE_CURRENT_BINARY_DIR}/raven-animation-pdb/$<CONFIG>")
    set_target_properties(RavenAnimationCPU PROPERTIES
        COMPILE_PDB_NAME RavenAnimationCPU
        COMPILE_PDB_NAME_DEBUG RavenAnimationCPUd
        COMPILE_PDB_OUTPUT_DIRECTORY "${raven_animation_pdb_directory}"
    )
    install(FILES "${raven_animation_pdb_directory}/RavenAnimationCPU$<$<CONFIG:Debug>:d>.pdb"
        DESTINATION "${CMAKE_INSTALL_LIBDIR}" OPTIONAL)
endif()

configure_package_config_file("${CMAKE_CURRENT_LIST_DIR}/RavenAnimationConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/RavenAnimationConfig.cmake"
    INSTALL_DESTINATION "${raven_animation_package_directory}"
)
# 1.0までは、2番目の数字が変わると互換を保証しない。
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/RavenAnimationConfigVersion.cmake"
    VERSION "${PROJECT_VERSION}" COMPATIBILITY SameMinorVersion)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/RavenAnimationConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/RavenAnimationConfigVersion.cmake"
    DESTINATION "${raven_animation_package_directory}")
