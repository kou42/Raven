#pragma once
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
#include <cstddef>
#include <span>
#include <vector>
namespace Raven::math::simd
{
// 3 次元ベクトル配列のメモリ配置です。
//   AoS  (Array of Structures):  x0 y0 z0 x1 y1 z1 ...           1 要素ずつ扱う通常のコードに向きます。
//   SoA  (Structure of Arrays):  x0 x1 x2 ... / y0 y1 ... / z0 ...  SIMD で同じ成分を連続して読み込めます。
//   AoSoA(Array of SoA blocks):  Width 個ずつの SoA ブロックの配列。SoA の SIMD 効率と AoS のメモリ局所性（1 ブロックが連続）を両立します。
// AoS の要素型は DenseVector<float, 3>（std::array<float, 3>）です。

// SoA の読み取り用ビューです（所有しません。参照先の配列は呼び出し中に生存している必要があります）。
struct SoAVector3View
{
    std::span<const float> m_X;
    std::span<const float> m_Y;
    std::span<const float> m_Z;

    // 3 成分の長さの最小値を返します（長さが揃っているかは HasConsistentSize で確認します）。
    [[nodiscard]] std::size_t GetCount() const noexcept;
    [[nodiscard]] bool HasConsistentSize() const noexcept;
};

// SoA の書き込み用ビューです（所有しません）。
struct SoAVector3Span
{
    std::span<float> m_X;
    std::span<float> m_Y;
    std::span<float> m_Z;

    [[nodiscard]] std::size_t GetCount() const noexcept;
    [[nodiscard]] bool HasConsistentSize() const noexcept;
    [[nodiscard]] SoAVector3View AsView() const noexcept;
};

// SoA を所有するコンテナです。
struct SoAVector3Array
{
    std::vector<float> m_X;
    std::vector<float> m_Y;
    std::vector<float> m_Z;

    [[nodiscard]] std::size_t GetCount() const noexcept;
    [[nodiscard]] SoAVector3View AsView() const noexcept;
    [[nodiscard]] SoAVector3Span AsSpan() noexcept;
};

// Width 個のベクトルを SoA で持つ AoSoA のブロックです。Float4 / Float8 でそのまま読み込めるよう Width·4 バイトに整列します。
template<std::size_t Width>
struct alignas(Width * sizeof(float)) AoSoAVector3Block
{
    float m_X[Width];
    float m_Y[Width];
    float m_Z[Width];
};

// AoS → SoA です。
[[nodiscard]] SoAVector3Array ToSoA(std::span<const DenseVector<float, 3>> source);

// SoA → AoS です。3 成分の長さが異なる場合は最小の長さまで変換します。
[[nodiscard]] std::vector<DenseVector<float, 3>> ToAoS(const SoAVector3View& source);

// AoS → AoSoA です。最後のブロックの端数（count が Width の倍数でない部分）は 0 で埋めます。
template<std::size_t Width>
[[nodiscard]] std::vector<AoSoAVector3Block<Width>> ToAoSoA(std::span<const DenseVector<float, 3>> source);

// AoSoA → AoS です。count 個（埋め草を除いた元の個数）だけ取り出します。count がブロックの容量を超える場合は容量までです。
template<std::size_t Width>
[[nodiscard]] std::vector<DenseVector<float, 3>> FromAoSoA(std::span<const AoSoAVector3Block<Width>> source, std::size_t count);
}
#include "Raven/Math/SIMD/SimdLayout.inl"
