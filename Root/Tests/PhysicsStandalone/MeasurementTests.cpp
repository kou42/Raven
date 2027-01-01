// 既存Profiler/Diagnostics実装での回帰。No-op archiveとは別の実行ファイル。
#include "Raven/Physics/Fluid/SPHSolver.h"
#include "Raven/Physics/Solver/PhysicsMeasurement.h"
#include "Raven/Diagnostics/DiagnosticSink.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <sstream>
#include <vector>

namespace
{
void Check(bool condition, const char* pLabel)
{
    if (!condition)
    {
        std::fprintf(stderr, "FAIL: %s\n", pLabel);
        std::exit(EXIT_FAILURE);
    }
}

std::vector<Raven::ph::FluidParticle> Run()
{
    Raven::ph::SPHSettings settings;
    settings.StableTimeStepEnabled = false;
    Raven::ph::SPHSolver solver(settings);
    std::vector<Raven::ph::FluidParticle> particles(128);
    for (std::size_t i = 0; i < particles.size(); ++i)
    {
        particles[i].Position = {0.04f * static_cast<float>(i % 8),
            0.04f * static_cast<float>((i / 8) % 8), 0.04f * static_cast<float>(i / 64)};
    }
    solver.Step(particles, 0.0001f);
    return particles;
}
}

int main()
{
    auto& profiler = Raven::CPUProfiler::Get();
    Raven::Diagnostics::SetMeasurementsEnabled(false);
    profiler.SetEnabled(false);
    const auto before = Run();
    profiler.SetEnabled(true);
    Raven::Diagnostics::SetDiagnosticsEnabled(true);
    Raven::Diagnostics::SetMeasurementsEnabled(true);
    Raven::Diagnostics::SetDiagnosticCategoryEnabled(Raven::Diagnostics::DiagnosticCategory::Physics, true);
    std::ostringstream output;
    std::vector<Raven::ph::FluidParticle> after;
    {
        std::vector<std::unique_ptr<Raven::Diagnostics::IDiagnosticSink>> sinks;
        sinks.push_back(std::make_unique<Raven::Diagnostics::ConsoleSink>(output));
        Raven::Diagnostics::DiagnosticSession session(std::move(sinks));
        Check(session.IsActive(), "diagnostics session");
        profiler.BeginFrame(Raven::Diagnostics::BeginDiagnosticFrame());
        after = Run();
    }
    Check(output.str().find("Physics.Fluid.SPH.ParticleCount") != std::string::npos, "existing diagnostics counter");
    profiler.BeginFrame();
    const auto& counters = profiler.GetLastFrame().Counters;
    Check(std::any_of(counters.begin(), counters.end(), [](const auto& counter)
    {
        return counter.Name == "Physics.Fluid.SPH.ParticleCount" && counter.Value == 128.0;
    }), "existing CPU counter");
    for (std::size_t i = 0; i < before.size(); ++i)
    {
        Check(std::isfinite(after[i].Density) && before[i].Density == after[i].Density &&
            before[i].Pressure == after[i].Pressure, "measurement density/pressure");
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            Check(before[i].Position[axis] == after[i].Position[axis] &&
                before[i].Velocity[axis] == after[i].Velocity[axis] &&
                before[i].Force[axis] == after[i].Force[axis], "measurement particle state");
        }
    }
    Raven::Diagnostics::SetMeasurementsEnabled(false);
    profiler.SetEnabled(false);
    std::puts("PHS02 legacy measurement enabled/disabled PASS");
}
