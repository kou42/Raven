#!/usr/bin/env bash
# AnimationBatchExecutor（Animation評価のJob実行）の試験をビルド・実行します。
# 使い方: scripts/test-linux-animation-jobs.sh [Debug|Release|Tsan|Asan] [--benchmark]
set -euo pipefail

configuration="${1:-Debug}"
case "$configuration" in
    Debug) flags=(-O0 -g) ;;
    Release) flags=(-O2 -DNDEBUG) ;;
    Tsan) flags=(-O1 -g -fsanitize=thread) ;;
    Asan) flags=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined) ;;
    *) echo "Usage: $0 [Debug|Release|Tsan|Asan] [--benchmark]" >&2; exit 2 ;;
esac

repo="$(cd "$(dirname "$0")/.." && pwd)"
output="$repo/artifacts/animation-jobs/linux-$configuration"
mkdir -p "$output"
cd "$repo"

sources=(
    Root/Root/Raven/Animation/{AnimationBatchExecutor,AnimationClip,AnimationRuntimeDebug,AnimationSystem,Animator}.cpp
    Root/Root/Raven/Animation/{AnimatorStateMachine,AnimatorStateMachineBlendTree,AnimatorStateMachineLocomotion}.cpp
    Root/Root/Raven/Animation/{BlendTree1D,PoseBlending,Skeleton,SkeletonPose}.cpp
    Root/Root/Raven/Core/Containers/{Name,String,StringView}.cpp
    Root/Root/Raven/Core/Memory/HeapAllocator.cpp
    Root/Root/Raven/Core/Jobs/{JobGroup,JobSystem}.cpp
    Root/Root/Raven/Core/Jobs/Graph/{CompiledJobGraph,JobGraphBuilder,JobGraphExecution,JobGraphExecutor,JobGraphProfile}.cpp
    Root/Root/Raven/Graph/Core/{AdjacencySnapshot,GraphResult}.cpp
    Root/Tests/AnimationBatchExecutorTests.cpp
)
compiler="${CXX:-g++}"
flags+=(-std=c++23 -pthread -I Root/Root)
export compiler output
printf '%s\0' "${sources[@]}" |
    xargs -0 -P "$(nproc)" -I{} bash -c '"$compiler" "${@:2}" -c "$1" -o "$output/$(basename "$1").o"' _ {} "${flags[@]}"
# 以前の一覧で作られたオブジェクトを混ぜないよう、今回ビルドしたものだけをリンクします。
objects=()
for source in "${sources[@]}"; do
    objects+=("$output/$(basename "$source").o")
done
"$compiler" "${flags[@]}" "${objects[@]}" -o "$output/AnimationBatchExecutorTests"
"$output/AnimationBatchExecutorTests" "${@:2}"
