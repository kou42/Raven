#pragma once

#include "Raven/Experiment/Core/Environment.h"
#include "Raven/Physics/RigidBody/RigidBodyWorld.h"

#include <cstddef>
#include <cstdint>
#include <memory>

namespace RavenExample
{
// 長さはm、質量はkg、力はN、時間はs。床の上面はy = 0で、箱はすべて1辺が1 mの立方体。
struct RigidBodyPushConfig
{
    float m_Mass = 1;
    float m_MaxForce = 20;
    float m_FixedDeltaSeconds = 1.0f / 60.0f;
    // 操作する箱の初期位置は、原点から各軸でこの範囲にばらつく。
    float m_ResetPositionSpread = 0.1f;
    float m_TargetX = 2;
    float m_TargetZ = 0;
    // 距離と速さの両方が許容値以下になれば、エピソードを終える。
    float m_PositionTolerance = 0.05f;
    float m_VelocityTolerance = 0.05f;
    // +Xの側へ格子状に並べる、操作しない箱の数。
    std::uint32_t m_ObstacleCount = 0;
    std::uint64_t m_Horizon = 600;
};

// ============================================================================
// RigidBodyPushEnvironment
// ============================================================================
// 床の上の箱を水平な力で押し、目標の位置で止める実験。独立したRigidBodyWorldだけを使い、SceneもWindowも使わない。
//
// 所有と再現:
//   - 環境ごとにWorldを1つ所有し、他の環境と状態を共有しない。別々の環境は別々のThreadで同時に使える。
//   - 1回のStepが、1回の意思決定と1回の物理Stepに対応する。
//   - Resetは新しいWorldを作る。同じ設定、seed、actionの列からは、同じビルドで同じ結果になる。
//   - エピソードの途中の状態は保存も復元もしない。再生は、初期状態からactionを与え直す。
class RigidBodyPushEnvironment final : public Raven::experiment::Environment
{
public:
    static constexpr std::uint32_t s_MaxObstacles = 256;

    explicit RigidBodyPushEnvironment(RigidBodyPushConfig config = {});

    const Raven::experiment::ExperimentSchema& GetSchema() const noexcept override;
    double GetFixedDeltaSeconds() const noexcept override;
    // Worldが確保した領域を含む。最初のResetより前はWorldがないため、環境自身の大きさだけを返す。
    std::size_t GetWorkingBytes() const noexcept override;
    Raven::experiment::ExperimentStatus Reset(std::uint64_t seed, Raven::experiment::Observation& initial) override;
    Raven::experiment::EnvironmentStep Step(const Raven::experiment::Action& requested) override;

private:
    RigidBodyPushConfig m_Config;
    Raven::experiment::ExperimentSchema m_Schema;
    std::unique_ptr<Raven::ph::RigidBodyWorld> m_World;
    Raven::ph::RigidBodyId m_Box;
    std::uint64_t m_Steps = 0;
    bool m_IsActive = false;
};
}
