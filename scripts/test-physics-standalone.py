"""Build and test the standalone CPU physics library (PHS01-PHS07), including a separately configured external consumer."""
import argparse
import ast
from collections import Counter
import json
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET


ALLOWED_MODULES = {"Physics", "Math", "Core", "Graph"}
# PHS03で承認範囲に加えたField / Grid / SDF。PHS00の33件の基準は変更しない。
PHS03_SOURCES = {
    "Physics/Collision/StaticSDFCollider.cpp",
    "Physics/Coupling/ConservativeGridTransfer.cpp",
    "Physics/Electromagnetism/GridElectromagnetism.cpp",
    "Physics/Field/DenseSDFGrid.cpp",
    "Physics/Field/DenseSDFSource.cpp",
    "Physics/Field/SparseSDFSnapshot.cpp",
    "Physics/Thermal/GridTemperatureField.cpp",
}
# PHS04Aで加えた衝突形状・接触・三角形BVHと、PHS04Bで加えたTree・衝突候補。
PHS04_SOURCES = {
    "Physics/Collision/DynamicAABBTree.cpp",
    "Physics/Collision/DynamicAABBTreeValidation.cpp",
    "Physics/Collision/Geometry/BoxContact.cpp",
    "Physics/Collision/Geometry/CapsuleContact.cpp",
    "Physics/Collision/Geometry/PlaneContact.cpp",
    "Physics/Collision/Geometry/ShapeGeometry.cpp",
    "Physics/Collision/Geometry/SphereContact.cpp",
    "Physics/Collision/Geometry/TriangleBVH.cpp",
    "Physics/Collision/Geometry/TriangleMeshQuery.cpp",
    "Physics/Collision/Geometry/TriangleMeshView.cpp",
    "Physics/Collision/ProxyBroadPhase.cpp",
}
# PHS05Aで加えた剛体・接触・関節の計算と、PHS05Bで加えた独立した剛体World。Sleepの判定は#686の後に加えた。
PHS05_SOURCES = {
    "Physics/RigidBody/ContactConstraintSolver.cpp",
    "Physics/RigidBody/ContactPersistence.cpp",
    "Physics/RigidBody/JointConstraintSolver.cpp",
    "Physics/RigidBody/RigidBodyKernel.cpp",
    "Physics/RigidBody/RigidBodyMesh.cpp",
    "Physics/RigidBody/RigidBodySleep.cpp",
    "Physics/RigidBody/RigidBodyWorld.cpp",
    "Physics/RigidBody/RigidBodyWorldQuery.cpp",
    "Physics/RigidBody/RigidBodyWorldStep.cpp",
    "Physics/RigidBodyMassProperties.cpp",
}
# PHS06Aで加えた熱・電磁気・天体と、それらが使う保存量の記録。
PHS06A_SOURCES = {
    "Physics/Astro/AstroConservation.cpp",
    "Physics/Astro/AstroGravityWorld.cpp",
    "Physics/Astro/Gravity/BarnesHutGravitySolver.cpp",
    "Physics/Astro/Gravity/DirectGravitySolver.cpp",
    "Physics/Astro/OrbitalDiagnostics.cpp",
    "Physics/Astro/Spatial/AstroOctree.cpp",
    "Physics/Conservation/Balance/ConservationBudget.cpp",
    "Physics/Conservation/Balance/ConservationLedger.cpp",
    "Physics/Conservation/Core/ConservationContext.cpp",
    "Physics/Conservation/Core/ConservedQuantity.cpp",
    "Physics/Conservation/Diagnostics/ConservationResidual.cpp",
    "Physics/Conservation/Observation/ConservationCollector.cpp",
    "Physics/Conservation/Observation/ConservationSnapshot.cpp",
    "Physics/Coupling/ThermalExchange.cpp",
    "Physics/Electromagnetism/BarnesHutCoulombSolver.cpp",
    "Physics/Electromagnetism/CoulombForce.cpp",
    "Physics/Electromagnetism/ElectricField.cpp",
    "Physics/Electromagnetism/ElectricPotentialField.cpp",
    "Physics/Electromagnetism/ElectromagneticConservation.cpp",
    "Physics/Electromagnetism/ElectromagneticWorld.cpp",
    "Physics/Electromagnetism/MagneticField.cpp",
    "Physics/Electromagnetism/Spatial/CoulombOctree.cpp",
    "Physics/Electromagnetism/YeeFDTD.cpp",
    "Physics/Spatial/LongRangeOctree.cpp",
    "Physics/Thermal/TemperatureField.cpp",
    "Physics/Thermal/TemperatureFieldRegistry.cpp",
    "Physics/Thermal/ThermalConservation.cpp",
    "Physics/Thermal/ThermalWorld.cpp",
}
# PHS06Bで加えた流体・柔体・連続体と、柔体が使うFrameAllocator。
PHS06B_SOURCES = {
    "Core/Memory/FrameAllocator.cpp",
    "Core/Memory/LinearAllocator.cpp",
    "Physics/Continuum/AveragedNodalPressure.cpp",
    "Physics/Continuum/ContinuumConservation.cpp",
    "Physics/Continuum/ContinuumDynamicsParticipant.cpp",
    "Physics/Continuum/ContinuumWorld.cpp",
    "Physics/Continuum/HyperelasticStatic.cpp",
    "Physics/Continuum/HyperelasticTetElement.cpp",
    "Physics/Continuum/LinearElasticAssembly.cpp",
    "Physics/Continuum/LinearElasticDynamics.cpp",
    "Physics/Continuum/LinearElasticMatrixFree.cpp",
    "Physics/Continuum/LinearElasticStatic.cpp",
    "Physics/Continuum/LinearTetElement.cpp",
    "Physics/Continuum/NeoHookeanMaterial.cpp",
    "Physics/Fluid/FluidConservation.cpp",
    "Physics/Fluid/FluidSpatialHashGrid.cpp",
    "Physics/Fluid/MacFluidReference.cpp",
    "Physics/Fluid/SPHKernel.cpp",
    "Physics/Fluid/SPHSolver.cpp",
    "Physics/Numerical/Interpolation/GridSampling.cpp",
    "Physics/Particle/ParticleSpatialHashGrid.cpp",
    "Physics/SoftBody/SoftBodyCloth.cpp",
    "Physics/SoftBody/SoftBodyConservation.cpp",
    "Physics/SoftBody/SoftBodyIntegratedStep.cpp",
    "Physics/SoftBody/SoftBodyJelly.cpp",
    "Physics/SoftBody/SoftBodyJellySurface.cpp",
    "Physics/SoftBody/SoftBodyParticleTriangleSelfCollision.cpp",
    "Physics/SoftBody/SoftBodySelfCollision.cpp",
    "Physics/SoftBody/SoftBodySolver.cpp",
    "Physics/SoftBody/SoftBodySpatialHashGrid.cpp",
    "Physics/SoftBody/SoftBodyTemporaryCandidateOutput.cpp",
    "Physics/SoftBody/SoftBodyTriangleSpatialHashGrid.cpp",
    "Physics/SoftBody/SoftBodyTriangleSpatialHashGridDebug.cpp",
    "Physics/SoftBody/SoftBodyVolumeStep.cpp",
    "Physics/SoftBody/XPBDVolumeConstraint.cpp",
}
# PHS07で加えた流体と剛体の連成、接触による熱伝導、剛体の観測、固定Stepの入口。
PHS07_SOURCES = {
    "Physics/Coupling/FluidColliderContact.cpp",
    "Physics/Coupling/FluidRigidBodyExchange.cpp",
    "Physics/Coupling/FluidRigidBodyKernel.cpp",
    "Physics/Coupling/FluidRigidBodyWorldCoupling.cpp",
    "Physics/Coupling/RigidThermalContact.cpp",
    "Physics/RigidBody/RigidBodyObservation.cpp",
    "Physics/Standalone/SimulationWorld.cpp",
}
ADDED_SOURCES = PHS03_SOURCES | PHS04_SOURCES | PHS05_SOURCES | PHS06A_SOURCES | PHS06B_SOURCES | PHS07_SOURCES


def verify_manifest(root):
    """Keep the PHS00 baseline and current MSBuild ownership in sync."""
    cmake = (root / "cmake/RavenPhysicsSources.cmake").read_text(encoding="utf-8")
    match = re.search(r"set\(RAVEN_PHYSICS_STANDALONE_SOURCES\s+([^)]*)\)", cmake)
    if match is None:
        raise ValueError("Missing explicit CMake source manifest")
    sources = match.group(1).split()
    baseline = ast.parse((root / "scripts/test-linux-physics-standalone-baseline.py").read_text(encoding="utf-8"))
    expected = next(ast.literal_eval(node.value) for node in baseline.body
                    if isinstance(node, ast.Assign) and any(isinstance(target, ast.Name) and target.id == "MINIMAL"
                                                           for target in node.targets))
    baseline_sources = tuple(source for source in sources if source not in ADDED_SOURCES)
    if baseline_sources != expected or len(expected) != 33 or len(sources) != 131 or not ADDED_SOURCES <= set(sources):
        raise ValueError("Manifest does not match the PHS00 33-source baseline plus the PHS03, PHS04, PHS05, PHS06 and PHS07 sources")
    owners = {source: [] for source in sources}
    project_root = root / "Root/Root"
    for props in project_root.glob("*.Items.props"):
        for item in ET.parse(props).iter():
            if not item.tag.endswith("Source"):
                continue
            path = item.attrib.get("Include", "").replace("\\", "/")
            if path.startswith("Raven/") and path[6:] in owners:
                owners[path[6:]].append(props.name)
    for source, actual in owners.items():
        if not (project_root / "Raven" / source).is_file():
            raise ValueError(f"Missing source: {source}")
        expected_owner = "Raven.Runtime.Items.props" if source.startswith("Physics/") else "Raven.Foundation.Items.props"
        if actual != [expected_owner]:
            raise ValueError(f"Unexpected MSBuild owners: {source}: {actual}")
    counts = Counter(source.split("/")[0] for source in sources)
    print(f"Manifest and MSBuild ownership PASS: {dict(counts)}", flush=True)
    return sources


def verify_gpu_manifest(root, cpu_sources):
    """GPU側の一覧が、CPUの一覧と重ならず、MSBuildの所属と一致することを確認する。"""
    text = (root / "cmake/RavenPhysicsGPUSources.cmake").read_text(encoding="utf-8")
    lists = {}
    for name in ("RAVEN_PHYSICS_GPU_SOURCES", "RAVEN_PHYSICS_GPU_OPENGL_SOURCES", "RAVEN_PHYSICS_GPU_VULKAN_SOURCES",
                 "RAVEN_PHYSICS_GPU_DX12_SOURCES"):
        match = re.search(rf"set\({name}\s+(.*?)\)", text, re.DOTALL)
        if match is None:
            raise ValueError(f"Missing {name}")
        # 一覧の中の説明行は除く。
        lists[name] = re.sub(r"#.*", "", match.group(1)).split()
    neutral, opengl, vulkan, dx12 = lists.values()
    combined = [*cpu_sources, *neutral, *opengl, *vulkan, *dx12]
    if len(combined) != len(set(combined)):
        raise ValueError("GPU manifest overlaps another manifest")
    if any(source.startswith("Platform/") for source in neutral):
        raise ValueError("Backend source in the backend-neutral GPU manifest")
    owners = {}
    for props in (root / "Root/Root").glob("*.Items.props"):
        for item in ET.parse(props).iter():
            if item.tag.endswith("Source"):
                owners.setdefault(item.attrib.get("Include", "").replace("\\", "/"), []).append(props.name)
    for source in neutral + opengl + vulkan + dx12:
        expected = "Raven.Runtime.Items.props" if source.startswith("Physics/") else "Raven.Graphics.Items.props"
        if owners.get(f"Raven/{source}") != [expected]:
            raise ValueError(f"Unexpected MSBuild owners: {source}: {owners.get(f'Raven/{source}')}")
    print(f"GPU manifest PASS: neutral {len(neutral)}, OpenGL {len(opengl)}, Vulkan {len(vulkan)}, DirectX 12 {len(dx12)}", flush=True)


def audit_gpu_linux(build):
    """Backendを持たないGPU archiveが、OpenGL、GLFW、Platform、Sceneを参照しないことを確認する。"""
    symbols = subprocess.check_output(["nm", "-C", str(build / "libRavenPhysicsGPU.a")], text=True, errors="replace")
    forbidden = re.search(r"\b(?:glfw[A-Z]\w+|glad_\w+|vk[A-Z]\w+|D3D\w+)|Raven::(?:Scene|Application|OpenGL\w*|Vulkan\w*|DX12\w*)\b", symbols)
    if forbidden:
        raise ValueError(f"Backend symbol in the GPU archive: {forbidden.group(0)}")
    print("GPU archive audit PASS", flush=True)


def audit_windowless_linux(executable):
    """Vulkanだけを使う実行ファイルが、ウィンドウのためのライブラリを必要としないことを確認する。"""
    dynamic = subprocess.check_output(["readelf", "-d", str(executable)], text=True, errors="replace")
    needed = re.findall(r"Shared library: \[([^]]+)\]", dynamic)
    if any(re.match(r"lib(glfw|X11|xcb|wayland|GL|EGL)", name) for name in needed):
        raise ValueError(f"Window or OpenGL dependency in the Vulkan configuration: {needed}")
    print(f"Windowless audit PASS: NEEDED={needed}", flush=True)


def run(command, log):
    print("+ " + subprocess.list2cmdline([str(value) for value in command]), flush=True)
    with log.open("w", encoding="utf-8") as stream:
        result = subprocess.run(command, stdout=stream, stderr=subprocess.STDOUT, check=False)
    if result.returncode:
        print(log.read_text(encoding="utf-8", errors="replace")[-12000:], file=sys.stderr)
        raise RuntimeError(f"exit {result.returncode}: {log}")


def audit_linux(root, build, sources, jobs_enabled, heap_enabled):
    """Check actual GNU/Clang Makefile dependencies for the CPU archive, not test TUs."""
    dependency_dir = build / "CMakeFiles/RavenPhysicsCPU.dir"
    depfiles = sorted(dependency_dir.rglob("*.o.d"))
    if len(depfiles) != len(sources):
        raise ValueError(f"Expected {len(sources)} CPU dependency files, found {len(depfiles)}")
    raven_root = root / "Root/Root/Raven"
    actual_sources = set()
    dependencies = set()
    for depfile in depfiles:
        # CMake's Makefile generator writes one object depfile per translation unit.
        data = depfile.read_text(encoding="utf-8").replace("\\\n", " ")
        _, separator, value = data.partition(":")
        if not separator:
            raise ValueError(f"Invalid depfile: {depfile}")
        for token in shlex.split(value):
            path = (build / token).resolve()
            if not path.is_relative_to(root):
                continue
            if not path.is_relative_to(raven_root):
                raise ValueError(f"Unexpected repository dependency: {path}")
            relative = path.relative_to(raven_root).as_posix()
            module = relative.split("/")[0]
            if module not in ALLOWED_MODULES or "/Debug/" in relative or "/Tests/" in relative:
                raise ValueError(f"Forbidden CPU dependency: {relative}")
            if not jobs_enabled and relative.startswith(("Core/Jobs/", "Graph/")):
                raise ValueError(f"Jobs dependency in serial configuration: {relative}")
            if not heap_enabled and relative.startswith("Core/Memory/HeapAllocator."):
                raise ValueError(f"HeapAllocator dependency in standard configuration: {relative}")
            dependencies.add(relative)
            if path.suffix == ".cpp":
                actual_sources.add(relative)
    if actual_sources != set(sources):
        raise ValueError(f"CPU sources differ from manifest: {actual_sources ^ set(sources)}")
    archive = build / "libRavenPhysicsCPU.a"
    consumer = build / "Root/Tests/PhysicsStandalone/PhysicsStandaloneWholeArchive"
    symbols = subprocess.check_output(["nm", "-C", "--defined-only", str(archive)], text=True, errors="replace")
    unresolved = subprocess.check_output(["nm", "-C", "-u", str(consumer)], text=True, errors="replace")
    dynamic = subprocess.check_output(["readelf", "-d", str(consumer)], text=True, errors="replace")
    forbidden = re.compile(r"Raven::(?:Scene|Renderer|RHI|Application|Diagnostics|Platform|UI|Audio)\b|\b(?:glfw\w+|vk[A-Z]\w+|D3D\w+)", re.IGNORECASE)
    if forbidden.search(symbols) or forbidden.search(unresolved):
        raise ValueError("Unexpected engine/graphics symbol in CPU archive or linked consumer")
    # SPHSolver::Stepの引数は、Jobsなしでも前方宣言のJobSystem*を含む。型名ではなく、実体のメンバーだけを調べる。
    if not jobs_enabled and re.search(r"Raven::(?:JobSystem|JobGraph\w*)::", symbols + unresolved):
        raise ValueError("Jobs symbols in serial CPU archive")
    if not heap_enabled and "Raven::HeapAllocator::" in symbols + unresolved:
        raise ValueError("HeapAllocator symbols in standard CPU archive")
    needed = re.findall(r"Shared library: \[([^]]+)\]", dynamic)
    if any(not re.match(r"^(libstdc\+\+|libc\+\+|libgcc_s|libm|libc|libpthread|libatomic|libdl|librt|libunwind)\.so(?:\.|$)", name) for name in needed):
        raise ValueError(f"Unexpected shared-library dependency: {needed}")
    modules = Counter(path.split("/")[0] for path in dependencies)
    print(f"CPU dependency/link audit PASS: {len(dependencies)} files, {dict(modules)}, NEEDED={needed}", flush=True)
    return {"modules": dict(modules), "dependencies": sorted(dependencies), "needed": needed,
            "archive_bytes": archive.stat().st_size}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--output", type=Path, required=True, help="New output directory outside the Raven checkout")
    parser.add_argument("--configuration", choices=("Debug", "Release", "both"), default="both")
    parser.add_argument("--backend", choices=("jobs", "serial", "jobs-std", "serial-heap"), default="jobs")
    parser.add_argument("--gpu", choices=("off", "neutral", "opengl", "vulkan", "dx12"), default="off",
                        help="Also build the optional GPU target; opengl needs GLFW 3 and an OpenGL 4.3 context, "
                             "vulkan needs the Vulkan SDK (glslc) and a Vulkan device, "
                             "dx12 needs Windows and the Windows SDK (dxc), and uses WARP without a GPU")
    parser.add_argument("--skip-gpu-execution", action="store_true",
                        help="Build the GPU tests and examples, but do not run the ones that need a device")
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--cmake", default="cmake", help="CMake executable (ctest must be alongside it)")
    options = parser.parse_args()
    root = options.root.resolve()
    output = options.output.resolve()
    if output == root or output.is_relative_to(root) or options.jobs < 1:
        parser.error("Choose a new output directory outside the checkout and positive --jobs")
    sources = verify_manifest(root)
    verify_gpu_manifest(root, sources)
    subprocess.run([sys.executable, "-B", str(root / "scripts/check-gpu-shader-pairs.py")], check=True)
    jobs_enabled = options.backend.startswith("jobs")
    heap_enabled = options.backend in ("jobs", "serial-heap")
    sources = [source for source in sources if
               (jobs_enabled or not source.startswith(("Core/Jobs/", "Graph/"))) and
               (heap_enabled or source != "Core/Memory/HeapAllocator.cpp")]
    feature_options = [f"-DRAVEN_PHYSICS_ENABLE_JOBS={'ON' if jobs_enabled else 'OFF'}",
                       f"-DRAVEN_PHYSICS_USE_RAVEN_HEAP={'ON' if heap_enabled else 'OFF'}"]
    # GPUを使わない構成では、GPUのoptionを渡さない。既定がOFFであることも確認するため。
    gpu_options = [] if options.gpu == "off" else ["-DRAVEN_PHYSICS_ENABLE_GPU=ON"]
    backend_options = [f"-DRAVEN_PHYSICS_ENABLE_GPU_{options.gpu.upper()}=ON"] if options.gpu in ("opengl", "vulkan", "dx12") else []
    # Deviceを使うテストだけを除く。Shaderの変換と読み込み、Backendを使わないテストは実行する。
    skipped_tests = ["--exclude-regex", "^(PhysicsStandalonePHS08OpenGL|PhysicsStandalonePGB03Vulkan|PhysicsStandalonePGB05DX12)$"]
    if options.skip_gpu_execution:
        print("GPU execution: SKIPPED by --skip-gpu-execution; only the build is checked", flush=True)
    else:
        skipped_tests = []
    print(f"CPU configuration: {options.backend}, {len(sources)} sources", flush=True)
    cmake = shutil.which(options.cmake)
    if cmake is None:
        parser.error("CMake not found; use CMake 3.24+ or --cmake")
    ctest = str(Path(cmake).with_name("ctest.exe" if sys.platform == "win32" else "ctest"))
    output.mkdir(parents=True, exist_ok=False)
    # コピーした Consumer は Raven checkout 内のテストの include path を一切使用しない。
    consumer = output / "consumer-source"
    shutil.copytree(root / "Root/Tests/PhysicsStandalone/Consumer", consumer)
    gpu_consumer = output / "gpu-consumer-source"
    shutil.copytree(root / "Root/Tests/PhysicsStandalone/ConsumerGPU", gpu_consumer)
    configs = ("Debug", "Release") if options.configuration == "both" else (options.configuration,)
    generator = ["-G", "Visual Studio 17 2022", "-A", "x64"] if sys.platform == "win32" else ["-G", "Unix Makefiles"]
    report = {}
    for config in configs:
        build = output / f"root-{config}"
        external = output / f"consumer-{config}"
        config_options = [f"-DCMAKE_BUILD_TYPE={config}"] if sys.platform != "win32" else []
        run([cmake, "-S", str(root), "-B", str(build), *generator, *config_options, *feature_options,
             *gpu_options, *backend_options,
             "-DRAVEN_BUILD_PHYSICS_STANDALONE=ON", "-DRAVEN_PHYSICS_BUILD_TESTS=ON"], output / f"configure-{config}.log")
        run([cmake, "--build", str(build), "--config", config, "--parallel", str(options.jobs)], output / f"build-{config}.log")
        run([ctest, "--test-dir", str(build), "-C", config, "--output-on-failure", "--no-tests=error", *skipped_tests],
            output / f"ctest-{config}.log")
        report[config] = {"root_tests": "passed"}
        if sys.platform.startswith("linux"):
            report[config]["cpu_dependency_audit"] = audit_linux(root, build, sources, jobs_enabled, heap_enabled)
        else:
            report[config]["cpu_dependency_audit"] = "Linux depfile/ELF audit not applicable; whole archive test remains enabled"
        if options.gpu != "off" and sys.platform.startswith("linux"):
            audit_gpu_linux(build)
            if options.gpu == "vulkan":
                audit_windowless_linux(output / f"root-{config}/Root/Tests/PhysicsStandalone/PhysicsStandalonePGB03Vulkan")
        elif options.gpu == "off" and any("PhysicsGPU" in path.name for path in build.rglob("*.*")):
            raise ValueError("GPU target exists in the CPU-only configuration")
        consumers = [("consumer", consumer, external, [])]
        if options.gpu != "off":
            consumers.append(("gpu-consumer", gpu_consumer, output / f"gpu-consumer-{config}", backend_options))
        for name, source, target, extra in consumers:
            run([cmake, "-S", str(source), "-B", str(target), *generator, *config_options, *feature_options, *extra,
                 f"-DRAVEN_SOURCE_DIR={root.as_posix()}"], output / f"{name}-configure-{config}.log")
            run([cmake, "--build", str(target), "--config", config, "--parallel", str(options.jobs)], output / f"{name}-build-{config}.log")
            # GPUのない環境では、CPUだけで動く例を実行する。
            selected = ["-R", "ExampleCPU"] if name == "gpu-consumer" and options.skip_gpu_execution else []
            run([ctest, "--test-dir", str(target), "-C", config, "--output-on-failure", "--no-tests=error", *selected],
                output / f"{name}-ctest-{config}.log")
        report[config]["external_consumer"] = "passed"
        report[config]["gpu"] = f"{options.gpu} (built only)" if options.skip_gpu_execution else options.gpu
        (output / "report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"Physics standalone PASS: {', '.join(configs)}", flush=True)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError) as error:
        print(error, file=sys.stderr)
        sys.exit(1)
