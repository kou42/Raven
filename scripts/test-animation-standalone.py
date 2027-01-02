#!/usr/bin/env python3
"""Build and execute the minimal Scene-free Animation consumer with GCC on Linux."""
import argparse
from pathlib import Path
import re
import subprocess


ROOT = Path(__file__).resolve().parents[1]
INCLUDE = ROOT / "Root/Root"
SOURCES = (
    "Animation/AnimationSystem.cpp",
    "Animation/AnimationClip.cpp",
    "Animation/Animator.cpp",
    "Animation/AnimatorStateMachine.cpp",
    "Animation/AnimatorStateMachineBlendTree.cpp",
    "Animation/AnimatorStateMachineLocomotion.cpp",
    "Animation/BlendTree1D.cpp",
    "Animation/PoseBlending.cpp",
    "Animation/Skeleton.cpp",
    "Animation/SkeletonPose.cpp",
    "Animation/Tests/AnimationSystemSelfTests.cpp",
    "Core/Containers/Name.cpp",
    "Core/Containers/String.cpp",
    "Core/Containers/StringView.cpp",
    "Core/Memory/HeapAllocator.cpp",
)
FORBIDDEN = re.compile(r"Raven/(?:Scene|Physics|Renderer|RHI)/|Raven/Core/CPUProfiler\.h")


def run(command):
    print("+", subprocess.list2cmdline([str(arg) for arg in command]), flush=True)
    subprocess.run(command, cwd=ROOT, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cxx", default="g++")
    parser.add_argument("--output", type=Path, default=ROOT / "artifacts/animation-separation")
    args = parser.parse_args()
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    sources = [INCLUDE / "Raven" / name for name in SOURCES]
    header = output / "header.cpp"
    header.write_text('#include "Raven/Animation/AnimationSystem.h"\n', encoding="utf-8")
    consumer = output / "consumer.cpp"
    consumer.write_text(
        '#include "Raven/Animation/AnimationSystem.h"\n'
        '#include "Raven/Animation/Tests/AnimationSystemSelfTests.h"\n'
        'int main() { Raven::tests::RunAnimationSystemSelfTests(); }\n',
        encoding="utf-8",
    )
    common = [args.cxx, "-std=c++23", "-I", str(INCLUDE)]
    run([args.cxx, "--version"])
    run([*common, "-fsyntax-only", str(header)])
    for source in [header, consumer, *sources]:
        dependencies = subprocess.check_output(
            [*common, "-MM", str(source)], cwd=ROOT, text=True
        ).replace("\\", "/")
        (output / f"{source.stem}.deps.txt").write_text(dependencies, encoding="utf-8")
        if FORBIDDEN.search(dependencies):
            raise RuntimeError(f"Forbidden dependency in {source}: {dependencies}")
    print("Dependency audit passed.", flush=True)
    for config, flags in (("debug", ["-O0", "-g"]), ("release", ["-O2", "-DNDEBUG"])):
        exe = output / f"animation-{config}"
        run([*common, *flags, "-ffunction-sections", "-fdata-sections",
             *(str(source) for source in sources), str(consumer),
             "-Wl,--gc-sections", "-o", str(exe)])
        run([str(exe)])
        print(f"{config}: A01-A08 passed", flush=True)


if __name__ == "__main__":
    main()
