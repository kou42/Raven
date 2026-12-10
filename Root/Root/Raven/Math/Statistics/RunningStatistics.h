#pragma once
#include "Raven/Math/Statistics/DescriptiveStatistics.h"
#include <concepts>
#include <cstddef>
#include <optional>
#include <vector>
namespace Raven::math
{
// Welford 法による逐次統計量です（Welford, 1962）。値を1つずつ追加し、データを保持せずに平均・分散を更新します。
// 平均との差分で更新するため、Σx² を貯める方法より桁落ちに強くなります。
// Merge は Chan らの並列結合式（Chan, Golub, LeVeque, 1979）で、別々に集計した結果を結合できます。
template<std::floating_point T>
class RunningStatistics
{
public:
    void Add(T value);
    // other の集計結果を自身へ結合します。全データを1つずつ Add した場合と丸め誤差を除いて一致します。
    void Merge(const RunningStatistics& other);
    void Reset();

    [[nodiscard]] std::size_t GetCount() const noexcept;
    // 以下はデータがない場合（Variance は VarianceKind の要件を満たさない場合）nullopt です。
    [[nodiscard]] std::optional<T> GetMean() const;
    [[nodiscard]] std::optional<T> GetVariance(VarianceKind kind) const;
    [[nodiscard]] std::optional<T> GetStandardDeviation(VarianceKind kind) const;
    [[nodiscard]] std::optional<T> GetMin() const;
    [[nodiscard]] std::optional<T> GetMax() const;

private:
    std::size_t m_Count = 0;
    T m_Mean = 0;
    // 平均からの偏差の二乗和 Σ(xᵢ - x̄)² です。
    T m_SquaredDeviationSum = 0;
    T m_Min = 0;
    T m_Max = 0;
};

// 直近 windowSize 個の単純移動平均です。リングバッファで保持し、追加ごとに O(1) で更新します。
// 加算と減算を繰り返す累積和は丸め誤差が蓄積するため、windowSize 回の追加ごとにバッファから総和を再計算します。
// windowSize == 0 は 1 として扱います。
template<std::floating_point T>
class MovingAverage
{
public:
    explicit MovingAverage(std::size_t windowSize);

    // 値を追加し、追加後の平均（バッファが満たないうちは追加済みの値の平均）を返します。
    T Add(T value);
    void Reset();

    [[nodiscard]] std::optional<T> GetValue() const;
    [[nodiscard]] std::size_t GetWindowSize() const noexcept;
    [[nodiscard]] std::size_t GetCount() const noexcept;

private:
    std::vector<T> m_Buffer;
    std::size_t m_Next = 0;
    std::size_t m_Count = 0;
    std::size_t m_AddsSinceRecompute = 0;
    T m_Sum = 0;
};

// 指数移動平均 y ← y + α(x - y) です（α ∈ (0, 1]、α が大きいほど新しい値への追従が速い）。
// 最初の値で y を初期化します（0 から始めると初期値へ偏るため）。α が範囲外または NaN の場合は 1 として扱います。
template<std::floating_point T>
class ExponentialMovingAverage
{
public:
    explicit ExponentialMovingAverage(T alpha);

    // 半減期 halfLife（サンプル数）から α = 1 - 2^(-1/halfLife) を求めて作ります。halfLife <= 0 は α = 1 です。
    [[nodiscard]] static ExponentialMovingAverage FromHalfLife(T halfLife);

    T Add(T value);
    void Reset();

    [[nodiscard]] std::optional<T> GetValue() const;
    [[nodiscard]] T GetAlpha() const noexcept;

private:
    T m_Alpha = 1;
    T m_Value = 0;
    bool m_HasValue = false;
};
}
#include "Raven/Math/Statistics/RunningStatistics.inl"
