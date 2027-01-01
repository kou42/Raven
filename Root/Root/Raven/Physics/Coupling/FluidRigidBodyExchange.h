#pragma once

#include "Raven/Math/MathMatrix.h"
#include "Raven/Physics/Conservation/Balance/ConservationLedger.h"
#include "Raven/Physics/Coupling/ExchangeStepLog.h"
#include "Raven/Physics/Fluid/FluidParticle.h"

#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <vector>

namespace Raven::ph
{
// 交換の相手の剛体を区別する番号。記録と台帳の照合だけに使い、剛体の参照には使わない。
// SceneのEntityではm_WorldIdを0とし、独立したRigidBodyWorldではWorldの番号を入れる。
// 変換にはSceneRigidBodyImpulse.hかFluidRigidBodyWorldCoupling.hのToExchangeBodyId()を使う。
struct ExchangeBodyId
{
    static constexpr std::uint32_t InvalidIndex = std::numeric_limits<std::uint32_t>::max();

    std::uint32_t m_Index = InvalidIndex;
    std::uint32_t m_Generation = 0;
    std::uint64_t m_WorldId = 0;

    constexpr bool operator==(const ExchangeBodyId& other) const = default;
};

struct RigidBodyVelocitySample
{
    math::Vec3 m_Linear{};
    math::Vec3 m_Angular{};
};

// 力積の適用直前と直後に読んだ剛体の状態。適用側の成否は、予定量ではなくこの差から判断する。
struct RigidBodyImpulseSample
{
    ExchangeBodyId m_Body{};
    bool m_HasBody = false; // 適用時に剛体が存在しなければfalse。受け取った量はゼロで確定する。
    float m_InverseMass = 0.0f;
    math::Mat3 m_InverseInertia{};
    math::Vec3 m_Center{};
    RigidBodyVelocitySample m_Before;
    RigidBodyVelocitySample m_After;
};

enum class FluidExchangeKind { PositionCorrection, Normal, Pressure, Buoyancy, Drag, StaticCollider };

struct FluidParticleMotion
{
    math::Vec3 m_Position{};
    math::Vec3 m_Velocity{};
};

struct FluidExchangeSample
{
    FluidExchangeKind m_Kind = FluidExchangeKind::Normal;
    // 所有する配列の判別だけに使い、参照しない。配列を再確保する前に台帳へ移す。
    const FluidParticle* m_pParticle = nullptr;
    float m_ParticleMass = 0.0f;
    FluidParticleMotion m_Before;
    FluidParticleMotion m_After;
    RigidBodyImpulseSample m_Rigid; // StaticColliderではm_Bodyだけを使う。
    math::Vec3 m_IntendedOnRigid{}; // 参考値。合計には使わない。
};

class FluidRigidBodyExchangeLog : public ExchangeStepLog<FluidExchangeSample>
{
public:
    using ExchangeStepLog::ExchangeStepLog;
};

struct RigidBodyExchangeOwner
{
    ExchangeBodyId m_Body{};
    std::uint64_t m_OwnerId = 0;
};

// 台帳の所有者は世代0を未設定とみなすが、SceneのEntityの世代は0から始まる。1を加えて区別する。
std::uint64_t GetExchangeOwnerGeneration(ExchangeBodyId body);

struct FluidExchangeOwner
{
    std::span<const FluidParticle> m_Particles;
    std::uint64_t m_OwnerId = 0;
    std::uint64_t m_OwnerGeneration = 0;
};

inline constexpr std::uint64_t MomentumExchangeDefinition = 1;

// 両側の運動量と角運動量を、それぞれの状態変化から求めて記録する。片側の値から反対側を作らない。
// どちらも選択していない交換は記録しない。
ExchangeReport RecordFluidRigidBodyExchange(const FluidRigidBodyExchangeLog& log,
    std::span<const FluidExchangeOwner> fluids, std::span<const RigidBodyExchangeOwner> rigids,
    const ExchangeTarget& target);

// 以下は剛体を相手とする他のCouplingと共有する。
struct MomentumEndpoint
{
    conservation::EndpointKind m_Kind = conservation::EndpointKind::Reservoir;
    std::uint64_t m_Id = 0;
    std::uint64_t m_Generation = 0;
    conservation::EndpointStatus m_Status = conservation::EndpointStatus::Missing;
    conservation::ConservationVector3 m_Linear;
    // 慣性を復元できない剛体では、線運動量だけが判明する。
    std::optional<conservation::ConservationVector3> m_Angular;
    std::optional<conservation::ConservationVector3> m_IntendedLinear;
};

struct RigidBodyOwnerMatch
{
    const RigidBodyExchangeOwner* m_pOwner = nullptr;
    bool m_IsStale = false; // 同じ番号の別世代を選択している。
};

RigidBodyOwnerMatch FindRigidBodyOwner(std::span<const RigidBodyExchangeOwner> owners, ExchangeBodyId body);
MomentumEndpoint MeasureRigidBodyImpulse(const RigidBodyImpulseSample& sample,
    conservation::ConservationVector3 origin, const RigidBodyExchangeOwner* pOwner, std::uint64_t reservoirId,
    std::optional<conservation::ConservationVector3> intended);
conservation::LedgerError RecordMomentumExchange(const ExchangeTarget& target, std::uint64_t sequence,
    const MomentumEndpoint& first, const MomentumEndpoint& second);
}
