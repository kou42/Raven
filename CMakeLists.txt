cmake_minimum_required(VERSION 3.24)
project(RavenStandalone LANGUAGES NONE)

# 従来の Root.sln とは別の、CPU のみのソース利用入口。
option(RAVEN_BUILD_PHYSICS_STANDALONE "Build the Raven CPU physics static library" OFF)
option(RAVEN_PHYSICS_BUILD_TESTS "Build CPU physics standalone regression tests" OFF)

if(RAVEN_PHYSICS_BUILD_TESTS AND NOT RAVEN_BUILD_PHYSICS_STANDALONE)
    message(FATAL_ERROR "RAVEN_PHYSICS_BUILD_TESTS requires RAVEN_BUILD_PHYSICS_STANDALONE")
endif()

if(RAVEN_BUILD_PHYSICS_STANDALONE)
    enable_language(CXX)
    find_package(Threads REQUIRED)
    include(cmake/RavenPhysicsSources.cmake)

    set(raven_include_root "${CMAKE_CURRENT_SOURCE_DIR}/Root/Root")
    set(raven_physics_sources)
    foreach(source IN LISTS RAVEN_PHYSICS_STANDALONE_SOURCES)
        list(APPEND raven_physics_sources "${raven_include_root}/Raven/${source}")
    endforeach()

    # PHS01 では既存の Jobs/Graph 8 cpp を含める。任意化と target 分割は PHS02 以降。
    add_library(RavenPhysicsCPU STATIC ${raven_physics_sources})
    add_library(Raven::PhysicsCPU ALIAS RavenPhysicsCPU)
    target_compile_features(RavenPhysicsCPU PUBLIC cxx_std_23)
    set_target_properties(RavenPhysicsCPU PROPERTIES
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF
    )
    target_include_directories(RavenPhysicsCPU PUBLIC "$<BUILD_INTERFACE:${raven_include_root}>")
    target_link_libraries(RavenPhysicsCPU PUBLIC Threads::Threads)
    if(MSVC)
        # 既存 Raven.Common.props と同じ文字コード・標準ライブラリ設定を利用側にも適用。
        target_compile_options(RavenPhysicsCPU PUBLIC /utf-8)
        target_compile_definitions(RavenPhysicsCPU PUBLIC NOMINMAX _ENABLE_EXTENDED_ALIGNED_STORAGE)
    endif()

    if(RAVEN_PHYSICS_BUILD_TESTS)
        enable_testing()
        add_subdirectory(Root/Tests/PhysicsStandalone)
    endif()
endif()
