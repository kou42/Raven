cmake_minimum_required(VERSION 3.24)
project(RavenAnimationExternalConsumer LANGUAGES CXX)

# このディレクトリは Raven の checkout 外へコピーして利用できる。
# RAVEN_SOURCE_DIRを渡すとソースから一緒にビルドし、渡さなければインストール済みのRavenAnimationを使う。
# インストール先は、CMAKE_PREFIX_PATHで渡す。
set(RAVEN_SOURCE_DIR "" CACHE PATH "Path to the Raven repository (empty: use the installed package)")
if(RAVEN_SOURCE_DIR STREQUAL "")
    find_package(RavenAnimation 0.1 CONFIG REQUIRED)
elseif(EXISTS "${RAVEN_SOURCE_DIR}/cmake/RavenAnimationSources.cmake")
    set(RAVEN_BUILD_ANIMATION_STANDALONE ON)
    set(RAVEN_ANIMATION_BUILD_TESTS OFF)
    add_subdirectory("${RAVEN_SOURCE_DIR}" raven-animation)
else()
    message(FATAL_ERROR "RAVEN_SOURCE_DIR is not the Raven repository root")
endif()

add_executable(RavenAnimationExternalConsumer ExternalConsumer.cpp)
target_link_libraries(RavenAnimationExternalConsumer PRIVATE Raven::AnimationCPU)
set_target_properties(RavenAnimationExternalConsumer PROPERTIES CXX_EXTENSIONS OFF)
enable_testing()
add_test(NAME RavenAnimationExternalConsumer COMMAND RavenAnimationExternalConsumer)
set_tests_properties(RavenAnimationExternalConsumer PROPERTIES TIMEOUT 120)
