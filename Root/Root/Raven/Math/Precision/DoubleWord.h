#pragma once
#include <compare>
#include <concepts>
namespace Raven::math
{
// 誤差なし変換（error-free transformation）の結果です。m_Value + m_Error が演算の厳密な結果に等しくなります。
template<std::floating_point T>
struct ErrorFreeResult
{
    T m_Value = 0;
    T m_Error = 0;
};

// a + b を s = fl(a + b) と丸め誤差 e に分けます（Knuth の TwoSum、6 演算）。a + b = s + e が厳密に成り立ちます。
// オーバーフローしない有限値が前提です。-ffast-math / /fp:fast では演算が並べ替えられて成り立ちません。
template<std::floating_point T>
[[nodiscard]] constexpr ErrorFreeResult<T> TwoSum(T a, T b) noexcept;

// |a| >= |b|（または a = 0）が分かっている場合の TwoSum です（Dekker の FastTwoSum、3 演算）。
template<std::floating_point T>
[[nodiscard]] constexpr ErrorFreeResult<T> FastTwoSum(T a, T b) noexcept;

// a·b を p = fl(a·b) と誤差 e = fma(a, b, -p) に分けます。a·b = p + e が厳密に成り立ちます（積がアンダーフローしない場合）。
// std::fma が正しく融合積和を計算することが前提です（ハードウェア FMA がない環境ではソフトウェア実装になり遅くなります）。
template<std::floating_point T>
[[nodiscard]] ErrorFreeResult<T> TwoProduct(T a, T b) noexcept;

// 2つの浮動小数点数の和 m_High + m_Low で、T の約2倍の精度（double なら約 106 ビット ≈ 32 桁）を表す数です（double-word 算術）。
// 正規化条件: m_High = fl(m_High + m_Low)、すなわち |m_Low| <= ulp(m_High)/2。
// 四則演算は Joldes, Muller, Popescu, "Tight and rigorous error bounds for basic building blocks of double-word arithmetic",
// ACM TOMS 44(2), 2017 の Algorithm 4 / 6 / 9 / 12 / 17 です。相対誤差の上限（u = 2^-p、double では 2^-53）は
// 加減算 3u²、DW·T 2u²、DW·DW 5u²、DW/DW 15u² + 56u³ です（同論文の定理）。
// 指数部の範囲は T と同じで、T の最大値付近や非正規化数付近では精度を保証しません。
// T = double の DoubleDouble は高精度の参照値の計算や誤差の補償に、T = float の FloatFloat は double がない環境（GPU 等）での高精度化に使います。
template<std::floating_point T>
struct DoubleWord
{
    T m_High = 0;
    T m_Low = 0;

    [[nodiscard]] static constexpr DoubleWord FromValue(T value) noexcept;
    // 正規化されていない2数から正規化した値を作ります。
    [[nodiscard]] static constexpr DoubleWord FromSum(T high, T low) noexcept;
    // T へ丸めた値（m_High + m_Low）です。
    [[nodiscard]] constexpr T ToValue() const noexcept;

    friend constexpr bool operator==(const DoubleWord&, const DoubleWord&) = default;
};

using DoubleDouble = DoubleWord<double>;
using FloatFloat = DoubleWord<float>;

template<std::floating_point T>
[[nodiscard]] constexpr DoubleWord<T> operator-(const DoubleWord<T>& a) noexcept;
template<std::floating_point T>
[[nodiscard]] constexpr DoubleWord<T> operator+(const DoubleWord<T>& a, const DoubleWord<T>& b) noexcept;
template<std::floating_point T>
[[nodiscard]] constexpr DoubleWord<T> operator+(const DoubleWord<T>& a, T b) noexcept;
template<std::floating_point T>
[[nodiscard]] constexpr DoubleWord<T> operator-(const DoubleWord<T>& a, const DoubleWord<T>& b) noexcept;
template<std::floating_point T>
[[nodiscard]] constexpr DoubleWord<T> operator-(const DoubleWord<T>& a, T b) noexcept;
template<std::floating_point T>
[[nodiscard]] DoubleWord<T> operator*(const DoubleWord<T>& a, const DoubleWord<T>& b) noexcept;
template<std::floating_point T>
[[nodiscard]] DoubleWord<T> operator*(const DoubleWord<T>& a, T b) noexcept;
template<std::floating_point T>
[[nodiscard]] DoubleWord<T> operator/(const DoubleWord<T>& a, const DoubleWord<T>& b) noexcept;
template<std::floating_point T>
[[nodiscard]] DoubleWord<T> operator/(const DoubleWord<T>& a, T b) noexcept;
// 正規化された値どうしの大小比較です（m_High を比べ、等しければ m_Low を比べます）。
template<std::floating_point T>
[[nodiscard]] constexpr bool operator<(const DoubleWord<T>& a, const DoubleWord<T>& b) noexcept;

template<std::floating_point T>
[[nodiscard]] constexpr DoubleWord<T> Abs(const DoubleWord<T>& a) noexcept;
// 平方根です。T の平方根を初期値に Newton 法を1回適用します（相対誤差は約 u² 程度）。負の値は NaN です。
template<std::floating_point T>
[[nodiscard]] DoubleWord<T> Sqrt(const DoubleWord<T>& a) noexcept;

// 以下の初等関数は高精度の参照値を計算するためのもので、速度は重視していません。
// 相対誤差（または |x| が小さいときの絶対誤差）は T = double でおおむね 1e-30 以下を目標とし、テストで mpmath の値と比較しています。
// exp(x) です。結果がオーバーフローする x は +∞、アンダーフローする x は 0 です。
template<std::floating_point T>
[[nodiscard]] DoubleWord<T> Exp(const DoubleWord<T>& x) noexcept;
// 自然対数です。x <= 0 は NaN（x = 0 は -∞）です。
template<std::floating_point T>
[[nodiscard]] DoubleWord<T> Log(const DoubleWord<T>& x) noexcept;
// sin / cos です。π/2 の倍数を double-word の π/2 で引く引数還元のため、|x| が大きいほど還元誤差が増えます
// （T = double で |x| <= 1e5 の範囲を参照値として使う想定です。これより大きい引数の還元には ReduceArgumentPayneHanek を使ってください）。
template<std::floating_point T>
[[nodiscard]] DoubleWord<T> Sin(const DoubleWord<T>& x) noexcept;
template<std::floating_point T>
[[nodiscard]] DoubleWord<T> Cos(const DoubleWord<T>& x) noexcept;

// double-word の定数です。m_High は T へ最近接丸めした値、m_Low は残差を T へ丸めた値です（mpmath で計算）。
template<std::floating_point T>
[[nodiscard]] constexpr DoubleWord<T> DoubleWordPi() noexcept;
template<std::floating_point T>
[[nodiscard]] constexpr DoubleWord<T> DoubleWordHalfPi() noexcept;
template<std::floating_point T>
[[nodiscard]] constexpr DoubleWord<T> DoubleWordLn2() noexcept;
}
#include "Raven/Math/Precision/DoubleWord.inl"
