#pragma once
#include <compare>
#include <concepts>
#include <cstdint>
#include <type_traits>
namespace Raven::math
{
// 2 の補数の整数 m_Raw に 2^-FractionBits を掛けた値を表す固定小数点数です（Q 形式）。
// 整数の加減乗除とシフトだけで計算するため、コンパイラ・最適化・CPU・浮動小数点の丸めモード・FMA の有無に関係なく
// 同じ入力に対して同じビット列を返します（ロックステップ同期・リプレイ等の決定論が必要な計算向け）。
//
// 契約:
// - 加減乗除の結果が表現範囲を超えた場合は 2 の補数で折り返します（未定義動作にはなりません）。
// - 乗算・除算の結果は最近接に丸め、ちょうど中間の場合は 0 から遠い方へ丸めます。
// - 0 での除算は、被除数が正なら最大値、負なら最小値、0 なら 0 を返します（例外は投げません）。
// - double との変換（FromDouble / ToDouble）は浮動小数点演算を含みますが、IEEE 754 の基本演算だけなので結果は環境に依存しません。
//   FromDouble は最近接（中間は 0 から遠い方）に丸め、範囲外は最大値・最小値に飽和し、NaN は 0 にします。
// 精度（決定論とは別の契約）: 1 LSB = 2^-FractionBits（Q16.16 で約 1.5e-5、Q32.32 で約 2.3e-10）です。
template<std::signed_integral TStorage, int FractionBits>
struct FixedPoint
{
    static_assert(FractionBits > 0 && FractionBits < static_cast<int>(sizeof(TStorage) * 8) - 1, "FractionBits must leave room for the sign and integer part.");
    static_assert(sizeof(TStorage) == 4 || sizeof(TStorage) == 8, "FixedPoint supports 32-bit and 64-bit storage.");

    using Storage = TStorage;
    static constexpr int FractionBitCount = FractionBits;

    TStorage m_Raw = 0;

    [[nodiscard]] static constexpr FixedPoint FromRaw(TStorage raw) noexcept;
    [[nodiscard]] static constexpr FixedPoint FromInt(TStorage value) noexcept;
    [[nodiscard]] static constexpr FixedPoint FromDouble(double value) noexcept;
    [[nodiscard]] constexpr double ToDouble() const noexcept;
    // 負の無限大方向への切り捨てで整数部を返します。
    [[nodiscard]] constexpr TStorage FloorToInt() const noexcept;

    [[nodiscard]] static constexpr FixedPoint Max() noexcept;
    [[nodiscard]] static constexpr FixedPoint Min() noexcept;

    friend constexpr auto operator<=>(const FixedPoint&, const FixedPoint&) = default;
};

using Fixed16_16 = FixedPoint<std::int32_t, 16>;
using Fixed32_32 = FixedPoint<std::int64_t, 32>;

template<std::signed_integral TStorage, int FractionBits>
[[nodiscard]] constexpr FixedPoint<TStorage, FractionBits> operator+(FixedPoint<TStorage, FractionBits> a, FixedPoint<TStorage, FractionBits> b) noexcept;
template<std::signed_integral TStorage, int FractionBits>
[[nodiscard]] constexpr FixedPoint<TStorage, FractionBits> operator-(FixedPoint<TStorage, FractionBits> a, FixedPoint<TStorage, FractionBits> b) noexcept;
template<std::signed_integral TStorage, int FractionBits>
[[nodiscard]] constexpr FixedPoint<TStorage, FractionBits> operator-(FixedPoint<TStorage, FractionBits> a) noexcept;
template<std::signed_integral TStorage, int FractionBits>
[[nodiscard]] constexpr FixedPoint<TStorage, FractionBits> operator*(FixedPoint<TStorage, FractionBits> a, FixedPoint<TStorage, FractionBits> b) noexcept;
template<std::signed_integral TStorage, int FractionBits>
[[nodiscard]] constexpr FixedPoint<TStorage, FractionBits> operator/(FixedPoint<TStorage, FractionBits> a, FixedPoint<TStorage, FractionBits> b) noexcept;
template<std::signed_integral TStorage, int FractionBits>
[[nodiscard]] constexpr FixedPoint<TStorage, FractionBits> Abs(FixedPoint<TStorage, FractionBits> a) noexcept;
// 平方根を整数の平方根で計算します（切り捨て）。負の値は 0 を返します。
template<std::signed_integral TStorage, int FractionBits>
[[nodiscard]] constexpr FixedPoint<TStorage, FractionBits> Sqrt(FixedPoint<TStorage, FractionBits> a) noexcept;

namespace detail
{
// 128 ビットの符号なし整数です（MSVC に __int128 がないため、移植性のある実装を使います）。
struct UInt128
{
    std::uint64_t m_High = 0;
    std::uint64_t m_Low = 0;
};

[[nodiscard]] constexpr UInt128 MultiplyUInt64(std::uint64_t a, std::uint64_t b) noexcept;
[[nodiscard]] constexpr UInt128 ShiftLeft(UInt128 value, int count) noexcept;
[[nodiscard]] constexpr UInt128 ShiftRight(UInt128 value, int count) noexcept;
[[nodiscard]] constexpr UInt128 Add(UInt128 a, UInt128 b) noexcept;
[[nodiscard]] constexpr bool IsLess(UInt128 a, UInt128 b) noexcept;
// 128 ビット ÷ 64 ビットの商（128 ビット）と余りを求めます（ビットごとの筆算、divisor != 0）。
struct UInt128Division
{
    UInt128 m_Quotient;
    std::uint64_t m_Remainder = 0;
};
[[nodiscard]] constexpr UInt128Division DivideUInt128(UInt128 dividend, std::uint64_t divisor) noexcept;
// 128 ビット整数の平方根（切り捨て）です。
[[nodiscard]] constexpr std::uint64_t SqrtUInt128(UInt128 value) noexcept;
}
}
#include "Raven/Math/Deterministic/FixedPoint.inl"
