#include "Raven/Physics/Thermal/ThermalSystem.h"

#include "Raven/Physics/Contact.h"
#include "Raven/Physics/Coupling/RigidThermalContact.h"
#include "Raven/Physics/PhysicsSimulationWorld.h"
#include "Raven/Physics/Thermal/ThermalComponents.h"
#include "Raven/Scene/Components.h"
#include "Raven/Scene/Scene.h"

namespace Raven::ph
{
namespace
{
RigidThermalContactSettings MakeRigidThermalSettings(const ThermalRigidContactComponent& component)
{
    return { component.NominalContactAreaPerPoint, component.ConductionDistance, component.ConductivityScale };
}
}

void ThermalSystem::SynchronizeWorld(Scene& scene)
{
    ThermalWorld& thermalWorld = scene.GetPhysicsSimulationWorld().GetThermalWorld();

    // ComponentStorageはdense vectorなので、ECSの追加・削除でComponent addressが変わる可能性があります。
    // そのためThermalWorldの非所有pointerをframe間で信頼せず、各Fixed Stepで必ず再構築します。
    // ECSを唯一の正規データにすることで、Entity破棄後のdangling pointerも持ち越しません。
    thermalWorld.Clear();

    // 先に全Bodyを登録します。Contact登録時は両端BodyがWorldへ存在することを検証するため、
    // Body -> 境界/Contactの順序を固定しています。
    for (auto [entity, thermalBodyComponent] : scene.View<ThermalBodyComponent>())
    {
        if (thermalBodyComponent.Enabled == false)
        {
            continue;
        }
        thermalWorld.RegisterBody(thermalBodyComponent.Body);
    }

    // ECS上の明示的なBody間伝導リンクをRuntime ThermalContactへ変換します。
    // TargetEntityはgenerationを含むHandleで生存確認し、破棄済みEntityへの参照を登録しません。
    for (auto [entity, thermalContactComponent] : scene.View<ThermalContactComponent>())
    {
        if (thermalContactComponent.Enabled == false
            || thermalContactComponent.TargetEntity.IsValid() == false
            || scene.IsEntityAlive(thermalContactComponent.TargetEntity) == false)
        {
            continue;
        }
        ThermalBodyComponent* sourceBodyComponent = scene.TryGetComponent<ThermalBodyComponent>(entity.GetIndex());
        ThermalBodyComponent* targetBodyComponent = scene.TryGetComponent<ThermalBodyComponent>(thermalContactComponent.TargetEntity.m_Index);
        if (sourceBodyComponent == nullptr || targetBodyComponent == nullptr
            || sourceBodyComponent->Enabled == false || targetBodyComponent->Enabled == false)
        {
            continue;
        }

        // Solverへ形状依存式を持ち込まないため、ECS境界で k_eff*A/d をG [W/K]へ正規化します。
        ThermalContact contact{};
        contact.BodyA = &sourceBodyComponent->Body;
        contact.BodyB = &targetBodyComponent->Body;
        contact.ContactArea = thermalContactComponent.ContactArea;
        contact.ConductionDistance = thermalContactComponent.ConductionDistance;
        contact.ConductivityScale = thermalContactComponent.ConductivityScale;
        contact.ThermalConductance = ThermalWorld::CalculateConductance(
            sourceBodyComponent->Body, targetBodyComponent->Body,
            contact.ContactArea, contact.ConductionDistance, contact.ConductivityScale);
        thermalWorld.RegisterContact(contact);
    }

    // 対流もhと面積をECS側の入力として保持し、RuntimeではG=h*Aへ変換します。
    // Environmentは無限Reservoirなので、ThermalBodyをもう1つ生成して熱容量を持たせる必要はありません。
    // TemperatureFieldは空間側の環境境界なので、各Entityのworld-space Transform位置で評価します。
    // Field未登録時はRegistryがComponentのAmbientTemperatureへfallbackするため、既存Sceneの挙動は変わりません。
    for (auto [entity, convectionComponent] : scene.View<ThermalConvectionComponent>())
    {
        if (convectionComponent.Enabled == false)
        {
            continue;
        }
        ThermalBodyComponent* bodyComponent = scene.TryGetComponent<ThermalBodyComponent>(entity.GetIndex());
        const TransformComponent* transformComponent = scene.TryGetComponent<TransformComponent>(entity.GetIndex());
        if (bodyComponent == nullptr || bodyComponent->Enabled == false || transformComponent == nullptr)
        {
            continue;
        }

        ThermalEnvironmentContact environmentContact{};
        environmentContact.Body = &bodyComponent->Body;
        environmentContact.AmbientTemperature = thermalWorld.GetTemperatureFieldRegistry().Evaluate(
            transformComponent->Position, convectionComponent.AmbientTemperature);
        environmentContact.HeatTransferCoefficient = convectionComponent.HeatTransferCoefficient;
        environmentContact.SurfaceArea = convectionComponent.SurfaceArea;
        environmentContact.ThermalConductance = ThermalWorld::CalculateConvectionConductance(
            environmentContact.HeatTransferCoefficient, environmentContact.SurfaceArea);
        thermalWorld.RegisterEnvironmentContact(environmentContact);
    }

    // 放射境界もECSにはRuntime pointerを保持せず、Fixed StepごとにThermalBodyへ解決します。
    // 対流とは異なりT^4非線形なので、World側で各substepの現在温度から熱流を再評価します。
    for (auto [entity, radiationComponent] : scene.View<ThermalRadiationComponent>())
    {
        if (radiationComponent.Enabled == false)
        {
            continue;
        }
        ThermalBodyComponent* bodyComponent = scene.TryGetComponent<ThermalBodyComponent>(entity.GetIndex());
        if (bodyComponent == nullptr || bodyComponent->Enabled == false)
        {
            continue;
        }
        ThermalRadiationContact radiationContact{};
        radiationContact.Body = &bodyComponent->Body;
        radiationContact.EnvironmentTemperature = radiationComponent.EnvironmentTemperature;
        radiationContact.Emissivity = radiationComponent.Emissivity;
        radiationContact.SurfaceArea = radiationComponent.SurfaceArea;
        thermalWorld.RegisterRadiationContact(radiationContact);
    }
}

void ThermalSystem::AppendRigidBodyContacts(Scene& scene, const std::vector<ContactManifold>& manifolds)
{
    ThermalWorld& thermalWorld = scene.GetPhysicsSimulationWorld().GetThermalWorld();

    // PhysicsWorldが「このFixed Step」で確定したManifoldだけを熱接触へ変換します。
    // これにより、離れたBody間へ前Stepの熱接触が残ることを避け、機械接触と熱接触を同期させます。
    for (const ContactManifold& manifold : manifolds)
    {
        // Triggerは物理的な接触面を表さないため伝導対象にせず、接触点なしのManifoldも除外します。
        if (manifold.IsTrigger == true || manifold.PointCount == 0u)
        {
            continue;
        }
        const EntityHandle handleA = manifold.A.GetHandle();
        const EntityHandle handleB = manifold.B.GetHandle();
        if (scene.IsEntityAlive(handleA) == false || scene.IsEntityAlive(handleB) == false)
        {
            continue;
        }
        ThermalBodyComponent* bodyComponentA = scene.TryGetComponent<ThermalBodyComponent>(handleA.m_Index);
        ThermalBodyComponent* bodyComponentB = scene.TryGetComponent<ThermalBodyComponent>(handleB.m_Index);
        const ThermalRigidContactComponent* settingsA = scene.TryGetComponent<ThermalRigidContactComponent>(handleA.m_Index);
        const ThermalRigidContactComponent* settingsB = scene.TryGetComponent<ThermalRigidContactComponent>(handleB.m_Index);
        if (bodyComponentA == nullptr || bodyComponentB == nullptr || settingsA == nullptr || settingsB == nullptr
            || bodyComponentA->Enabled == false || bodyComponentB->Enabled == false
            || settingsA->Enabled == false || settingsB->Enabled == false)
        {
            continue;
        }

        AppendRigidThermalContact(thermalWorld,
            { bodyComponentA->Body, MakeRigidThermalSettings(*settingsA) },
            { bodyComponentB->Body, MakeRigidThermalSettings(*settingsB) },
            manifold.PointCount);
    }
}

} // namespace Raven::ph
