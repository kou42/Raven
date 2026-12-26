#pragma once

#include "Raven/Physics/Conservation/Diagnostics/ConservationResidual.h"
#include "Raven/Physics/Numerical/AMR/AMRHierarchy.h"
#include "Raven/Physics/Numerical/AMR/AMRPatch.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

// Physics Subsystem Integration PSI10A: 格子の総量、境界の流出量、総量の収支を、時間更新とは別に計算します。
//
// 規約:
// - 値はセル平均の密度、総量は値と体積の積の和です。時間更新が返す増減量や流束は使いません。
// - 状態の変更、GPU の待機、読み戻しは行いません。
// - 総量の一致は、非負性や解の精度を保証しません。それぞれ別に判定します。
namespace Raven::ph::numerical
{
enum class NumericalTotalStatus : std::uint8_t
{
    InvalidInput,
    // 有限の入力から計算した総量が有限になりませんでした。
    NonFinite,
    // 同じ階層のパッチが重なっています。
    Overlap,
    // 最粗階層が領域を覆っていないか、細かいパッチの下に親のセルがありません。
    Hole,
    Evaluated
};

struct NumericalTotalResult
{
    NumericalTotalStatus m_Status = NumericalTotalStatus::InvalidInput;
    double m_Total = 0.0;
    // 値の絶対値と体積の積の和です。符号が打ち消し合う場合にも使える、相対誤差の尺度です。
    double m_AbsoluteTotal = 0.0;
};

// 体積はセルごとの正の有限値で、値と同じ個数です。
[[nodiscard]] NumericalTotalResult ComputeGridTotal(std::span<const double> values, std::span<const double> volumes);
[[nodiscard]] NumericalTotalResult ComputeGridTotal(std::span<const double> values, double cellVolume);

// 1 階層の直方体パッチです。セル番号はその階層の全領域で数え、値は X 最速です。1 次元・2 次元では残りの軸の寸法を 1 にします。
struct AMRTotalPatch
{
    std::size_t m_Level = 0;
    AMRIndex3D m_FirstCell{};
    AMRIndex3D m_Extent{1, 1, 1};
    std::span<const double> m_Values;
};

struct AMRTotalDomain
{
    AMRIndex3D m_RootExtent{1, 1, 1};
    std::array<double, 3> m_RootSpacing{1.0, 1.0, 1.0};
    // 階層が 1 つ細かくなるごとの各軸の分割数です。細分化しない軸は 1 です。
    AMRIndex3D m_RefinementRatio{2, 2, 2};
};

// より細かいパッチに覆われたセルを除き、各位置を 1 回だけ数えます。
// 階層は 0 が最粗です。最粗階層は領域を隙間なく覆い、細かいパッチは親のセルの境界に揃っている必要があります。
[[nodiscard]] NumericalTotalResult ComputeAMRTotal(const AMRTotalDomain& domain, std::span<const AMRTotalPatch> patches);
// AMRHierarchy1D の階層（子の先頭は親の配列内の番号）をそのまま渡します。断面積は 1 とします。
[[nodiscard]] NumericalTotalResult ComputeAMRTotal(std::span<const AMRLevel1D> levels, double rootWidth);

struct BoundaryFaceFlux
{
    // 単位面積・単位時間あたりの流束です。領域の外へ向かう向きを正とします。
    double m_OutwardFlux = 0.0;
    double m_Area = 0.0;
};

struct BoundaryExchangeResult
{
    NumericalTotalStatus m_Status = NumericalTotalStatus::InvalidInput;
    // どちらも非負です。
    double m_Out = 0.0;
    double m_In = 0.0;
};

// 開いた境界を区間 dt の間に通過した量を、流出と流入に分けて求めます。
[[nodiscard]] BoundaryExchangeResult ComputeBoundaryExchange(std::span<const BoundaryFaceFlux> faces, double dt);

enum class NumericalCompletion : std::uint8_t
{
    Pending,
    Ready,
    Failed
};

struct NumericalResultStamp
{
    // 有効な世代は 1 以上です。
    std::uint64_t m_Generation = 0;
    double m_Time = 0.0;

    bool operator==(const NumericalResultStamp&) const = default;
};

// 判定の対象とする時間更新の結果です。CPU の結果は、計算の終了時に Ready とします。
struct NumericalResultObservation
{
    NumericalCompletion m_Completion = NumericalCompletion::Pending;
    NumericalResultStamp m_Stamp;
    // 読み戻しが終わるまでは値を持ちません。
    std::optional<NumericalTotalResult> m_Total;
};

struct NumericalBalanceInput
{
    NumericalTotalResult m_Before;
    NumericalResultObservation m_After;
    // 評価したい時間更新の世代と時刻です。
    NumericalResultStamp m_Expected;
    BoundaryExchangeResult m_Exchange;
    conservation::ConservationTolerance m_Tolerance{0.0, 0.0};
};

enum class NumericalBalanceReason : std::uint8_t
{
    None,
    ResultPending,
    ResultFailed,
    // 世代または時刻が、評価したい更新と異なります。
    StampMismatch,
    MissingTotal,
    InvalidExchange,
    InvalidTolerance,
    NonFinite
};

struct NumericalBalanceResult
{
    conservation::ConservationVerdict m_Verdict = conservation::ConservationVerdict::NotEvaluated;
    NumericalBalanceReason m_Reason = NumericalBalanceReason::ResultPending;
    // 未評価の場合は値を持ちません。
    std::optional<double> m_Residual;
    std::optional<double> m_Threshold;
};

// 残差 = 更新後 − 更新前 − 流入 + 流出 です。相対誤差の尺度は、更新前後の m_AbsoluteTotal、流入、流出の最大値です。
// 結果が届いていない、失敗した、別の世代である場合は、0 とみなさず未評価にします。
[[nodiscard]] NumericalBalanceResult EvaluateNumericalBalance(const NumericalBalanceInput& input);
}
