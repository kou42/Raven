#pragma once

namespace Raven::ph::tests
{

// ScalarField系の回帰テストをDebug Startupから一括実行するための入口です。
void RunPhysicsFieldSelfTests();
bool RunNumericalGridSelfTests();
bool RunGridDifferentialSelfTests();
int RunGridDifferentialBenchmark();
bool RunLinearSolverSelfTests();
bool RunMultigridSelfTests();
int RunMultigridBenchmark();
int RunLinearDispatchBenchmark();
bool RunCpuExecutionSelfTests();
int RunCpuExecutionBenchmark();
bool RunAdaptiveGridSelfTests();
int RunAMRGridBenchmark();
int RunSparseTileBenchmark();
bool RunMacFluidSelfTests();

} // namespace Raven::ph::tests
