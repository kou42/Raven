// Large Scale Optimization ロードマップ LO04 の検証です（Application: CVT、LO00 Baseline §8）。
// 既存の EvaluateCvt2D（Geometry/Sampling）を DynamicObjective に包み、Math の MinimizeLBFGS（LO02）と MinimizeNewtonCG（LO03）で
// CVT エネルギーを最小化します。既存の OptimizeCvt2D（自前の L-BFGS + Armijo）と、同じ初期点から目的値・勾配ノルム・評価回数を比べます。
// OptimizeCvt2D は変更しません（置換は別途承認、Roadmap §2）。
//
// 包み方（CvtObjective）:
// - 変数は site 座標を [x₀, y₀, x₁, y₁, …] に並べた 2n 次元です。
// - 領域外の site を含む点、または site が重複する点（EvaluateCvt2D が DuplicateElement を返す）は、目的値 +∞ を返します。
//   OptimizeCvt2D はこれらの試行を棄却して刻みを縮めます。Math の解法は非有限の試行を「減少しなかった」として縮めるため、同じ扱いになります。
// - それ以外の EvaluateCvt2D の失敗は Evaluate の失敗（false）とします。
// Newton-CG の Hessian 作用（CvtHessianProduct）は勾配の前進差分 (∇f(x + h·v) − ∇f(x)) / h で、h = √ε·(1 + ‖x‖∞) / ‖v‖∞ です（LO01 §9 と同じ規則）。
// ∇f(x) は直前の Evaluate の結果を再利用します。x + h·v が領域外・重複になる場合は後退差分 (∇f(x) − ∇f(x − h·v)) / h を使います。
//
// - 判定は assert ではなく Check で行い、失敗数を終了コードで返します（Release / NDEBUG でも同じ検証が有効）。
// - 事前に固定した閾値は各 Check に記載しています。
//
// ビルド: Geometry の .cpp（test-windows-math.ps1 の $samplingSources と同じ組）を一緒にリンクします。
#include "Raven/Geometry/Core/ExactPredicates.h"
#include "Raven/Geometry/Sampling/Sampling.h"
#include "Raven/Math/Numerical/Optimization/DynamicLbfgs.h"
#include "Raven/Math/Numerical/Optimization/NewtonCG.h"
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
    int EvaluateRaw(std::span<const double> x, double& value, std::span<double> gradient) const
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
        return 1;
    }

    bool Evaluate(std::span<const double> x, double& value, std::span<double> gradient) const
    {
        const int status = EvaluateRaw(x, value, gradient);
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

    // 既存 OptimizeCvt2D（LO01 §9 と同じ入力）。評価回数は返さないため記録しません。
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

    // Math の動的次元 L-BFGS（履歴 8 は OptimizeCvt2D の履歴数と同じ）。
    {
        std::vector<double> solution = start;
        math::LbfgsWorkspace<double> workspace;
        math::LbfgsOptions<double> options;
        options.m_Base.m_Tolerance = tolerance;
        options.m_Base.m_MaxIterations = maxIterations;
        objective.m_Calls = 0;
        const auto begin = std::chrono::steady_clock::now();
        const auto result = math::MinimizeLBFGS<double>(objective, std::span<double>(solution), workspace, options);
        const double time = Milliseconds(std::chrono::steady_clock::now() - begin);
        const std::size_t calls = objective.m_Calls;
        const double gradient = GradientNorm(objective, solution);
        // 閾値: Converged、報告した勾配ノルムが許容値以下で再評価と一致（相対 1e−12）、目的値が初期値より小さい。
        Check(result.m_Status == Status::Converged && result.m_GradientNorm <= tolerance &&
            std::abs(gradient - result.m_GradientNorm) <= 1e-12 * std::max(1.0, gradient) && result.m_Objective < initialEnergy &&
            calls == result.m_Evaluations, "MinimizeLBFGS on CVT");
        std::printf("  MinimizeLBFGS m=8   iter=%-4zu evals=%-4zu energy -> %.10f |grad|=%.3e status=%s time=%.3f ms | energy - OptimizeCvt2D = %.3e\n",
            result.m_Iterations, result.m_Evaluations, result.m_Objective, result.m_GradientNorm, StatusName(result.m_Status), time,
            result.m_Objective - existingEnergy);
    }

    // Math の Newton-CG（Hessian 作用は勾配の差分）。
    {
        std::vector<double> solution = start;
        math::NewtonCgWorkspace<double> workspace;
        math::NewtonCgOptions<double> options;
        options.m_Base.m_Tolerance = tolerance;
        options.m_Base.m_MaxIterations = maxIterations;
        CvtHessianProduct hessian;
        hessian.m_pObjective = &objective;
        objective.m_Calls = 0;
        const auto begin = std::chrono::steady_clock::now();
        const auto result = math::MinimizeNewtonCG<double>(objective, hessian, std::span<double>(solution), workspace, options);
        const double time = Milliseconds(std::chrono::steady_clock::now() - begin);
        const std::size_t calls = objective.m_Calls;
        const double gradient = GradientNorm(objective, solution);
        Check(result.m_Status == Status::Converged && result.m_GradientNorm <= tolerance &&
            std::abs(gradient - result.m_GradientNorm) <= 1e-12 * std::max(1.0, gradient) && result.m_Objective < initialEnergy,
            "MinimizeNewtonCG on CVT");
        std::printf("  MinimizeNewtonCG    iter=%-4zu evals=%-4zu Hv=%-4zu EvaluateCvt2D=%-5zu backward=%zu negative curvature=%zu energy -> %.10f |grad|=%.3e status=%s time=%.3f ms | energy - OptimizeCvt2D = %.3e\n",
            result.m_Iterations, result.m_Evaluations, result.m_HessianProducts, calls, hessian.m_BackwardCount, result.m_NegativeCurvatureSteps,
            result.m_Objective, result.m_GradientNorm, StatusName(result.m_Status), time, result.m_Objective - existingEnergy);
    }
}

// 包み方の確認: 領域外の点は +∞、勾配は EvaluateCvt2D と一致、Hessian 作用は勾配の中心差分と一致します。
void TestWrapper()
{
    const std::vector<math::DVec2> region{math::DVec2{0, 0}, math::DVec2{1, 0}, math::DVec2{1, 1}, math::DVec2{0, 1}};
    const std::vector<math::DVec2> sites{{0.2, 0.3}, {0.7, 0.2}, {0.5, 0.8}, {0.15, 0.75}, {0.8, 0.7}};
    CvtObjective objective;
    objective.m_Region = region;
    objective.m_SiteCount = sites.size();
    std::vector<double> x;
    for (const auto& site : sites)
    {
        x.push_back(site[0]);
        x.push_back(site[1]);
    }
    std::vector<double> gradient(x.size());
    double value = 0.0;
    Check(objective.Evaluate(x, value, gradient) && std::isfinite(value), "wrapper evaluate");
    const auto reference = geometry::EvaluateCvt2D(sites, region);
    bool isSame = reference.HasValue() && reference->m_Energy == value;
    for (std::size_t i = 0; isSame && i < sites.size(); ++i)
    {
        isSame = reference->m_Gradient[i][0] == gradient[2 * i] && reference->m_Gradient[i][1] == gradient[2 * i + 1];
    }
    Check(isSame, "wrapper matches EvaluateCvt2D");
    std::vector<double> outside = x;
    outside[0] = -0.1;
    Check(objective.Evaluate(outside, value, gradient) && std::isinf(value), "wrapper outside is +inf");
    std::vector<double> duplicate = x;
    duplicate[2] = duplicate[0];
    duplicate[3] = duplicate[1];
    Check(objective.Evaluate(duplicate, value, gradient) && std::isinf(value), "wrapper duplicate is +inf");

    // Hessian 作用: 中心差分（刻み 1e−5）の参照と相対 1e−4 以内（前進差分の打ち切り誤差 O(h) と参照の誤差を含む許容値）。
    Check(objective.Evaluate(x, value, gradient), "wrapper evaluate again");
    CvtHessianProduct hessian;
    hessian.m_pObjective = &objective;
    std::vector<double> direction(x.size());
    for (std::size_t i = 0; i < direction.size(); ++i)
    {
        direction[i] = std::sin(static_cast<double>(i) + 1.0);
    }
    std::vector<double> product(x.size());
    Check(hessian.Apply(x, direction, product), "wrapper Hessian product");
    constexpr double h = 1e-5;
    std::vector<double> plus(x.size());
    std::vector<double> minus(x.size());
    std::vector<double> gradientPlus(x.size());
    std::vector<double> gradientMinus(x.size());
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        plus[i] = x[i] + h * direction[i];
        minus[i] = x[i] - h * direction[i];
    }
    Check(objective.EvaluateRaw(plus, value, gradientPlus) == 1 && objective.EvaluateRaw(minus, value, gradientMinus) == 1, "wrapper central");
    double error = 0.0;
    double scale = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        const double central = (gradientPlus[i] - gradientMinus[i]) / (2 * h);
        error = std::max(error, std::abs(product[i] - central));
        scale = std::max(scale, std::abs(central));
    }
    Check(error <= 1e-4 * scale, "wrapper Hessian product matches central difference");
    std::printf("wrapper: Hessian product vs central difference relative error %.3e\n", error / scale);
}
}

int main()
{
    TestWrapper();
    RunCase(0.2);
    RunCase(0.1);
    if (g_FailureCount != 0)
    {
        std::printf("LO04 CVT: %d failure(s)\n", g_FailureCount);
        return 1;
    }
    std::printf("LO04 CVT: all checks passed\n");
    return 0;
}
