#pragma once

#include <cstdint>
#include <limits>
#include <vector>

#include "Raven/Physics/Astro/AstroStatistics.h"
#include "Raven/Physics/Astro/AstroVector.h"

namespace Raven::ph
{

// 天体を見分ける番号です。Sceneとは無関係で、利用側がIndexと世代を割り当てます。
// Indexを別の天体へ再利用するときは世代を変えます。AstroWorldは、Entityの番号と世代をそのまま写します。
struct AstroBodyId
{
    static constexpr std::uint32_t InvalidIndex = std::numeric_limits<std::uint32_t>::max();

    std::uint32_t Index = InvalidIndex;
    std::uint32_t Generation = 0u;

    constexpr bool IsValid() const
    {
        return Index != InvalidIndex;
    }

    // 保存量の集計と重複の判定に使う、世代を含む1つの値です。
    constexpr std::uint64_t Value() const
    {
        return (static_cast<std::uint64_t>(Generation) << 32) | Index;
    }

    constexpr bool operator==(const AstroBodyId& other) const = default;
};

struct AstroBodyState
{
    AstroBodyId Id{};
    AstroVector3 Position{};
    AstroVector3 Velocity{};
    double Mass = 0.0;
    bool GenerateGravity = true;
    bool ReceiveGravity = true;
};

struct GravitySolverSettings
{
    // SI単位系を基準とするNewton重力定数です。
    // Ravenの通常Sceneで別スケールを使う場合はAstroWorld経由で明示的に変更します。
    double GravitationalConstant = 6.67430e-11;
    double MinimumDistance = 0.01;
};

class GravitySolver
{
public:
    virtual ~GravitySolver() = default;

    virtual void ComputeForces(
        const std::vector<AstroBodyState>& bodies,
        const GravitySolverSettings& settings,
        std::vector<AstroVector3>& outForces,
        AstroStatistics* statistics = nullptr) const = 0;
};

} // namespace Raven::ph
