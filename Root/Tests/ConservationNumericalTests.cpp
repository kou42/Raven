// Physics Subsystem Integration PSI10A: 格子の総量・境界の流出量・総量の収支（NumericalConservation）と、既存の輸送・AMR・
// Poisson・非対称求解の保存性を検証します（N01〜N07、N09）。GPU を使う N08 と N09 の残りは GPUParallelReductionIntegrationTests.cpp です。
// 判定は assert ではなく Check で行うため、NDEBUG（Release）でも同じ検証が有効です。
#include "Raven/Math/Numerical/LinearAlgebra/GmresSolver.h"
#include "Raven/Physics/Numerical/Linear/PoissonOperator.h"
#include "Raven/Physics/Numerical/NumericalConservation.h"
#include "Raven/Physics/Numerical/Transport/AMRDiffusion1D.h"
#include "Raven/Physics/Numerical/Transport/AMRDiffusion2D.h"
#include "Raven/Physics/Numerical/Transport/AMRDiffusion3D.h"
#include "Raven/Physics/Numerical/Transport/GridTransport.h"
#include "Raven/Physics/Numerical/Transport/ImplicitGridTransportOperator.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace
{
namespace Numerical = Raven::ph::numerical;
namespace Conservation = Raven::ph::conservation;
using MathVec3 = Raven::math::Vec3;
using NumericalTotal = Numerical::NumericalTotalResult;
using TotalStatus = Numerical::NumericalTotalStatus;
using BalanceReason = Numerical::NumericalBalanceReason;
using Completion = Numerical::NumericalCompletion;
using Verdict = Conservation::ConservationVerdict;

constexpr double TotalTolerance = 1e-12;
constexpr double PoissonTolerance = 1e-9;
constexpr double ImplicitTotalTolerance = 1e-10;
constexpr double SolutionTolerance = 1e-12;
constexpr double NaN = std::numeric_limits<double>::quiet_NaN();
constexpr double Infinity = std::numeric_limits<double>::infinity();

int g_FailureCount = 0;

void Check(bool isPassed, const std::string& name)
{
    if (isPassed == false)
    {
        std::printf("FAILED: %s\n", name.c_str());
        ++g_FailureCount;
    }
}

double RelativeDifference(double actual, double expected)
{
    return std::abs(actual - expected) / std::abs(expected);
}

bool IsTotal(const NumericalTotal& result, double expected)
{
    return result.m_Status == TotalStatus::Evaluated && RelativeDifference(result.m_Total, expected) <= TotalTolerance;
}

// CPU で計算が終わった結果の収支です。
Numerical::NumericalBalanceInput MakeBalance(const NumericalTotal& before, const NumericalTotal& after, double relativeTolerance)
{
    Numerical::NumericalBalanceInput input;
    input.m_Before = before;
    input.m_Expected = {1, 0.5};
    input.m_After = {Completion::Ready, input.m_Expected, after};
    input.m_Exchange = {TotalStatus::Evaluated, 0.0, 0.0};
    input.m_Tolerance = {0.0, relativeTolerance};
    return input;
}

bool IsPass(const Numerical::NumericalBalanceInput& input)
{
    return Numerical::EvaluateNumericalBalance(input).m_Verdict == Verdict::Pass;
}

// N01: 閉じた 2 セル（体積 2 m³、密度 3 と 1 kg/m³）の輸送で、総量 8 kg を保ちます。
void TestClosedTransport()
{
    const Numerical::GridIndex extent{2, 1, 1};
    const Numerical::GridPosition spacing{2.0, 1.0, 1.0};
    const double volume = spacing[0] * spacing[1] * spacing[2];
    std::vector<double> density{3.0, 1.0};
    const NumericalTotal before = Numerical::ComputeGridTotal(density, volume);
    Check(IsTotal(before, 8.0), "N01 initial total is 8 kg");
    const std::vector<MathVec3> velocity{{0.5f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
    const auto transport = Numerical::ComputeClosedGridTransport(extent, spacing, 0.5, {0.1, 0.0, 0.0}, density, velocity);
    Check(transport.m_Status == Numerical::GridTransportStatus::Advanced, "N01 transport");
    for (std::size_t cell = 0; cell < transport.m_Change.size(); ++cell)
    {
        density[cell] += transport.m_Change[cell];
    }
    const NumericalTotal after = Numerical::ComputeGridTotal(density, volume);
    Check(density[0] < 3.0 && density[1] > 1.0, "N01 density moves");
    Check(IsTotal(after, 8.0) && IsPass(MakeBalance(before, after, TotalTolerance)), "N01 total after transport");

    // 相殺しない誤りは不合格になります。
    density[1] *= 1.0 + 1e-9;
    const auto broken = Numerical::EvaluateNumericalBalance(MakeBalance(before, Numerical::ComputeGridTotal(density, volume), TotalTolerance));
    Check(broken.m_Verdict == Verdict::Fail && broken.m_Residual.has_value() && *broken.m_Residual > 0.0, "N01 detects a gain");
}

// N02: 流束 2 kg/(m²·s)、面積 3 m²、0.5 s の流出は 3 kg です。
void TestBoundaryExchange()
{
    const std::array<Numerical::BoundaryFaceFlux, 1> outflow{{{2.0, 3.0}}};
    const auto out = Numerical::ComputeBoundaryExchange(outflow, 0.5);
    Check(out.m_Status == TotalStatus::Evaluated && RelativeDifference(out.m_Out, 3.0) <= TotalTolerance && out.m_In == 0.0,
          "N02 outflow is 3 kg");
    const std::array<Numerical::BoundaryFaceFlux, 3> mixed{{{2.0, 3.0}, {-4.0, 0.5}, {0.0, 1.0}}};
    const auto both = Numerical::ComputeBoundaryExchange(mixed, 0.5);
    Check(RelativeDifference(both.m_Out, 3.0) <= TotalTolerance && RelativeDifference(both.m_In, 1.0) <= TotalTolerance,
          "N02 outflow and inflow are separate");

    // 8 kg から 3 kg が出ると 5 kg です。符号を逆にした収支は不合格になります。
    const NumericalTotal before = Numerical::ComputeGridTotal(std::vector<double>{3.0, 1.0}, 2.0);
    const NumericalTotal after = Numerical::ComputeGridTotal(std::vector<double>{1.5, 1.0}, 2.0);
    auto balance = MakeBalance(before, after, TotalTolerance);
    balance.m_Exchange = out;
    Check(IsPass(balance), "N02 balance with outflow");
    balance.m_Exchange = {TotalStatus::Evaluated, 0.0, out.m_Out};
    Check(Numerical::EvaluateNumericalBalance(balance).m_Verdict == Verdict::Fail, "N02 reversed sign fails");
    balance.m_Exchange = {TotalStatus::Evaluated, 0.0, 0.0};
    Check(Numerical::EvaluateNumericalBalance(balance).m_Verdict == Verdict::Fail, "N02 missing outflow fails");
    // 流入の例です。5 kg に 3 kg が入ると 8 kg です。
    balance = MakeBalance(after, before, TotalTolerance);
    balance.m_Exchange = {TotalStatus::Evaluated, 0.0, 3.0};
    Check(IsPass(balance), "N02 balance with inflow");

    for (const Numerical::BoundaryFaceFlux& face : {Numerical::BoundaryFaceFlux{NaN, 1.0}, Numerical::BoundaryFaceFlux{1.0, 0.0},
                                                    Numerical::BoundaryFaceFlux{1.0, -1.0}, Numerical::BoundaryFaceFlux{1.0, Infinity}})
    {
        Check(Numerical::ComputeBoundaryExchange(std::array{face}, 0.5).m_Status == TotalStatus::InvalidInput, "N02 invalid face");
    }
    for (const double dt : {0.0, -0.5, NaN})
    {
        Check(Numerical::ComputeBoundaryExchange(outflow, dt).m_Status == TotalStatus::InvalidInput, "N02 invalid time step");
    }
    const std::array<Numerical::BoundaryFaceFlux, 1> huge{{{std::numeric_limits<double>::max(), 10.0}}};
    Check(Numerical::ComputeBoundaryExchange(huge, 1.0).m_Status == TotalStatus::NonFinite, "N02 overflow");
}

// N03: 体積の異なるセルは、体積で重み付けした総量で比べます。
void TestUnequalVolumes()
{
    const std::vector<double> volumes{0.5, 2.0, 1.25};
    const std::vector<double> before{4.0, 1.0, 2.0};
    const NumericalTotal total = Numerical::ComputeGridTotal(before, volumes);
    Check(IsTotal(total, 6.5), "N03 weighted total");
    // 1 番目から 2 番目へ 1 kg を移します。値の単純な和は変わりますが、総量は変わりません。
    const std::vector<double> after{2.0, 1.5, 2.0};
    Check(IsPass(MakeBalance(total, Numerical::ComputeGridTotal(after, volumes), TotalTolerance)), "N03 weighted exchange");
    // 値の単純な和だけが等しい変化は不合格です。
    const std::vector<double> unweighted{3.0, 2.0, 2.0};
    Check(IsPass(MakeBalance(total, Numerical::ComputeGridTotal(unweighted, volumes), TotalTolerance)) == false, "N03 unweighted exchange fails");
    // 打ち消し合う値でも、尺度は 0 になりません。
    const NumericalTotal cancelled = Numerical::ComputeGridTotal(std::vector<double>{1e16, 1.0, -1e16}, 1.0);
    Check(cancelled.m_Total == 1.0 && cancelled.m_AbsoluteTotal >= 2e16, "N03 compensated sum");

    Check(Numerical::ComputeGridTotal(std::vector<double>{}, 1.0).m_Status == TotalStatus::InvalidInput, "N03 empty");
    Check(Numerical::ComputeGridTotal(before, std::vector<double>{1.0, 1.0}).m_Status == TotalStatus::InvalidInput, "N03 size");
    Check(Numerical::ComputeGridTotal(std::vector<double>{1.0, NaN}, 1.0).m_Status == TotalStatus::InvalidInput, "N03 NaN");
    Check(Numerical::ComputeGridTotal(before, std::vector<double>{1.0, 0.0, 1.0}).m_Status == TotalStatus::InvalidInput, "N03 zero volume");
    Check(Numerical::ComputeGridTotal(before, -1.0).m_Status == TotalStatus::InvalidInput, "N03 negative volume");
    Check(Numerical::ComputeGridTotal(std::vector<double>{std::numeric_limits<double>::max(), 1.0}, 10.0).m_Status == TotalStatus::NonFinite,
          "N03 overflow");
}

std::vector<double> MakeValues(std::size_t count, double phase)
{
    std::vector<double> values(count);
    for (std::size_t index = 0; index < count; ++index)
    {
        values[index] = 2.0 + std::sin(phase + 0.7 * static_cast<double>(index));
    }
    return values;
}

Numerical::AMRTotalPatch MakePatch(std::size_t level, Numerical::AMRIndex3D first, Numerical::AMRIndex3D extent,
                                   const std::vector<double>& values)
{
    return {level, first, extent, values};
}

// N04: 粗格子と細格子を重複なく数え、AMR の拡散・再格子化で総量を保ちます。
void TestAMRTotals()
{
    // 手計算: 粗 4 セル（幅 1）のうち 1〜2 番を細 4 セルで置き換えます。被覆された粗セルの値 100 は数えません。
    const std::vector<double> coarse{1.0, 100.0, 100.0, 4.0};
    const std::vector<double> fine{2.0, 3.0, 5.0, 7.0};
    const Numerical::AMRTotalDomain line{{4, 1, 1}, {1.0, 1.0, 1.0}, {2, 1, 1}};
    const std::array patches{MakePatch(0, {0, 0, 0}, {4, 1, 1}, coarse), MakePatch(1, {2, 0, 0}, {4, 1, 1}, fine)};
    Check(IsTotal(Numerical::ComputeAMRTotal(line, patches), 1.0 + 4.0 + 0.5 * 17.0), "N04 hand calculation");
    const std::array<Numerical::AMRLevel1D, 2> levels{{{0, coarse}, {1, fine}}};
    Check(IsTotal(Numerical::ComputeAMRTotal(levels, 1.0), 13.5), "N04 hierarchy hand calculation");

    // 1 次元: 拡散。
    std::vector<double> coarse1 = MakeValues(12, 0.0);
    std::vector<double> fine1 = MakeValues(8, 1.0);
    const Numerical::AMRTotalDomain domain1{{12, 1, 1}, {0.5, 1.0, 1.0}, {2, 1, 1}};
    const std::array patches1{MakePatch(0, {0, 0, 0}, {12, 1, 1}, coarse1), MakePatch(1, {8, 0, 0}, {8, 1, 1}, fine1)};
    const NumericalTotal before1 = Numerical::ComputeAMRTotal(domain1, patches1);
    const std::vector<double> initial1 = fine1;
    Check(Numerical::AdvanceAMRDiffusion1D(coarse1, fine1, 4, 0.5, 0.75, 0.01).has_value() && fine1 != initial1, "N04 advance 1D");
    Check(IsPass(MakeBalance(before1, Numerical::ComputeAMRTotal(domain1, patches1), TotalTolerance)), "N04 total 1D");

    // 2 次元。
    std::vector<double> coarse2 = MakeValues(6 * 5, 0.3);
    std::vector<double> fine2 = MakeValues(4 * 6, 1.7);
    const Numerical::AMRTotalDomain domain2{{6, 5, 1}, {0.5, 0.25, 1.0}, {2, 2, 1}};
    const std::array patches2{MakePatch(0, {0, 0, 0}, {6, 5, 1}, coarse2), MakePatch(1, {4, 2, 0}, {4, 6, 1}, fine2)};
    const NumericalTotal before2 = Numerical::ComputeAMRTotal(domain2, patches2);
    const std::vector<double> initial2 = fine2;
    Check(Numerical::AdvanceAMRDiffusion2D(coarse2, {6, 5}, fine2, {4, 6}, {2, 1}, {0.5, 0.25}, 0.4, 0.005).has_value() && fine2 != initial2,
          "N04 advance 2D");
    Check(IsPass(MakeBalance(before2, Numerical::ComputeAMRTotal(domain2, patches2), TotalTolerance)), "N04 total 2D");

    // 3 次元。
    std::vector<double> coarse3 = MakeValues(4 * 5 * 6, 0.9);
    std::vector<double> fine3 = MakeValues(4 * 4 * 6, 2.1);
    const Numerical::AMRTotalDomain domain3{{4, 5, 6}, {0.5, 0.25, 1.0}, {2, 2, 2}};
    const std::array patches3{MakePatch(0, {0, 0, 0}, {4, 5, 6}, coarse3), MakePatch(1, {2, 4, 2}, {4, 4, 6}, fine3)};
    const NumericalTotal before3 = Numerical::ComputeAMRTotal(domain3, patches3);
    const std::vector<double> initial3 = fine3;
    Check(Numerical::AdvanceAMRDiffusion3D(coarse3, {4, 5, 6}, fine3, {4, 4, 6}, {1, 2, 1}, {0.5, 0.25, 1.0}, 0.4, 0.005).has_value()
              && fine3 != initial3,
          "N04 advance 3D");
    Check(IsPass(MakeBalance(before3, Numerical::ComputeAMRTotal(domain3, patches3), TotalTolerance)), "N04 total 3D");

    // 3 階層の拡散と再格子化。子の先頭は親の配列内の番号です。
    const std::array<Numerical::AMRLevel1D, 3> input{{{0, MakeValues(10, 0.0)}, {3, MakeValues(12, 1.0)}, {2, MakeValues(8, 2.0)}}};
    auto hierarchy = Numerical::AMRHierarchy1D::Create(input, 1.0);
    Check(hierarchy.has_value(), "N04 hierarchy");
    if (hierarchy.has_value())
    {
        // 基準は、各階層の被覆されていないセルを直接数えた値です。
        const auto directTotal = [](std::span<const Numerical::AMRLevel1D> hierarchyLevels)
        {
            double total = 0.0;
            double width = 1.0;
            for (std::size_t level = 0; level < hierarchyLevels.size(); ++level)
            {
                const auto& values = hierarchyLevels[level].m_Values;
                const bool hasChild = level + 1 < hierarchyLevels.size();
                const std::size_t first = hasChild ? hierarchyLevels[level + 1].m_FirstParentCell : values.size();
                const std::size_t past = hasChild ? first + hierarchyLevels[level + 1].m_Values.size() / 2 : values.size();
                for (std::size_t cell = 0; cell < values.size(); ++cell)
                {
                    if (cell < first || cell >= past)
                    {
                        total += width * values[cell];
                    }
                }
                width *= 0.5;
            }
            return total;
        };
        const NumericalTotal before = Numerical::ComputeAMRTotal(hierarchy->GetLevels(), 1.0);
        Check(IsTotal(before, directTotal(hierarchy->GetLevels())), "N04 hierarchy total");
        Check(hierarchy->Advance(0.2, 0.05).has_value(), "N04 hierarchy advance");
        Check(IsPass(MakeBalance(before, Numerical::ComputeAMRTotal(hierarchy->GetLevels(), 1.0), TotalTolerance)), "N04 hierarchy diffusion");
        Check(hierarchy->RegridFinest(4, 5), "N04 regrid");
        Check(IsPass(MakeBalance(before, Numerical::ComputeAMRTotal(hierarchy->GetLevels(), 1.0), TotalTolerance)), "N04 regrid total");
    }
}

void TestAMRRejection()
{
    const std::vector<double> four(4, 1.0);
    const std::vector<double> two(2, 1.0);
    const Numerical::AMRTotalDomain domain{{4, 1, 1}, {1.0, 1.0, 1.0}, {2, 1, 1}};
    const auto evaluate = [&](std::initializer_list<Numerical::AMRTotalPatch> list)
    {
        const std::vector<Numerical::AMRTotalPatch> patches(list);
        return Numerical::ComputeAMRTotal(domain, patches).m_Status;
    };
    const auto root = MakePatch(0, {0, 0, 0}, {4, 1, 1}, four);
    Check(evaluate({root, MakePatch(1, {2, 0, 0}, {4, 1, 1}, four), MakePatch(1, {4, 0, 0}, {2, 1, 1}, two)}) == TotalStatus::Overlap,
          "N04 overlap");
    Check(evaluate({root, root}) == TotalStatus::Overlap, "N04 duplicate root");
    Check(evaluate({MakePatch(0, {0, 0, 0}, {2, 1, 1}, two)}) == TotalStatus::Hole, "N04 root hole");
    Check(evaluate({MakePatch(0, {0, 0, 0}, {2, 1, 1}, two), MakePatch(0, {2, 0, 0}, {2, 1, 1}, two)}) == TotalStatus::Evaluated,
          "N04 root in two patches");
    // 階層 2 の親（階層 1）が一部にしかない場合と、階層 1 がない場合です。
    Check(evaluate({root, MakePatch(1, {2, 0, 0}, {2, 1, 1}, two), MakePatch(2, {6, 0, 0}, {4, 1, 1}, four)}) == TotalStatus::Hole,
          "N04 partly missing parent");
    Check(evaluate({root, MakePatch(2, {4, 0, 0}, {4, 1, 1}, four)}) == TotalStatus::Hole, "N04 missing level");
    // 隣り合う 2 つの親にまたがる子は有効です。値はすべて 1 なので、総量は領域の長さです。
    const std::vector<Numerical::AMRTotalPatch> across{root, MakePatch(1, {2, 0, 0}, {2, 1, 1}, two), MakePatch(1, {4, 0, 0}, {2, 1, 1}, two),
                                                       MakePatch(2, {6, 0, 0}, {4, 1, 1}, four)};
    Check(IsTotal(Numerical::ComputeAMRTotal(domain, across), 4.0), "N04 child across two parents");
    const std::vector<double> one(1, 1.0);
    const std::vector<double> three(3, 1.0);
    Check(evaluate({root, MakePatch(1, {1, 0, 0}, {3, 1, 1}, three)}) == TotalStatus::InvalidInput, "N04 misaligned first cell");
    Check(evaluate({root, MakePatch(1, {2, 0, 0}, {1, 1, 1}, one)}) == TotalStatus::InvalidInput, "N04 misaligned last cell");
    Check(evaluate({root, MakePatch(1, {6, 0, 0}, {4, 1, 1}, four)}) == TotalStatus::InvalidInput, "N04 outside patch");
    Check(evaluate({MakePatch(0, {0, 0, 0}, {4, 1, 1}, two)}) == TotalStatus::InvalidInput, "N04 value count");
    Check(evaluate({}) == TotalStatus::InvalidInput, "N04 no patch");
    Check(evaluate({root, MakePatch(std::numeric_limits<std::size_t>::max(), {0, 0, 0}, {2, 1, 1}, two)}) == TotalStatus::InvalidInput,
          "N04 level overflow");
    const std::array<Numerical::AMRLevel1D, 2> outside{{{0, four}, {3, four}}};
    Check(Numerical::ComputeAMRTotal(outside, 1.0).m_Status == TotalStatus::InvalidInput, "N04 hierarchy outside");
    Check(Numerical::ComputeAMRTotal(std::array<Numerical::AMRLevel1D, 1>{{{1, four}}}, 1.0).m_Status == TotalStatus::InvalidInput,
          "N04 hierarchy root offset");
    Check(Numerical::ComputeAMRTotal(std::array<Numerical::AMRLevel1D, 1>{{{0, four}}}, 0.0).m_Status == TotalStatus::InvalidInput,
          "N04 hierarchy width");
}

// N05: 閉じた領域の Poisson 方程式を、演算子を使わない面流束の差で検証します。
void TestPoisson()
{
    const Numerical::GridIndex extent{5, 4, 3};
    const Numerical::GridPosition spacing{0.2, 0.25, 0.5};
    const auto geometry = Numerical::GridGeometry::Create({}, spacing, extent);
    const std::array axes{Numerical::GridAxis::X, Numerical::GridAxis::Y, Numerical::GridAxis::Z};
    std::vector<Numerical::GridLayout> layouts;
    std::array<std::vector<double>, 3> coefficients;
    for (std::size_t axis = 0; axis < 3; ++axis)
    {
        layouts.push_back(*Numerical::GridLayout::Create(*geometry, Numerical::GridPlacement::FaceCentered, axes[axis]));
        coefficients[axis] = MakeValues(layouts[axis].GetSampleCount(), static_cast<double>(axis));
    }
    const Numerical::VectorGridView view{*Numerical::ScalarGridView::Create(coefficients[0], layouts[0]),
                                         *Numerical::ScalarGridView::Create(coefficients[1], layouts[1]),
                                         *Numerical::ScalarGridView::Create(coefficients[2], layouts[2])};
    constexpr double reference = 1.5;
    const auto op = Numerical::PoissonOperator::Create(*geometry, view, {}, reference);
    Check(op.has_value(), "N05 operator");
    if (op.has_value() == false)
    {
        return;
    }
    const std::size_t count = op->GetSize();
    std::vector<double> source = MakeValues(count, 0.4);
    const double mean = std::accumulate(source.begin(), source.end(), 0.0) / static_cast<double>(count);
    for (double& value : source)
    {
        value -= mean;
    }
    // −∇·(k∇x) を、各面を 1 回だけ計算して両側へ逆符号で配ります。外周の流束は 0 です。
    const auto applyIndependent = [&](const std::vector<double>& values)
    {
        std::vector<double> result(count, 0.0);
        const std::array<std::size_t, 3> stride{1, extent[0], std::size_t{extent[0]} * extent[1]};
        for (std::uint32_t z = 0; z < extent[2]; ++z)
        {
            for (std::uint32_t y = 0; y < extent[1]; ++y)
            {
                for (std::uint32_t x = 0; x < extent[0]; ++x)
                {
                    const std::array<std::uint32_t, 3> index{x, y, z};
                    const std::size_t cell = x + y * stride[1] + z * stride[2];
                    for (std::size_t axis = 0; axis < 3; ++axis)
                    {
                        if (index[axis] + 1 == extent[axis])
                        {
                            continue;
                        }
                        Numerical::GridIndex face = index;
                        ++face[axis];
                        const double coefficient = coefficients[axis][*layouts[axis].FindIndex(face)];
                        const std::size_t neighbor = cell + stride[axis];
                        const double flow = coefficient * (values[cell] - values[neighbor]) / (spacing[axis] * spacing[axis]);
                        result[cell] += flow;
                        result[neighbor] -= flow;
                    }
                }
            }
        }
        return result;
    };
    const auto norm = [](std::span<const double> values)
    {
        return std::sqrt(std::inner_product(values.begin(), values.end(), values.begin(), 0.0));
    };
    const auto relativeResidual = [&](const std::vector<double>& values)
    {
        std::vector<double> residual = applyIndependent(values);
        for (std::size_t cell = 0; cell < count; ++cell)
        {
            residual[cell] -= source[cell];
        }
        return norm(residual) / norm(source);
    };

    const auto rhs = op->PrepareRhs(source);
    Check(rhs.has_value(), "N05 compatible source");
    if (rhs.has_value() == false)
    {
        return;
    }
    std::vector<double> solution(count, 0.0);
    Numerical::LinearWorkspace workspace;
    const auto solve = Numerical::SolveStatic<Numerical::LinearMethod::JacobiPreconditionedCG>(*op, *rhs, solution, {1000, 1e-13, 0.0}, workspace);
    Check(solve.m_Status == Numerical::LinearStatus::Converged, "N05 solve");
    const double residual = relativeResidual(solution);
    Check(residual <= PoissonTolerance, "N05 independent residual");
    Check(std::abs(solution[0] - reference) <= PoissonTolerance, "N05 reference value");
    // 定数を足しても方程式は変わりません（零空間）。定数以外を足すと変わります。
    std::vector<double> shifted = solution;
    for (double& value : shifted)
    {
        value += 10.0;
    }
    const double shiftedResidual = relativeResidual(shifted);
    Check(shiftedResidual <= PoissonTolerance, "N05 null space");
    shifted[7] += 1e-3;
    Check(relativeResidual(shifted) > PoissonTolerance, "N05 a non-constant change is detected");
    // 閉じた領域なので、流束の差の総量は 0 です。
    const double volume = spacing[0] * spacing[1] * spacing[2];
    const NumericalTotal divergence = Numerical::ComputeGridTotal(applyIndependent(solution), volume);
    Check(std::abs(divergence.m_Total) <= PoissonTolerance * divergence.m_AbsoluteTotal, "N05 total flux");
    // 総量が 0 でないソースには解がないため、拒否します。
    std::vector<double> incompatible = source;
    incompatible[3] += 0.1;
    Check(op->PrepareRhs(incompatible).has_value() == false, "N05 incompatible source");
    std::printf("N05 residual=%.3e shifted=%.3e iterations=%zu\n", residual, shiftedResidual, solve.m_Iterations);
}

// 対称ではない 2×2 の行列 [[2, 0], [-1, 1]] です。
class NonsymmetricOperator
{
public:
    std::size_t GetSize() const
    {
        return 2;
    }

    bool Apply(std::span<const double> input, std::span<double> output) const
    {
        output[0] = 2.0 * input[0];
        output[1] = -input[0] + input[1];
        return true;
    }

    bool GetDiagonal(std::span<double> output) const
    {
        output[0] = 2.0;
        output[1] = 1.0;
        return true;
    }

    bool IsSymmetricPositiveDefinite() const
    {
        return false;
    }
};

// N06: 非対称の系は GMRES で解き、SPD 専用の解法は拒否します。
void TestNonsymmetric()
{
    const NonsymmetricOperator op;
    const std::vector<double> rhs{2.0, 0.0};
    std::vector<double> solution(2, 0.0);
    Raven::math::GmresWorkspace<double> workspace;
    const auto gmres = Raven::math::SolveMatrixFreeGMRES<double>(op, rhs, solution, workspace, {{1e-14, 100}, 30});
    Check(gmres.m_Status == Raven::math::MatrixFreeStatus::Converged && std::abs(solution[0] - 1.0) <= SolutionTolerance
              && std::abs(solution[1] - 1.0) <= SolutionTolerance,
          "N06 GMRES solution");
    Numerical::LinearWorkspace linearWorkspace;
    std::vector<double> rejected{0.25, 0.5};
    const auto cg = Numerical::SolveStatic<Numerical::LinearMethod::ConjugateGradient>(op, rhs, rejected, {}, linearWorkspace);
    const auto pcg = Numerical::SolveStatic<Numerical::LinearMethod::JacobiPreconditionedCG>(op, rhs, rejected, {}, linearWorkspace);
    Check(cg.m_Status == Numerical::LinearStatus::RequiresPositiveDefinite && pcg.m_Status == Numerical::LinearStatus::RequiresPositiveDefinite,
          "N06 SPD solvers reject");
    Check(rejected == std::vector<double>{0.25, 0.5}, "N06 rejected solution is unchanged");
}

// N07: 陽的な更新が拒否する時間刻みを陰的に進めます。総量、非負性、誤差は別の判定です。
void TestImplicitTransport()
{
    constexpr std::uint32_t cellCount = 40;
    const Numerical::GridIndex extent{cellCount, 1, 1};
    const Numerical::GridPosition spacing{0.1, 1.0, 1.0};
    constexpr double dt = 0.2;
    constexpr double diffusion = 0.05;
    const std::vector<MathVec3> velocity(cellCount, MathVec3{1.0f, 0.0f, 0.0f});
    std::vector<double> initial(cellCount, 0.0);
    std::fill(initial.begin() + 5, initial.begin() + 10, 1.0);
    const auto explicitStep = Numerical::ComputeClosedGridTransport(extent, spacing, dt, {diffusion, 0.0, 0.0}, initial, velocity);
    Check(explicitStep.m_Status == Numerical::GridTransportStatus::UnstableStep && explicitStep.m_Change.empty(), "N07 explicit step is rejected");

    const auto op = Numerical::ImplicitGridTransportOperator::Create(extent, spacing, dt, {diffusion, 0.0, 0.0}, velocity);
    Check(op.has_value(), "N07 operator");
    if (op.has_value() == false)
    {
        return;
    }
    std::vector<double> implicitValues = initial;
    Raven::math::GmresWorkspace<double> workspace;
    const auto solve = Raven::math::SolveMatrixFreeGMRES<double>(*op, initial, implicitValues, workspace, {{1e-12, 1000}, 40});
    Check(solve.m_Status == Raven::math::MatrixFreeStatus::Converged, "N07 implicit solve");
    const double volume = spacing[0];
    const NumericalTotal before = Numerical::ComputeGridTotal(initial, volume);
    const NumericalTotal after = Numerical::ComputeGridTotal(implicitValues, volume);
    const auto balance = Numerical::EvaluateNumericalBalance(MakeBalance(before, after, ImplicitTotalTolerance));
    Check(balance.m_Verdict == Verdict::Pass, "N07 implicit total");
    const double minimum = *std::ranges::min_element(implicitValues);
    Check(minimum >= -ImplicitTotalTolerance, "N07 non-negative");

    // 同じ離散化を 200 分割で陽的に進めた基準との差です。拡散係数は 1 ステップあたりの量なので、分割数で割ります。
    constexpr int substeps = 200;
    std::vector<double> reference = initial;
    bool isAdvanced = true;
    for (int step = 0; step < substeps; ++step)
    {
        const auto change =
            Numerical::ComputeClosedGridTransport(extent, spacing, dt / substeps, {diffusion / substeps, 0.0, 0.0}, reference, velocity);
        isAdvanced = isAdvanced && change.m_Status == Numerical::GridTransportStatus::Advanced;
        for (std::size_t cell = 0; cell < change.m_Change.size(); ++cell)
        {
            reference[cell] += change.m_Change[cell];
        }
    }
    Check(isAdvanced, "N07 reference");
    double error = 0.0;
    double referenceNorm = 0.0;
    for (std::size_t cell = 0; cell < cellCount; ++cell)
    {
        error += std::abs(implicitValues[cell] - reference[cell]);
        referenceNorm += std::abs(reference[cell]);
    }
    // 総量が合格しても誤差は残ります。総量の判定を精度の判定に使えないことの確認です。
    Check(error / referenceNorm > ImplicitTotalTolerance && error / referenceNorm < 1.0, "N07 the error is judged separately");
    std::printf("N07 total_residual=%.3e minimum=%.3e l1_error=%.3e iterations=%zu\n", balance.m_Residual.value_or(NaN), minimum,
                error / referenceNorm, solve.m_Iterations);

    // 総量を保ったまま負の値を作っても、総量の判定では検出できません。
    std::vector<double> negative = initial;
    negative[0] -= 0.5;
    negative[1] += 0.5;
    Check(IsPass(MakeBalance(before, Numerical::ComputeGridTotal(negative, volume), ImplicitTotalTolerance))
              && *std::ranges::min_element(negative) < 0.0,
          "N07 the total does not detect negative values");
}

// N09: 遅延、失敗、旧世代の結果は未評価です。総量が等しくても合格にしません。
void TestAvailability()
{
    const NumericalTotal total = Numerical::ComputeGridTotal(std::vector<double>{3.0, 1.0}, 2.0);
    const auto valid = MakeBalance(total, total, TotalTolerance);
    Check(IsPass(valid), "N09 ready result");
    const auto isNotEvaluated = [](const Numerical::NumericalBalanceInput& input, BalanceReason reason)
    {
        const auto result = Numerical::EvaluateNumericalBalance(input);
        return result.m_Verdict == Verdict::NotEvaluated && result.m_Reason == reason && result.m_Residual.has_value() == false
            && result.m_Threshold.has_value() == false;
    };
    auto input = valid;
    input.m_After.m_Completion = Completion::Pending;
    Check(isNotEvaluated(input, BalanceReason::ResultPending), "N09 pending");
    input.m_After.m_Completion = Completion::Failed;
    Check(isNotEvaluated(input, BalanceReason::ResultFailed), "N09 failed");
    input = valid;
    input.m_Expected.m_Generation = 2;
    Check(isNotEvaluated(input, BalanceReason::StampMismatch), "N09 stale generation");
    input = valid;
    input.m_Expected.m_Time = 0.75;
    Check(isNotEvaluated(input, BalanceReason::StampMismatch), "N09 other time");
    input = valid;
    input.m_Expected = {};
    input.m_After.m_Stamp = {};
    Check(isNotEvaluated(input, BalanceReason::StampMismatch), "N09 unset generation");
    input = valid;
    input.m_After.m_Total.reset();
    Check(isNotEvaluated(input, BalanceReason::MissingTotal), "N09 missing total");
    input = valid;
    input.m_Before = {};
    Check(isNotEvaluated(input, BalanceReason::MissingTotal), "N09 missing initial total");
    input = valid;
    input.m_After.m_Total = NumericalTotal{TotalStatus::Hole, 0.0, 0.0};
    Check(isNotEvaluated(input, BalanceReason::MissingTotal), "N09 rejected total");
    input = valid;
    input.m_Exchange = {};
    Check(isNotEvaluated(input, BalanceReason::InvalidExchange), "N09 missing exchange");
    input = valid;
    input.m_Tolerance.m_Relative = -1.0;
    Check(isNotEvaluated(input, BalanceReason::InvalidTolerance), "N09 tolerance");
    Check(isNotEvaluated({}, BalanceReason::ResultPending), "N09 default input");
}
}

int main()
{
    TestClosedTransport();
    TestBoundaryExchange();
    TestUnequalVolumes();
    TestAMRTotals();
    TestAMRRejection();
    TestPoisson();
    TestNonsymmetric();
    TestImplicitTransport();
    TestAvailability();
    if (g_FailureCount != 0)
    {
        std::printf("ConservationNumericalTests: %d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("ConservationNumericalTests: all passed (N01-N07, N09 CPU)\n");
    return 0;
}
