#pragma once

#include "Raven/Physics/PhysicsBuildConfig.h"
#include <string_view>
#include <utility>

#if RAVEN_PHYSICS_ENABLE_MEASUREMENTS
#include "Raven/Diagnostics/DiagnosticMeasurement.h"
#endif

namespace Raven::ph::measurement
{
// 計測はビルド構成単位。無効構成では Core Profiler や Diagnostics をリンクしない。
// 有効構成では既存の Frame ID、Category、Counter 名、Scope の寿命を維持する。
#if RAVEN_PHYSICS_ENABLE_MEASUREMENTS
using Category = Diagnostics::DiagnosticCategory;
using ProfiledTraceScope = Diagnostics::ProfiledTraceScope;
using TraceScope = Diagnostics::TraceScope;
using CpuProfileScope = CPUProfileScope;

inline bool IsCpuProfilingEnabled() noexcept
{
    return CPUProfiler::Get().IsEnabled();
}

inline bool IsMeasurementsEnabled() noexcept
{
    return Diagnostics::IsMeasurementsEnabled();
}

inline bool IsCategoryEnabled(Category category) noexcept
{
    return Diagnostics::IsDiagnosticCategoryEnabled(category);
}

inline void AddCpuCounter(const char* pName, double value)
{
    CPUProfiler::Get().AddCounter(pName, value);
}

inline void AddTimingResult(const char* pName, double milliseconds)
{
    CPUProfileResult result{};
    result.Name = pName;
    result.DurationMilliseconds = milliseconds;
    result.ThreadId = std::this_thread::get_id();
    result.Depth = 0u;
    CPUProfiler::Get().AddResult(std::move(result));
}

inline void RecordCounter(std::string_view name, double value, Category category) noexcept
{
    Diagnostics::RecordCounter(name, value, category);
}
#else
enum class Category { Physics, SoftBody };

class CpuProfileScope
{
public:
    explicit constexpr CpuProfileScope(const char*) noexcept {}
};

class TraceScope
{
public:
    constexpr TraceScope(std::string_view, Category) noexcept {}
};

class ProfiledTraceScope
{
public:
    constexpr ProfiledTraceScope(const char*, Category) noexcept {}
};

inline constexpr bool IsCpuProfilingEnabled() noexcept { return false; }
inline constexpr bool IsMeasurementsEnabled() noexcept { return false; }
inline constexpr bool IsCategoryEnabled(Category) noexcept { return false; }
inline constexpr void AddCpuCounter(const char*, double) noexcept {}
inline constexpr void AddTimingResult(const char*, double) noexcept {}
inline constexpr void RecordCounter(std::string_view, double, Category) noexcept {}
#endif
} // namespace Raven::ph::measurement

#define RAVEN_PHYSICS_CONCAT_IMPL(a, b) a##b
#define RAVEN_PHYSICS_CONCAT(a, b) RAVEN_PHYSICS_CONCAT_IMPL(a, b)
#define RAVEN_PHYSICS_PROFILE_SCOPE(name) \
    [[maybe_unused]] ::Raven::ph::measurement::CpuProfileScope RAVEN_PHYSICS_CONCAT(ravenPhysicsScope_, __LINE__)(name)
