#include "Raven/Geometry/Sampling/Sampling.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace
{
using namespace Raven::geometry;
using Raven::math::DVec2;
using Raven::math::DVec3;
using Points = std::vector<DVec2>;

void Check(bool ok, const char* pLabel)
{
    if (ok == false)
    {
        std::fprintf(stderr, "FAIL %s\n", pLabel);
        std::exit(1);
    }
}

void TestDisks()
{
    PoissonOptions options;
    options.m_Seed = 24;
    options.m_MinDistance = 0.065;
    const DVec2 bounds{1, 1};
    auto a = SamplePoissonDisk2D(bounds, options);
    auto b = SamplePoissonDisk2D(bounds, options);
    Check(a.HasValue() && b.HasValue() && a->m_Points == b->m_Points && a->m_GridCells == 484, "CG24 replay");
    std::array<int, 4> counts{};
    for (std::size_t i = 0; i < a->m_Points.size(); ++i)
    {
        const auto& p = a->m_Points[i];
        Check(p[0] >= 0 && p[1] >= 0 && p[0] < 1 && p[1] < 1, "CG24 box");
        ++counts[(p[0] >= 0.5 ? 1 : 0) + (p[1] >= 0.5 ? 2 : 0)];
        for (std::size_t j = 0; j < i; ++j)
        {
            const auto d = p - a->m_Points[j];
            Check(std::hypot(d[0], d[1]) >= options.m_MinDistance, "CG24 spacing");
        }
    }
    Check(*std::min_element(counts.begin(), counts.end()) >= 22 && *std::max_element(counts.begin(), counts.end()) <= 56,
          "CG24 distribution");
    auto domain = [](const DVec2& p) { return p[0] < 0.2 || p[0] > 0.8; };
    auto cut = SamplePoissonDisk2D(bounds, options, domain);
    Check(cut.HasValue() && cut->m_Points.size() > 30 && std::all_of(cut->m_Points.begin(), cut->m_Points.end(), domain),
          "CG24 domain");
    ++options.m_Seed;
    Check(SamplePoissonDisk2D(bounds, options)->m_Points != a->m_Points, "CG24 different seed");
    options.m_MinDistance = 0.13;
    const DVec3 volume{1, 1, 1};
    auto ball = [](const DVec3& p) { return std::hypot(p[0] - 0.5, p[1] - 0.5, p[2] - 0.5) <= 0.5; };
    auto c = SamplePoissonDisk3D(volume, options, ball);
    auto d = SamplePoissonDisk3D(volume, options, ball);
    Check(c.HasValue() && d.HasValue() && c->m_Points == d->m_Points && c->m_GridCells == 2744, "CG25 replay");
    Check(c->m_Points.size() > 90 && c->m_Points.size() < 230, "CG25 density");
    for (std::size_t i = 0; i < c->m_Points.size(); ++i)
    {
        const auto& p = c->m_Points[i];
        Check(ball(p), "CG25 volume");
        for (std::size_t j = 0; j < i; ++j)
        {
            const auto delta = p - c->m_Points[j];
            Check(std::hypot(delta[0], delta[1], delta[2]) >= options.m_MinDistance, "CG25 spacing");
        }
    }
    options.m_MaxGridCells = 1;
    Check(SamplePoissonDisk3D(volume, options).GetError().m_Status == GeometryStatus::CapacityExceeded, "CG25 grid cap");
    Check(SamplePoissonDisk2D(bounds, options).GetError().m_Status == GeometryStatus::CapacityExceeded, "CG24 grid cap");
    options.m_Attempts = 0;
    Check(SamplePoissonDisk3D(volume, options).HasValue() == false, "CG25 zero attempts");
    options = {};
    Check(SamplePoissonDisk2D(DVec2{1, -2}, options).HasValue() == false, "CG24 negative extent");
    options.m_MinDistance = 1e-100;
    Check(SamplePoissonDisk3D(volume, options).HasValue() == false, "CG25 oversized grid");
}

void TestCvt()
{
    const Points box{DVec2{0, 0}, DVec2{1, 0}, DVec2{1, 1}, DVec2{0, 1}};
    const Points center{DVec2{0.5, 0.5}};
    const auto unit = EvaluateCvt2D(center, box);
    Check(unit.HasValue() && std::abs(unit->m_Energy - 1.0 / 6) < 1e-13, "CG26 exact integral");
    const auto empty = EvaluateCvt2D(Points{center[0], DVec2{5, 5}}, box);
    Check(empty.HasValue() && empty->m_Mass[1] == 0 && empty->m_Gradient[1] == DVec2{0, 0} && empty->m_Centroids[1] == DVec2{5, 5},
          "CG26 empty");
    Check(EvaluateCvt2D(Points{center[0], center[0]}, box).HasValue() == false, "CG26 duplicate");
    Check(EvaluateCvt2D(center, box, [](const DVec2&) { return -1.0; }).HasValue() == false, "CG27 negative density");
    auto density = [](const DVec2& x) { return 1.0 + x[0]; };
    auto one = EvaluateCvt2D(center, box, density);
    Check(one.HasValue() && std::abs(one->m_Mass[0] - 1.5) < 1e-13 && std::abs(one->m_Centroids[0][0] - 5.0 / 9) < 1e-13,
          "CG27 linear density");
    Points sites{DVec2{0, 0.5}, DVec2{0.25, 0.13}, DVec2{0.57, 0.63}, DVec2{0.85, 0.1}, DVec2{0.34, 0.85}};
    auto eval = EvaluateCvt2D(sites, box, density);
    Check(eval.HasValue(), "CG27 evaluate");
    constexpr double h = 1e-6;
    for (std::size_t i = 0; i < sites.size(); ++i)
    {
        for (int axis = 0; axis < 2; ++axis)
        {
            auto plus = sites;
            auto minus = sites;
            plus[i][axis] += h;
            minus[i][axis] -= h;
            const auto high = EvaluateCvt2D(plus, box, density);
            const auto low = EvaluateCvt2D(minus, box, density);
            Check(high.HasValue() && low.HasValue() &&
                      std::abs((high->m_Energy - low->m_Energy) / (2 * h) - eval->m_Gradient[i][axis]) < 1e-8,
                  "CG27 gradient");
        }
    }
    CvtOptions options;
    options.m_Fixed = {1, 0, 0, 0, 0};
    options.m_MaxIterations = 0;
    Check(OptimizeCvt2D(sites, box, options)->m_Stop == CvtStop::IterationLimit, "CG26 limit");
    options.m_MaxIterations = 300;
    options.m_GradientTolerance = 1e-7;
    for (auto method : {CvtMethod::Lloyd, CvtMethod::LBFGS})
    {
        options.m_Method = method;
        for (bool weighted : {false, true})
        {
            options.m_Density = weighted ? Density2D{density} : Density2D{};
            auto result = OptimizeCvt2D(sites, box, options);
            Check(result.HasValue() && result->m_Stop == CvtStop::Converged, "CG26/27 convergence");
            Check(result->m_Sites[0] == sites[0], "CG26 fixed site");
            const auto& energy = result->m_Energies;
            Check(energy.size() > 1 && energy.back() < energy.front() && std::is_sorted(energy.rbegin(), energy.rend()),
                  "CG26/27 energy");
        }
    }
    options.m_Fixed = {1};
    Check(OptimizeCvt2D(sites, box, options).HasValue() == false, "CG26 mask");
    Check(OptimizeCvt2D(center, box, options)->m_Energies.size() == 1, "CG26 all fixed");
}
}

int main()
{
    TestDisks();
    TestCvt();
    std::puts("GeometrySamplingTests passed");
}
