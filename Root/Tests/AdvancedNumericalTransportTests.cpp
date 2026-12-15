// Advanced Numerical ロードマップ AN02（陰的輸送演算子 + GMRES）のテストです。
// ビルド: Physics/Numerical/Transport/{ImplicitGridTransportOperator, GridTransport, Scheme/TransportSchemes}.cpp と、
// GridTransport.cpp が参照する Grid/Interpolation の .cpp を一緒にコンパイルしてリンクします（スクリプト参照）。
// 判定は assert ではなく Check で行うため、NDEBUG（Release）でも同じ検証が有効です。
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
#include "Raven/Math/Numerical/LinearAlgebra/GmresSolver.h"
#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"
#include "Raven/Physics/Numerical/Transport/GridTransport.h"
#include "Raven/Physics/Numerical/Transport/ImplicitGridTransportOperator.h"
#include <cmath>
#include <cstdio>
#include <numeric>
#include <random>
#include <span>
#include <vector>
using namespace Raven;
using namespace Raven::ph::numerical;

static_assert(math::MatrixFreeOperator<ImplicitGridTransportOperator, double>);

namespace
{
int g_FailureCount = 0;

// 条件が偽なら名前を出力して失敗数を数えます。全項目を実行してから終了コードで報告します。
void Check(bool condition, const char* name)
{
    if (condition == false)
    {
        std::printf("FAILED: %s\n", name);
        ++g_FailureCount;
    }
}

std::size_t CellCount(GridIndex extent)
{
    return std::size_t(extent[0]) * extent[1] * extent[2];
}

std::vector<math::Vec3> MakeVelocity(std::size_t count, std::uint32_t seed, float magnitude)
{
    std::mt19937 engine(seed);
    std::uniform_real_distribution<float> distribution(-magnitude, magnitude);
    std::vector<math::Vec3> velocity(count);
    for (math::Vec3& value : velocity)
    {
        value = math::Vec3(distribution(engine), distribution(engine), distribution(engine));
    }
    return velocity;
}

std::vector<double> MakeValues(std::size_t count, std::uint32_t seed)
{
    std::mt19937 engine(seed);
    std::uniform_real_distribution<double> distribution(0.0, 1.0);
    std::vector<double> values(count);
    for (double& value : values)
    {
        value = distribution(engine);
    }
    return values;
}

double MaxDifference(std::span<const double> left, std::span<const double> right)
{
    double maximum = 0.0;
    for (std::size_t i = 0; i < left.size(); ++i)
    {
        maximum = std::max(maximum, std::abs(left[i] - right[i]));
    }
    return maximum;
}

// A を単位ベクトルに適用して列ごとに密行列を組み立てます（小規模の照合用）。
std::vector<double> Densify(const ImplicitGridTransportOperator& op)
{
    const std::size_t size = op.GetSize();
    std::vector<double> dense(size * size);
    std::vector<double> unit(size, 0.0);
    std::vector<double> column(size);
    for (std::size_t j = 0; j < size; ++j)
    {
        unit[j] = 1.0;
        if (op.Apply(unit, column) == false)
        {
            return {};
        }
        unit[j] = 0.0;
        for (std::size_t i = 0; i < size; ++i)
        {
            dense[i * size + j] = column[i];
        }
    }
    return dense;
}

// 陰的 1 ステップ A·u¹ = u⁰ を Jacobi 右前処理付き GMRES で解きます。
math::MatrixFreeResult<double> SolveStep(const ImplicitGridTransportOperator& op, std::span<const double> current,
    std::vector<double>& next, math::GmresWorkspace<double>& workspace, double tolerance = 1e-13)
{
    std::vector<double> diagonal(op.GetSize());
    const bool hasDiagonal = op.GetDiagonal(diagonal);
    const auto jacobi = math::MatrixFreeJacobi<double>::FromDiagonal(diagonal);
    next.assign(current.begin(), current.end());
    math::GmresOptions<double> options;
    options.m_Base.m_Tolerance = tolerance;
    options.m_Restart = 30;
    if (hasDiagonal == false || jacobi.has_value() == false)
    {
        return {};
    }
    return math::SolveMatrixFreePreconditionedGMRES<double>(op, current, next, *jacobi, workspace, options);
}

void TestMatchesExplicitOperator()
{
    // A·u = u − change（change は既存の陽的経路の増減量）を、陽的経路が安定な dt で照合します。
    const GridIndex extent{ 5, 4, 3 };
    const GridPosition spacing{ 0.5, 0.25, 1.0 };
    const GridPosition diffusion{ 0.05, 0.02, 0.03 };
    const double dt = 0.01;
    const std::size_t count = CellCount(extent);
    const auto velocity = MakeVelocity(count, 1, 2.0F);
    const auto values = MakeValues(count, 2);
    const auto op = ImplicitGridTransportOperator::Create(extent, spacing, dt, diffusion, velocity);
    const auto explicitResult = ComputeClosedGridTransport(extent, spacing, dt, diffusion, values, velocity);
    Check(op.has_value() == true && explicitResult.m_Status == GridTransportStatus::Advanced, "explicit match: construction");
    std::vector<double> applied(count);
    Check(op->Apply(values, applied) == true, "explicit match: apply");
    std::vector<double> expected(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        expected[i] = values[i] - explicitResult.m_Change[i];
    }
    Check(MaxDifference(applied, expected) <= 1e-15, "explicit match: A u equals u - explicit change");
}

void TestStructure()
{
    const GridIndex extent{ 4, 3, 5 };
    const GridPosition spacing{ 1.0, 1.0, 1.0 };
    const GridPosition diffusion{ 0.1, 0.1, 0.1 };
    const std::size_t count = CellCount(extent);
    const auto velocity = MakeVelocity(count, 3, 1.0F);
    const auto op = ImplicitGridTransportOperator::Create(extent, spacing, 0.5, diffusion, velocity);
    const auto still = ImplicitGridTransportOperator::Create(extent, spacing, 0.5, diffusion, {});
    const auto dense = Densify(*op);
    const auto stillDense = Densify(*still);
    double asymmetry = 0.0;
    double stillAsymmetry = 0.0;
    bool hasUnitColumnSums = true;
    bool isMMatrix = true;
    std::vector<double> diagonal(count);
    Check(op->GetDiagonal(diagonal) == true, "structure: diagonal available");
    for (std::size_t i = 0; i < count; ++i)
    {
        double columnSum = 0.0;
        for (std::size_t j = 0; j < count; ++j)
        {
            asymmetry = std::max(asymmetry, std::abs(dense[i * count + j] - dense[j * count + i]));
            stillAsymmetry = std::max(stillAsymmetry, std::abs(stillDense[i * count + j] - stillDense[j * count + i]));
            columnSum += dense[j * count + i];
            if (i != j && dense[i * count + j] > 0.0)
            {
                isMMatrix = false;
            }
        }
        hasUnitColumnSums = hasUnitColumnSums && std::abs(columnSum - 1.0) <= 1e-14;
        isMMatrix = isMMatrix && std::abs(dense[i * count + i] - diagonal[i]) <= 1e-15;
    }
    Check(asymmetry > 1e-3, "structure: nonsymmetric with advection");
    Check(stillAsymmetry == 0.0, "structure: symmetric without advection");
    Check(hasUnitColumnSums == true, "structure: column sums are one (conservation)");
    Check(isMMatrix == true, "structure: nonpositive off-diagonal and diagonal matches GetDiagonal");
}

template<std::size_t N>
void TestAgainstLU(GridIndex extent)
{
    // 陽的経路が UnstableStep を返す大きな dt で、GMRES の解を固定次元 LU の直接解と照合します。
    const GridPosition spacing{ 0.5, 0.5, 0.5 };
    const GridPosition diffusion{ 0.4, 0.4, 0.4 };
    const double dt = 1.0;
    const auto velocity = MakeVelocity(N, 4, 3.0F);
    const auto values = MakeValues(N, 5);
    const auto explicitResult = ComputeClosedGridTransport(extent, spacing, dt, diffusion, values, velocity);
    Check(explicitResult.m_Status == GridTransportStatus::UnstableStep, "large dt: explicit path is unstable");
    const auto op = ImplicitGridTransportOperator::Create(extent, spacing, dt, diffusion, velocity);
    math::GmresWorkspace<double> workspace;
    std::vector<double> next;
    const auto result = SolveStep(*op, values, next, workspace);
    Check(result.m_Status == math::MatrixFreeStatus::Converged, "large dt: GMRES converged");
    const auto dense = Densify(*op);
    math::DenseMatrix<double, N> matrix{};
    std::array<double, N> rhs{};
    for (std::size_t i = 0; i < N; ++i)
    {
        for (std::size_t j = 0; j < N; ++j)
        {
            matrix[i][j] = dense[i * N + j];
        }
        rhs[i] = values[i];
    }
    const auto lu = math::LUDecompose(matrix);
    const auto reference = lu.has_value() == true ? math::LUSolve(*lu, rhs) : std::nullopt;
    Check(reference.has_value() == true && MaxDifference(next, *reference) <= 1e-11, "large dt: matches LU reference");
    const double before = std::accumulate(values.begin(), values.end(), 0.0);
    const double after = std::accumulate(next.begin(), next.end(), 0.0);
    Check(std::abs(after - before) <= 1e-11 * std::abs(before), "large dt: total amount conserved");
    Check(std::ranges::all_of(next, [](double value) { return value >= -1e-13; }), "large dt: nonnegative input stays nonnegative");
}

void TestFirstOrderAgreement()
{
    // dt と 1 ステップあたりの拡散係数を同じ比で縮めると、陰的と陽的の 1 ステップの差は O(h²) で減ります。
    // 比が 4 前後（事前固定の範囲 [3.5, 4.5]）であることを確認します。
    // h = 0.08, 0.04, 0.02 では比が 3.03, 3.37 で漸近域に入っていなかったため、閾値は変えずに h を 1/8 にしました。
    const GridIndex extent{ 6, 5, 4 };
    const GridPosition spacing{ 1.0, 1.0, 1.0 };
    const std::size_t count = CellCount(extent);
    const auto velocity = MakeVelocity(count, 6, 1.0F);
    const auto values = MakeValues(count, 7);
    math::GmresWorkspace<double> workspace;
    std::vector<double> differences;
    for (const double scale : { 0.01, 0.005, 0.0025 })
    {
        const GridPosition diffusion{ scale, scale, scale };
        const auto op = ImplicitGridTransportOperator::Create(extent, spacing, scale, diffusion, velocity);
        const auto explicitResult = ComputeClosedGridTransport(extent, spacing, scale, diffusion, values, velocity);
        std::vector<double> next;
        const auto result = SolveStep(*op, values, next, workspace, 1e-14);
        if (result.m_Status != math::MatrixFreeStatus::Converged || explicitResult.m_Status != GridTransportStatus::Advanced)
        {
            Check(false, "first order: both paths succeed");
            return;
        }
        double maximum = 0.0;
        for (std::size_t i = 0; i < count; ++i)
        {
            maximum = std::max(maximum, std::abs(next[i] - (values[i] + explicitResult.m_Change[i])));
        }
        differences.push_back(maximum);
    }
    const double firstRatio = differences[0] / differences[1];
    const double secondRatio = differences[1] / differences[2];
    std::printf("  implicit vs explicit step difference: %.3e %.3e %.3e (ratios %.3f %.3f)\n",
        differences[0], differences[1], differences[2], firstRatio, secondRatio);
    Check(firstRatio >= 3.5 && firstRatio <= 4.5 && secondRatio >= 3.5 && secondRatio <= 4.5, "first order: difference ratio near 4");
}

void TestDiffusionOnlyMatchesCG()
{
    // 速度 0 では A は対称（拡散のみ）で、GMRES と既存 MatrixFree CG が同じ解になります。
    const GridIndex extent{ 8, 6, 5 };
    const GridPosition spacing{ 1.0, 1.0, 1.0 };
    const GridPosition diffusion{ 2.0, 1.0, 0.5 };
    const std::size_t count = CellCount(extent);
    const auto values = MakeValues(count, 8);
    const auto op = ImplicitGridTransportOperator::Create(extent, spacing, 1.0, diffusion, {});
    math::GmresWorkspace<double> workspace;
    std::vector<double> gmres;
    const auto gmresResult = SolveStep(*op, values, gmres, workspace);
    std::vector<double> cg(values);
    math::IterativeSolveOptions<double> cgOptions;
    cgOptions.m_Tolerance = 1e-13;
    const auto cgResult = math::SolveMatrixFreeCG<double>(*op, values, cg, cgOptions);
    Check(gmresResult.m_Status == math::MatrixFreeStatus::Converged && cgResult.m_Status == math::MatrixFreeStatus::Converged, "diffusion only: both converged");
    Check(MaxDifference(gmres, cg) <= 1e-11, "diffusion only: GMRES matches CG");
}

void TestInvalidInput()
{
    const GridIndex extent{ 3, 3, 3 };
    const GridPosition spacing{ 1.0, 1.0, 1.0 };
    const GridPosition diffusion{ 0.1, 0.1, 0.1 };
    const std::size_t count = CellCount(extent);
    const auto velocity = MakeVelocity(count, 9, 1.0F);
    Check(ImplicitGridTransportOperator::Create({ 0, 3, 3 }, spacing, 1.0, diffusion, {}).has_value() == false, "invalid: zero extent");
    Check(ImplicitGridTransportOperator::Create(extent, { 1.0, 0.0, 1.0 }, 1.0, diffusion, {}).has_value() == false, "invalid: zero spacing");
    Check(ImplicitGridTransportOperator::Create(extent, spacing, 0.0, diffusion, {}).has_value() == false, "invalid: zero dt");
    Check(ImplicitGridTransportOperator::Create(extent, spacing, 1.0, { 0.1, -0.1, 0.1 }, {}).has_value() == false, "invalid: negative diffusion");
    Check(ImplicitGridTransportOperator::Create(extent, spacing, 1.0, diffusion, std::span(velocity).first(count - 1)).has_value() == false,
        "invalid: velocity size");
    auto nanVelocity = velocity;
    nanVelocity[4] = math::Vec3(std::numeric_limits<float>::quiet_NaN(), 0.0F, 0.0F);
    Check(ImplicitGridTransportOperator::Create(extent, spacing, 1.0, diffusion, nanVelocity).has_value() == false, "invalid: non-finite velocity");
    const auto op = ImplicitGridTransportOperator::Create(extent, spacing, 1.0, diffusion, velocity);
    std::vector<double> input(count, 1.0);
    std::vector<double> shortOutput(count - 1);
    Check(op->Apply(input, shortOutput) == false && op->GetDiagonal(shortOutput) == false, "invalid: apply size mismatch");
    // 速度配列を作成後に破棄しても、演算子は複製した重みを使い続けます。
    std::vector<double> before(count);
    std::vector<double> after(count);
    std::optional<ImplicitGridTransportOperator> owned;
    {
        const auto temporary = MakeVelocity(count, 10, 1.0F);
        owned = ImplicitGridTransportOperator::Create(extent, spacing, 1.0, diffusion, temporary);
        Check(owned->Apply(input, before) == true, "ownership: apply before release");
    }
    Check(owned->Apply(input, after) == true && before == after, "ownership: independent of velocity storage");
}
}

int main()
{
    TestMatchesExplicitOperator();
    TestStructure();
    TestAgainstLU<60>({ 4, 3, 5 });
    TestFirstOrderAgreement();
    TestDiffusionOnlyMatchesCG();
    TestInvalidInput();
    if (g_FailureCount != 0)
    {
        std::printf("AdvancedNumericalTransportTests: %d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("AdvancedNumericalTransportTests: all passed\n");
    return 0;
}
