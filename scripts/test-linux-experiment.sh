#!/usr/bin/env bash
# CPU-onlyのExperimentと既存JobGraph回帰を同じ構成でビルド・実行する。
set -euo pipefail

configuration="${1:-Debug}"
case "$configuration" in
    Debug) flags=(-O0 -g) ;;
    Release) flags=(-O2 -DNDEBUG) ;;
    *) echo "Usage: $0 [Debug|Release]" >&2; exit 2 ;;
esac

repo="$(cd "$(dirname "$0")/.." && pwd)"
output="${RAVEN_EXPERIMENT_OUTPUT:-$repo/artifacts/experiment/linux-$configuration}"
mkdir -p "$output"
output="$(cd "$output" && pwd)"
cd "$repo"

sources=(
    Root/Root/Raven/Core/JsonLexicalReader.cpp
    Root/Root/Raven/Data/{DataDocument,DataElement,DataReader,DataWriter,DataUtf8}.cpp
    Root/Root/Raven/Data/Formats/Json/{JsonParser,JsonWriter}.cpp
    Root/Root/Raven/Experiment/Contracts/ExperimentSchema.cpp
    Root/Root/Raven/Experiment/Core/{ExperimentRunner,SeedSequence}.cpp
    Root/Root/Raven/Experiment/Environments/OscillatorEnvironment.cpp
    Root/Root/Raven/Experiment/Recording/{EpisodeReader,EpisodeWriter,RunStore,ReplayVerifier}.cpp
    Root/Root/Raven/Experiment/Batch/ExperimentBatchRunner.cpp
    Root/Root/Raven/Core/Jobs/JobSystem.cpp
    Root/Root/Raven/Core/Jobs/Graph/{CompiledJobGraph,JobGraphBuilder,JobGraphExecution,JobGraphExecutor,JobGraphProfile}.cpp
    Root/Root/Raven/Graph/Core/{AdjacencySnapshot,GraphResult}.cpp
)

compiler="${CXX:-g++}"
flags+=(-std=c++23 -pthread -Wall -Wextra -Werror -I Root/Root)
objects=()
for source in "${sources[@]}"; do
    object="$output/${source##*/}.o"
    "$compiler" "${flags[@]}" -c "$source" -o "$object"
    objects+=("$object")
done
archive="$output/ExperimentTestSupport.a"
"${AR:-ar}" rcs "$archive" "${objects[@]}"

for name in ExperimentContractTests ExperimentRunnerTests ExperimentReplayTests ExperimentBatchTests; do
    "$compiler" "${flags[@]}" "Root/Tests/$name.cpp" "$archive" -o "$output/$name"
    "$output/$name"
done

# JobGraphTests injects allocation failures into these three translation units.
hooks=()
for source in Root/Root/Raven/Core/Jobs/{JobSystem,Graph/JobGraphBuilder,Graph/JobGraphExecutor}.cpp; do
    object="$output/${source##*/}.test.o"
    "$compiler" "${flags[@]}" -DRAVEN_JOB_GRAPH_TESTS -c "$source" -o "$object"
    hooks+=("$object")
done
# このfixtureはnew/deleteをmalloc/freeで置き換えて確保回数を計測する。
"$compiler" "${flags[@]}" -Wno-mismatched-new-delete -DRAVEN_JOB_GRAPH_TESTS \
    Root/Tests/JobGraphTests.cpp "${hooks[@]}" "$archive" -o "$output/JobGraphTests"
"$output/JobGraphTests"
