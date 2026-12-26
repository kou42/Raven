#pragma once

#include "Raven/Physics/Conservation/Balance/ConservationLedger.h"
#include "Raven/Physics/Conservation/Observation/ConservationCollector.h"
#include "Raven/Physics/Coupling/FluidRigidBodyExchange.h"
#include "Raven/Physics/Coupling/SoftRigidBodyExchange.h"
#include "Raven/Physics/Coupling/ThermalExchange.h"
#include "Raven/Physics/RigidBodyConservation.h"
#include "Raven/Physics/SoftBody/SoftBodyConservation.h"
#include "Raven/Scene/Entity.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace Raven
{
class Scene;
}

namespace Raven::ph
{
class GridTemperatureField;
class PhysicsSimulationWorld;

enum class MonitorDomain
{
    System, // 選択した全所有者の合計。
    RigidBody,
    Fluid,
    SoftBody,
    ThermalBody,
    ThermalGrid,
    Electromagnetism,
    Astro,
    Continuum
};

// 重力、減衰、固定物の拘束、荷重など、交換の記録に現れない入力の有無。
// Worldからは確認できないため利用者が宣言する。宣言がなければ収支を評価しない。
enum class MonitorExternalInput { Unmeasured, None };

enum class MonitorReason
{
    None,
    InvalidDeltaTime,
    InputTransform,
    OutputTransform,
    InterruptedStep,
    CapacityExceeded,
    MissingOwner,
    ObservationFailed,
    UnmeasuredInput,
    UnrecordedContact, // 剛体同士の接触とJointの力積は記録されない。
    ExchangeLogInUse,
    ExchangeIncomplete,
    IncompatibleEvaluation,
    ModelNotCovered // 一部の項だけを観測しており、収支の対象にしない。
};

struct ConservationMonitorSettings
{
    std::uint64_t m_RunId = 1; // World実行ごとの非ゼロID。
    std::uint32_t m_SamplingInterval = 100; // 1なら毎step。最初の採取は有効化した直後のstep。
    conservation::ConservationVector3 m_Origin;
    std::size_t m_MaximumContributions = 4096 * 4; // 1つの対象が使う寄与数。粒子は1個につき4件。
    std::size_t m_FluidExchanges = 1024;
    std::size_t m_SoftExchanges = 64;
    std::size_t m_ThermalExchanges = 256;
    std::size_t m_HistoryCapacity = 8;
};

struct RigidBodyMonitorSource
{
    EntityHandle m_Entity{};
    MonitorExternalInput m_ExternalInput = MonitorExternalInput::Unmeasured;
};

struct FluidMonitorSource
{
    const std::vector<FluidParticle>* m_pParticles = nullptr;
    MonitorExternalInput m_ExternalInput = MonitorExternalInput::Unmeasured;
};

// 交換を測るには、SolverのSetSphereExchangeMeasurementEnabledを利用者が有効にする。
struct SoftBodyMonitorSource
{
    const SoftBodySolver* m_pSolver = nullptr;
    EntityHandle m_Entity{}; // 座標系を持つEntity。登録時から動いた場合は評価しない。
    SoftBodyFrame m_Frame;
    std::vector<std::optional<double>> m_Masses;
    MonitorExternalInput m_ExternalInput = MonitorExternalInput::Unmeasured;
};

// 熱の記録は、利用者がThermalWorldとGridThermalCouplingへ設定したものを読む。監視からは設定を変えない。
struct ThermalBodyMonitorSource
{
    EntityHandle m_Entity{};
    MonitorExternalInput m_ExternalInput = MonitorExternalInput::Unmeasured;
};

struct ThermalGridMonitorSource
{
    const GridTemperatureField* m_pField = nullptr;
    double m_VolumetricHeatCapacity = 0.0; // Fieldの作成時と同じ値 [J/(m³ K)]。
    MonitorExternalInput m_ExternalInput = MonitorExternalInput::Unmeasured;
};

// 交換の記録を持たないDomain用。借用先は登録を外すまで有効であること。
struct ObservationMonitorSource
{
    using Observe = std::function<conservation::ConservationSnapshot(
        const conservation::ConservationObservationStamp&, conservation::ConservationCollector&)>;

    MonitorDomain m_Domain = MonitorDomain::Continuum;
    Observe m_Observe;
    // 収支を判定する量。ほかの観測値は表示だけに使う。
    std::vector<conservation::ConservedQuantity> m_Judged;
    conservation::ConservationTolerance m_Tolerance{1e-12, 1e-12};
    MonitorExternalInput m_ExternalInput = MonitorExternalInput::Unmeasured;
};

struct ConservationMonitorRow
{
    MonitorDomain m_Domain = MonitorDomain::System;
    std::uint64_t m_OwnerId = 0; // Systemでは0。
    conservation::ConservedQuantity m_Quantity = conservation::ConservedQuantity::Mass;
    conservation::EnergyTerm m_Term = conservation::EnergyTerm::Total;
    bool m_IsJudged = false;
    std::optional<conservation::ObservationValue> m_Before;
    std::optional<conservation::ObservationValue> m_After;
    std::optional<conservation::ObservationValue> m_Net;
    std::optional<double> m_Norm;
    std::optional<double> m_Threshold;
    conservation::Coverage m_Coverage = conservation::Coverage::Missing;
    conservation::ConservationValidity m_Validity = conservation::ConservationValidity::Missing;
    conservation::ConservationVerdict m_Verdict = conservation::ConservationVerdict::NotEvaluated;
    MonitorReason m_Reason = MonitorReason::None;
};

struct ConservationMonitorReport
{
    conservation::ConservationObservationStamp m_Before;
    conservation::ConservationObservationStamp m_After;
    // stepが完了しなかった理由。None以外では行を持たない。
    MonitorReason m_Reason = MonitorReason::None;
    // 判定対象の行がすべて合格した場合だけPass。1行でも未評価ならNotEvaluated（Failを優先する）。
    conservation::ConservationVerdict m_Verdict = conservation::ConservationVerdict::NotEvaluated;
    std::size_t m_LedgerRecords = 0;
    std::size_t m_DroppedExchanges = 0;
    std::vector<ConservationMonitorRow> m_Rows;
};

struct ConservationMonitorStatistics
{
    std::uint64_t m_Steps = 0;
    std::uint64_t m_Samples = 0;
    std::uint64_t m_Discarded = 0;
};

// 選択した所有者の収支を、採取するstepの直前と直後だけで評価する読み取り専用の監視。
// 利用者が所有し、Worldは非所有で参照する。破棄前にSetConservationMonitor(nullptr)で外す。
// 採取しないstepをまたぐ収支は評価しない。GPU上の状態は対象外で、読戻しも行わない。
class PhysicsConservationMonitor
{
public:
    explicit PhysicsConservationMonitor(const ConservationMonitorSettings& settings);
    PhysicsConservationMonitor(const PhysicsConservationMonitor&) = delete;
    PhysicsConservationMonitor& operator=(const PhysicsConservationMonitor&) = delete;

    // 登録した所有者のIDを返す。無効な入力、同じ対象の重複、step実行中の登録はnullopt。
    // 対象が変わるため、登録とClearは履歴を破棄して新しいepochを始める。
    std::optional<std::uint64_t> AddRigidBody(const RigidBodyMonitorSource& source);
    std::optional<std::uint64_t> AddFluid(const FluidMonitorSource& source);
    std::optional<std::uint64_t> AddSoftBody(const Scene& scene, const SoftBodyMonitorSource& source);
    std::optional<std::uint64_t> AddThermalBody(const ThermalBodyMonitorSource& source);
    std::optional<std::uint64_t> AddThermalGrid(const ThermalGridMonitorSource& source);
    std::optional<std::uint64_t> AddObservation(const ObservationMonitorSource& source);
    void SetThermalLogs(const ThermalBodyExchangeLog* pBodies, const GridThermalExchangeLog* pGrid);
    bool Clear();

    // age=0が最新。登録したEntityが破棄されていれば、以前の世代の結果を返さない。
    // 次の採取または登録の変更まで有効。
    const ConservationMonitorReport* GetReport(const Scene& scene, std::size_t age = 0) const;
    const ConservationMonitorStatistics& GetStatistics() const;
    const ConservationMonitorSettings& GetSettings() const;

private:
    friend class PhysicsSimulationWorld;

    struct Source
    {
        MonitorDomain m_Domain = MonitorDomain::System;
        std::uint64_t m_OwnerId = 0;
        MonitorExternalInput m_ExternalInput = MonitorExternalInput::Unmeasured;
        conservation::ConservationTolerance m_Tolerance{};
        EntityHandle m_Entity{};
        const std::vector<FluidParticle>* m_pParticles = nullptr;
        const SoftBodySolver* m_pSolver = nullptr;
        SoftBodyFrame m_Frame;
        math::Vec3 m_FramePosition{};
        math::Vec3 m_FrameRotation{};
        std::vector<std::optional<double>> m_Masses;
        const GridTemperatureField* m_pField = nullptr;
        double m_VolumetricHeatCapacity = 0.0;
        ObservationMonitorSource::Observe m_Observe;
        std::vector<conservation::ConservedQuantity> m_Judged;

        conservation::ConservationSnapshot m_Before;
        conservation::ConservationSnapshot m_After;
        // 相殺を含む合計に対する許容値の尺度。質点ごとの大きさの和。
        double m_LinearScale = 0.0;
        double m_AngularScale = 0.0;
        double m_HeatScale = 0.0;
        MonitorReason m_Reason = MonitorReason::None;
        MonitorReason m_ContactReason = MonitorReason::None;
    };

    struct SelectedBody
    {
        std::uint64_t m_EntityValue = 0;
        std::size_t m_SourceIndex = 0;
    };

    // Worldだけが呼ぶ。採取対象のstepでなければBeginStepはfalseを返す。
    bool BeginStep(Scene& scene, PhysicsSimulationWorld& world, std::uint64_t tick, double seconds);
    void FinishStep(Scene& scene, PhysicsSimulationWorld& world, std::uint64_t tick, double seconds,
        bool isTransformValid);
    void RejectInput(MonitorReason reason);
    void AbortStep(PhysicsSimulationWorld& world);

    std::optional<std::uint64_t> Add(Source source);
    void StartEpoch();
    void DetachLogs(PhysicsSimulationWorld& world);
    conservation::ConservationObservationStamp MakeStamp(std::uint64_t tick, double seconds,
        conservation::ObservationPhase phase) const;
    conservation::ConservationSnapshot Observe(Scene& scene, Source& source,
        const conservation::ConservationObservationStamp& stamp);
    void CheckInterval(Source& source) const;
    void FindUnrecordedContacts(const Scene& scene);
    void AddUnrecordedContact(EntityHandle a, EntityHandle b);
    void RecordExchanges(const Scene& scene);
    MonitorReason GetExchangeReason(bool isThermal) const;
    // 所有者ごとの観測値を合計する。熱はThermal項だけをEnergyとして扱う。
    conservation::ConservationSnapshot Combine(std::span<const Source> sources, bool isThermal, bool isBefore);
    conservation::ConservationTolerance GetTolerance(const Source& source) const;
    void EvaluateSystem(bool isThermal, ConservationMonitorReport& report);
    void EvaluateExchangeSource(const Source& source, ConservationMonitorReport& report);
    void EvaluateObservationSource(const Source& source, ConservationMonitorReport& report) const;
    ConservationMonitorReport& NextReport();

    ConservationMonitorSettings m_Settings;
    conservation::ConservationCollector m_Collector;
    conservation::ConservationLedger m_Ledger;
    FluidRigidBodyExchangeLog m_FluidLog;
    SoftRigidBodyExchangeLog m_SoftLog;
    const ThermalBodyExchangeLog* m_pThermalLog = nullptr;
    const GridThermalExchangeLog* m_pGridLog = nullptr;

    std::vector<Source> m_Sources;
    std::vector<ConservationMonitorReport> m_History;
    std::size_t m_Next = 0;
    std::size_t m_Count = 0;
    ConservationMonitorStatistics m_Statistics;
    std::uint64_t m_Epoch = 1;
    std::uint64_t m_IntervalId = 0;
    std::uint32_t m_StepsUntilSample = 0;

    // 採取中のstepだけが使う。
    bool m_IsPending = false;
    bool m_HasAttachedLogs = false;
    conservation::ConservationObservationStamp m_Before;
    conservation::ConservationObservationStamp m_After;
    std::uint64_t m_ThermalStep = 0;
    std::uint64_t m_GridStep = 0;
    ExchangeReportError m_MomentumError = ExchangeReportError::None;
    ExchangeReportError m_ThermalError = ExchangeReportError::None;
    std::vector<conservation::LedgerOwner> m_LedgerOwners;
    std::vector<FluidExchangeOwner> m_FluidOwners;
    std::vector<SoftExchangeOwner> m_SoftOwners;
    std::vector<RigidBodyExchangeOwner> m_RigidOwners;
    std::vector<ThermalBodyExchangeOwner> m_ThermalOwners;
    std::vector<SelectedBody> m_SelectedBodies; // Entityの順。
    bool m_HasExternalContact = false;
    std::vector<conservation::ExpectedContribution> m_Expected;
    std::vector<conservation::ConservationContribution> m_Contributions;
};
}
