// Large Scale Optimization ロードマップ LA04 の検証です（CVT での比較、Roadmap §17）。
// LO04（LargeScaleOptimizationCvtTests.cpp）と同じ入力・同じ包み方で、LA01〜LA03 で追加した解法を CVT エネルギーの最小化に使い、
// 既存の OptimizeCvt2D・前処理なしの解法と比べます。製品コード（Math・Geometry）は変更しません。
//
// 比べる解法（同じ初期点、許容値 ‖∇E‖₂ <= 1e−6、反復上限 300）:
// - 既存 OptimizeCvt2D（LBFGS）
// - MinimizeLBFGS / MinimizePreconditionedLBFGS（LA03）
// - MinimizeNewtonCG / MinimizePreconditionedNewtonCG（LA03）
// - MinimizeTrustRegionNewtonCG（LA01） / MinimizePreconditionedTrustRegionNewtonCG（LA02）（Δ₀ は既定の 1）
//
// 前処理（CvtMassPreconditioner）: site i の 2 座標に M = diag(2·mᵢ)（mᵢ はセル質量）を与えます。
// EvaluateCvt2D の勾配は 2·mᵢ·(xᵢ − cᵢ)（Sampling.cpp の m_Gradient = −2·moment、重心 c = x + moment / mass）なので、
// −M⁻¹∇E = cᵢ − xᵢ（重心への移動）になります。この関係は TestPreconditioner で数値的に確認します。
// 質量は現在点 x で必要になるため、直前の Evaluate が x と同じ点ならその質量を再利用し、異なれば EvaluateCvt2D を追加で呼びます
// （trust region 型で試行を棄却した後など）。質量が 0 以下のセルは下限 MassFloor·max(2mⱼ) を使います。
//
// - 判定は assert ではなく Check で行い、失敗数を終了コードで返します（Release / NDEBUG でも同じ検証が有効）。
// - 事前に固定した閾値は各 Check に記載しています。反復・評価回数・時間は記録のみです。
//
// ビルド: Geometry の .cpp（test-windows-math.ps1 の $samplingSources と同じ組）を一緒にリンクします。
#include "Raven/Geometry/Core/ExactPredicates.h"
#include "Raven/Geometry/Sampling/Sampling.h"
#include "Raven/Math/Numerical/Optimization/DynamicLbfgs.h"
#include "Raven/Math/Numerical/Optimization/NewtonCG.h"
#include "Raven/Math/Numerical/Optimization/PreconditionedTrustRegionNewtonCG.h"
#include "Raven/Math/Numerical/Optimization/TrustRegionNewtonCG.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <span>
#include <vector>
using namespace Raven;

namespace
{
int g_FailureCount = 0;

void Check(bool condition, const char* name)
{
    if (condition == false)
    {
        std::printf("FAILED: %s\n", name);
        ++g_FailureCount;
    }
}

using Status = math::LargeScaleOptimizationStatus;

const char* StatusName(Status status)
{
    switch (status)
    {
    case Status::Converged:
        return "Converged";
    case Status::IterationLimit:
        return "IterationLimit";
    case Status::InvalidInput:
        return "InvalidInput";
    case Status::EvaluationFailure:
        return "EvaluationFailure";
    case Status::NonFinite:
        return "NonFinite";
    case Status::LineSearchFailed:
        return "LineSearchFailed";
    }
    return "Unknown";
}

const char* StopName(geometry::CvtStop stop)
{
    switch (stop)
    {
    case geometry::CvtStop::Converged:
        return "Converged";
    case geometry::CvtStop::IterationLimit:
        return "IterationLimit";
    case geometry::CvtStop::LineSearchFailed:
        return "LineSearchFailed";
    }
    return "Unknown";
}

double Milliseconds(std::chrono::steady_clock::duration duration)
{
    return std::chrono::duration<double, std::milli>(duration).count();
}

// EvaluateCvt2D を DynamicObjective として包みます。評価回数と、直前に評価した点・勾配を保持します（Hessian 作用の差分で再利用するため）。
struct CvtObjective
{
    std::span<const math::DVec2> m_Region;
    geometry::Density2D m_Density;
    std::size_t m_SiteCount = 0;
    mutable std::size_t m_Calls = 0;
    mutable std::vector<math::DVec2> m_Sites;
    mutable std::vector<double> m_LastPoint;
    mutable std::vector<double> m_LastGradient;
    // LA04: 直前に評価した点のセル質量です（前処理で再利用します）。
    mutable std::vector<double> m_LastMass;
    mutable bool m_HasLast = false;

    std::size_t GetSize() const
    {
        return 2 * m_SiteCount;
    }

    bool IsInside(const math::DVec2& site) const
    {
        if (std::isfinite(site[0]) == false || std::isfinite(site[1]) == false)
        {
            return false;
        }
        for (std::size_t i = 0; i < m_Region.size(); ++i)
        {
            if (geometry::ExactOrient2D(m_Region[i], m_Region[(i + 1) % m_Region.size()], site) < 0)
            {
                return false;
            }
        }
        return true;
    }

    // 戻り値: 1 = 評価成功、0 = 領域外・重複（目的値 +∞ として扱う）、−1 = その他の失敗。
    // mass が空でなければ、セル質量（長さ m_SiteCount）も書きます（LA04）。
    int EvaluateRaw(std::span<const double> x, double& value, std::span<double> gradient, std::span<double> mass = {}) const
    {
        ++m_Calls;
        m_Sites.resize(m_SiteCount);
        for (std::size_t i = 0; i < m_SiteCount; ++i)
        {
            m_Sites[i] = math::DVec2{x[2 * i], x[2 * i + 1]};
            if (IsInside(m_Sites[i]) == false)
            {
                return 0;
            }
        }
        const auto evaluation = geometry::EvaluateCvt2D(m_Sites, m_Region, m_Density);
        if (evaluation.HasValue() == false)
        {
            return evaluation.GetError().m_Status == geometry::GeometryStatus::DuplicateElement ? 0 : -1;
        }
        value = evaluation->m_Energy;
        for (std::size_t i = 0; i < m_SiteCount; ++i)
        {
            gradient[2 * i] = evaluation->m_Gradient[i][0];
            gradient[2 * i + 1] = evaluation->m_Gradient[i][1];
        }
        for (std::size_t i = 0; i < mass.size(); ++i)
        {
            mass[i] = evaluation->m_Mass[i];
        }
        return 1;
    }

    bool Evaluate(std::span<const double> x, double& value, std::span<double> gradient) const
    {
        m_LastMass.resize(m_SiteCount);
        const int status = EvaluateRaw(x, value, gradient, std::span<double>(m_LastMass));
        if (status < 0)
        {
            return false;
        }
        if (status == 0)
        {
            value = std::numeric_limits<double>::infinity();
            std::fill(gradient.begin(), gradient.end(), std::numeric_limits<double>::quiet_NaN());
            m_HasLast = false;
            return true;
        }
        m_LastPoint.assign(x.begin(), x.end());
        m_LastGradient.assign(gradient.begin(), gradient.end());
        m_HasLast = true;
        return true;
    }
};

struct CvtHessianProduct
{
    const CvtObjective* m_pObjective = nullptr;
    mutable std::vector<double> m_Gradient;
    mutable std::vector<double> m_Shifted;
    mutable std::vector<double> m_ShiftedGradient;
    mutable std::size_t m_BackwardCount = 0;

    bool Apply(std::span<const double> x, std::span<const double> direction, std::span<double> product) const
    {
        const std::size_t size = x.size();
        double value = 0.0;
        m_Gradient.resize(size);
        // 直前の Evaluate が x と同じ点なら、その勾配を再利用します（Newton-CG は受理した点で Apply を呼ぶため通常は一致します）。
        if (m_pObjective->m_HasLast == true && std::equal(x.begin(), x.end(), m_pObjective->m_LastPoint.begin(), m_pObjective->m_LastPoint.end()))
        {
            std::copy(m_pObjective->m_LastGradient.begin(), m_pObjective->m_LastGradient.end(), m_Gradient.begin());
        }
        else if (m_pObjective->EvaluateRaw(x, value, m_Gradient) != 1)
        {
            return false;
        }
        double xNorm = 0.0;
        double vNorm = 0.0;
        for (std::size_t i = 0; i < size; ++i)
        {
            xNorm = std::max(xNorm, std::abs(x[i]));
            vNorm = std::max(vNorm, std::abs(direction[i]));
        }
        if (vNorm == 0.0)
        {
            std::fill(product.begin(), product.end(), 0.0);
            return true;
        }
        const double step = std::sqrt(std::numeric_limits<double>::epsilon()) * (1.0 + xNorm) / vNorm;
        m_Shifted.resize(size);
        m_ShiftedGradient.resize(size);
        for (const double sign : {1.0, -1.0})
        {
            for (std::size_t i = 0; i < size; ++i)
            {
                m_Shifted[i] = x[i] + sign * step * direction[i];
            }
            const int status = m_pObjective->EvaluateRaw(m_Shifted, value, m_ShiftedGradient);
            if (status < 0)
            {
                return false;
            }
            if (status == 1)
            {
                if (sign < 0)
                {
                    ++m_BackwardCount;
                }
                for (std::size_t i = 0; i < size; ++i)
                {
                    product[i] = sign * (m_ShiftedGradient[i] - m_Gradient[i]) / step;
                }
                return true;
            }
        }
        return false;
    }
};

double GradientNorm(const CvtObjective& objective, std::span<const double> x)
{
    std::vector<double> gradient(x.size());
    double value = 0.0;
    if (objective.EvaluateRaw(x, value, gradient) != 1)
    {
        return std::numeric_limits<double>::quiet_NaN();
    }
    double sum = 0.0;
    for (const double g : gradient)
    {
        sum += g * g;
    }
    return std::sqrt(sum);
}

// site i の 2 座標に M = diag(2·mᵢ) を与える前処理です（ファイル冒頭の説明を参照）。
struct CvtMassPreconditioner
{
    static constexpr double MassFloor = 1e-12;

    const CvtObjective* m_pObjective = nullptr;
    mutable std::vector<double> m_Mass;
    mutable std::vector<double> m_Gradient;
    // 直前の Evaluate と異なる点で質量を求めるために EvaluateCvt2D を追加で呼んだ回数です。
    mutable std::size_t m_ExtraEvaluations = 0;
    mutable std::size_t m_Calls = 0;

    bool Apply(std::span<const double> x, std::span<const double> residual, std::span<double> output) const
    {
        ++m_Calls;
        const std::size_t siteCount = m_pObjective->m_SiteCount;
        m_Mass.resize(siteCount);
        if (m_pObjective->m_HasLast == true && std::equal(x.begin(), x.end(), m_pObjective->m_LastPoint.begin(), m_pObjective->m_LastPoint.end()))
        {
            std::copy(m_pObjective->m_LastMass.begin(), m_pObjective->m_LastMass.end(), m_Mass.begin());
        }
        else
        {
            ++m_ExtraEvaluations;
            m_Gradient.resize(x.size());
            double value = 0.0;
            if (m_pObjective->EvaluateRaw(x, value, m_Gradient, std::span<double>(m_Mass)) != 1)
            {
                return false;
            }
        }
        double largest = 0.0;
        for (const double mass : m_Mass)
        {
            largest = std::max(largest, 2.0 * mass);
        }
        const double floor = MassFloor * largest;
        if ((floor > 0) == false)
        {
            return false;
        }
        for (std::size_t i = 0; i < siteCount; ++i)
        {
            const double diagonal = std::max(2.0 * m_Mass[i], floor);
            output[2 * i] = residual[2 * i] / diagonal;
            output[2 * i + 1] = residual[2 * i + 1] / diagonal;
        }
        return true;
    }
};

// 前処理の確認: 一般の点で −M⁻¹∇E が重心への移動 c − x と一致すること（閾値: 最大絶対差 1e−12）、
// および Apply が評価済みの点では EvaluateCvt2D を追加で呼ばないことを確認します。
void TestPreconditioner()
{
    const std::vector<math::DVec2> region{math::DVec2{0, 0}, math::DVec2{1, 0}, math::DVec2{1, 1}, math::DVec2{0, 1}};
    const std::vector<math::DVec2> sites{{0.2, 0.3}, {0.7, 0.2}, {0.5, 0.8}, {0.15, 0.75}, {0.8, 0.7}};
    const geometry::Density2D density = [](const math::DVec2& x)
    {
        return 1 + x[0];
    };
    CvtObjective objective;
    objective.m_Region = region;
    objective.m_Density = density;
    objective.m_SiteCount = sites.size();
    std::vector<double> x;
    for (const auto& site : sites)
    {
        x.push_back(site[0]);
        x.push_back(site[1]);
    }
    std::vector<double> gradient(x.size());
    double value = 0.0;
    Check(objective.Evaluate(x, value, gradient), "preconditioner evaluate");
    const auto reference = geometry::EvaluateCvt2D(sites, region, density);
    Check(reference.HasValue(), "preconditioner reference");
    if (reference.HasValue() == false)
    {
        return;
    }
    CvtMassPreconditioner preconditioner;
    preconditioner.m_pObjective = &objective;
    std::vector<double> output(x.size());
    Check(preconditioner.Apply(x, gradient, output), "preconditioner apply");
    double difference = 0.0;
    for (std::size_t i = 0; i < sites.size(); ++i)
    {
        for (int axis = 0; axis < 2; ++axis)
        {
            const double move = reference->m_Centroids[i][axis] - sites[i][axis];
            difference = std::max(difference, std::abs(-output[2 * i + axis] - move));
        }
    }
    Check(difference <= 1e-12, "preconditioned gradient equals centroid move");
    Check(preconditioner.m_ExtraEvaluations == 0, "preconditioner reuses last mass");
    std::printf("preconditioner: max|-M^-1 grad - (c - x)| = %.3e\n", difference);
}

struct RunRecord
{
    const char* m_Name = "";
    math::LargeScaleOptimizationResult<double> m_Result;
    std::size_t m_Calls = 0;
    std::size_t m_PreconditionerCalls = 0;
    std::size_t m_ExtraEvaluations = 0;
    double m_Time = 0.0;
};

void RunCase(double minDistance)
{
    geometry::PoissonOptions poisson;
    poisson.m_Seed = 24;
    poisson.m_MinDistance = minDistance;
    const auto points = geometry::SamplePoissonDisk2D(math::DVec2{1, 1}, poisson);
    Check(points.HasValue(), "CVT points");
    if (points.HasValue() == false)
    {
        return;
    }
    const std::vector<math::DVec2> region{math::DVec2{0, 0}, math::DVec2{1, 0}, math::DVec2{1, 1}, math::DVec2{0, 1}};
    const geometry::Density2D density = [](const math::DVec2& x)
    {
        return 1 + x[0];
    };
    const std::size_t siteCount = points->m_Points.size();
    constexpr double tolerance = 1e-6;
    constexpr std::size_t maxIterations = 300;

    // 既存 OptimizeCvt2D（LO04 と同じ入力）。評価回数は返さないため記録しません。
    geometry::CvtOptions cvtOptions;
    cvtOptions.m_Method = geometry::CvtMethod::LBFGS;
    cvtOptions.m_Density = density;
    cvtOptions.m_GradientTolerance = tolerance;
    cvtOptions.m_MaxIterations = maxIterations;
    const auto existingStart = std::chrono::steady_clock::now();
    const auto existing = geometry::OptimizeCvt2D(points->m_Points, region, cvtOptions);
    const double existingTime = Milliseconds(std::chrono::steady_clock::now() - existingStart);
    Check(existing.HasValue() && existing->m_Stop == geometry::CvtStop::Converged, "existing OptimizeCvt2D converged");
    if (existing.HasValue() == false)
    {
        return;
    }

    std::vector<double> start(2 * siteCount);
    for (std::size_t i = 0; i < siteCount; ++i)
    {
        start[2 * i] = points->m_Points[i][0];
        start[2 * i + 1] = points->m_Points[i][1];
    }
    CvtObjective objective;
    objective.m_Region = region;
    objective.m_Density = density;
    objective.m_SiteCount = siteCount;
    std::vector<double> existingFlat(2 * siteCount);
    for (std::size_t i = 0; i < siteCount; ++i)
    {
        existingFlat[2 * i] = existing->m_Sites[i][0];
        existingFlat[2 * i + 1] = existing->m_Sites[i][1];
    }
    const double existingGradient = GradientNorm(objective, existingFlat);
    const double initialEnergy = existing->m_Energies.front();
    const double existingEnergy = existing->m_Energies.back();
    std::printf("CVT r=%.2f sites=%zu n=%zu: OptimizeCvt2D LBFGS iter=%zu energy %.10f -> %.10f |grad|=%.3e stop=%s time=%.3f ms\n",
        minDistance, siteCount, 2 * siteCount, existing->m_Energies.size() - 1, initialEnergy, existingEnergy, existingGradient,
        StopName(existing->m_Stop), existingTime);

    CvtHessianProduct hessian;
    hessian.m_pObjective = &objective;
    CvtMassPreconditioner preconditioner;
    preconditioner.m_pObjective = &objective;
    auto run = [&](const char* name, auto&& solve)
    {
        RunRecord record;
        record.m_Name = name;
        std::vector<double> solution = start;
        objective.m_Calls = 0;
        objective.m_HasLast = false;
        hessian.m_BackwardCount = 0;
        preconditioner.m_Calls = 0;
        preconditioner.m_ExtraEvaluations = 0;
        const auto begin = std::chrono::steady_clock::now();
        record.m_Result = solve(std::span<double>(solution));
        record.m_Time = Milliseconds(std::chrono::steady_clock::now() - begin);
        record.m_Calls = objective.m_Calls;
        record.m_PreconditionerCalls = preconditioner.m_Calls;
        record.m_ExtraEvaluations = preconditioner.m_ExtraEvaluations;
        const auto& result = record.m_Result;
        const double gradient = GradientNorm(objective, solution);
        // 閾値（LO04 と同じ）: Converged、報告した勾配ノルムが許容値以下で再評価と一致（相対 1e−12）、目的値が初期値より小さい。
        Check(result.m_Status == Status::Converged && result.m_GradientNorm <= tolerance &&
            std::abs(gradient - result.m_GradientNorm) <= 1e-12 * std::max(1.0, gradient) && result.m_Objective < initialEnergy, name);
        std::printf("  %-34s iter=%-4zu evals=%-4zu Hv=%-4zu neg=%-3zu EvaluateCvt2D=%-5zu M^-1=%-4zu extra=%-3zu energy -> %.10f |grad|=%.3e status=%s time=%.3f ms | energy - OptimizeCvt2D = %.3e\n",
            name, result.m_Iterations, result.m_Evaluations, result.m_HessianProducts, result.m_NegativeCurvatureSteps, record.m_Calls,
            record.m_PreconditionerCalls, record.m_ExtraEvaluations, result.m_Objective, result.m_GradientNorm, StatusName(result.m_Status),
            record.m_Time, result.m_Objective - existingEnergy);
        return record;
    };

    math::LbfgsOptions<double> lbfgsOptions;
    lbfgsOptions.m_Base.m_Tolerance = tolerance;
    lbfgsOptions.m_Base.m_MaxIterations = maxIterations;
    math::LbfgsWorkspace<double> lbfgsWorkspace;
    math::NewtonCgOptions<double> newtonOptions;
    newtonOptions.m_Base.m_Tolerance = tolerance;
    newtonOptions.m_Base.m_MaxIterations = maxIterations;
    math::NewtonCgWorkspace<double> newtonWorkspace;
    math::TrustRegionOptions<double> trustOptions;
    trustOptions.m_Base.m_Tolerance = tolerance;
    trustOptions.m_Base.m_MaxIterations = maxIterations;
    math::TrustRegionWorkspace<double> trustWorkspace;
    math::PreconditionedTrustRegionWorkspace<double> preconditionedTrustWorkspace;

    (void)run("MinimizeLBFGS m=8", [&](std::span<double> x)
    {
        return math::MinimizeLBFGS<double>(objective, x, lbfgsWorkspace, lbfgsOptions);
    });
    (void)run("MinimizePreconditionedLBFGS M=2m", [&](std::span<double> x)
    {
        return math::MinimizePreconditionedLBFGS<double>(objective, preconditioner, x, lbfgsWorkspace, lbfgsOptions);
    });
    (void)run("MinimizeNewtonCG", [&](std::span<double> x)
    {
        return math::MinimizeNewtonCG<double>(objective, hessian, x, newtonWorkspace, newtonOptions);
    });
    (void)run("MinimizePreconditionedNewtonCG M=2m", [&](std::span<double> x)
    {
        return math::MinimizePreconditionedNewtonCG<double>(objective, hessian, preconditioner, x, newtonWorkspace, newtonOptions);
    });
    (void)run("MinimizeTrustRegionNewtonCG", [&](std::span<double> x)
    {
        return math::MinimizeTrustRegionNewtonCG<double>(objective, hessian, x, trustWorkspace, trustOptions);
    });
    (void)run("PreconditionedTrustRegion M=2m", [&](std::span<double> x)
    {
        return math::MinimizePreconditionedTrustRegionNewtonCG<double>(objective, hessian, preconditioner, x, preconditionedTrustWorkspace,
            trustOptions);
    });
}
}

int main()
{
    TestPreconditioner();
    RunCase(0.2);
    RunCase(0.1);
    if (g_FailureCount != 0)
    {
        std::printf("LA04 CVT comparison: %d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("LA04 CVT comparison: all checks passed\n");
    return 0;
}
