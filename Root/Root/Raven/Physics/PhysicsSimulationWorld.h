#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "Raven/Physics/Astro/AstroWorld.h"
#include "Raven/Physics/ConservationObservationController.h"
#include "Raven/Physics/Continuum/ContinuumWorld.h"
#include "Raven/Physics/Coupling/FluidRigidBodyCoupling.h"
#include "Raven/Physics/Coupling/FluidStaticColliderCoupling.h"
#include "Raven/Physics/Electromagnetism/ElectromagneticSystem.h"
#include "Raven/Physics/Fluid/FluidCouplingBinding.h"
#include "Raven/Physics/Fluid/FluidSimulationParticipant.h"
#include "Raven/Physics/PhysicsWorld.h"
#include "Raven/Physics/SoftBody/SoftBodySimulationParticipant.h"
#include "Raven/Physics/Thermal/ThermalWorld.h"
#include "Raven/Scene/Entity.h"

namespace Raven
{
class Scene;

namespace ph
{
class PhysicsConservationMonitor;
class SoftBodySolver;
class SoftRigidBodyExchangeLog;
struct SoftRigidExchangeSample;
enum class SoftRigidExchangeOutcome;
class DipoleMagneticField;

// ============================================================================
// SoftBodyWorld
// ============================================================================
// SoftBody DomainをPhysicsSimulationWorld配下へ統合するための非所有Registryです。
// Solver参照はDebug/Coupling用、SimulationParticipant参照はFixed Step実行用として分離します。
// 所有権は従来どおりDeformer側に残し、MeshDeformationSystemが各frame先頭でRegistryを再構築します。
class SoftBodyWorld
{
public:
    bool RegisterSolver(SoftBodySolver& solver);
    bool UnregisterSolver(SoftBodySolver& solver);

    bool RegisterSimulationParticipant(SoftBodySimulationParticipant& participant);
    bool UnregisterSimulationParticipant(SoftBodySimulationParticipant& participant);

    // 互換入口です。単独Step時はSimulationと出力同期を連続実行します。
    void Step(float fixedDeltaTime);

    // Application frame内で複数Fixed Stepをcatch-upする場合、Simulationだけを繰り返し、
    // 最終Stateの出力同期を1回へ集約できるようPhaseを明示的に分離します。
    void StepSimulation(float fixedDeltaTime);
    void SynchronizeOutputs();

    void Clear();

    // Clear()した後の登録を、SceneのComponentから作ったものとして扱います。
    // MeshDeformationSystemだけが使います。巻き戻しは、この登録の値だけをComponentからたどって保存できます。
    void BeginSceneRegistration();
    bool IsRegisteredFromScene() const { return m_IsRegisteredFromScene; }

    bool ContainsSolver(const SoftBodySolver& solver) const;
    bool ContainsSimulationParticipant(const SoftBodySimulationParticipant& participant) const;

    std::size_t GetRegisteredSolverCount() const { return m_Solvers.size(); }
    std::size_t GetRegisteredSimulationParticipantCount() const { return m_SimulationParticipants.size(); }

    const std::vector<SoftBodySolver*>& GetRegisteredSolvers() const { return m_Solvers; }
    const std::vector<SoftBodySimulationParticipant*>& GetRegisteredSimulationParticipants() const
    {
        return m_SimulationParticipants;
    }

private:
    std::vector<SoftBodySolver*> m_Solvers;
    std::vector<SoftBodySimulationParticipant*> m_SimulationParticipants;
    bool m_IsRegisteredFromScene = false;
};

// ============================================================================
// Fluid Coupling Statistics Accumulator
// ============================================================================
// FluidWorldは同じCoupling SolverをBindingごとに設定し直して利用します。Solver単体の
// LastStatisticsはResolveSceneごとに初期化されるため、そのまま公開すると最後のBindingだけが
// 見えてしまいます。このAdapterは既存Solver APIを維持したまま、登録順の先頭Bindingを
// fixed-step境界として検出し、全Bindingの診断値を加算します。
class FluidStaticColliderCouplingAccumulator
{
public:
    explicit FluidStaticColliderCouplingAccumulator(const std::vector<FluidCouplingBinding*>& bindings)
        : m_Bindings(bindings)
    {
    }

    void SetSettings(const FluidStaticColliderCouplingSettings& settings) { m_Solver.SetSettings(settings); }
    void SetExchangeLog(FluidRigidBodyExchangeLog* pLog) { m_Solver.SetExchangeLog(pLog); }

    void ResolveScene(Scene& scene, std::vector<FluidParticle>& particles)
    {
        if (IsFirstEnabledBinding(particles) == true)
        {
            m_AggregatedStatistics = {};
        }

        m_Solver.ResolveScene(scene, particles);
        const FluidStaticColliderCouplingStatistics& statistics = m_Solver.GetLastStatistics();
        m_AggregatedStatistics.SupportedColliderCount += statistics.SupportedColliderCount;
        m_AggregatedStatistics.CandidatePairCount += statistics.CandidatePairCount;
        m_AggregatedStatistics.BroadPhaseRejectedPairCount += statistics.BroadPhaseRejectedPairCount;
        m_AggregatedStatistics.ResolvedContactCount += statistics.ResolvedContactCount;
    }

    const FluidStaticColliderCouplingStatistics& GetLastStatistics() const
    {
        if (HasEnabledBinding() == false)
        {
            static const FluidStaticColliderCouplingStatistics EmptyStatistics{};
            return EmptyStatistics;
        }
        return m_AggregatedStatistics;
    }

private:
    bool HasEnabledBinding() const
    {
        for (const FluidCouplingBinding* binding : m_Bindings)
        {
            if (binding != nullptr
                && binding->Particles != nullptr
                && binding->StaticColliderCouplingEnabled == true)
            {
                return true;
            }
        }
        return false;
    }

    bool IsFirstEnabledBinding(const std::vector<FluidParticle>& particles) const
    {
        for (const FluidCouplingBinding* binding : m_Bindings)
        {
            if (binding == nullptr
                || binding->Particles == nullptr
                || binding->StaticColliderCouplingEnabled == false)
            {
                continue;
            }
            return binding->Particles == &particles;
        }
        return false;
    }

private:
    const std::vector<FluidCouplingBinding*>& m_Bindings;
    FluidStaticColliderCoupling m_Solver{};
    FluidStaticColliderCouplingStatistics m_AggregatedStatistics{};
};

class FluidRigidBodyCouplingAccumulator
{
public:
    explicit FluidRigidBodyCouplingAccumulator(const std::vector<FluidCouplingBinding*>& bindings)
        : m_Bindings(bindings)
    {
    }

    void SetSettings(const FluidRigidBodyCouplingSettings& settings) { m_Solver.SetSettings(settings); }
    void SetExchangeLog(FluidRigidBodyExchangeLog* pLog) { m_Solver.SetExchangeLog(pLog); }

    void ResolveScene(Scene& scene, PhysicsWorld& physicsWorld, std::vector<FluidParticle>& particles,
        float fixedDeltaTime)
    {
        if (IsFirstEnabledBinding(particles) == true)
        {
            m_AggregatedStatistics = {};
        }

        m_Solver.ResolveScene(scene, physicsWorld, particles, fixedDeltaTime);
        const FluidRigidBodyCouplingStatistics& statistics = m_Solver.GetLastStatistics();
        m_AggregatedStatistics.DynamicBodyCount += statistics.DynamicBodyCount;
        m_AggregatedStatistics.CandidatePairCount += statistics.CandidatePairCount;
        m_AggregatedStatistics.BroadPhaseRejectedPairCount += statistics.BroadPhaseRejectedPairCount;
        m_AggregatedStatistics.ResolvedContactCount += statistics.ResolvedContactCount;
        m_AggregatedStatistics.AppliedImpulseCount += statistics.AppliedImpulseCount;
        m_AggregatedStatistics.AppliedDragImpulseCount += statistics.AppliedDragImpulseCount;
        m_AggregatedStatistics.AppliedPressureImpulseCount += statistics.AppliedPressureImpulseCount;
        m_AggregatedStatistics.AppliedBuoyancyImpulseCount += statistics.AppliedBuoyancyImpulseCount;
        m_AggregatedStatistics.TotalNormalImpulse += statistics.TotalNormalImpulse;
        m_AggregatedStatistics.TotalDragImpulse += statistics.TotalDragImpulse;
        m_AggregatedStatistics.TotalPressureImpulse += statistics.TotalPressureImpulse;
        m_AggregatedStatistics.TotalBuoyancyImpulse += statistics.TotalBuoyancyImpulse;
        m_AggregatedStatistics.TotalDisplacedFluidMass += statistics.TotalDisplacedFluidMass;
    }

    const FluidRigidBodyCouplingStatistics& GetLastStatistics() const
    {
        if (HasEnabledBinding() == false)
        {
            static const FluidRigidBodyCouplingStatistics EmptyStatistics{};
            return EmptyStatistics;
        }
        return m_AggregatedStatistics;
    }

private:
    bool HasEnabledBinding() const
    {
        for (const FluidCouplingBinding* binding : m_Bindings)
        {
            if (binding != nullptr
                && binding->Particles != nullptr
                && binding->RigidBodyCouplingEnabled == true)
            {
                return true;
            }
        }
        return false;
    }

    bool IsFirstEnabledBinding(const std::vector<FluidParticle>& particles) const
    {
        for (const FluidCouplingBinding* binding : m_Bindings)
        {
            if (binding == nullptr
                || binding->Particles == nullptr
                || binding->RigidBodyCouplingEnabled == false)
            {
                continue;
            }
            return binding->Particles == &particles;
        }
        return false;
    }

private:
    const std::vector<FluidCouplingBinding*>& m_Bindings;
    FluidRigidBodyCoupling m_Solver{};
    FluidRigidBodyCouplingStatistics m_AggregatedStatistics{};
};

// ============================================================================
// Fluid Coupling Measurement
// ============================================================================
// Render frameではなくFluid fixed-step境界でCoupling診断値を累積します。
// catch-upで1 frame中に複数Fixed Stepが実行された場合も、各Stepを1回ずつ正確に記録します。
struct FluidCouplingMeasurement
{
    float ElapsedFixedTime = 0.0f;
    uint64_t FixedStepCount = 0u;
    uint64_t ResolvedContactCount = 0u;
    uint64_t AppliedNormalImpulseCount = 0u;
    uint64_t AppliedDragImpulseCount = 0u;
    uint64_t AppliedPressureImpulseCount = 0u;
    uint64_t AppliedBuoyancyImpulseCount = 0u;
    float TotalNormalImpulse = 0.0f;
    float TotalDragImpulse = 0.0f;
    float TotalPressureImpulse = 0.0f;
    float TotalBuoyancyImpulse = 0.0f;
    float TotalDisplacedFluidMass = 0.0f;
};

// ============================================================================
// FluidWorld
// ============================================================================
// Fluid DomainをPhysicsSimulationWorld配下へ統合するための非所有Registryです。
// SPH / PBF / FLIPなど具体的なSolverやParticle所有権はParticipant側へ残し、
// WorldはFixed Step実行順序、Application frame末尾の出力同期、Scene/RigidBodyとの
// Coupling実装を所有します。
//
// Coupling BindingとParticle配列はいずれもParticipant側が所有し、FluidWorldは非所有参照だけを保持します。
// 登録中のBindingはFluidWorldより長く生存し、所有者は破棄前に必ずUnregisterする必要があります。
// この契約により登録後のCoupling設定変更を次のfixed-stepからそのまま反映できます。
class FluidWorld
{
public:
    FluidWorld()
        : m_StaticColliderCoupling(m_CouplingBindings)
        , m_RigidBodyCoupling(m_CouplingBindings)
    {
    }

    bool RegisterSimulationParticipant(FluidSimulationParticipant& participant);
    bool UnregisterSimulationParticipant(FluidSimulationParticipant& participant);

    // 同じParticle配列へCouplingを二重適用しないよう、Particle配列を一意キーとして管理します。
    // Binding自体はコピーせず非所有参照するため、登録後に変更した設定は次のfixed-stepで使用されます。
    bool RegisterCouplingBinding(FluidCouplingBinding& binding);
    bool UnregisterCouplingBinding(std::vector<FluidParticle>& particles);

    // 単独利用向けの互換入口です。Simulation後に出力同期まで完了します。
    // Sceneを持たないため、この入口ではCouplingを実行しません。
    void Step(float fixedDeltaTime);

    // Scene統合時の正式入口です。Participant Simulation後、同じFixed Step内で
    // Static Collider -> Dynamic RigidBodyの順にCouplingを解決します。
    void StepSimulation(Scene& scene, PhysicsWorld& physicsWorld, float fixedDeltaTime);

    // Physics単体TestなどSceneを持たない利用向けにSimulationだけを進めます。
    void StepSimulation(float fixedDeltaTime);
    void SynchronizeOutputs();

    void Clear();

    bool ContainsSimulationParticipant(const FluidSimulationParticipant& participant) const;
    bool ContainsCouplingBinding(const std::vector<FluidParticle>& particles) const;

    std::size_t GetRegisteredSimulationParticipantCount() const
    {
        return m_SimulationParticipants.size();
    }

    std::size_t GetCouplingBindingCount() const
    {
        return m_CouplingBindings.size();
    }

    const std::vector<FluidSimulationParticipant*>& GetRegisteredSimulationParticipants() const
    {
        return m_SimulationParticipants;
    }

    const std::vector<FluidCouplingBinding*>& GetCouplingBindings() const
    {
        return m_CouplingBindings;
    }

    // 直近のFluid fixed-stepで有効な全Bindingに対して発生したCoupling診断値の合計です。
    const FluidStaticColliderCouplingStatistics& GetLastStaticColliderCouplingStatistics() const
    {
        return m_StaticColliderCoupling.GetLastStatistics();
    }

    const FluidRigidBodyCouplingStatistics& GetLastRigidBodyCouplingStatistics() const
    {
        return m_RigidBodyCoupling.GetLastStatistics();
    }

    // Measurementの開始・停止は累積値を保持したまま切り替えます。
    // Resetは計測状態を変更せず、同じPreset条件で再計測できるよう累積値だけを初期化します。
    void SetCouplingMeasurementEnabled(bool enabled) { m_CouplingMeasurementEnabled = enabled; }
    bool IsCouplingMeasurementEnabled() const { return m_CouplingMeasurementEnabled; }
    void ResetCouplingMeasurement() { m_CouplingMeasurement = {}; }

    const FluidCouplingMeasurement& GetCouplingMeasurement() const
    {
        return m_CouplingMeasurement;
    }

    // 全Bindingの交換をfixed stepごとに記録する。非所有なので、Logの破棄前にnullptrを設定する。
    void SetExchangeLog(FluidRigidBodyExchangeLog* pLog);
    FluidRigidBodyExchangeLog* GetExchangeLog() const { return m_pExchangeLog; }

private:
    // Participantの数値計算が確定したParticle状態へCouplingを適用します。
    // Domain間依存をDebug/Application Layerへ戻さず、Fluid fixed-step境界へ閉じ込めます。
    void ResolveCouplings(Scene& scene, PhysicsWorld& physicsWorld, float fixedDeltaTime);

    // ResolveCouplings()で確定したWorld集約Statisticsを1 fixed-stepにつき1回だけ記録します。
    // Binding数やApplication render frame数に依存させないことで、catch-up時も測定漏れを防ぎます。
    void AccumulateCouplingMeasurement(float fixedDeltaTime);

private:
    std::vector<FluidSimulationParticipant*> m_SimulationParticipants;
    std::vector<FluidCouplingBinding*> m_CouplingBindings;

    // Coupling SolverはFluidWorldが所有します。
    // Bindingごとの設定をResolve直前に反映し、Participant固有のParticle Radius等を維持します。
    FluidStaticColliderCouplingAccumulator m_StaticColliderCoupling;
    FluidRigidBodyCouplingAccumulator m_RigidBodyCoupling;

    FluidRigidBodyExchangeLog* m_pExchangeLog = nullptr;
    FluidCouplingMeasurement m_CouplingMeasurement{};
    bool m_CouplingMeasurementEnabled = true;
};

// ============================================================================
// RigidSoftSphereColliderBinding
// ============================================================================
// RigidBody側のSphere ColliderをSoftBody SolverのSphere Colliderへ同期するための非所有Bindingです。
// SourceRigidEntityはWorld-space Colliderの正規データ、TargetSoftBodyEntityはSolver local-spaceを
// 定義するTransform、TargetSolver/TargetColliderIndexは同期先を表します。
//
// TargetSolver + TargetColliderIndexはBinding Registry内で一意な同期先です。1つのSoft Colliderへ
// 複数Rigid Sourceを割り当てると、Collider状態の上書き順が不定になり、同じSoft反作用を複数Rigidへ
// 返してしまうため、PhysicsSimulationWorldは同一同期先への2件目の登録を拒否します。
//
// Soft -> Rigid反作用も同じ接触Pairに属するため、このBindingへ設定を集約します。
// ReactionImpulseScaleはSoftBody local-spaceで得た反作用をworld-spaceへ変換した後に掛ける係数です。
// 現段階ではRigid/Softの質量単位系が完全統一されていないため、Demo側で校正値を指定できます。
// MaximumReactionImpulseが0以下ならClampしません。
//
// Solverの所有権はDeformer側、Entityの所有権はScene側に残します。PhysicsSimulationWorldは
// Fixed Step境界で両Domainを接続する情報だけを保持し、Renderer/具体的なCloth型へ依存しません。
struct RigidSoftSphereColliderBinding
{
    EntityHandle SourceRigidEntity{};
    EntityHandle TargetSoftBodyEntity{};
    SoftBodySolver* TargetSolver = nullptr;
    uint32_t TargetColliderIndex = 0u;

    bool ReactionEnabled = false;
    float ReactionImpulseScale = 1.0f;
    float MaximumReactionImpulse = 0.0f;
};

// ============================================================================
// CelestialDipoleMagneticFieldBinding
// ============================================================================
// Scene EntityのTransformを外部所有DipoleMagneticFieldへfixed-stepごとに同期するBindingです。
// LocalDipoleMomentはEntity local-spaceの磁気双極子モーメントで、Scaleは物理量へ適用しません。
// FieldはElectromagneticSystemと同様に非所有であり、破棄前にBinding登録解除が必要です。
struct CelestialDipoleMagneticFieldBinding
{
    EntityHandle SourceEntity{};
    DipoleMagneticField* TargetField = nullptr;
    math::Vec3 LocalDipoleMoment{};
};

// ============================================================================
// PhysicsSimulationWorld
// ============================================================================
// Raven全体のPhysics Domainを統括する上位Worldです。
// Electromagnetism / Rigid Body / Fluid / Soft Body / ThermalのFixed Step順序をここへ集約し、
// 後続のCoupling実装でもScene/Game/RendererへDomain間依存を漏らさない構造を維持します。
class GridThermalCoupling;

class PhysicsSimulationWorld
{
public:
    // 単発実行向けの互換入口です。Simulation後に出力同期まで完了します。
    void Step(Scene& scene, float fixedDeltaTime);

    // Sceneのcatch-up loopから使用するSimulation専用入口です。
    void StepSimulation(Scene& scene, float fixedDeltaTime);

    // runIdは呼び出し側がWorldの実行ごとに発行する非ゼロID。単一剛体の読み取り専用観測。
    bool EnableRigidBodyObservation(const Scene& scene, Entity target, std::uint64_t runId,
        conservation::ConservationVector3 origin = {});
    void DisableRigidBodyObservation();
    // age=0が最新。対象の破棄・Scene終了後は以前の世代の履歴を返さない。
    std::optional<WorldObservationInterval> GetRigidBodyObservation(const Scene& scene, std::size_t age = 0) const;
    WorldObservationStatistics GetRigidBodyObservationStatistics(const Scene& scene) const;
    // 選択した所有者の収支をstepの前後で評価する。非所有なので、監視の破棄前にnullptrを設定する。
    // このWorldを所有するSceneを進めるstepだけが対象。step中に外した場合、そのstepは評価しない。
    void SetConservationMonitor(PhysicsConservationMonitor* pMonitor);
    PhysicsConservationMonitor* GetConservationMonitor() const { return m_pConservationMonitor; }
    void SynchronizeOutputs();
    std::uint64_t GetSimulationTick() const noexcept { return m_SimulationTick; }

    // Rigid -> Soft Sphere Collider同期Bindingを登録します。
    // TargetSolver + TargetColliderIndexを一意な同期先として扱い、同一Soft Colliderへ
    // 2件目のBindingを登録しようとした場合はfalseを返して既存Bindingを維持します。
    bool RegisterRigidSoftSphereColliderBinding(const RigidSoftSphereColliderBinding& binding);
    bool UnregisterRigidSoftSphereColliderBinding(
        SoftBodySolver& targetSolver,
        uint32_t targetColliderIndex);
    void ClearRigidSoftSphereColliderBindings();
    // Soft Bodyの反作用を返すfixed stepごとに、全Bindingの交換を記録する。非所有なので、Logの破棄前にnullptrを設定する。
    // Soft側を計測するには、各SolverのSetSphereExchangeMeasurementEnabledも必要。
    void SetSoftRigidBodyExchangeLog(SoftRigidBodyExchangeLog* pLog);
    SoftRigidBodyExchangeLog* GetSoftRigidBodyExchangeLog() const { return m_pSoftRigidExchangeLog; }

    // 天体Entityの位置・姿勢をDipole Magnetic Fieldへ同期する非所有Bindingです。
    // 1つのFieldへ複数Entityから書き込む曖昧さを避けるためTargetFieldを一意キーにします。
    bool RegisterCelestialDipoleMagneticFieldBinding(
        const CelestialDipoleMagneticFieldBinding& binding);
    bool UnregisterCelestialDipoleMagneticFieldBinding(DipoleMagneticField& targetField);
    void ClearCelestialDipoleMagneticFieldBindings();

    std::size_t GetCelestialDipoleMagneticFieldBindingCount() const
    {
        return m_CelestialDipoleMagneticFieldBindings.size();
    }

    std::size_t GetRigidSoftSphereColliderBindingCount() const
    {
        return m_RigidSoftSphereColliderBindings.size();
    }

    AstroWorld& GetAstroWorld();
    const AstroWorld& GetAstroWorld() const;

    PhysicsWorld& GetRigidBodyWorld();
    const PhysicsWorld& GetRigidBodyWorld() const;

    ElectromagneticSystem& GetElectromagneticSystem();
    const ElectromagneticSystem& GetElectromagneticSystem() const;

    FluidWorld& GetFluidWorld();
    const FluidWorld& GetFluidWorld() const;

    SoftBodyWorld& GetSoftBodyWorld();
    const SoftBodyWorld& GetSoftBodyWorld() const;

    // 線形動的 FEM の参加者。登録した場合だけ動き、他の Domain とは力をやり取りしない。
    continuum::ContinuumWorld& GetContinuumWorld();
    const continuum::ContinuumWorld& GetContinuumWorld() const;

    void SetGridThermalCoupling(std::shared_ptr<GridThermalCoupling> coupling);
    bool ConfigureGridThermalSchedule(bool isEnabled, std::uint32_t substeps);
    // 流体側は呼び出し時点で確定済みの温度を読む。熱更新は Fluid Step の後に行う。
    std::optional<math::Vec3> SampleGridThermalBuoyancy(const math::Vec3& position, const math::Vec3& gravity,
        double referenceTemperature, double expansionCoefficient) const;

    ThermalWorld& GetThermalWorld();
    const ThermalWorld& GetThermalWorld() const;

private:
    friend class PhysicsWorldState;

    // Rigid Body Stepで確定した最新Transform/ColliderをSoftBody local-spaceへ変換します。
    // SoftBody Step直前に呼ぶことで、同じFixed Step内で最新Rigid状態をCollision Constraintへ渡します。
    // Electromagnetic force評価前にEntity TransformをDipole Fieldへ反映します。
    void SynchronizeCelestialDipoleMagneticFields(Scene& scene);

    void SynchronizeRigidBodyCollidersToSoftBody(Scene& scene);

    // SoftBody Stepで生成されたTransientなSphere反作用をworld-spaceへ変換し、
    // 対応するDynamic RigidBodyへImpulseとして返します。
    // catch-up中も各Soft Step直後に適用するため、次のRigid substepから反作用を利用できます。
    void ApplySoftBodyReactionsToRigidBodies(Scene& scene);

private:
    // pSampleは記録しない場合にnullptr。計算と適用順は記録の有無によらない。
    SoftRigidExchangeOutcome ApplySoftBodyReaction(
        Scene& scene, const RigidSoftSphereColliderBinding& binding, SoftRigidExchangeSample* pSample);

    // Astro Solver設定と外部Electric Field Registry / Coulomb設定をfixed-step間で保持します。
    // 登録Fieldは非所有参照のため、所有側はField破棄前に登録解除する必要があります。
    AstroWorld m_AstroWorld;
    ElectromagneticSystem m_ElectromagneticSystem;
    PhysicsWorld m_RigidBodyWorld;
    FluidWorld m_FluidWorld;
    SoftBodyWorld m_SoftBodyWorld;
    continuum::ContinuumWorld m_ContinuumWorld;
    std::shared_ptr<GridThermalCoupling> m_GridThermalCoupling;
    bool m_RegisteredGridTemperature = false;
    bool m_IsGridThermalEnabled = true;
    std::uint32_t m_GridThermalSubsteps = 1;
    std::optional<ConservationObservationController> m_Observation;
    std::uint64_t m_ObservationEpoch = 0;
    PhysicsConservationMonitor* m_pConservationMonitor = nullptr;
    std::uint64_t m_SimulationTick = 0;
    double m_SimulationTimeSeconds = 0.0;
    ThermalWorld m_ThermalWorld;
    std::vector<RigidSoftSphereColliderBinding> m_RigidSoftSphereColliderBindings;
    SoftRigidBodyExchangeLog* m_pSoftRigidExchangeLog = nullptr;
    std::vector<CelestialDipoleMagneticFieldBinding> m_CelestialDipoleMagneticFieldBindings;
};

} // namespace ph
} // namespace Raven
