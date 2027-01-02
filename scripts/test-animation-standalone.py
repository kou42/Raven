#!/usr/bin/env python3
"""Build and execute the Scene-free Animation CPU sources.

Default: compile the source collection with GCC on Linux, without CMake (ANS04).
--package: build, test and install Raven::AnimationCPU with CMake, and use it from external projects (ANS07, Linux and Windows).
"""
import argparse
import importlib.util
import json
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
INCLUDE = ROOT / "Root/Root"
SPEC = importlib.util.spec_from_file_location("animation_audit", Path(__file__).with_name("audit-animation-includes.py"))
AUDIT = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(AUDIT)


def run(command):
    print("+", subprocess.list2cmdline([str(arg) for arg in command]), flush=True)
    subprocess.run(command, cwd=ROOT, check=True)


def read_manifest(name):
    text = (ROOT / "cmake/RavenAnimationSources.cmake").read_text(encoding="utf-8")
    match = re.search(rf"set\({name}\s+(.*?)\n?\)", text, re.DOTALL)
    if match is None:
        raise ValueError(f"Missing {name}")
    return match.group(1).split()


def verify_manifest():
    """CMakeの一覧が、依存監査の分類とMSBuildの所属に一致することを確認する。"""
    sources = read_manifest("RAVEN_ANIMATION_STANDALONE_SOURCES")
    headers = read_manifest("RAVEN_ANIMATION_STANDALONE_HEADERS")
    expected = {*(f"Animation/{name}.cpp" for name in AUDIT.CORE_CPP), *AUDIT.SUPPORT_CPP}
    if len(sources) != len(set(sources)) or set(sources) != expected:
        raise ValueError(f"CMake sources differ from the include audit: {sorted(set(sources) ^ expected)}")
    expected = {f"Animation/{name}.h" for name in AUDIT.CORE_HEADERS}
    if set(headers) != expected:
        raise ValueError(f"CMake headers differ from the include audit: {sorted(set(headers) ^ expected)}")
    owners = {source: [] for source in sources}
    for props in INCLUDE.glob("*.Items.props"):
        for item in ET.parse(props).iter():
            path = item.attrib.get("Include", "").replace("\\", "/")
            if item.tag.endswith("Source") and path.startswith("Raven/") and path[6:] in owners:
                owners[path[6:]].append(props.name)
    for source, actual in owners.items():
        owner = "Raven.Runtime.Items.props" if source.startswith("Animation/") else "Raven.Foundation.Items.props"
        if actual != [owner]:
            raise ValueError(f"Unexpected MSBuild owners: {source}: {actual}")
    print(f"Manifest PASS: {len(sources)} sources, {len(headers)} public headers", flush=True)
    return sources


def run_logged(command, log):
    print("+", subprocess.list2cmdline([str(arg) for arg in command]), flush=True)
    with log.open("w", encoding="utf-8") as stream:
        result = subprocess.run(command, stdout=stream, stderr=subprocess.STDOUT, check=False)
    if result.returncode != 0:
        print(log.read_text(encoding="utf-8", errors="replace")[-12000:], file=sys.stderr)
        raise RuntimeError(f"exit {result.returncode}: {log}")


def read_dependencies(build):
    """GNU形式の依存ファイルから、実際に読み込んだファイルを集める（Linux）。"""
    dependencies = set()
    for depfile in build.rglob("*.o.d"):
        text = depfile.read_text(encoding="utf-8").replace("\\\n", " ").partition(":")[2]
        dependencies.update((build / token).resolve() for token in shlex.split(text))
    if len(dependencies) == 0:
        raise ValueError(f"No dependency files: {build}")
    return dependencies


def audit_library(build, config, sources):
    """ライブラリ本体の依存と記号に、Scene、Physics、描画、Job実行が含まれないことを確認する（Linux）。"""
    raven = INCLUDE / "Raven"
    used = {path.relative_to(raven).as_posix() for path in read_dependencies(build / "CMakeFiles/RavenAnimationCPU.dir")
            if path.is_relative_to(ROOT)}
    unexpected = [name for name in used if name.split("/")[0] not in ("Animation", "Core", "Math")
                  or name.startswith("Core/Jobs/")]
    if unexpected or {name for name in used if name.endswith(".cpp")} != set(sources):
        raise ValueError(f"Unexpected library dependency: {sorted(unexpected)}")
    archive = build / f"libRavenAnimationCPU{'d' if config == 'Debug' else ''}.a"
    consumer = build / "Root/Tests/AnimationStandalone/AnimationStandaloneWholeArchive"
    symbols = subprocess.check_output(["nm", "-C", str(archive)], text=True, errors="replace")
    forbidden = re.search(r"Raven::(?:Scene\w*|ph|Physics\w*|Renderer\w*|RHI\w*|Application|JobSystem|JobGraph\w*"
                          r"|AnimationBatchExecutor)::|\b(?:glfw[A-Z]\w+|vk[A-Z]\w+|D3D\w+)", symbols)
    if forbidden:
        raise ValueError(f"Unexpected symbol in the animation archive: {forbidden.group(0)}")
    dynamic = subprocess.check_output(["readelf", "-d", str(consumer)], text=True, errors="replace")
    needed = re.findall(r"Shared library: \[([^]]+)\]", dynamic)
    if any(re.match(r"(libstdc\+\+|libgcc_s|libm|libc|ld-linux[\w-]*)\.so", name) is None for name in needed):
        raise ValueError(f"Unexpected shared-library dependency: {needed}")
    print(f"Library audit PASS: {len(used)} files, NEEDED={needed}", flush=True)
    return {"dependencies": sorted(used), "needed": needed, "archive_bytes": archive.stat().st_size}


def verify_install(prefix):
    """インストールしたヘッダーの過不足と、CMakeのファイルへの作業用パスの混入を調べる。"""
    expected = {*read_manifest("RAVEN_ANIMATION_STANDALONE_HEADERS"),
                *read_manifest("RAVEN_ANIMATION_STANDALONE_SUPPORT_HEADERS")}
    include = prefix / "include/Raven"
    actual = {path.relative_to(include).as_posix() for path in include.rglob("*") if path.is_file()}
    if actual != expected:
        raise ValueError(f"Installed headers differ from the manifest: {sorted(actual ^ expected)}")
    for path in (prefix / "lib/cmake").rglob("*.cmake"):
        text = path.read_text(encoding="utf-8").replace("\\", "/").lower()
        for forbidden in (ROOT.as_posix(), prefix.parent.as_posix()):
            if forbidden.lower() in text:
                raise ValueError(f"Absolute path in {path.name}: {forbidden}")
    print(f"Installed package audit PASS: {len(actual)} headers", flush=True)


def verify_installed_dependencies(prefix, build, check_unused):
    """インストール先だけを使ってビルドしたことと、配布するヘッダーに余りがないことを確認する（Linux）。"""
    dependencies = read_dependencies(build)
    checkout = [str(path) for path in dependencies if path.is_relative_to(ROOT)]
    if checkout:
        raise ValueError(f"The package consumer uses the checkout: {checkout}")
    include = prefix / "include/Raven"
    used = {path.relative_to(include).as_posix() for path in dependencies if path.is_relative_to(include)}
    unused = set(read_manifest("RAVEN_ANIMATION_STANDALONE_SUPPORT_HEADERS")) - used
    if check_unused and unused:
        raise ValueError(f"Support headers that no public header needs: {sorted(unused)}")


def write_project(folder, packages, libraries, source):
    """インストールした結果だけを使う、最小の利用側を作る。"""
    folder.mkdir()
    find = "".join(f"find_package({package} CONFIG REQUIRED)\n" for package in packages)
    (folder / "CMakeLists.txt").write_text(
        f"cmake_minimum_required(VERSION 3.24)\nproject(PackageTest LANGUAGES CXX)\n{find}"
        f"add_executable(PackageTest Main.cpp)\ntarget_link_libraries(PackageTest PRIVATE {' '.join(libraries)})\n"
        "enable_testing()\nadd_test(NAME PackageTest COMMAND PackageTest)\n", encoding="utf-8")
    (folder / "Main.cpp").write_text(source, encoding="utf-8")


def test_package(options, parser):
    output = options.output.resolve()
    if output.is_relative_to(ROOT) or output.exists():
        parser.error("--package needs a new --output directory outside the checkout")
    cmake = shutil.which(options.cmake)
    if cmake is None:
        parser.error("CMake not found; use CMake 3.24+ or --cmake")
    ctest = str(Path(cmake).with_name("ctest.exe" if sys.platform == "win32" else "ctest"))
    sources = verify_manifest()
    output.mkdir(parents=True)
    is_linux = sys.platform.startswith("linux")
    generator = ["-G", "Visual Studio 17 2022", "-A", "x64"] if sys.platform == "win32" else ["-G", "Unix Makefiles"]
    configs = ("Debug", "Release") if options.configuration == "both" else (options.configuration,)
    consumer = output / "consumer-source"
    shutil.copytree(ROOT / "Root/Tests/AnimationStandalone/Consumer", consumer)

    def build(name, source, config, arguments, tests=()):
        folder = output / f"{name}-{config}"
        single = [f"-DCMAKE_BUILD_TYPE={config}"] if sys.platform != "win32" else []
        run_logged([cmake, "-S", str(source), "-B", str(folder), *generator, *single, *arguments],
                   output / f"{name}-{config}-configure.log")
        run_logged([cmake, "--build", str(folder), "--config", config, "--parallel", str(options.jobs)],
                   output / f"{name}-{config}-build.log")
        run_logged([ctest, "--test-dir", str(folder), "-C", config, "--output-on-failure", "--no-tests=error", *tests],
                   output / f"{name}-{config}-ctest.log")
        return folder

    def install(folder, config, stage):
        run_logged([cmake, "--install", str(folder), "--config", config, "--prefix", str(output / stage)],
                   output / f"{folder.name}-install.log")

    animation = ["-DRAVEN_BUILD_ANIMATION_STANDALONE=ON", "-DRAVEN_ANIMATION_BUILD_TESTS=ON"]
    report = {config: {} for config in configs}
    for config in configs:
        folder = build("library", ROOT, config, animation)
        if is_linux:
            report[config]["library_audit"] = audit_library(folder, config, sources)
        install(folder, config, "stage")
        build("source-consumer", consumer, config, [f"-DRAVEN_SOURCE_DIR={ROOT.as_posix()}"])

    # 空白を含む別の場所へ移してから使い、インストール先の絶対パスに依存しないことを確認する。
    prefix = output / "moved package"
    (output / "stage").rename(prefix)
    verify_install(prefix)
    headers = "".join(f'#include "Raven/{name}"\n' for name in read_manifest("RAVEN_ANIMATION_STANDALONE_HEADERS"))
    write_project(output / "headers-source", ["RavenAnimation 0.1"], ["Raven::AnimationCPU"], headers + "int main() {}\n")
    package = f"-DCMAKE_PREFIX_PATH={prefix.as_posix()}"
    for config in configs:
        for name, source in (("package-headers", output / "headers-source"), ("package-consumer", consumer)):
            folder = build(name, source, config, [package])
            if is_linux:
                verify_installed_dependencies(prefix, folder, name == "package-headers")
        report[config]["installed_package"] = "passed"

    # 合わない版を要求した場合は、CMakeが理由を示して止まる。
    write_project(output / "version-source", ["RavenAnimation 0.2"], ["Raven::AnimationCPU"], "int main() {}\n")
    result = subprocess.run([cmake, "-S", str(output / "version-source"), "-B", str(output / "version"), *generator, package],
                            capture_output=True, text=True, errors="replace", check=False)
    if result.returncode == 0 or "compatible with requested version" not in " ".join(result.stderr.split()):
        raise ValueError(f"An incompatible version was not rejected: {result.stderr}")

    if options.with_physics:
        # RavenPhysicsCPUもHeapAllocatorなどを含む。同じ場所へ両方を入れ、1つの実行ファイルで使えることを確認する。
        test = ROOT / "Root/Tests/AnimationStandalone/WithPhysicsTests.cpp"
        write_project(output / "both-source", ["RavenAnimation 0.1", "RavenPhysics 0.1"],
                      ["Raven::AnimationCPU", "Raven::PhysicsCPU"], test.read_text(encoding="utf-8"))
        for config in configs:
            folder = build("with-physics", ROOT, config, [*animation, "-DRAVEN_BUILD_PHYSICS_STANDALONE=ON"])
            install(folder, config, "stage-both")
        for config in configs:
            build("package-both", output / "both-source", config, [f"-DCMAKE_PREFIX_PATH={(output / 'stage-both').as_posix()}"])
            report[config]["with_physics"] = "passed"
    (output / "report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"Animation standalone package PASS: {', '.join(configs)}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--cxx", default="g++")
    parser.add_argument("--output", type=Path, default=ROOT / "artifacts/animation-separation")
    parser.add_argument("--package", action="store_true", help="Test the CMake library, install and external projects")
    parser.add_argument("--configuration", choices=("Debug", "Release", "both"), default="both", help="--package only")
    parser.add_argument("--with-physics", action="store_true",
                        help="--package only: also link RavenPhysicsCPU into the same executable")
    parser.add_argument("--jobs", type=int, default=4, help="--package only: parallel build jobs")
    parser.add_argument("--cmake", default="cmake", help="--package only: CMake 3.24+ (ctest must be alongside it)")
    args = parser.parse_args()
    if args.package:
        test_package(args, parser)
        return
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
    try:
        main()
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError) as error:
        print(error, file=sys.stderr)
        sys.exit(1)
