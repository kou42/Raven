#include "Raven/Physics/PhysicsSimulationWorld.h"
#include "Raven/Physics/PhysicsConservationMonitor.h"
#include "Raven/Physics/RigidBodyDynamics.h"
#include "Raven/Physics/Coupling/FluidRigidBodyExchange.h"
#include "Raven/Physics/Coupling/GridThermalCoupling.h"
#include "Raven/Physics/Coupling/SceneRigidBodyImpulse.h"
#include "Raven/Physics/Coupling/SoftRigidBodyExchange.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "Raven/Physics/SoftBody/SoftBodySolver.h"
#include "Raven/Physics/Electromagnetism/MagneticField.h"
#include "Raven/Physics/Thermal/ThermalSystem.h"
#include "Raven/Scene/Components.h"
#include "Raven/Scene/Scene.h"
#include "Raven/Core/CPUProfiler.h"
#include "Raven/Diagnostics/DiagnosticMeasurement.h"

namespace Raven::ph
{
namespace
{
bool HasSameRigidSoftSphereColliderDestination(
    const RigidSoftSphereColliderBinding& left,
    const RigidSoftSphereColliderBinding& right)
{
    return left.TargetSolver == right.TargetSolver
        && left.TargetColliderIndex == right.TargetColliderIndex;
}

math::Vec3 ClampMagnitude(const math::Vec3& value, float maximumMagnitude)
{
    if (maximumMagnitude <= 0.0f)
    {
        return value;
    }

    const float lengthSq = value.LengthSq();
    const float maximumMagnitudeSq = maximumMagnitude * maximumMagnitude;
    if (lengthSq <= maximumMagnitudeSq
        || lengthSq <= math::Epsilon * math::Epsilon)
    {
        return value;
    }

    return value * (maximumMagnitude / std::sqrt(lengthSq));
}

bool BuildInverseSoftBodyTransform(
    const TransformComponent& transform,
    math::Mat4& outInverseTransform,
    float& outUniformScale)
{
    constexpr float scaleEpsilon = 1.0e-8f;
    constexpr float uniformScaleTolerance = 1.0e-4f;

    const float scaleX = std::abs(transform.Scale.x);
    const float scaleY = std::abs(transform.Scale.y);
    const float scaleZ = std::abs(transform.Scale.z);

    if (scaleX <= scaleEpsilon
        || scaleY <= scaleEpsilon
        || scaleZ <= scaleEpsilon)
    {
        return false;
    }

    // Sphereを非一様ScaleのSoftBody local-spaceへ写すと楕円体になります。
    // 現在のSoftBody SolverはSphere Colliderだけを扱うため、形状を暗黙に歪めず
    // uniform scaleだけを同期対象とします。非一様Scale対応はEllipsoid等の形状追加時に行います。
    const float maximumScale = std::max(scaleX, std::max(scaleY, scaleZ));
    if (std::abs(scaleX - scaleY) > maximumScale * uniformScaleTolerance
        || std::abs(scaleX - scaleZ) > maximumScale * uniformScaleTolerance)
    {
        return false;
    }

    // TransformComponent::GetTransform() = T * Rx * Ry * Rz * S の逆変換を明示的に構築します。
    // Collider centerはpointとしてw=1で変換し、Radiusはuniform scaleだけで長さ変換します。
    const math::Mat4 inverseScale = math::Mat4::Scaling(math::Vec3{
        1.0f / transform.Scale.x,
        1.0f / transform.Scale.y,
        1.0f / transform.Scale.z
    });
    const math::Mat4 inverseRotationZ = math::Mat4::RotationZ(-transform.Rotation.z);
    const math::Mat4 inverseRotationY = math::Mat4::RotationY(-transform.Rotation.y);
    const math::Mat4 inverseRotationX = math::Mat4::RotationX(-transform.Rotation.x);
    const math::Mat4 inverseTranslation = math::Mat4::Translation(-transform.Position);

    outInverseTransform =
        inverseScale
        * inverseRotationZ
        * inverseRotationY
        * inverseRotationX
        * inverseTranslation;
    outUniformScale = scaleX;
    return true;
}
}

bool SoftBodyWorld::RegisterSolver(SoftBodySolver& solver)
{
    if (ContainsSolver(solver) == true)
    {
        return false;
    }

    m_Solvers.push_back(&solver);
    return true;
}

bool SoftBodyWorld::UnregisterSolver(SoftBodySolver& solver)
{
    const auto iterator = std::find(m_Solvers.begin(), m_Solvers.end(), &solver);
    if (iterator == m_Solvers.end())
    {
        return false;
    }

    m_Solvers.erase(iterator);
    return true;
}

bool SoftBodyWorld::RegisterSimulationParticipant(SoftBodySimulationParticipant& participant)
{
    if (ContainsSimulationParticipant(participant) == true)
    {
        return false;
    }

    m_SimulationParticipants.push_back(&participant);
    return true;
}

bool SoftBodyWorld::UnregisterSimulationParticipant(SoftBodySimulationParticipant& participant)
{
    const auto iterator = std::find(
        m_SimulationParticipants.begin(),
        m_SimulationParticipants.end(),
        &participant);

    if (iterator == m_SimulationParticipants.end())
    {
        return false;
    }

    m_SimulationParticipants.erase(iterator);
    return true;
}

void SoftBodyWorld::Clear()
{
    // RegistryはSolver/Participantを所有しないため、破棄は行わず参照だけを解除します。
    m_Solvers.clear();
    m_SimulationParticipants.clear();
    m_IsRegisteredFromScene = false;
}

void SoftBodyWorld::BeginSceneRegistration()
{
    Clear();
    m_IsRegisteredFromScene = true;
}

void SoftBodyWorld::Step(float fixedDeltaTime)
{
    // 単発Stepの互換契約では、Simulation結果をその場で出力側へ反映します。
    StepSimulation(fixedDeltaTime);
    SynchronizeOutputs();
}

void SoftBodyWorld::StepSimulation(float fixedDeltaTime)
{
    // ========================================================================
    // SoftBody Simulation Phase
    // ========================================================================
    // Meshや具体的なCloth/Jelly型をPhysics Domainへ持ち込まず、登録済みParticipantだけを進めます。
    // catch-up時もここだけを複数回呼ぶことで、GPU更新を挟まずPhysics Stateを連続して積分できます。
    for (SoftBodySimulationParticipant* participant : m_SimulationParticipants)
    {
        if (participant == nullptr)
        {
            continue;
        }

        participant->SimulateSoftBody(fixedDeltaTime);
    }
}

void SoftBodyWorld::SynchronizeOutputs()
{
    // ========================================================================
    // Post-Simulation Output Synchronization
    // ========================================================================
    // 現在はMeshDeformerがこのhookを使ってParticle結果をMesh/GPUへ同期します。
    // Physics側は具体的な出力型を知らず、Participantの抽象境界だけを呼びます。
    // Sceneのcatch-up loop終了後に1回だけ呼ぶことで、途中Stateの不要なGPU uploadを避けます。
    for (SoftBodySimulationParticipant* participant : m_SimulationParticipants)
    {
        if (participant == nullptr)
        {
            continue;
        }

        participant->SynchronizeSoftBodyOutput();
    }
}

bool SoftBodyWorld::ContainsSolver(const SoftBodySolver& solver) const
{
    return std::find(m_Solvers.begin(), m_Solvers.end(), &solver) != m_Solvers.end();
}

bool SoftBodyWorld::ContainsSimulationParticipant(const SoftBodySimulationParticipant& participant) const
{
    return std::find(
        m_SimulationParticipants.begin(),
        m_SimulationParticipants.end(),
        &participant) != m_SimulationParticipants.end();
}

bool FluidWorld::RegisterSimulationParticipant(FluidSimulationParticipant& participant)
{
    if (ContainsSimulationParticipant(participant) == true)
    {
        return false;
    }

    FluidCouplingBinding* couplingBinding = participant.GetFluidCouplingBinding();
    if (couplingBinding != nullptr)
    {
        if (RegisterCouplingBinding(*couplingBinding) == false)
        {
            return false;
        }
    }

    m_SimulationParticipants.push_back(&participant);
    return true;
}

bool FluidWorld::UnregisterSimulationParticipant(FluidSimulationParticipant& participant)
{
    const auto iterator = std::find(
        m_SimulationParticipants.begin(),
        m_SimulationParticipants.end(),
        &participant);

    if (iterator == m_SimulationParticipants.end())
    {
        return false;
    }

    // Participantが所有するParticle配列やBindingより先に非所有参照を解除します。
    FluidCouplingBinding* couplingBinding = participant.GetFluidCouplingBinding();
    if (couplingBinding != nullptr && couplingBinding->Particles != nullptr)
    {
        UnregisterCouplingBinding(*couplingBinding->Particles);
    }

    m_SimulationParticipants.erase(iterator);
    return true;
}

bool FluidWorld::RegisterCouplingBinding(FluidCouplingBinding& binding)
{
    if (binding.Particles == nullptr)
    {
        return false;
    }

    if (ContainsCouplingBinding(*binding.Particles) == true)
    {
        // 1つのParticle配列へCouplingを二重適用すると位置補正・Impulseが重複するため、
        // Particle配列を一意なFluid Simulation境界として扱います。
        return false;
    }

    // BindingはParticipant側が所有します。コピーせず参照を保持することで、Runtimeに変更された
    // Coupling係数やEnable状態を次のfixed-stepからそのまま使用します。
    m_CouplingBindings.push_back(&binding);
    return true;
}

bool FluidWorld::UnregisterCouplingBinding(std::vector<FluidParticle>& particles)
{
    const auto iterator = std::find_if(
        m_CouplingBindings.begin(),
        m_CouplingBindings.end(),
        [&particles](const FluidCouplingBinding* binding)
        {
            return binding != nullptr && binding->Particles == &particles;
        });

    if (iterator == m_CouplingBindings.end())
    {
        return false;
    }

    m_CouplingBindings.erase(iterator);
    return true;
}

void FluidWorld::Step(float fixedDeltaTime)
{
    StepSimulation(fixedDeltaTime);
    SynchronizeOutputs();
}

void FluidWorld::StepSimulation(float fixedDeltaTime)
{
    // Sceneを持たないPhysics単体利用ではFluid数値計算だけを進めます。
    for (FluidSimulationParticipant* participant : m_SimulationParticipants)
    {
        if (participant == nullptr)
        {
            continue;
        }

        participant->SimulateFluid(fixedDeltaTime);
    }
}

void FluidWorld::StepSimulation(
    Scene& scene,
    PhysicsWorld& physicsWorld,
    float fixedDeltaTime)
{
    // ========================================================================
    // Fluid Domain Fixed Step
    // ========================================================================
    // 1. 各ParticipantのSPH/PBF/FLIP等の数値計算を完了
    // 2. 最新Particle位置に対してStatic Collider境界応答を解決
    // 3. Dynamic RigidBodyとの法線応答・Drag・Pressure・Buoyancyを双方向へ解決
    //
    // CouplingをParticipant::SimulateFluid()の外へ出すことで、Application/Debug Layerは
    // Scene/RigidBodyとのDomain間実行順序を知らず、FluidWorldだけがFixed Step境界を統括します。
    {
        Diagnostics::TraceScope trace("Physics.Fluid.ParticleSimulation", Diagnostics::DiagnosticCategory::Physics);
        StepSimulation(fixedDeltaTime);
    }
    {
        Diagnostics::TraceScope trace("Physics.Fluid.Couplings", Diagnostics::DiagnosticCategory::Physics);
        ResolveCouplings(scene, physicsWorld, fixedDeltaTime);
    }
    AccumulateCouplingMeasurement(fixedDeltaTime);
}

void FluidWorld::SetExchangeLog(FluidRigidBodyExchangeLog* pLog)
{
    m_pExchangeLog = pLog;
    m_StaticColliderCoupling.SetExchangeLog(pLog);
    m_RigidBodyCoupling.SetExchangeLog(pLog);
}

void FluidWorld::ResolveCouplings(
    Scene& scene,
    PhysicsWorld& physicsWorld,
    float fixedDeltaTime)
{
    if (m_pExchangeLog != nullptr)
    {
        m_pExchangeLog->BeginStep();
    }
    for (FluidCouplingBinding* binding : m_CouplingBindings)
    {
        if (binding == nullptr || binding->Particles == nullptr)
        {
            continue;
        }

        if (binding->StaticColliderCouplingEnabled == true)
        {
            m_StaticColliderCoupling.SetSettings(binding->StaticColliderSettings);
            m_StaticColliderCoupling.ResolveScene(scene, *binding->Particles);
        }

        if (binding->RigidBodyCouplingEnabled == true)
        {
            m_RigidBodyCoupling.SetSettings(binding->RigidBodySettings);
            m_RigidBodyCoupling.ResolveScene(
                scene,
                physicsWorld,
                *binding->Particles,
                fixedDeltaTime);
        }
    }
    if (m_pExchangeLog != nullptr)
    {
        m_pExchangeLog->CompleteStep();
    }
}

void FluidWorld::AccumulateCouplingMeasurement(float fixedDeltaTime)
{
    if (m_CouplingMeasurementEnabled == false || fixedDeltaTime <= 0.0f)
    {
        return;
    }

    const FluidRigidBodyCouplingStatistics& statistics =
        GetLastRigidBodyCouplingStatistics();

    // World集約済みStatisticsをfixed-step終了時に1回だけ加算します。
    // Binding数が増えても二重計上せず、Couplingを無効化したStepも時間・Step数は進むため、
    // Preset間で同じ固定時間幅を基準に比較できます。
    m_CouplingMeasurement.ElapsedFixedTime += fixedDeltaTime;
    ++m_CouplingMeasurement.FixedStepCount;
    m_CouplingMeasurement.ResolvedContactCount += statistics.ResolvedContactCount;
    m_CouplingMeasurement.AppliedNormalImpulseCount += statistics.AppliedImpulseCount;
    m_CouplingMeasurement.AppliedDragImpulseCount += statistics.AppliedDragImpulseCount;
    m_CouplingMeasurement.AppliedPressureImpulseCount += statistics.AppliedPressureImpulseCount;
    m_CouplingMeasurement.AppliedBuoyancyImpulseCount += statistics.AppliedBuoyancyImpulseCount;
    m_CouplingMeasurement.TotalNormalImpulse += statistics.TotalNormalImpulse;
    m_CouplingMeasurement.TotalDragImpulse += statistics.TotalDragImpulse;
    m_CouplingMeasurement.TotalPressureImpulse += statistics.TotalPressureImpulse;
    m_CouplingMeasurement.TotalBuoyancyImpulse += statistics.TotalBuoyancyImpulse;
    m_CouplingMeasurement.TotalDisplacedFluidMass += statistics.TotalDisplacedFluidMass;
}

void FluidWorld::SynchronizeOutputs()
{
    // catch-up中の途中StateをRender/GPUへ送らず、Application frame末尾の最新状態だけを同期します。
    for (FluidSimulationParticipant* participant : m_SimulationParticipants)
    {
        if (participant == nullptr)
        {
            continue;
        }

        participant->SynchronizeFluidOutput();
    }
}

void FluidWorld::Clear()
{
    // Registryはいずれも非所有です。Binding/Particle/Participantを破棄せず参照だけを解除します。
    m_SimulationParticipants.clear();
    m_CouplingBindings.clear();
}

bool FluidWorld::ContainsSimulationParticipant(const FluidSimulationParticipant& participant) const
{
    return std::find(
        m_SimulationParticipants.begin(),
        m_SimulationParticipants.end(),
        &participant) != m_SimulationParticipants.end();
}

bool FluidWorld::ContainsCouplingBinding(const std::vector<FluidParticle>& particles) const
{
    return std::find_if(
        m_CouplingBindings.begin(),
        m_CouplingBindings.end(),
        [&particles](const FluidCouplingBinding* binding)
        {
            return binding != nullptr && binding->Particles == &particles;
        }) != m_CouplingBindings.end();
}

void PhysicsSimulationWorld::Step(Scene& scene, float fixedDeltaTime)
{
    // 単発Step利用側の互換性を維持し、Simulationと出力同期を連続して完了させます。
    StepSimulation(scene, fixedDeltaTime);
    SynchronizeOutputs();
}

bool PhysicsSimulationWorld::EnableRigidBodyObservation(const Scene& scene, Entity target, std::uint64_t runId,
    conservation::ConservationVector3 origin)
{
    if (&scene.GetPhysicsSimulationWorld() != this || scene.IsEntityAlive(target) == false || runId == 0
        || std::isfinite(origin.m_X) == false || std::isfinite(origin.m_Y) == false || std::isfinite(origin.m_Z) == false
        || (m_Observation && m_Observation->IsTargetAlive(scene)))
    {
        return false;
    }
    // 破棄済みHandleの再利用や登録の組み直しで、古い履歴と新しい区間を混ぜない。
    ++m_ObservationEpoch;
    m_Observation.emplace(target.GetHandle(), runId, m_ObservationEpoch, origin);
    return true;
}

void PhysicsSimulationWorld::DisableRigidBodyObservation()
{
    m_Observation.reset();
}

std::optional<WorldObservationInterval> PhysicsSimulationWorld::GetRigidBodyObservation(
    const Scene& scene, std::size_t age) const
{
    if (m_Observation && &scene.GetPhysicsSimulationWorld() == this && m_Observation->IsTargetAlive(scene))
    {
        return m_Observation->GetInterval(age);
    }
    return std::nullopt;
}

WorldObservationStatistics PhysicsSimulationWorld::GetRigidBodyObservationStatistics(const Scene& scene) const
{
    if (m_Observation && &scene.GetPhysicsSimulationWorld() == this && m_Observation->IsTargetAlive(scene))
    {
        return m_Observation->GetStatistics();
    }
    return {};
}

void PhysicsSimulationWorld::SetConservationMonitor(PhysicsConservationMonitor* pMonitor)
{
    if (m_pConservationMonitor != nullptr && m_pConservationMonitor != pMonitor)
    {
        // step中に外されても、監視が接続した記録への参照を残さない。
        m_pConservationMonitor->AbortStep(*this);
    }
    m_pConservationMonitor = pMonitor;
}

void PhysicsSimulationWorld::StepSimulation(Scene& scene, float fixedDeltaTime)
{
    // Astro/FieldもWorld姿勢を読むため、Rigid Stepより先に入力を確定します。
    // 無効な親Scale等がある場合はDomain全体を進めず、混在した時刻のCouplingを防ぎます。
    // 無効時は観測用のScene参照・集計・割当を行わない。観測者は所有Worldに限定する。
    if (m_Observation && (&scene.GetPhysicsSimulationWorld() != this || m_Observation->IsTargetAlive(scene) == false))
    {
        DisableRigidBodyObservation();
    }
    const double stepEnd = m_SimulationTimeSeconds + fixedDeltaTime;
    const bool isTimeValid = std::isfinite(fixedDeltaTime) && fixedDeltaTime > 0.0f
        && std::isfinite(stepEnd) && stepEnd > m_SimulationTimeSeconds;
    if (isTimeValid == false || scene.EvaluateWorldTransforms() == false)
    {
        if (m_Observation)
        {
            m_Observation->RejectInput(isTimeValid ? WorldObservationReason::InputTransform
                : WorldObservationReason::InvalidDeltaTime);
        }
        if (m_pConservationMonitor != nullptr)
        {
            m_pConservationMonitor->RejectInput(isTimeValid ? MonitorReason::InputTransform
                : MonitorReason::InvalidDeltaTime);
        }
        if (fixedDeltaTime > 0.0f)
        {
            CPUProfiler::Get().AddCounter("Physics.Transform.SynchronizationFailures", 1.0);
        }
        return;
    }
    const auto observationEpoch = m_ObservationEpoch;
    if (m_Observation)
    {
        m_Observation->Begin(scene, m_SimulationTick, m_SimulationTimeSeconds);
    }
    PhysicsConservationMonitor* pSampling = nullptr;
    if (m_pConservationMonitor != nullptr && &scene.GetPhysicsSimulationWorld() == this)
    {
        Diagnostics::TraceScope trace("Physics.Conservation", Diagnostics::DiagnosticCategory::Physics);
        if (m_pConservationMonitor->BeginStep(scene, *this, m_SimulationTick, m_SimulationTimeSeconds))
        {
            pSampling = m_pConservationMonitor;
        }
    }
    m_SimulationTimeSeconds = stepEnd;
    ++m_SimulationTick;
    // ========================================================================
    // Electromagnetism / Rigid / Fluid / Soft / Thermal fixed-step ordering
    // ========================================================================
    // 1. AstroWorldでN-body重力をRigidBodyのForce accumulatorへ蓄積
    // 2. 永続Registryの外部Electric FieldからF=qEをRigidBodyのForce accumulatorへ蓄積
    // 3. 永続Registryの外部Magnetic FieldからF=q(v x B)を同じAccumulatorへ蓄積
    // 4. Scene内の点電荷ペアからCoulomb Forceを同じAccumulatorへ蓄積
    //    Boris法を選んだ場合は3を行わず、4の後に磁場による回転と等価な力を蓄積
    // 5. Rigid Bodyを進め、蓄積済み外力とCollision Detection / Contact Solverを解決
    // 6. Fluid数値計算とRigid/Collider Couplingを同じFixed Step内で完了
    // 7. 最新Rigid ColliderをSoftBody local-spaceへ同期
    // 8. Soft Bodyを進めてCollision ConstraintとReaction Feedbackを確定
    // 9. そのSoft Stepで生成された反作用ImpulseをRigid Bodyへ返す
    // 10. 登録された線形動的 FEM を独立に進める（他の Domain とは力をやり取りしない）
    // 11. 格子の熱を更新した後、ECSからThermal Registryを再構築し、同じRigid Stepで得たContact Manifoldを熱接触へ変換
    // 12. Thermal Domainの熱伝導を同じFixed Step幅で進める
    //
    // ElectromagneticSystemは位置や速度を直接変更せず、RigidBodyComponent::Forceだけへ書き込みます。
    // PhysicsWorld::Step()が同じfixed-step内でそのForceを積分し、末尾でClearForces()するため、
    // Electric / Magnetic FieldとCoulomb Forceは毎step現在状態から再計算され、古い値を持ち越しません。
    // System自体は永続所有するため、外部Field RegistryとCoulomb設定だけがstep間で維持されます。
    // GravityとElectromagnetismは優先順位を持たず、Rigid積分前に同じForceへ揃えます。
    {
        Diagnostics::TraceScope trace("Physics.ExternalForces", Diagnostics::DiagnosticCategory::Physics);
        m_AstroWorld.AccumulateGravityForces(scene, fixedDeltaTime);
        // Magnetic Field評価より先に天体Transformを同期し、このfixed-stepの最新Scene姿勢を使用します。
        SynchronizeCelestialDipoleMagneticFields(scene);
        m_ElectromagneticSystem.ApplyElectricFieldForces(scene);
        const bool isBoris = m_ElectromagneticSystem.GetMagneticForceMode() == MagneticForceMode::Boris;
        if (isBoris == false)
        {
            m_ElectromagneticSystem.ApplyMagneticFieldForces(scene);
        }
        m_ElectromagneticSystem.ApplyCoulombForces(scene);
        if (isBoris == true)
        {
            // 磁場以外の力を回転の前後へ半分ずつ分けるため、他の外力をすべて蓄積してから計算します。
            m_ElectromagneticSystem.ApplyBorisMagneticForces(scene, m_RigidBodyWorld.GetGravity(), fixedDeltaTime);
        }
    }

    // Fluid -> Rigid反作用はFluid Step内でRigid速度へ反映され、次Fixed StepのRigid積分から利用されます。
    {
        Diagnostics::TraceScope trace("Physics.RigidBody", Diagnostics::DiagnosticCategory::Physics);
        m_RigidBodyWorld.Step(scene, fixedDeltaTime);
    }
    {
        Diagnostics::TraceScope trace("Physics.Fluid", Diagnostics::DiagnosticCategory::Physics);
        m_FluidWorld.StepSimulation(scene, m_RigidBodyWorld, fixedDeltaTime);
    }
    {
        Diagnostics::TraceScope trace("Physics.SoftBody", Diagnostics::DiagnosticCategory::Physics);
        SynchronizeRigidBodyCollidersToSoftBody(scene);
        m_SoftBodyWorld.StepSimulation(fixedDeltaTime);
        ApplySoftBodyReactionsToRigidBodies(scene);
    }
    if (m_ContinuumWorld.GetParticipantCount() > 0)
    {
        Diagnostics::TraceScope trace("Physics.Continuum", Diagnostics::DiagnosticCategory::Physics);
        m_ContinuumWorld.StepSimulation({ fixedDeltaTime, m_SimulationTick, m_SimulationTimeSeconds });
    }

    // Fluid/Rigid Couplingが補正したWorld位置も次Fixed Stepまで持ち越さずLocalへ反映します。
    const bool isTransformValid = scene.EvaluateWorldTransforms();
    if (isTransformValid == false)
    {
        CPUProfiler::Get().AddCounter("Physics.Transform.SynchronizationFailures", 1.0);
    }

    {
        Diagnostics::TraceScope trace("Physics.Thermal", Diagnostics::DiagnosticCategory::Physics);
        if (m_IsGridThermalEnabled && m_GridThermalCoupling != nullptr)
        {
            // Fluid 更新後の完了済み速度を固定し、成功した熱サブステップの結果だけを環境へ渡す。
            m_GridThermalCoupling->StepScheduled(fixedDeltaTime, m_GridThermalSubsteps,
                { m_SimulationTick, m_SimulationTimeSeconds });
        }
        ThermalSystem::SynchronizeWorld(scene);
        ThermalSystem::AppendRigidBodyContacts(scene, m_RigidBodyWorld.GetContactManifolds());
        m_ThermalWorld.Step(fixedDeltaTime);
    }
    // 参加者のコールバックで解除・再登録された場合、旧Stepを新しい観測者へ渡さない。
    if (m_Observation && observationEpoch == m_Observation->GetEpoch())
    {
        if (m_Observation->IsTargetAlive(scene) == false)
        {
            DisableRigidBodyObservation();
        }
        else
        {
            // voidのDomain処理や非同期出力から完了を推定しない。GPU待機や読戻しは行わない。
            const bool isRigidOnly = m_FluidWorld.GetRegisteredSimulationParticipantCount() == 0
                && m_FluidWorld.GetCouplingBindingCount() == 0
                && m_SoftBodyWorld.GetRegisteredSolverCount() == 0
                && m_SoftBodyWorld.GetRegisteredSimulationParticipantCount() == 0
                && m_ContinuumWorld.GetParticipantCount() == 0
                && m_RigidSoftSphereColliderBindings.empty() && m_CelestialDipoleMagneticFieldBindings.empty()
                && m_ElectromagneticSystem.GetRegisteredElectricFieldCount() == 0
                && m_ElectromagneticSystem.GetRegisteredMagneticFieldCount() == 0
                && m_ThermalWorld.GetRegisteredBodyCount() == 0 && m_GridThermalCoupling == nullptr;
            m_Observation->Finish(scene, m_SimulationTick, m_SimulationTimeSeconds, isTransformValid, isRigidOnly);
        }
    }
    // 参加者のコールバックで外されたか置き換えられた場合は、このstepの結果を渡さない。
    if (pSampling != nullptr && pSampling == m_pConservationMonitor)
    {
        Diagnostics::TraceScope trace("Physics.Conservation", Diagnostics::DiagnosticCategory::Physics);
        pSampling->FinishStep(scene, *this, m_SimulationTick, m_SimulationTimeSeconds, isTransformValid);
    }
}

bool PhysicsSimulationWorld::RegisterRigidSoftSphereColliderBinding(
    const RigidSoftSphereColliderBinding& binding)
{
    if (binding.TargetSolver == nullptr)
    {
        return false;
    }

    const auto iterator = std::find_if(
        m_RigidSoftSphereColliderBindings.begin(),
        m_RigidSoftSphereColliderBindings.end(),
        [&binding](const RigidSoftSphereColliderBinding& registeredBinding)
        {
            return HasSameRigidSoftSphereColliderDestination(registeredBinding, binding);
        });

    if (iterator != m_RigidSoftSphereColliderBindings.end())
    {
        // 1つのSoft Sphere Colliderは1つのRigid Sourceだけが所有します。
        // 複数Sourceを許可するとRigid -> Soft同期で後勝ちになり、Soft -> Rigid反作用も
        // 同じColliderのFeedbackを複数Rigidへ返せるため、登録時点で曖昧なPairを拒否します。
        return false;
    }

    m_RigidSoftSphereColliderBindings.push_back(binding);
    return true;
}

bool PhysicsSimulationWorld::UnregisterRigidSoftSphereColliderBinding(
    SoftBodySolver& targetSolver,
    uint32_t targetColliderIndex)
{
    const auto iterator = std::find_if(
        m_RigidSoftSphereColliderBindings.begin(),
        m_RigidSoftSphereColliderBindings.end(),
        [&targetSolver, targetColliderIndex](const RigidSoftSphereColliderBinding& binding)
        {
            return binding.TargetSolver == &targetSolver
                && binding.TargetColliderIndex == targetColliderIndex;
        });

    if (iterator == m_RigidSoftSphereColliderBindings.end())
    {
        return false;
    }

    m_RigidSoftSphereColliderBindings.erase(iterator);
    return true;
}

void PhysicsSimulationWorld::ClearRigidSoftSphereColliderBindings()
{
    // BindingはEntity/Solverを所有しません。SceneやDeformer破棄前に参照だけを解除します。
    m_RigidSoftSphereColliderBindings.clear();
}

bool PhysicsSimulationWorld::RegisterCelestialDipoleMagneticFieldBinding(
    const CelestialDipoleMagneticFieldBinding& binding)
{
    if (binding.TargetField == nullptr)
    {
        return false;
    }

    const auto iterator = std::find_if(
        m_CelestialDipoleMagneticFieldBindings.begin(),
        m_CelestialDipoleMagneticFieldBindings.end(),
        [&binding](const CelestialDipoleMagneticFieldBinding& registeredBinding)
        {
            return registeredBinding.TargetField == binding.TargetField;
        });
    if (iterator != m_CelestialDipoleMagneticFieldBindings.end())
    {
        return false;
    }

    m_CelestialDipoleMagneticFieldBindings.push_back(binding);
    return true;
}

bool PhysicsSimulationWorld::UnregisterCelestialDipoleMagneticFieldBinding(
    DipoleMagneticField& targetField)
{
    const auto iterator = std::find_if(
        m_CelestialDipoleMagneticFieldBindings.begin(),
        m_CelestialDipoleMagneticFieldBindings.end(),
        [&targetField](const CelestialDipoleMagneticFieldBinding& binding)
        {
            return binding.TargetField == &targetField;
        });
    if (iterator == m_CelestialDipoleMagneticFieldBindings.end())
    {
        return false;
    }

    m_CelestialDipoleMagneticFieldBindings.erase(iterator);
    return true;
}

void PhysicsSimulationWorld::ClearCelestialDipoleMagneticFieldBindings()
{
    // Field/Entityはいずれも所有せず、同期関係だけを解除します。
    m_CelestialDipoleMagneticFieldBindings.clear();
}

void PhysicsSimulationWorld::SynchronizeCelestialDipoleMagneticFields(Scene& scene)
{
    for (const CelestialDipoleMagneticFieldBinding& binding : m_CelestialDipoleMagneticFieldBindings)
    {
        if (binding.TargetField == nullptr)
        {
            continue;
        }
        if (scene.IsEntityAlive(binding.SourceEntity) == false)
        {
            // Source消滅後に最後の磁場だけが残って作用し続けないよう、Bindingは保持したまま無効化します。
            binding.TargetField->SetDipoleMoment({});
            continue;
        }

        const TransformComponent* transform =
            scene.TryGetComponent<TransformComponent>(binding.SourceEntity.m_Index);
        if (transform == nullptr)
        {
            binding.TargetField->SetDipoleMoment({});
            continue;
        }

        // Transform::GetTransform()にはScaleも含まれるため、磁気モーメントの大きさを
        // Entity表示Scaleで変化させないよう回転行列だけを明示的に適用します。
        const math::Mat4 rotation =
            math::Mat4::RotationX(transform->Rotation.x)
            * math::Mat4::RotationY(transform->Rotation.y)
            * math::Mat4::RotationZ(transform->Rotation.z);
        const math::Vec4 worldMoment4 = rotation * math::Vec4{ binding.LocalDipoleMoment, 0.0f };
        binding.TargetField->SetCenter(transform->Position);
        binding.TargetField->SetDipoleMoment({ worldMoment4.x, worldMoment4.y, worldMoment4.z });
    }
}

void PhysicsSimulationWorld::SynchronizeRigidBodyCollidersToSoftBody(Scene& scene)
{
    for (const RigidSoftSphereColliderBinding& binding : m_RigidSoftSphereColliderBindings)
    {
        if (binding.TargetSolver == nullptr)
        {
            continue;
        }
        if (scene.IsEntityAlive(binding.SourceRigidEntity) == false
            || scene.IsEntityAlive(binding.TargetSoftBodyEntity) == false)
        {
            // 破棄済みEntityの最後の位置をSoft側だけで使い続けない。
            binding.TargetSolver->SetSphereColliderEnabled(binding.TargetColliderIndex, false);
            continue;
        }

        const auto* pRigidBody = scene.TryGetComponent<RigidBodyComponent>(binding.SourceRigidEntity.m_Index);
        const Entity source(binding.SourceRigidEntity, &scene);
        if (m_RigidBodyWorld.IsCenterOfMassBodyAvailable(scene, source, pRigidBody) == false)
        {
            binding.TargetSolver->SetSphereColliderEnabled(binding.TargetColliderIndex, false);
            continue;
        }
        const TransformComponent* rigidTransform =
            scene.TryGetComponent<TransformComponent>(binding.SourceRigidEntity.m_Index);
        const ColliderComponent* rigidCollider =
            scene.TryGetComponent<ColliderComponent>(binding.SourceRigidEntity.m_Index);
        const TransformComponent* softBodyTransform =
            scene.TryGetComponent<TransformComponent>(binding.TargetSoftBodyEntity.m_Index);

        if (rigidTransform == nullptr
            || rigidCollider == nullptr
            || softBodyTransform == nullptr
            || rigidCollider->Type != ColliderType::Sphere)
        {
            continue;
        }

        math::Mat4 inverseSoftBodyTransform{};
        float softBodyUniformScale = 1.0f;
        if (BuildInverseSoftBodyTransform(
            *softBodyTransform,
            inverseSoftBodyTransform,
            softBodyUniformScale) == false)
        {
            continue;
        }

        // 既存Rigid/Soft Demoと同じCollider center契約を維持し、Transform PositionへOffsetを加えた
        // World centerをSoftBody local-spaceへ逆変換します。
        const math::Vec3 worldCenter = rigidTransform->Position + rigidCollider->Offset;
        const math::Vec4 localCenter4 =
            inverseSoftBodyTransform * math::Vec4{ worldCenter, 1.0f };
        const math::Vec3 localCenter{
            localCenter4.x,
            localCenter4.y,
            localCenter4.z
        };
        const float localRadius = rigidCollider->Radius / softBodyUniformScale;

        // Bindingが有効な同期値を供給できた時点で、前stepの無効化を解除する。
        binding.TargetSolver->SetSphereColliderEnabled(binding.TargetColliderIndex, true);
        binding.TargetSolver->SetSphereCollider(
            binding.TargetColliderIndex,
            localCenter,
            localRadius);
    }
}

void PhysicsSimulationWorld::SetSoftRigidBodyExchangeLog(SoftRigidBodyExchangeLog* pLog)
{
    m_pSoftRigidExchangeLog = pLog;
}

void PhysicsSimulationWorld::ApplySoftBodyReactionsToRigidBodies(Scene& scene)
{
    if (m_pSoftRigidExchangeLog != nullptr)
    {
        m_pSoftRigidExchangeLog->BeginStep();
    }
    for (const RigidSoftSphereColliderBinding& binding : m_RigidSoftSphereColliderBindings)
    {
        if (m_pSoftRigidExchangeLog == nullptr || binding.TargetSolver == nullptr)
        {
            ApplySoftBodyReaction(scene, binding, nullptr);
            continue;
        }
        // Rigidへ返さない場合も、粒子は既に力積を受け取っている。理由とともに記録する。
        SoftRigidExchangeSample sample;
        sample.m_pSolver = binding.TargetSolver;
        sample.m_ColliderIndex = binding.TargetColliderIndex;
        sample.m_Soft = binding.TargetSolver->TakeSphereExchange(binding.TargetColliderIndex);
        sample.m_Rigid.m_Body = ToExchangeBodyId(binding.SourceRigidEntity);
        if (scene.IsEntityAlive(binding.TargetSoftBodyEntity))
        {
            const auto* pTransform = scene.TryGetComponent<TransformComponent>(binding.TargetSoftBodyEntity.m_Index);
            if (pTransform != nullptr)
            {
                sample.m_SoftFrame = SoftExchangeFrame{pTransform->GetTransform(), pTransform->Scale};
            }
        }
        sample.m_Outcome = ApplySoftBodyReaction(scene, binding, &sample);
        m_pSoftRigidExchangeLog->Record(sample);
    }
    if (m_pSoftRigidExchangeLog != nullptr)
    {
        m_pSoftRigidExchangeLog->CompleteStep();
    }
}

SoftRigidExchangeOutcome PhysicsSimulationWorld::ApplySoftBodyReaction(
    Scene& scene, const RigidSoftSphereColliderBinding& binding, SoftRigidExchangeSample* pSample)
{
    using Outcome = SoftRigidExchangeOutcome;
    if (binding.ReactionEnabled == false || binding.TargetSolver == nullptr)
    {
        return Outcome::ReactionDisabled;
    }
    if (scene.IsEntityAlive(binding.SourceRigidEntity) == false
        || scene.IsEntityAlive(binding.TargetSoftBodyEntity) == false)
    {
        return Outcome::EntityDestroyed;
    }

    const TransformComponent* softBodyTransform =
        scene.TryGetComponent<TransformComponent>(binding.TargetSoftBodyEntity.m_Index);
    if (softBodyTransform == nullptr)
    {
        return Outcome::UnsupportedTransform;
    }

    // Rigid -> Soft同期と同じShape契約を使います。非一様ScaleではSphereがlocal-spaceで
    // EllipsoidになるためCollider同期自体を行わず、古いFeedbackを誤ってRigidへ返すことも避けます。
    math::Mat4 unusedInverseTransform{};
    float uniformScale = 1.0f;
    if (BuildInverseSoftBodyTransform(
        *softBodyTransform,
        unusedInverseTransform,
        uniformScale) == false)
    {
        return Outcome::UnsupportedTransform;
    }

    const std::vector<SoftBodySphereCollider>& sphereColliders =
        binding.TargetSolver->GetSphereColliders();
    if (binding.TargetColliderIndex >= sphereColliders.size())
    {
        return Outcome::ColliderUnavailable;
    }

    const SoftBodySphereCollider& softSphere = sphereColliders[binding.TargetColliderIndex];
    if (softSphere.m_IsEnabled == false || softSphere.ContactCount == 0u)
    {
        return Outcome::NoContact;
    }

    // 反作用の力積、角力積、Sphere中心はSolver local-spaceです。
    // Vectorはw=0、Pointはw=1でEntity Transformを適用し、translationがImpulseへ混ざらないようにします。
    const math::Mat4 softBodyWorldTransform = softBodyTransform->GetTransform();
    const math::Vec4 worldReactionImpulse4 = softBodyWorldTransform
        * math::Vec4{ softSphere.AccumulatedReactionImpulse, 0.0f };
    math::Vec3 worldReactionImpulse{
        worldReactionImpulse4.x,
        worldReactionImpulse4.y,
        worldReactionImpulse4.z
    };
    if (pSample != nullptr)
    {
        pSample->m_CandidateOnRigid = worldReactionImpulse;
    }
    worldReactionImpulse *= binding.ReactionImpulseScale;
    const float unclampedMagnitude = worldReactionImpulse.Length();
    worldReactionImpulse = ClampMagnitude(
        worldReactionImpulse,
        binding.MaximumReactionImpulse);

    // 角力積は腕と力積の積なので、変換行列に加えてScaleをもう1回掛ける。鏡映では外積の向きが反転する。
    const math::Vec3& scale = softBodyTransform->Scale;
    const float mirrorSign = scale.x * scale.y * scale.z < 0.0f ? -1.0f : 1.0f;
    const math::Vec4 worldReactionAngular4 = softBodyWorldTransform
        * math::Vec4{ softSphere.AccumulatedReactionAngularImpulse, 0.0f };
    // 上限で力積を減らした場合は、角力積も同じ割合で減らす。
    const float clampRatio = unclampedMagnitude > math::Epsilon
        ? worldReactionImpulse.Length() / unclampedMagnitude : 1.0f;
    const math::Vec3 worldReactionAngularImpulse = math::Vec3{
        worldReactionAngular4.x,
        worldReactionAngular4.y,
        worldReactionAngular4.z
    } * (uniformScale * mirrorSign * binding.ReactionImpulseScale * clampRatio);

    // 力積の合計が0でも、偶力が残っていれば剛体へ返す。
    if (worldReactionImpulse.LengthSq() <= math::Epsilon * math::Epsilon
        && worldReactionAngularImpulse.LengthSq() <= math::Epsilon * math::Epsilon)
    {
        return Outcome::NegligibleImpulse;
    }

    const math::Vec4 worldSphereCenter4 = softBodyWorldTransform
        * math::Vec4{ softSphere.Center, 1.0f };
    const math::Vec3 worldSphereCenter{
        worldSphereCenter4.x,
        worldSphereCenter4.y,
        worldSphereCenter4.z
    };

    // 力積はSphere中心へ加え、中心まわりの角力積を別に加える。接触点を1点に平均すると、複数の接触の角力積を表せない。
    // Dynamic Body判定、InverseMass判定、Wake-upはPhysicsWorldが行うため、RigidBody内部状態を直接変更しない。
    if (pSample != nullptr)
    {
        pSample->m_IntendedOnRigid = worldReactionImpulse;
        pSample->m_Rigid = BeginRigidBodyImpulse(scene, binding.SourceRigidEntity);
    }
    m_RigidBodyWorld.AddImpulseAtPoint(
        scene,
        Entity(binding.SourceRigidEntity, &scene),
        worldReactionImpulse,
        worldSphereCenter);
    m_RigidBodyWorld.AddAngularImpulse(
        scene,
        Entity(binding.SourceRigidEntity, &scene),
        worldReactionAngularImpulse);
    if (pSample != nullptr)
    {
        EndRigidBodyImpulse(scene, pSample->m_Rigid);
    }
    return Outcome::Delivered;
}

void PhysicsSimulationWorld::SynchronizeOutputs()
{
    {
        Diagnostics::TraceScope trace("Physics.Fluid.OutputSynchronization", Diagnostics::DiagnosticCategory::Physics);
        m_FluidWorld.SynchronizeOutputs();
    }
    {
        Diagnostics::TraceScope trace("Physics.SoftBody.OutputSynchronization", Diagnostics::DiagnosticCategory::Physics);
        m_SoftBodyWorld.SynchronizeOutputs();
    }
    if (m_ContinuumWorld.GetParticipantCount() > 0)
    {
        Diagnostics::TraceScope trace("Physics.Continuum.OutputSynchronization", Diagnostics::DiagnosticCategory::Physics);
        m_ContinuumWorld.SynchronizeOutputs();
    }
}

AstroWorld& PhysicsSimulationWorld::GetAstroWorld()
{
    return m_AstroWorld;
}

const AstroWorld& PhysicsSimulationWorld::GetAstroWorld() const
{
    return m_AstroWorld;
}

PhysicsWorld& PhysicsSimulationWorld::GetRigidBodyWorld()
{
    return m_RigidBodyWorld;
}

const PhysicsWorld& PhysicsSimulationWorld::GetRigidBodyWorld() const
{
    return m_RigidBodyWorld;
}

ElectromagneticSystem& PhysicsSimulationWorld::GetElectromagneticSystem()
{
    return m_ElectromagneticSystem;
}

const ElectromagneticSystem& PhysicsSimulationWorld::GetElectromagneticSystem() const
{
    return m_ElectromagneticSystem;
}

FluidWorld& PhysicsSimulationWorld::GetFluidWorld()
{
    return m_FluidWorld;
}

const FluidWorld& PhysicsSimulationWorld::GetFluidWorld() const
{
    return m_FluidWorld;
}

SoftBodyWorld& PhysicsSimulationWorld::GetSoftBodyWorld()
{
    return m_SoftBodyWorld;
}

const SoftBodyWorld& PhysicsSimulationWorld::GetSoftBodyWorld() const
{
    return m_SoftBodyWorld;
}

continuum::ContinuumWorld& PhysicsSimulationWorld::GetContinuumWorld()
{
    return m_ContinuumWorld;
}

const continuum::ContinuumWorld& PhysicsSimulationWorld::GetContinuumWorld() const
{
    return m_ContinuumWorld;
}

void PhysicsSimulationWorld::SetGridThermalCoupling(std::shared_ptr<GridThermalCoupling> coupling)
{
    // Registry の非所有参照を解除してから、以前の格子の所有権を手放す。
    auto& registry = m_ThermalWorld.GetTemperatureFieldRegistry();
    if (m_GridThermalCoupling != nullptr && m_RegisteredGridTemperature)
    {
        registry.UnregisterField(m_GridThermalCoupling->GetEnvironmentField());
    }
    if (coupling != nullptr && coupling != m_GridThermalCoupling)
    {
        coupling->ResetScheduledClock();
    }
    m_GridThermalCoupling = std::move(coupling);
    m_RegisteredGridTemperature = m_IsGridThermalEnabled && m_GridThermalCoupling != nullptr &&
        registry.RegisterField(m_GridThermalCoupling->GetEnvironmentField());
}

bool PhysicsSimulationWorld::ConfigureGridThermalSchedule(bool isEnabled, std::uint32_t substeps)
{
    if (substeps == 0)
    {
        return false;
    }
    m_GridThermalSubsteps = substeps;
    if (m_IsGridThermalEnabled != isEnabled)
    {
        m_IsGridThermalEnabled = isEnabled;
        SetGridThermalCoupling(m_GridThermalCoupling);
    }
    return true;
}

std::optional<math::Vec3> PhysicsSimulationWorld::SampleGridThermalBuoyancy(const math::Vec3& position,
    const math::Vec3& gravity, double referenceTemperature, double expansionCoefficient) const
{
    if (m_IsGridThermalEnabled == false || m_GridThermalCoupling == nullptr)
    {
        return std::nullopt;
    }
    return m_GridThermalCoupling->SampleBuoyancyAcceleration(position, gravity, referenceTemperature, expansionCoefficient);
}

ThermalWorld& PhysicsSimulationWorld::GetThermalWorld()
{
    return m_ThermalWorld;
}

const ThermalWorld& PhysicsSimulationWorld::GetThermalWorld() const
{
    return m_ThermalWorld;
}

}
