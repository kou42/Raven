#include "Raven/Physics/Coupling/RigidThermalContact.h"

#include <algorithm>
#include <cmath>

#include "Raven/Physics/Thermal/ThermalWorld.h"

namespace Raven::ph
{
namespace
{
// 明示ThermalContactとRigid Contact由来の自動接触を同じPairへ二重登録しないための確認です。
// 明示設定を優先することで、ユーザーが指定した接触面積・伝導距離をRigid近似で上書きしません。
bool HasRegisteredThermalPair(const ThermalWorld& thermalWorld, const ThermalBody& bodyA, const ThermalBody& bodyB)
{
    for (const ThermalContact& contact : thermalWorld.GetContacts())
    {
        const bool sameOrder = contact.BodyA == &bodyA && contact.BodyB == &bodyB;
        const bool reverseOrder = contact.BodyA == &bodyB && contact.BodyB == &bodyA;
        if (sameOrder == true || reverseOrder == true)
        {
            return true;
        }
    }
    return false;
}
}

bool AppendRigidThermalContact(ThermalWorld& thermalWorld, const RigidThermalSide& a, const RigidThermalSide& b,
    std::size_t pointCount)
{
    if (pointCount == 0u)
    {
        return false;
    }
    // 明示ThermalContactが存在するPairはそちらを正とし、自動生成による二重熱伝導を防ぎます。
    if (HasRegisteredThermalPair(thermalWorld, a.Body, b.Body) == true)
    {
        return false;
    }
    if (a.Settings.NominalContactAreaPerPoint <= 0.0f || b.Settings.NominalContactAreaPerPoint <= 0.0f
        || a.Settings.ConductionDistance <= 0.0f || b.Settings.ConductionDistance <= 0.0f
        || a.Settings.ConductivityScale < 0.0f || b.Settings.ConductivityScale < 0.0f)
    {
        return false;
    }

    // 現在のContact Manifoldには厳密な接触面積がないため、Point数×代表面積で近似します。
    // Pair両側で設定値が異なる場合、面積は過大評価を避けるため小さい側、距離は平均、
    // Scaleは対称性を保ち片側だけに偏らないよう幾何平均を採用します。
    const float areaPerPoint = std::min(a.Settings.NominalContactAreaPerPoint, b.Settings.NominalContactAreaPerPoint);
    ThermalContact contact{};
    contact.BodyA = &a.Body;
    contact.BodyB = &b.Body;
    contact.ContactArea = areaPerPoint * static_cast<float>(pointCount);
    contact.ConductionDistance = 0.5f * (a.Settings.ConductionDistance + b.Settings.ConductionDistance);
    contact.ConductivityScale = std::sqrt(a.Settings.ConductivityScale * b.Settings.ConductivityScale);
    contact.ThermalConductance = ThermalWorld::CalculateConductance(
        a.Body, b.Body,
        contact.ContactArea, contact.ConductionDistance, contact.ConductivityScale);
    return thermalWorld.RegisterContact(contact);
}

} // namespace Raven::ph
