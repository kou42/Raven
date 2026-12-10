#pragma once
#include "Raven/Math/Random/RandomEngine.h"
#include <concepts>
#include <cstddef>
#include <optional>
#include <span>
#include <vector>
namespace Raven::math
{
// 重み（非負・有限、合計が正）に比例した確率で添字を選ぶ関数群です。
// 重みが不正（空、負、非有限、合計0）の場合は nullopt / 構築失敗とし、偏った結果を黙って返さないようにします。

// 累積和を線形走査して1回だけ選びます。O(n)。重みが毎回変わる場合や、選ぶ回数が少ない場合に使います。
// 一様乱数を1個消費します。重み0の添字は選ばれません。
template<std::floating_point T, RandomEngine E>
[[nodiscard]] std::optional<std::size_t> WeightedRandomIndex(E& engine, std::span<const T> weights);

// Walker の Alias Method（Vose の構築法、1991）です。構築 O(n)、1回の抽選 O(1) です。
// 同じ重みで何度も抽選する場合に WeightedRandomIndex より速くなります。
// 各列は「その列の添字を選ぶ確率 m_Probability」と「選ばれなかったときの代替添字 m_Alias」を持ちます。
template<std::floating_point T>
class AliasTable
{
public:
    // 重みからテーブルを構築します。重みが不正なら false を返し、テーブルは空になります。
    bool Build(std::span<const T> weights);

    // 添字を1つ抽選します。一様整数1個と一様実数1個を消費します。空のテーブルでは nullopt です。
    template<RandomEngine E>
    [[nodiscard]] std::optional<std::size_t> Sample(E& engine) const;

    // 添字 index が選ばれる確率（重みの正規化値）を返します。範囲外は 0 です。
    [[nodiscard]] T GetProbability(std::size_t index) const;

    [[nodiscard]] std::size_t GetSize() const noexcept;
    [[nodiscard]] bool IsEmpty() const noexcept;

private:
    std::vector<T> m_Probability;
    std::vector<std::size_t> m_Alias;
    // 正規化した元の重みです。GetProbability で返します。
    std::vector<T> m_Normalized;
};
}
#include "Raven/Math/Random/WeightedRandom.inl"
