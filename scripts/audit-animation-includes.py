#!/usr/bin/env python3
"""Audit the CPU Animation boundary with compiler-generated project dependencies."""
import argparse
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
INCLUDE = ROOT / "Root/Root"
ANIMATION = INCLUDE / "Raven/Animation"
CORE_CPP = (
    "AnimationClip", "AnimationRuntimeDebug", "AnimationSignalBake", "AnimationSystem",
    "Animator", "AnimatorStateMachine", "AnimatorStateMachineBlendTree",
    "AnimatorStateMachineLocomotion", "BlendTree1D", "HumanoidAnimationProfileSerialization",
    "MotionDatabase", "MotionFeatureNormalization", "MotionMatcher", "MotionMatcherNormalization",
    "MotionQueryBuilder", "PoseBlending", "PoseInertializer", "Skeleton", "SkeletonPose", "Skinning",
)
CORE_HEADERS = (
    "AnimationClip", "AnimationKeyframe", "AnimationRuntimeDebug", "AnimationSignalBake",
    "AnimationSystem", "AnimationTrack", "Animator", "AnimatorParameter", "AnimatorState",
    "AnimatorStateMachine", "AnimatorTransition", "BlendTree1D", "Bone", "HumanoidAnimationProfile",
    "HumanoidAnimationProfileSerialization", "MotionDatabase", "MotionMatcher", "MotionQueryBuilder",
    "PoseBlending", "PoseInertializer", "Skeleton", "SkeletonPose", "SkinWeight", "SkinnedMeshData", "Skinning",
)
SUPPORT_CPP = (
    "Core/Containers/Name.cpp", "Core/Containers/String.cpp",
    "Core/Containers/StringView.cpp", "Core/Memory/HeapAllocator.cpp",
    "Core/JsonLexicalReader.cpp", "Core/JsonParser.cpp", "Core/JsonWriter.cpp",
)
TEST_NAMES = ("AnimationSystemSelfTests", "BlendTreeRuntimeSelfTests", "PoseInertializerSelfTests")
INTEGRATION = (
    "AnimationBatchExecutor",
    "CharacterLocomotionRuntime", "CharacterMotionMatchingAdapter",
    "CharacterMotionMatchingRuntimeDriver", "CharacterTrajectoryPredictor", "SkeletalMeshDeformer",
)
DEBUG = ("Debug/AnimationDebugOverlayRenderer", "Debug/AnimationStateMachineGraphLayout")
ALL_TESTS = (*TEST_NAMES, "SkeletalDeformationSelfTests")
CORE_ALLOWED = ("Containers/", "Memory/", "Json")


def animation_sources():
    return [ANIMATION / f"{name}.cpp" for name in CORE_CPP]


def support_sources():
    return [INCLUDE / "Raven" / name for name in SUPPORT_CPP]


def test_sources():
    return [ANIMATION / "Tests" / f"{name}.cpp" for name in TEST_NAMES]


def audit(cxx, output):
    output.mkdir(parents=True, exist_ok=True)
    classified = {f"{name}.cpp" for name in CORE_CPP} | {f"{name}.h" for name in CORE_HEADERS}
    for name in (*INTEGRATION, *DEBUG, *(f"Tests/{name}" for name in ALL_TESTS)):
        classified.update((f"{name}.cpp", f"{name}.h"))
    actual = {p.relative_to(ANIMATION).as_posix() for p in ANIMATION.rglob("*")
              if p.suffix in (".h", ".cpp", ".inl")}
    if actual != classified:
        raise RuntimeError(f"Unclassified: {sorted(actual - classified)}; missing: {sorted(classified - actual)}")

    allowed_animation = {f"{name}.cpp" for name in CORE_CPP} | {f"{name}.h" for name in CORE_HEADERS}
    for name in TEST_NAMES:
        allowed_animation.update((f"Tests/{name}.h", f"Tests/{name}.cpp"))
    common = [cxx, "-std=c++23", "-I", str(INCLUDE)]
    units = [*animation_sources(), *support_sources(), *test_sources()]
    for name in CORE_HEADERS:
        header = output / f"header-{name}.cpp"
        header.write_text(f'#include "Raven/Animation/{name}.h"\n', encoding="utf-8")
        subprocess.run([*common, "-fsyntax-only", str(header)], cwd=ROOT, check=True)
        units.append(header)

    for unit in units:
        deps = subprocess.check_output([*common, "-MM", str(unit)], cwd=ROOT, text=True)
        # GCC Makefile escaping and line continuations, including Windows-style path separators.
        normalized = deps.replace("\\\n", " ").replace("\\ ", " ").replace("\\", "/")
        (output / f"{unit.stem}.deps.txt").write_text(deps, encoding="utf-8")
        for dependency in re.findall(r"Root/Root/Raven/([^\s]+)", normalized):
            domain, _, relative = dependency.partition("/")
            allowed = domain == "Math" or (
                domain == "Animation" and relative in allowed_animation
            ) or (domain == "Core" and relative.startswith(CORE_ALLOWED))
            if not allowed:
                raise RuntimeError(f"Forbidden dependency in {unit}: {dependency}")
    print(f"Classification: {len(actual)} files; dependency audit: {len(units)} units passed.", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cxx", default="g++")
    parser.add_argument("--output", type=Path, default=ROOT / "artifacts/animation-separation/audit")
    args = parser.parse_args()
    audit(args.cxx, args.output.resolve())


if __name__ == "__main__":
    main()
