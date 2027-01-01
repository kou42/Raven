"""PHS00: 既存ソースだけで Linux CPU 独立 archive を再現する調査用ハーネス。

正式な CMake ターゲットや配布用 SDK ではない。既存製品・MSBuild 設定は変更しない。
GCC / GNU ar / ELF を対象とし、メタデータ・閾値・既存テストは変更しない。
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

# PHS00 の固定した明示リスト。新規製品ソースを glob で無条件に追加しない。
MINIMAL = (
    "Core/Jobs/Graph/CompiledJobGraph.cpp",
    "Core/Jobs/Graph/JobGraphBuilder.cpp",
    "Core/Jobs/Graph/JobGraphExecution.cpp",
    "Core/Jobs/Graph/JobGraphExecutor.cpp",
    "Core/Jobs/JobSystem.cpp",
    "Core/Memory/HeapAllocator.cpp",
    "Graph/Core/AdjacencySnapshot.cpp",
    "Graph/Core/GraphResult.cpp",
    "Physics/Conservation/Diagnostics/ConservationTolerance.cpp",
    "Physics/Conservation/MassProperties/CompositeMassProperties.cpp",
    "Physics/Conservation/MassProperties/InertiaTensor.cpp",
    "Physics/Conservation/MassProperties/PrimitiveMassProperties.cpp",
    "Physics/Continuum/ContinuumTypes.cpp",
    "Physics/Continuum/LinearElasticMaterial.cpp",
    "Physics/Numerical/AMR/AMRFluxRegister.cpp",
    "Physics/Numerical/AMR/AMRHierarchy.cpp",
    "Physics/Numerical/AMR/AMRPatch.cpp",
    "Physics/Numerical/AMR/AMRTransfer.cpp",
    "Physics/Numerical/Execution/CPU/CpuDotProduct.cpp",
    "Physics/Numerical/Grid/GridGeometry.cpp",
    "Physics/Numerical/Grid/GridLayout.cpp",
    "Physics/Numerical/Grid/SparseTileGrid.cpp",
    "Physics/Numerical/Interpolation/Interpolation.cpp",
    "Physics/Numerical/Linear/LinearSolver.cpp",
    "Physics/Numerical/Linear/PoissonOperator.cpp",
    "Physics/Numerical/NumericalConservation.cpp",
    "Physics/Numerical/Operators/GridDifferential.cpp",
    "Physics/Numerical/Transport/AMRDiffusion1D.cpp",
    "Physics/Numerical/Transport/AMRDiffusion2D.cpp",
    "Physics/Numerical/Transport/AMRDiffusion3D.cpp",
    "Physics/Numerical/Transport/GridTransport.cpp",
    "Physics/Numerical/Transport/ImplicitGridTransportOperator.cpp",
    "Physics/Numerical/Transport/Scheme/TransportSchemes.cpp",
)

EXPANDED_ADDITIONS = (
    "Physics/Conservation/Balance/ConservationBudget.cpp",
    "Physics/Conservation/Balance/ConservationLedger.cpp",
    "Physics/Conservation/Core/ConservationContext.cpp",
    "Physics/Conservation/Core/ConservedQuantity.cpp",
    "Physics/Conservation/Diagnostics/ConservationResidual.cpp",
    "Physics/Conservation/Observation/ConservationCollector.cpp",
    "Physics/Conservation/Observation/ConservationSnapshot.cpp",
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
    "Physics/Numerical/Interpolation/GridSampling.cpp",
    "Physics/Numerical/Linear/GeometricMultigrid.cpp",
    "Physics/Numerical/Linear/MultigridKernels.cpp",
    "Physics/Numerical/Operators/Stencil/Laplacian7Point.cpp",
    "Physics/Numerical/Stochastic/LangevinParticle.cpp",
)

EXPANDED_TESTS = (
    "AdvancedCandidatesBiCGStabTests",
    "AdvancedCandidatesEigenTests",
    "AdvancedCandidatesIncompleteFactorizationTests",
    "AdvancedCandidatesLeastSquaresTests",
    "AdvancedCandidatesMinresTests",
    "AdvancedNumericalGmresTests",
    "AdvancedNumericalTransportTests",
    "ConservationNumericalTests",
    "ContinuumAssemblyTests",
    "ContinuumConservationTests",
    "ContinuumDynamicsTests",
    "ContinuumElementTests",
    "ContinuumHyperelasticTests",
    "ContinuumLockingTests",
    "ContinuumMaterialTests",
    "ContinuumMatrixFreeTests",
    "ContinuumNeoHookeanTests",
    "PhysicsNumericalComparisonTests",
)

MASS_MAIN = r'''
#include "Raven/Physics/Tests/MassPropertiesSelfTests.h"
int main()
{
    return Raven::ph::tests::RunMassPropertiesSelfTests() ? 0 : 1;
}
'''

CONSERVATION_MAIN = r'''
#include "Raven/Physics/Tests/ConservationCoreSelfTests.h"
#include "Raven/Physics/Tests/ConservationBudgetSelfTests.h"
#include "Raven/Physics/Tests/ConservationLedgerSelfTests.h"
#include "Raven/Physics/Tests/ConservationSnapshotSelfTests.h"
int main()
{
    const bool isCore = Raven::ph::tests::RunConservationCoreSelfTests();
    const bool isBudget = Raven::ph::tests::RunConservationBudgetSelfTests();
    const bool isLedger = Raven::ph::tests::RunConservationLedgerSelfTests();
    const bool isSnapshot = Raven::ph::tests::RunConservationSnapshotSelfTests();
    return isCore && isBudget && isLedger && isSnapshot ? 0 : 1;
}
'''

# Checkout 外の作業ディレクトリで生成・コンパイルする観測用 main。
CONSUMER_MAIN = r'''
#include "Raven/Physics/Conservation/MassProperties/PrimitiveMassProperties.h"
#include "Raven/Physics/Continuum/LinearElasticMaterial.h"
#include "Raven/Physics/Numerical/Execution/CPU/CpuDotProduct.h"
#include "Raven/Physics/Numerical/Grid/GridGeometry.h"
#include "Raven/Physics/Numerical/Grid/SparseTileGrid.h"
#include "Raven/Core/Jobs/JobSystem.h"
#ifdef PHS00_EXPANDED
#include "Raven/Physics/Continuum/ContinuumWorld.h"
#endif
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>
#include <cstdlib>
namespace Conservation = Raven::ph::conservation;
namespace Continuum = Raven::ph::continuum;
namespace Numerical = Raven::ph::numerical;
void Check(bool isValid, const char* pLabel)
{
    if (isValid == false)
    {
        std::fprintf(stderr, "FAIL: %s\n", pLabel);
        std::exit(1);
    }
}
int main()
{
    const auto sphere = Conservation::ComputeSphereMassProperties(2.0, {Conservation::MassInputKind::Mass, 5.0});
    Check(sphere.m_Validity == Conservation::ConservationValidity::Valid && sphere.m_Value.has_value(), "sphere");
    Check(std::abs(sphere.m_Value->m_InertiaAtCenter.m_XX - 8.0) < 1e-12, "sphere inertia");
    Check(Conservation::ComputeSphereMassProperties(-2.0, {Conservation::MassInputKind::Mass, 5.0}).m_Value.has_value() == false, "invalid radius");
    const auto material = Continuum::MakeLinearElasticMaterial(100000.0, 0.3);
    Check(material.HasValue(), "material");
    Check(Continuum::MakeLinearElasticMaterial(100000.0, 0.5).HasValue() == false, "invalid poisson");
    const auto geometry = Numerical::GridGeometry::Create({0.0, 0.0, 0.0}, {0.5, 0.5, 0.5}, {8, 8, 8});
    Check(geometry.has_value(), "geometry");
    Check(geometry->FindCell({3.99, 0.1, 0.1}) == Numerical::GridIndex{7, 0, 0}, "cell");
    Check(geometry->FindCell({4.0, 0.1, 0.1}).has_value() == false, "upper bound");
    const std::array<Numerical::GridIndex, 1> tiles{{{0, 0, 0}}};
    auto grid = Numerical::SparseTileGrid::Create({16, 8, 8}, tiles);
    Check(grid.has_value(), "grid");
    Check(grid->Set({7, 2, 3}, 2.0) && grid->Sample({7, 2, 3}) == 2.0, "grid sample");
    Check(grid->AddTile({1, 0, 0}), "add tile");
    Check(grid->GetActiveTiles().size() == 2, "tile count");
    Check(grid->RemoveTile({0, 0, 0}) && grid->Sample({7, 2, 3}) == 0.0, "remove tile");
    const std::array<double, 5> a{1, 2, 3, 4, 5};
    const std::array<double, 5> b{2, 3, 4, 5, 6};
    Numerical::DotWorkspace workspace;
    Raven::JobSystem jobs(2);
    for (const auto mode : {Numerical::CpuExecutionMode::Serial, Numerical::CpuExecutionMode::Simd,
                            Numerical::CpuExecutionMode::Jobs, Numerical::CpuExecutionMode::JobGraph})
    {
        Check(Numerical::DotProduct(a, b, {mode, &jobs}, workspace) == 70.0, "dot mode");
    }
    Check(std::isnan(Numerical::DotProduct(a, std::span(b).first(2), {}, workspace)), "invalid dot length");
    Check(Numerical::DotProduct(a, b, {Numerical::CpuExecutionMode::Jobs, nullptr}, workspace) == 70.0, "null jobs fallback");
    Check(jobs.Stop(), "stop jobs");
#ifdef PHS00_EXPANDED
    const std::array<Raven::math::DVec3, 4> points{{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
    const std::array<Continuum::TetCell, 1> cells{{{0, 1, 2, 3}}};
    std::vector<Continuum::DirichletCondition> conditions;
    for (std::uint32_t node = 0; node < 3; ++node)
    {
        for (std::uint32_t axis = 0; axis < 3; ++axis)
        {
            conditions.push_back({node, axis, 0.0});
        }
    }
    std::array<double, 12> load{};
    const std::array<double, 12> zero{};
    load[11] = -1.0;
    constexpr double delta = 0.01;
    Continuum::ContinuumDynamicsDefinition definition;
    definition.m_RestPositions = points;
    definition.m_Cells = cells;
    definition.m_Material = *material;
    definition.m_Density = 1000.0;
    definition.m_Conditions = conditions;
    definition.m_TimeStep = delta;
    Continuum::ContinuumDynamicsParticipant participant;
    Check(participant.Prepare(definition, load, zero, zero).HasValue(), "continuum prepare");
    {
        Continuum::ContinuumWorld first;
        Continuum::ContinuumWorld second;
        Check(first.RegisterParticipant(participant), "register");
        Check(first.RegisterParticipant(participant) == false && second.RegisterParticipant(participant) == false, "duplicate registration");
        first.StepSimulation({delta, 1, delta});
        first.SynchronizeOutputs();
        Check(participant.GetStamp().m_StateGeneration == 1 && participant.GetOutput() != nullptr, "accepted and published");
        Continuum::ContinuumDynamicsParticipant::RuntimeState snapshot;
        participant.CaptureRuntimeState(snapshot);
        first.StepSimulation({2 * delta, 2, 2 * delta});
        Check(participant.GetLastReport().m_Outcome == Continuum::ContinuumStepOutcome::TimeStepMismatch &&
            participant.GetStamp().m_StateGeneration == 1, "rejected dt preserves state");
        first.StepSimulation({delta, 2, 2 * delta});
        Check(participant.GetStamp().m_StateGeneration == 2, "accepted step 2");
        Check(participant.CanRestoreRuntimeState(snapshot), "snapshot check");
        participant.RestoreRuntimeState(snapshot);
        Check(participant.GetStamp().m_StateGeneration == 1, "restore state");
        {
            Continuum::ContinuumDynamicsParticipant temporary;
            Check(first.RegisterParticipant(temporary) && first.GetParticipantCount() == 2, "second participant");
        }
        Check(first.GetParticipantCount() == 1, "participant destroyed first");
    }
    Check(participant.IsRegistered() == false && participant.IsPrepared(), "world destroyed first");
    participant.Reset();
    Check(participant.IsPrepared() == false && participant.GetAcceptedState() == nullptr, "reset");
#endif
    std::puts("PHS00 external consumer: PASS");
    return 0;
}
'''

def execute(command, cwd, log, timeout, env):
    """ビルド・実行の終了コードと警告数を記録し、ログを保存する。"""
    try:
        result = subprocess.run(command, cwd=cwd, env=env, text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                timeout=timeout, check=False)
        output = result.stdout
        code = result.returncode
    except subprocess.TimeoutExpired as error:
        output = error.stdout or b""
        if isinstance(output, bytes):
            output = output.decode("utf-8", errors="replace")
        output += "\nTIMEOUT\n"
        code = 124
    log.write_text(output, encoding="utf-8")
    return {"exit": code, "warnings": output.count("warning:"),
            "command": command, "cwd": str(cwd), "log": str(log)}


def dependency_modules(depfile, root):
    """GCC -MMD の makefile を読み、リポジトリ内の実依存を分類する。"""
    data = depfile.read_text(encoding="utf-8").replace("\\\n", " ")
    paths = shlex.split(data.split(":", 1)[1])
    dependencies = set()
    for item in paths:
        path = Path(item)
        if not path.is_absolute():
            path = root / path
        path = path.resolve()
        if path.is_relative_to(root):
            dependencies.add(path.relative_to(root).as_posix())
    return dependencies


def classify(path):
    parts = path.split("/")
    if parts[:3] == ["Root", "Root", "Raven"] and len(parts) > 3:
        return parts[3]
    return "Other"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--scope", choices=("minimal", "expanded", "both"), default="both")
    parser.add_argument("--configuration", choices=("debug", "release", "both", "sanitizer"), default="both")
    parser.add_argument("--output", type=Path, help="新規ログ・生成物ディレクトリ。既存は拒否する")
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--timeout", type=int, default=300, help="各コマンドの上限（秒）")
    parser.add_argument("--cxx", default="g++")
    parser.add_argument("--ar", default="ar")
    parser.add_argument("--disable-leak-check", action="store_true",
                        help="LeakSanitizer が利用できない環境だけで指定する")
    args = parser.parse_args()
    if args.jobs < 1 or args.timeout < 1:
        parser.error("--jobs / --timeout must be positive")
    if args.disable_leak_check and args.configuration != "sanitizer":
        parser.error("--disable-leak-check requires --configuration sanitizer")

    root = args.root.resolve()
    source_root = root / "Root/Root/Raven"
    if not (source_root / "Physics").is_dir():
        parser.error("Raven source root not found")
    out = args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="raven-phs00-"))
    if out.is_relative_to(root):
        parser.error("output must be outside the repository")
    if args.output:
        out.mkdir(parents=True, exist_ok=False)
    print(f"output={out}", flush=True)
    consumer = out / "consumer"
    consumer.mkdir()
    (consumer / "mass.cpp").write_text(MASS_MAIN, encoding="utf-8")
    (consumer / "conservation.cpp").write_text(CONSERVATION_MAIN, encoding="utf-8")
    (consumer / "smoke.cpp").write_text(CONSUMER_MAIN, encoding="utf-8")
    (consumer / "empty.cpp").write_text("int main() { return 0; }\n", encoding="utf-8")

    scopes = ("minimal", "expanded") if args.scope == "both" else (args.scope,)
    configs = ("debug", "release") if args.configuration == "both" else (args.configuration,)
    if args.configuration == "sanitizer":
        configs = ("sanitizer",)
    env = os.environ.copy()
    if args.configuration == "sanitizer":
        env["ASAN_OPTIONS"] = "halt_on_error=1" + (":detect_leaks=0" if args.disable_leak_check else "")
        env["UBSAN_OPTIONS"] = "halt_on_error=1"
    selected = MINIMAL + EXPANDED_ADDITIONS if "expanded" in scopes else MINIMAL
    report = {"scope": args.scope, "leak_check_disabled": args.disable_leak_check,
              "configurations": {}}
    failed = False
    for config in configs:
        build = out / config
        build.mkdir()
        flags = ["-std=c++23", "-pthread", f"-I{root / 'Root/Root'}", "-Wall", "-Wextra"]
        if config == "debug":
            flags += ["-O0", "-g"]
        elif config == "release":
            flags += ["-O2", "-DNDEBUG"]
        else:
            flags += ["-O0", "-g1", "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer"]

        def object_path(source):
            return build / (source.replace("/", "_") + ".o")

        def compile_source(source):
            obj = object_path(source)
            result = execute([args.cxx, *flags, "-MMD", "-MF", str(obj) + ".d",
                              "-c", str(source_root / source), "-o", str(obj)],
                             root, Path(str(obj) + ".log"), args.timeout, env)
            return source, result

        with ThreadPoolExecutor(max_workers=args.jobs) as executor:
            results = dict(executor.map(compile_source, selected))
        config_report = {"objects": results, "archives": {}}
        report["configurations"][config] = config_report
        print(f"{config}: objects {sum(v['exit'] == 0 for v in results.values())}/{len(results)}", flush=True)
        for scope in scopes:
            sources = MINIMAL + EXPANDED_ADDITIONS if scope == "expanded" else MINIMAL
            scope_report = {"tests": {}}
            config_report["archives"][scope] = scope_report
            if any(results[p]["exit"] != 0 for p in sources):
                failed = True
                scope_report["status"] = "compile-failed"
                continue
            dependencies = set()
            for source in sources:
                dependencies.update(dependency_modules(Path(str(object_path(source)) + ".d"), root))
            modules = sorted({classify(p) for p in dependencies})
            scope_report["dependencies"] = sorted(dependencies)
            scope_report["modules"] = modules
            unexpected = set(modules) - {"Physics", "Math", "Core", "Graph"}
            if unexpected:
                failed = True
                scope_report["unexpected_modules"] = sorted(unexpected)

            lib = build / f"libPhysics_{scope}.a"
            arc = execute([args.ar, "rcs", str(lib), *[str(object_path(s)) for s in sources]],
                          root, build / f"{scope}.ar.log", args.timeout, env)
            scope_report["archive"] = arc
            if arc["exit"] != 0:
                failed = True
                continue
            scope_report["bytes"] = lib.stat().st_size

            test_root = root / "Root/Tests"
            physics_tests = source_root / "Physics/Tests"
            tests = {
                "MassPropertiesSelfTests": [str(consumer / "mass.cpp"), str(physics_tests / "MassPropertiesSelfTests.cpp")],
                "ContinuumMaterialTests": [str(test_root / "ContinuumMaterialTests.cpp")],
                "ConservationNumericalTests": [str(test_root / "ConservationNumericalTests.cpp")],
            }
            if scope == "expanded":
                if config != "sanitizer":
                    tests.update({name: [str(test_root / f"{name}.cpp")] for name in EXPANDED_TESTS})
                tests["ConservationCoreBudgetLedgerSnapshot"] = [
                    str(consumer / "conservation.cpp"),
                    *[str(physics_tests / f"Conservation{name}SelfTests.cpp") for name in ("Core", "Budget", "Ledger", "Snapshot")],
                ]
            tests["external-consumer"] = (["-DPHS00_EXPANDED"] if scope == "expanded" else []) + [str(consumer / "smoke.cpp")]
            tests["whole-archive"] = [str(consumer / "empty.cpp")]

            def run_test(entry):
                name, inputs = entry
                stem = f"{scope}-{name}"
                exe = build / stem
                link = ["-Wl,--whole-archive", str(lib), "-Wl,--no-whole-archive"] if name == "whole-archive" else [str(lib)]
                result = execute([args.cxx, *flags, *inputs, *link, "-o", str(exe)],
                                 consumer, build / f"{stem}.build.log", args.timeout, env)
                ran = (execute([str(exe)], consumer, build / f"{stem}.run.log", args.timeout, env)
                       if result["exit"] == 0 else None)
                return name, {"build": result, "run": ran}

            with ThreadPoolExecutor(max_workers=args.jobs) as executor:
                test_results = dict(executor.map(run_test, tests.items()))
            scope_report["tests"] = test_results
            passed = sum(v["run"] is not None and v["run"]["exit"] == 0 for v in test_results.values())
            print(f"{config} {scope}: tests {passed}/{len(tests)}, modules={','.join(modules)}", flush=True)
            failed |= passed != len(tests)
        (out / "report.json").write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
