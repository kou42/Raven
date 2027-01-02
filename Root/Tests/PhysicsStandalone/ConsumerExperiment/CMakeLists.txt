cmake_minimum_required(VERSION 3.24)
project(RavenPhysicsExperimentConsumer LANGUAGES CXX)

# インストール済みのRavenPhysicsを使う、描画なしの実験の例（PHS10）。このディレクトリはcheckoutの外へコピーして使える。
# 物理はパッケージだけを使い、実験の記録・再生・一括実行はRavenのExperimentをソースからビルドする。
# 一括実行がJobGraphを使うため、Jobsを有効にしてインストールしたパッケージが必要になる。
find_package(RavenPhysics 0.1 CONFIG REQUIRED)
get_target_property(package_include Raven::PhysicsCPU INTERFACE_INCLUDE_DIRECTORIES)
if(NOT EXISTS "${package_include}/Raven/Core/Jobs/JobSystem.h")
    message(FATAL_ERROR "This example needs RavenPhysics installed with RAVEN_PHYSICS_ENABLE_JOBS=ON")
endif()
set(RAVEN_SOURCE_DIR "" CACHE PATH "Path to the Raven repository (for Raven/Experiment)")
set(raven "${RAVEN_SOURCE_DIR}/Root/Root")
if(NOT EXISTS "${raven}/Raven/Experiment/Core/ExperimentRunner.h")
    message(FATAL_ERROR "RAVEN_SOURCE_DIR is not the Raven repository root")
endif()

add_library(RavenExperiment STATIC
    "${raven}/Raven/Core/JsonLexicalReader.cpp"
    "${raven}/Raven/Data/DataDocument.cpp"
    "${raven}/Raven/Data/DataElement.cpp"
    "${raven}/Raven/Data/DataReader.cpp"
    "${raven}/Raven/Data/DataUtf8.cpp"
    "${raven}/Raven/Data/DataWriter.cpp"
    "${raven}/Raven/Data/Formats/Json/JsonParser.cpp"
    "${raven}/Raven/Data/Formats/Json/JsonWriter.cpp"
    "${raven}/Raven/Experiment/Batch/ExperimentBatchRunner.cpp"
    "${raven}/Raven/Experiment/Contracts/ExperimentSchema.cpp"
    "${raven}/Raven/Experiment/Core/ExperimentRunner.cpp"
    "${raven}/Raven/Experiment/Core/SeedSequence.cpp"
    "${raven}/Raven/Experiment/Environments/OscillatorEnvironment.cpp"
    "${raven}/Raven/Experiment/Recording/EpisodeReader.cpp"
    "${raven}/Raven/Experiment/Recording/EpisodeWriter.cpp"
    "${raven}/Raven/Experiment/Recording/ReplayVerifier.cpp"
    "${raven}/Raven/Experiment/Recording/RunStore.cpp")
# パッケージのヘッダーを先に探し、パッケージにないもの（Experiment、Data、JobGraph）だけをソースから読む。
# パッケージ側がSYSTEMになるため、ソース側もSYSTEMにして、リンクに書いた順序を保つ。
add_library(RavenExperimentHeaders INTERFACE)
target_include_directories(RavenExperimentHeaders SYSTEM INTERFACE "${raven}")
target_link_libraries(RavenExperiment PUBLIC Raven::PhysicsCPU RavenExperimentHeaders)

add_library(RigidBodyPush STATIC RigidBodyPushEnvironment.cpp)
target_link_libraries(RigidBodyPush PUBLIC RavenExperiment)

add_executable(ExperimentPhysicsTests ExperimentPhysicsTests.cpp)
add_executable(ExperimentPhysicsBenchmark ExperimentPhysicsBenchmark.cpp)
foreach(target RigidBodyPush ExperimentPhysicsTests ExperimentPhysicsBenchmark)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra)
    endif()
endforeach()
target_link_libraries(ExperimentPhysicsTests PRIVATE RigidBodyPush)
target_link_libraries(ExperimentPhysicsBenchmark PRIVATE RigidBodyPush)

enable_testing()
add_test(NAME ExperimentPhysics COMMAND ExperimentPhysicsTests)
# 計測が動くことだけを確認する。時間の合否は判定しない。
add_test(NAME ExperimentPhysicsBenchmarkSmoke COMMAND ExperimentPhysicsBenchmark --smoke)
