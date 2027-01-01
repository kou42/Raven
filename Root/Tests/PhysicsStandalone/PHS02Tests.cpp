#include "Raven/Physics/Fluid/SPHSolver.h"
#include "Raven/Physics/SoftBody/SoftBodyCloth.h"
#include "Raven/Physics/SoftBody/SoftBodySelfCollision.h"
#include "Raven/Physics/SoftBody/SoftBodyParticleTriangleSelfCollision.h"
#include "Raven/Physics/Numerical/Grid/SparseTileGrid.h"
#include "Raven/Physics/Solver/SolverTemporaryAllocationCounter.h"
#include "Raven/Core/Memory/FrameAllocator.h"
#if RAVEN_PHYSICS_ENABLE_JOBS
#include "Raven/Core/Jobs/JobSystem.h"
#include <barrier>
#endif

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <memory>
#include <new>
#include <unordered_map>
#include <vector>

namespace ph = Raven::ph;
namespace num = Raven::ph::numerical;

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

class TrackingAllocator final : public Raven::Allocator
{
public:
    ~TrackingAllocator() override { Check(m_Allocations.empty(), "allocator released with live memory"); }
    void* Allocate(std::size_t size, std::size_t alignment) override
    {
        if (m_Fail)
        {
            throw std::bad_alloc();
        }
        void* pMemory = ::operator new(size, std::align_val_t(alignment));
        m_Allocations.emplace(pMemory, Allocation{size, alignment});
        m_Used += size;
        m_Peak = std::max(m_Peak, m_Used);
        return pMemory;
    }

    void Deallocate(void* pMemory) override
    {
        auto it = m_Allocations.find(pMemory);
        Check(it != m_Allocations.end(), "unknown allocation");
        m_Used -= it->second.m_Size;
        ::operator delete(pMemory, std::align_val_t(it->second.m_Alignment));
        m_Allocations.erase(it);
    }

    void Reset() override { Check(m_Allocations.empty(), "unexpected reset of live grid index"); }
    std::size_t GetCapacity() const override { return m_Used; }
    std::size_t GetUsedMemory() const override { return m_Used; }
    std::size_t GetPeakUsedMemory() const override { return m_Peak; }
    std::size_t GetAllocationCount() const override { return m_Allocations.size(); }
    bool m_Fail = false;

private:
    struct Allocation
    {
        std::size_t m_Size;
        std::size_t m_Alignment;
    };
    std::unordered_map<void*, Allocation> m_Allocations;
    std::size_t m_Used = 0;
    std::size_t m_Peak = 0;
};

void TestAllocator()
{
    const std::array<num::GridIndex, 1> tiles{{{0, 0, 0}}};
    auto allocator = std::make_shared<TrackingAllocator>();
    std::weak_ptr<TrackingAllocator> lifetime = allocator;
    allocator->m_Fail = true;
    bool createFailed = false;
    try
    {
        (void)num::SparseTileGrid::Create({128, 8, 8}, tiles, allocator);
    }
    catch (const std::bad_alloc&)
    {
        createFailed = true;
    }
    Check(createFailed && allocator->GetUsedMemory() == 0, "initial allocation failure");
    allocator->m_Fail = false;
    auto grid = num::SparseTileGrid::Create({128, 8, 8}, tiles, allocator);
    Check(grid.has_value(), "injected grid");
    Check(grid->GetIndexStorageBytes() == allocator->GetUsedMemory(), "index bytes");
    Check(grid->Set({0, 0, 0}, 7.0), "grid write");
    {
        auto copied = *grid;
        Check(copied.GetIndexStorageBytes() + grid->GetIndexStorageBytes() == allocator->GetUsedMemory(), "separate index accounting");
        Check(copied.Set({0, 0, 0}, 9.0) && grid->Sample({0, 0, 0}) == 7.0, "independent copy");
    }
    allocator->m_Fail = true;
    bool failed = false;
    for (std::uint32_t index = 1; index < 16; ++index)
    {
        const auto count = grid->GetActiveTiles().size();
        try
        {
            if (!grid->AddTile({index, 0, 0}))
            {
                failed = true;
            }
        }
        catch (const std::bad_alloc&)
        {
            failed = true;
        }
        if (failed)
        {
            Check(grid->GetActiveTiles().size() == count && grid->Sample({0, 0, 0}) == 7.0, "growth failure rollback");
            break;
        }
    }
    Check(failed, "allocation fault exercised");
    allocator->m_Fail = false;
    allocator.reset();
    Check(!lifetime.expired(), "allocator survives caller");
    auto moved = std::move(*grid);
    grid.reset();
    Check(moved.Sample({0, 0, 0}) == 7.0 && !lifetime.expired(), "move lifetime");
    {
        auto standard = num::SparseTileGrid::Create({8, 8, 8}, tiles, nullptr);
        Check(standard.has_value() && standard->GetIndexStorageBytes() > 0, "explicit standard allocator");
        moved = std::move(*standard);
    }
    Check(lifetime.expired(), "allocator lifetime ends with grid");
}

void TestTemporary()
{
    Raven::FrameAllocator frame(4096);
    for (Raven::Allocator* pBacking : {static_cast<Raven::Allocator*>(nullptr), static_cast<Raven::Allocator*>(&frame)})
    {
        ph::SolverTemporaryAllocationStatistics statistics(pBacking);
        statistics.SetCollectionEnabled(true);
        {
            std::vector<int, ph::SolverTemporaryAllocator<int>> values{ph::SolverTemporaryAllocator<int>(&statistics)};
            values.resize(32, 5);
            Check(values.front() == 5 && statistics.ActiveBytes >= 32 * sizeof(int), "temporary allocate");
        }
        Check(statistics.ActiveBytes == 0 && statistics.AllocationCount == statistics.DeallocationCount, "temporary release");
        statistics.SubmitProfilerCounters();
        statistics.Reset();
        Check(statistics.AllocationCount == 0 && statistics.GetBackingUsedMemory() == 0, "temporary reset");
    }
}

std::vector<ph::FluidParticle> Simulate(ph::SPHSolver::ExecutionBackend backend, Raven::JobSystem* pJobs)
{
    ph::SPHSettings settings;
    settings.StableTimeStepEnabled = false;
    std::vector<ph::FluidParticle> particles(2048);
    for (std::size_t index = 0; index < particles.size(); ++index)
    {
        particles[index].Position = {0.055f * static_cast<float>(index % 16),
            0.055f * static_cast<float>((index / 16) % 16), 0.055f * static_cast<float>(index / 256)};
    }
    ph::SPHSolver solver(settings);
    solver.SetExecutionBackend(backend);
    solver.Step(particles, 0.0001f, pJobs);
    return particles;
}

void Compare(const std::vector<ph::FluidParticle>& a, const std::vector<ph::FluidParticle>& b)
{
    auto close = [](float x, float y)
    {
        return std::isfinite(x) && std::isfinite(y) && std::abs(x - y) <= 1e-5f * std::max({1.0f, std::abs(x), std::abs(y)});
    };
    Check(a.size() == b.size(), "particle count");
    for (std::size_t index = 0; index < a.size(); ++index)
    {
        Check(close(a[index].Density, b[index].Density) && close(a[index].Pressure, b[index].Pressure), "SPH density and pressure");
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            Check(close(a[index].Position[axis], b[index].Position[axis]) &&
                close(a[index].Velocity[axis], b[index].Velocity[axis]) &&
                close(a[index].Force[axis], b[index].Force[axis]), "SPH state");
        }
    }
}

void TestSoftBody()
{
    ph::SoftBodySolverSettings settings;
    settings.TemporaryAllocatorMode = ph::SoftBodyTemporaryAllocatorMode::Heap;
    settings.DetailedTemporaryAllocationProfilingEnabled = true;
    ph::SoftBodySolver heap(settings);
    Check(heap.GetTemporaryAllocationStatistics().GetBackingCapacity() == 0, "heap mode no arena");
    ph::SoftBodyClothSettings clothSettings;
    clothSettings.Rows = 4;
    clothSettings.Columns = 4;
    const auto cloth = ph::SoftBodyClothBuilder::Build(heap, clothSettings);
    settings.TemporaryAllocatorMode = ph::SoftBodyTemporaryAllocatorMode::FrameAllocator;
    ph::SoftBodySolver frame = heap;
    frame.SetSettings(settings);
    Check(frame.GetTemporaryAllocationStatistics().GetBackingCapacity() > 0, "frame mode owns arena");
    ph::SoftBodySolver copied = frame;
    Check(copied.GetTemporaryAllocationStatistics().GetBackingAllocator() !=
        frame.GetTemporaryAllocationStatistics().GetBackingAllocator(), "copy owns independent arena");
    ph::SoftBodySelfCollisionSettings particleSettings;
    ph::SoftBodyParticleTriangleSelfCollisionSettings triangleSettings;
    for (int step = 0; step < 2; ++step)
    {
        heap.StepWithSelfCollisions(0.001f, cloth, particleSettings, triangleSettings);
        frame.StepWithSelfCollisions(0.001f, cloth, particleSettings, triangleSettings);
    }
    for (std::size_t i = 0; i < heap.GetParticles().size(); ++i)
    {
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            Check(heap.GetParticles()[i].Position[axis] == frame.GetParticles()[i].Position[axis], "softbody allocator equivalence");
        }
    }
    frame = heap;
    Check(frame.GetTemporaryAllocationStatistics().GetBackingCapacity() == 0, "assignment releases frame");
    copied.GetSettings().TemporaryAllocatorMode = ph::SoftBodyTemporaryAllocatorMode::Heap;
    copied.StepWithSelfCollisions(0.001f, cloth, particleSettings, triangleSettings);
    Check(copied.GetTemporaryAllocationStatistics().GetBackingCapacity() == 0, "mutable settings applied");
}

void TestSPH()
{
    using Backend = ph::SPHSolver::ExecutionBackend;
    const auto reference = Simulate(Backend::Serial, nullptr);
    Compare(reference, Simulate(Backend::Jobs, nullptr));
    Compare(reference, Simulate(Backend::JobGraph, nullptr));
#if RAVEN_PHYSICS_ENABLE_JOBS
    Raven::JobSystem jobs(2);
    for (auto backend : {Backend::Jobs, Backend::JobGraph})
    {
        Compare(reference, Simulate(backend, &jobs));
        std::barrier gate(2);
        auto nested = [&]()
        {
            gate.arrive_and_wait();
            return Simulate(backend, &jobs);
        };
        auto first = jobs.Submit(nested);
        auto second = jobs.Submit(nested);
        Compare(reference, first.get());
        Compare(reference, second.get());
    }
    Check(jobs.Stop(), "stop SPH jobs");
#endif
}
} // namespace

int main()
{
    TestAllocator();
    TestTemporary();
    TestSPH();
    TestSoftBody();
    std::puts("PHS02 allocator, no-op instrumentation and execution PASS");
}
