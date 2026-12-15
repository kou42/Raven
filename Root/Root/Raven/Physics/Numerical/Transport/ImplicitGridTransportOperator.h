#pragma once

#include "Raven/Physics/Numerical/Grid/GridGeometry.h"
#include "Raven/Math/MathVector.h"

#include <optional>
#include <span>
#include <vector>

namespace Raven::ph::numerical
{

// ComputeClosedGridTransport と同じ離散化（面ごとの上流移流＋拡散、不透過外周）を後退 Euler で解くための
// 線形演算子 A = I − T です。T·u は陽的経路が返す増減量 change と同じ線形写像で、
// 陰的 1 ステップは A·u¹ = u⁰ を解くことに相当します。
// - 移流項があると A は非対称です（上流側の重みだけが非対角に入るため）。SPD 前提の CG ではなく GMRES 等で解きます。
// - T の各列の和は 0（面ごとに逆符号で配る保存形）なので 1ᵀ·A = 1ᵀ となり、解の総量は右辺の総量と一致します。
// - 陽的経路の安定条件（流出係数合計 ≤ 1）は要求しません。A は列方向に対角優位な M 行列で、任意の dt で正則です。
// Math の MatrixFreeOperator（GetSize、Apply）を満たします。Physics の LinearOperatorLike（SPD 宣言を要求）には登録しません。
class ImplicitGridTransportOperator
{
public:
    // 引数の意味と検証は ComputeClosedGridTransport と同じです（dt > 0、spacing > 0、拡散係数 ≥ 0、速度は空またはセル数分）。
    // 面の重みを複製して所有するため、作成後に velocity の配列を破棄・変更しても演算子は影響を受けません。
    // 不正な入力、セル数の overflow、非有限な流量は nullopt です。
    [[nodiscard]] static std::optional<ImplicitGridTransportOperator> Create(GridIndex extent, GridPosition spacing,
        double dt, GridPosition diffusion, std::span<const math::Vec3> positiveFaceVelocity);

    [[nodiscard]] std::size_t GetSize() const;

    // output = input − T·input。入出力は別領域で、寸法不一致は false です。
    [[nodiscard]] bool Apply(std::span<const double> input, std::span<double> output) const;

    // A の対角成分 1 + （セルからの流出係数の合計）。Jacobi 前処理に使います。
    [[nodiscard]] bool GetDiagonal(std::span<double> output) const;

private:
    ImplicitGridTransportOperator() = default;

    GridIndex m_Extent{};
    std::array<std::size_t, 3> m_Stride{};
    std::size_t m_Count = 0;
    // セル c の正軸面（c と c + stride[axis] の間）の重み。添字は c * 3 + axis、外周面は 0 です。
    std::vector<double> m_FromCell;
    std::vector<double> m_FromNeighbor;
    std::vector<double> m_Diagonal;
};

} // namespace Raven::ph::numerical
