#include "Raven/Geometry/Sampling/Sampling.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>

namespace
{
using namespace Raven::geometry;
using Raven::math::DVec2;
using Raven::math::DVec3;

void Timing(const char* pLabel, auto run)
{
    std::vector<double> times;
    for (int i = 0; i <= 11; ++i)
    {
        const auto start = std::chrono::steady_clock::now();
        const auto result = run();
        const auto end = std::chrono::steady_clock::now();
        if (result.HasValue() == false)
        {
            std::fprintf(stderr, "failed: %s\n", pLabel);
            std::exit(1);
        }
        if (i != 0)
        {
            times.push_back(std::chrono::duration<double, std::micro>(end - start).count());
        }
    }
    std::sort(times.begin(), times.end());
    std::printf("%s p10/50/90 us %.1f %.1f %.1f\n", pLabel, times[1], times[5], times[9]);
}
}

int main()
{
    PoissonOptions options;
    options.m_Seed = 24;
    for (double r : {0.1, 0.05})
    {
        options.m_MinDistance = r;
        auto plane = [&]() { return SamplePoissonDisk2D(DVec2{1, 1}, options); };
        auto volume = [&]() { return SamplePoissonDisk3D(DVec3{1, 1, 1}, options); };
        Timing("CG24", plane);
        const auto a = plane();
        std::printf("r=%.2f points/unit area=%zu grid bytes=%zu\n", r, a->m_Points.size(), a->m_GridCells * sizeof(std::size_t));
        Timing("CG25", volume);
        const auto b = volume();
        std::printf("r=%.2f points/unit volume=%zu grid bytes=%zu\n", r, b->m_Points.size(), b->m_GridCells * sizeof(std::size_t));
    }
    options.m_MinDistance = 0.2;
    const auto points = SamplePoissonDisk2D(DVec2{1, 1}, options);
    if (points.HasValue() == false)
    {
        return 1;
    }
    const std::vector<DVec2> region{DVec2{0, 0}, DVec2{1, 0}, DVec2{1, 1}, DVec2{0, 1}};
    for (auto method : {CvtMethod::Lloyd, CvtMethod::LBFGS})
    {
        CvtOptions cvt;
        cvt.m_Method = method;
        cvt.m_Density = [](const DVec2& x) { return 1 + x[0]; };
        cvt.m_GradientTolerance = 1e-6;
        cvt.m_MaxIterations = 300;
        auto run = [&]() { return OptimizeCvt2D(points->m_Points, region, cvt); };
        Timing(method == CvtMethod::Lloyd ? "CG26 Lloyd" : "CG27 LBFGS", run);
        const auto result = run();
        std::printf("sites=%zu iterations=%zu energy %.10f -> %.10f converged=%d\n", result->m_Sites.size(),
                    result->m_Energies.size() - 1, result->m_Energies.front(), result->m_Energies.back(),
                    result->m_Stop == CvtStop::Converged);
    }
}
