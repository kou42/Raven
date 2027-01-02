#!/usr/bin/env bash
# Muninn（Scene状態の巻き戻し）の一致試験を clang++ でビルドし、試験と計測を実行します。
# 使い方: scripts/test-linux-scene-rewind.sh [Debug|Release]
set -euo pipefail

configuration="${1:-Release}"
case "$configuration" in
    Debug) flags=(-O0 -g) ;;
    Release) flags=(-O2 -DNDEBUG) ;;
    *) echo "Usage: $0 [Debug|Release]" >&2; exit 2 ;;
esac

repo="$(cd "$(dirname "$0")/.." && pwd)"
output="$repo/artifacts/scene-rewind/linux-$configuration"
mkdir -p "$output"
cd "$repo/Root/Root"

# 物理とSceneに必要な範囲だけを選びます。PoolAllocator.cppは試験で使わず、clang 18とlibstdc++の組では
# std::unique_ptr<std::byte, AlignedDeleter> の初期化がエラーになるため除きます。
mapfile -t sources < <(
    find Raven/Physics Raven/Core/Memory Raven/Core/Jobs Raven/Core/Containers Raven/Diagnostics Raven/Math -name '*.cpp' |
        grep -vE '/(Debug|Tests|Windows)/|GPU|Windows|PoolAllocator' | sort
    printf '%s\n' Raven/Core/{CPUProfiler,Input,JsonLexicalReader,JsonParser,JsonWriter}.cpp Raven/Renderer/Layer/Layer.cpp \
        Raven/Physics/Debug/PhysicsDebugRenderer.cpp \
        Raven/Animation/*.cpp Raven/Character/*.cpp Raven/Character/Debug/CharacterControllerDemo*.cpp \
        Raven/Gltf/{AccessorReader,AccessorReaderSkin,AnimationImporter,GlbReader,GltfDocument,MaterialImporter}.cpp \
        Raven/Gltf/{HumanoidSceneNormalization,NodeHierarchy,NodeHierarchyGraphView,SkinImporter,StaticMeshImporter}.cpp \
        Raven/Gltf/Skinned{BlendTreeRuntime,BlendTreeRuntimeOneShot,MeshImporter,MeshRuntime,MeshSceneSpawner,MotionMatchingRuntime}.cpp \
        Raven/Graph/Core/{AdjacencySnapshot,GraphResult}.cpp Raven/Renderer/RHI/RHIResource.cpp \
        Raven/Renderer/Mesh/{Mesh,PrimitiveMeshFactory}.cpp Raven/Renderer/Mesh/Deformation/*.cpp \
        Raven/Experiment/{Contracts/ExperimentSchema,Environments/SceneEnvironmentAdapter}.cpp \
        Raven/Scene/{Components,Entity,Scene,SceneAnimationSystem,SceneCamera,SceneCameraSystem,SceneGraph,SceneRewindHistory,SceneRewindParticipant,SceneSnapshot,SceneTransformSystem}.cpp \
        Raven/Scene/Tests/{SceneRewindHistorySelfTests,SceneRewindParticipantSelfTests,SceneRewindPhysicsSelfTests,SceneSnapshotSelfTests}.cpp \
        Raven/UI/{Core,Docking,Text,Widgets}/*.cpp Raven/Editor/EditorDockLayout.cpp \
        Raven/Editor/Panels/RewindRavenPanel.cpp Raven/Editor/Tests/RewindRavenPanelSelfTests.cpp
)
compile() {
    local source="$1"
    shift
    clang++ -std=c++23 -DGLFW_INCLUDE_NONE "$@" -I. -Iinclude -c "$source" -o "$OUTPUT/$(echo "$source" | tr '/.' '__').o"
}
export -f compile
export OUTPUT="$output"
rm -f "$output"/*.o
printf '%s\0' "${sources[@]}" ../Tests/SceneRewindTests.cpp |
    xargs -0 -P "$(nproc)" -I{} bash -c 'compile "$@"' _ {} "${flags[@]}" 2> "$output/build.log" ||
    { grep -m 10 'error' "$output/build.log" >&2; exit 1; }

# SceneはRendererなどWindows専用のモジュールも参照します。試験ではその関数を呼ばないため、未解決のままリンクします。
clang++ "$output"/*.o -o "$output/SceneRewindTests" -pthread -no-pie -Wl,--unresolved-symbols=ignore-all
"$output/SceneRewindTests" --measure | tee "$output/results.log"
