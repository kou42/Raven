#pragma once

#include "Raven/Physics/Conservation/Balance/ConservationBudget.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace Raven::ph::conservation
{
// Ownerは選択した系の内部。それ以外は系の外部で、外部側の変化量は測定対象にしない。
enum class EndpointKind { Owner, Reservoir, Source, Sink };

// Partialは予定の一部だけが適用され、実受理量が判明している状態。量が不明ならMissingとする。
enum class EndpointStatus { Missing, Applied, Partial, Rejected };

enum class LedgerError
{
    None,
    InvalidState,
    InvalidInterval,
    IdentifierReused,
    CapacityExceeded,
    InvalidRecord,
    IncompatibleRecord,
    InvalidValue,
    Duplicate,
    Conflict,
    InvalidCompletion
};

// 一つの適用処理を識別する。運動量と角運動量のように複数の量を持つ処理は、量ごとに同じキーで記録する。
struct ExchangeKey
{
    std::uint64_t m_RunId = 0;
    std::uint64_t m_Epoch = 0;
    std::uint64_t m_IntervalId = 0;
    std::uint64_t m_ProducerId = 0;
    std::uint64_t m_ProducerGeneration = 0;
    std::uint64_t m_Substep = 0; // 0から始まる区間内の番号。
    std::uint64_t m_Sequence = 0; // 0から始まるsubstep内の番号。
};

struct ExchangeEndpoint
{
    EndpointKind m_Kind = EndpointKind::Owner;
    std::uint64_t m_Id = 0; // Ownerは所有者ID、外部はreservoir等のID。
    std::uint64_t m_Generation = 0; // Ownerだけが使用する。
    EndpointStatus m_Status = EndpointStatus::Missing;

    // この端点が実際に受け取った符号付き変化量。反対側の値や予定量から補わない。
    ConservationMeasurement<ObservationValue> m_Actual;

    // 診断用の参考値。集計には使用しない。
    std::optional<ObservationValue> m_Intended;
};

struct ExchangeRecord
{
    ExchangeKey m_Key;
    ConservationObservationStamp m_Before;
    ConservationObservationStamp m_After;
    ConservedQuantity m_Quantity = ConservedQuantity::Mass;
    std::uint64_t m_DefinitionId = 0;
    ExchangeEndpoint m_A;
    ExchangeEndpoint m_B;
};

struct LedgerOwner
{
    std::uint64_t m_OwnerId = 0;
    std::uint64_t m_Generation = 0;
};

// 交換を報告すべき処理を量ごとに宣言する。宣言のない量は、記録がなくても既知ゼロとは扱わない。
struct ExpectedProducer
{
    std::uint64_t m_ProducerId = 0;
    std::uint64_t m_Generation = 0;
    std::uint64_t m_Substeps = 1;
    ConservedQuantity m_Quantity = ConservedQuantity::Mass;
    std::uint64_t m_DefinitionId = 0;
};

struct LedgerInterval
{
    ConservationObservationStamp m_Before;
    ConservationObservationStamp m_After;
    std::uint64_t m_IntervalId = 0; // 同じrunとepochの中で増加する非ゼロID。
    std::uint64_t m_MembershipGeneration = 0;
};

// 完了したsubstepでは、記録がないことも「交換なし」というproducerの報告として扱う。
struct ProducerCompletion
{
    std::uint64_t m_ProducerId = 0;
    std::uint64_t m_Generation = 0;
    std::uint64_t m_CompletedSubsteps = 0;
};

struct LedgerCapacity
{
    std::size_t m_Records = 0;
    std::size_t m_Owners = 0;
    std::size_t m_Producers = 0;
};

// 各測定値のValidityは評価可否を示す。Valid以外でも、値には判明している実適用分の合計を残す。
struct LedgerQuantity
{
    std::uint64_t m_DefinitionId = 0;
    std::size_t m_Records = 0;
    Coverage m_Coverage = Coverage::Missing;
    LedgerError m_Error = LedgerError::None;

    // 両端が判明した内部交換の (A + B) の和。
    ConservationMeasurement<ObservationValue> m_InternalImbalance;
    // 交換ごとの不一致の大きさの和。別々の交換の誤差が打ち消し合っても残る。
    double m_InternalMismatch = 0.0;
    double m_InternalGross = 0.0;

    ConservationMeasurement<ObservationValue> m_ExternalNet;
    ConservationMeasurement<ObservationValue> m_In;
    ConservationMeasurement<ObservationValue> m_Source;
    ConservationMeasurement<ObservationValue> m_Out;
    ConservationMeasurement<ObservationValue> m_Sink;
    double m_ExternalGross = 0.0;
};

struct LedgerOwnerTotal
{
    std::uint64_t m_OwnerId = 0;
    ConservedQuantity m_Quantity = ConservedQuantity::Mass;
    ConservationMeasurement<ObservationValue> m_Actual;
};

// 固定区間に実際に適用された交換の記録。物理状態の変更や巻き戻しは行わない。
// 記録領域は構築時に確保する。同時実行ではインスタンスを分ける。
class ConservationLedger
{
public:
    explicit ConservationLedger(LedgerCapacity capacity);

    // 失敗時は直前の状態を変更しない。Openの区間はSealかResetで終えてから次を開始する。
    LedgerError BeginInterval(const LedgerInterval& interval, std::span<const LedgerOwner> owners,
        std::span<const ExpectedProducer> producers);

    // 拒否した記録は合計へ加えない。この区間の交換が失われた可能性があれば、対象量を評価不可にする。
    LedgerError RecordActual(const ExchangeRecord& record);

    LedgerError SealInterval(std::span<const ProducerCompletion> completions);

    // 記録を破棄する。使用済みの区間IDは保持し、同じ区間の再開を防ぐ。
    void Reset();

    bool IsSealed() const;
    std::size_t GetRecordCount() const;
    std::size_t GetRejectedCount() const;

    // 以下は確定後だけ値を返す。ポインタは次のBeginIntervalの成功またはResetまで有効。
    const LedgerQuantity* Find(ConservedQuantity quantity) const;
    // 記録のない所有者と量の組はnullptrを返す。
    const LedgerOwnerTotal* FindOwner(std::uint64_t ownerId, ConservedQuantity quantity) const;
    std::optional<BudgetExchange> MakeBudgetExchange(ConservedQuantity quantity) const;

private:
    enum class State { Idle, Open, Sealed };

    struct OwnerEntry
    {
        std::uint64_t m_OwnerId;
        ConservedQuantity m_Quantity;
        std::size_t m_Order;
        const ExchangeEndpoint* m_pEndpoint;
    };

    LedgerError ValidateRecord(const ExchangeRecord& record) const;
    LedgerError Reject(const ExchangeRecord& record, LedgerError error, ConservationValidity validity);
    void Fail(ConservedQuantity quantity, LedgerError error, ConservationValidity validity);
    void AggregateQuantity(ConservedQuantity quantity);
    void AggregateOwners();

    template <typename TSelector>
    ConservationMeasurement<ObservationValue> Sum(ConservedQuantity quantity, TSelector selector);
    ConservationMeasurement<ObservationValue> SumWorkspace(ConservedQuantity quantity);
    void ClearWorkspace();
    void AddToWorkspace(ConservationVector3 value);

    LedgerCapacity m_Capacity;
    State m_State = State::Idle;
    LedgerInterval m_Interval;
    std::vector<LedgerOwner> m_Owners;
    std::vector<ExpectedProducer> m_Producers;
    std::vector<ExchangeRecord> m_Records;
    std::vector<std::size_t> m_Order; // 量とキーの順。集計を記録順に依存させない。
    std::vector<OwnerEntry> m_OwnerEntries;
    std::vector<LedgerOwnerTotal> m_OwnerTotals;
    std::vector<double> m_X;
    std::vector<double> m_Y;
    std::vector<double> m_Z;
    std::array<LedgerQuantity, 5> m_Quantities;
    std::array<ConservationValidity, 5> m_Failures{};
    std::array<bool, 5> m_HasCompleteProducers{};
    std::size_t m_Rejected = 0;
};

struct LedgerEvaluation
{
    ConservationVerdict m_Internal = ConservationVerdict::NotEvaluated;
    ConservationValidity m_InternalValidity = ConservationValidity::Missing;
    std::optional<double> m_InternalThreshold;
    BudgetResult m_Budget;
    // 内部交換とBudgetの両方が合格した場合だけPass。どちらかが未評価ならNotEvaluated。
    ConservationVerdict m_Overall = ConservationVerdict::NotEvaluated;
};

LedgerEvaluation EvaluateLedger(const ConservationLedger& ledger, ConservedQuantity quantity,
    const ConservationSnapshot& before, const ConservationSnapshot& after,
    double referenceScale, ConservationTolerance tolerance);

// 作用点ごとに (point - origin) x impulse + 純角力積 を求める。平均作用点を使うと純偶力が失われる。
ConservationVector3 ComputeAngularImpulse(ConservationVector3 point, ConservationVector3 origin,
    ConservationVector3 impulse, ConservationVector3 pureAngularImpulse = {});
}
