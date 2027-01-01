#pragma once

#include <cstdint>
#include <vector>

#include "Raven/Physics/RigidBody/ContactConstraint.h"

namespace Raven::ph
{

// 前Stepの接触から値を引き継いだ接触と接触点の数です。
struct ContactPersistenceStatistics
{
    std::uint32_t ManifoldCount = 0;
    std::uint32_t PointCount = 0;
};

// 法線が近く、同じ接触の続きとみなせるならtrueです。
// isSameOrderは、2つの接触で剛体A / Bの順序が同じかを表します。
bool HasSimilarContactNormal(const ContactConstraintData& current, const ContactConstraintData& previous, bool isSameOrder);

// Feature ID -> Local Anchor -> World Positionの順に接触点を対応付け、蓄積Impulseを引き継ぎます。
// aとbは現在の接触の剛体です。位置と姿勢がnullptrなら、Local Anchorでの対応付けを行いません。
// 戻り値は引き継いだ接触点の数です。
std::uint32_t TransferContactImpulses(
    ContactConstraintData& current,
    const ContactConstraintData& previous,
    bool sameOrder,
    const RigidBodyView& a,
    const RigidBodyView& b);

// 今回の全接触へ、前Stepの同じ剛体の組の接触から蓄積Impulseを引き継ぎます。Triggerと接触点なしは対象外です。
//   ContactType : ContactConstraintDataに、==で比較できる剛体の識別子A / Bを加えた型
//   getView(識別子) -> RigidBodyView : 現在の剛体の参照を返します
template <class ContactType, class GetView>
ContactPersistenceStatistics RestoreContactImpulses(
    std::vector<ContactType>& current,
    const std::vector<ContactType>& previous,
    GetView&& getView);

} // namespace Raven::ph

#include "Raven/Physics/RigidBody/ContactPersistence.inl"
