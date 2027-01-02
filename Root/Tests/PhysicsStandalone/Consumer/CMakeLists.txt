cmake_minimum_required(VERSION 3.24)
project(RavenPhysicsExternalConsumer LANGUAGES CXX)

# このディレクトリは Raven の checkout 外へコピーして利用できる。
# RAVEN_SOURCE_DIRを渡すとソースから一緒にビルドし、渡さなければインストール済みのRavenPhysicsを使う。
# インストール先は、CMAKE_PREFIX_PATHで渡す。
set(RAVEN_SOURCE_DIR "" CACHE PATH "Path to the Raven repository (empty: use the installed package)")
if(RAVEN_SOURCE_DIR STREQUAL "")
    find_package(RavenPhysics 0.1 CONFIG REQUIRED)
elseif(EXISTS "${RAVEN_SOURCE_DIR}/cmake/RavenPhysicsSources.cmake")
    set(RAVEN_BUILD_PHYSICS_STANDALONE ON)
    set(RAVEN_PHYSICS_BUILD_TESTS OFF)
    add_subdirectory("${RAVEN_SOURCE_DIR}" raven-physics)
else()
    message(FATAL_ERROR "RAVEN_SOURCE_DIR is not the Raven repository root")
endif()

add_executable(RavenPhysicsExternalConsumer ExternalConsumerSmoke.cpp)
target_link_libraries(RavenPhysicsExternalConsumer PRIVATE Raven::PhysicsCPU)
set_target_properties(RavenPhysicsExternalConsumer PROPERTIES CXX_EXTENSIONS OFF)
enable_testing()
add_test(NAME RavenPhysicsExternalConsumer COMMAND RavenPhysicsExternalConsumer)
set_tests_properties(RavenPhysicsExternalConsumer PROPERTIES TIMEOUT 120)
