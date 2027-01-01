cmake_minimum_required(VERSION 3.24)
project(RavenPhysicsExternalConsumer LANGUAGES CXX)

# このディレクトリは Raven の checkout 外へコピーして利用できる。
# install/export は PHS09 の対象なので、PHS01 はソース利用を検証する。
set(RAVEN_SOURCE_DIR "" CACHE PATH "Path to the Raven repository")
if(NOT EXISTS "${RAVEN_SOURCE_DIR}/cmake/RavenPhysicsSources.cmake")
    message(FATAL_ERROR "Set RAVEN_SOURCE_DIR to the Raven repository root")
endif()
set(RAVEN_BUILD_PHYSICS_STANDALONE ON)
set(RAVEN_PHYSICS_BUILD_TESTS OFF)
add_subdirectory("${RAVEN_SOURCE_DIR}" raven-physics)

add_executable(RavenPhysicsExternalConsumer ExternalConsumerSmoke.cpp)
target_link_libraries(RavenPhysicsExternalConsumer PRIVATE Raven::PhysicsCPU)
set_target_properties(RavenPhysicsExternalConsumer PROPERTIES CXX_EXTENSIONS OFF)
enable_testing()
add_test(NAME RavenPhysicsExternalConsumer COMMAND RavenPhysicsExternalConsumer)
set_tests_properties(RavenPhysicsExternalConsumer PROPERTIES TIMEOUT 120)
