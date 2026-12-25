#pragma once

#include "Raven/Physics/Coupling/FluidRigidBodyExchange.h"
#include "Raven/Physics/SoftBody/SoftBodySolver.h"

namespace Raven::ph
{
enum class SoftRigidExchangeOutcome
{
    Delivered, // 剛体へ力積を渡した。受け取ったかどうかは前後の速度から判断する。
    ReactionDisabled,
    EntityDestroyed,
    UnsupportedTransform,
    ColliderUnavailable,
    NoContact,
    NegligibleImpulse
};

struct SoftExchangeFrame
{
    math::Mat4 m_ToWorld{};
    math::Vec3 m_Scale{1.0f, 1.0f, 1.0f}; // 1以外は速度と質量の対応を定義できない。
};

struct SoftRigidExchangeSample
{
    const SoftBodySolver* m_pSolver = nullptr; // 所有者の判別だけに使い、参照しない。
    std::uint32_t m_ColliderIndex = 0;
    SoftRigidExchangeOutcome m_Outcome = SoftRigidExchangeOutcome::NoContact;
    std::optional<SoftBodySphereExchange> m_Soft; // Solver local。Solverの観測が無効なら空。
    std::optional<SoftExchangeFrame> m_SoftFrame; // EntityまたはTransformがなければ空。
    RigidBodyImpulseSample m_Rigid;
    // 以下は参考値。候補は接触の反作用の合計、予定量は倍率と上限を適用した後の値。
    math::Vec3 m_CandidateOnRigid{};
    math::Vec3 m_IntendedOnRigid{};
};

class SoftRigidBodyExchangeLog : public ExchangeStepLog<SoftRigidExchangeSample>
{
public:
    using ExchangeStepLog::ExchangeStepLog;
};

struct SoftExchangeOwner
{
    const SoftBodySolver* m_pSolver = nullptr;
    std::uint64_t m_OwnerId = 0;
    std::uint64_t m_OwnerGeneration = 0;
};

// 粒子側は位置補正、剛体側は前後の速度からそれぞれ求める。倍率、上限、作用点の平均化による差は補正しない。
// どちらも選択していない交換と、粒子が力積を受けず剛体へも渡していないBindingは記録しない。
ExchangeReport RecordSoftRigidBodyExchange(const SoftRigidBodyExchangeLog& log,
    std::span<const SoftExchangeOwner> softBodies, std::span<const RigidBodyExchangeOwner> rigids,
    const ExchangeTarget& target);
}
