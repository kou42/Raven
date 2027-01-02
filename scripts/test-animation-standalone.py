#!/usr/bin/env python3
"""Build and execute the Scene-free Animation CPU source collection with GCC on Linux."""
import argparse
import importlib.util
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
INCLUDE = ROOT / "Root/Root"
SPEC = importlib.util.spec_from_file_location("animation_audit", Path(__file__).with_name("audit-animation-includes.py"))
AUDIT = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(AUDIT)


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
    run([args.cxx, "--version"])
    AUDIT.audit(args.cxx, output / "audit")

    consumer = output / "consumer.cpp"
    consumer.write_text(
        '#include "Raven/Animation/AnimationSystem.h"\n'
        '#include "Raven/Animation/Tests/AnimationSystemSelfTests.h"\n'
        '#include "Raven/Animation/Tests/BlendTreeRuntimeSelfTests.h"\n'
        '#include "Raven/Animation/Tests/PoseInertializerSelfTests.h"\n'
        'int main() {\n'
        '    Raven::tests::RunAnimationSystemSelfTests();\n'
        '    Raven::tests::RunBlendTreeRuntimeSelfTests();\n'
        '    Raven::tests::RunPoseInertializerSelfTests();\n'
        '}\n',
        encoding="utf-8",
    )
    common = [args.cxx, "-std=c++23", "-I", str(INCLUDE)]
    runtime = [*AUDIT.animation_sources(), *AUDIT.support_sources()]
    tests = [*AUDIT.test_sources(), consumer]
    for config, flags in (("debug", ["-O0", "-g"]), ("release", ["-O2", "-DNDEBUG"])):
        # RuntimeをRelease相当でコンパイルし、既存assertを用いるテストだけは常に有効。
        objects = []
        folder = output / config
        folder.mkdir(exist_ok=True)
        for source in [*runtime, *tests]:
            obj = folder / f"{source.stem}.o"
            assertion_flags = ["-UNDEBUG"] if source in tests else []
            run([*common, *flags, *assertion_flags, "-c", str(source), "-o", str(obj)])
            objects.append(str(obj))
        exe = output / f"animation-{config}"
        # gc-sections無しの全実装直接Linkで未解決参照を検出する。
        run([args.cxx, *objects, "-o", str(exe)])
        run([str(exe)])
        print(f"{config}: Animation CPU regression passed", flush=True)


if __name__ == "__main__":
    main()
