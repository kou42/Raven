#include "Raven/Math/Precision/RobustPredicate.h"
#include "Raven/Math/Precision/DoubleWord.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>
namespace Raven::math
{
namespace
{
// 展開（expansion）は、互いに重ならない double の列で、絶対値の小さい順に並べた和 Σ e_i として実数を誤差なく表します。
// 最後（最大）の非ゼロ要素の符号が全体の符号です。
using Expansion = std::vector<double>;

// Shewchuk の論文の ε（1 + ε が 1 に丸められる最大の 2 の冪 = 2^-53）です。
constexpr double Epsilon = 1.1102230246251565e-16;
// 静的フィルタの誤差上限の係数です（同論文の ccwerrboundA, o3derrboundA, iccerrboundA）。
constexpr double Orient2DErrorBound = (3.0 + 16.0 * Epsilon) * Epsilon;
constexpr double Orient3DErrorBound = (7.0 + 56.0 * Epsilon) * Epsilon;
constexpr double InCircleErrorBound = (10.0 + 96.0 * Epsilon) * Epsilon;
// insphere の誤差上限係数（同論文の isperrboundA）です。
constexpr double InSphereErrorBound = (16.0 + 224.0 * Epsilon) * Epsilon;

// a - b を 2 要素の展開として誤差なく表します。
Expansion Difference(double a, double b)
{
    const ErrorFreeResult<double> sum = TwoSum(a, -b);
    Expansion result;
    if (sum.m_Error != 0)
    {
        result.push_back(sum.m_Error);
    }
    if (sum.m_Value != 0)
    {
        result.push_back(sum.m_Value);
    }
    return result;
}

// 展開に 1 つの値を足します（Grow-Expansion、0 の要素は除きます）。
Expansion GrowExpansion(const Expansion& e, double b)
{
    Expansion result;
    result.reserve(e.size() + 1);
    double q = b;
    for (const double component : e)
    {
        const ErrorFreeResult<double> sum = TwoSum(q, component);
        q = sum.m_Value;
        if (sum.m_Error != 0)
        {
            result.push_back(sum.m_Error);
        }
    }
    if (q != 0 || result.empty() == true)
    {
        result.push_back(q);
    }
    return result;
}

Expansion Add(const Expansion& e, const Expansion& f)
{
    Expansion result = e;
    for (const double component : f)
    {
        result = GrowExpansion(result, component);
    }
    return result;
}

Expansion Negate(Expansion e)
{
    for (double& component : e)
    {
        component = -component;
    }
    return e;
}

// 展開に 1 つの値を掛けます（Scale-Expansion）。
Expansion Scale(const Expansion& e, double b)
{
    Expansion result;
    if (e.empty() == true || b == 0)
    {
        return result;
    }
    result.reserve(e.size() * 2);
    const ErrorFreeResult<double> first = TwoProduct(e[0], b);
    if (first.m_Error != 0)
    {
        result.push_back(first.m_Error);
    }
    double q = first.m_Value;
    for (std::size_t i = 1; i < e.size(); ++i)
    {
        const ErrorFreeResult<double> product = TwoProduct(e[i], b);
        const ErrorFreeResult<double> sum = TwoSum(q, product.m_Error);
        if (sum.m_Error != 0)
        {
            result.push_back(sum.m_Error);
        }
        const ErrorFreeResult<double> fastSum = FastTwoSum(product.m_Value, sum.m_Value);
        if (fastSum.m_Error != 0)
        {
            result.push_back(fastSum.m_Error);
        }
        q = fastSum.m_Value;
    }
    if (q != 0)
    {
        result.push_back(q);
    }
    return result;
}

Expansion Multiply(const Expansion& e, const Expansion& f)
{
    Expansion result;
    for (const double component : f)
    {
        result = Add(result, Scale(e, component));
    }
    return result;
}

int Sign(const Expansion& e)
{
    for (std::size_t i = e.size(); i > 0; --i)
    {
        if (e[i - 1] > 0)
        {
            return 1;
        }
        if (e[i - 1] < 0)
        {
            return -1;
        }
    }
    return 0;
}

int SignOf(double value)
{
    return value > 0 ? 1 : (value < 0 ? -1 : 0);
}

// 2×2 の小行列式 p·s - q·r を展開で厳密に計算します。
Expansion Determinant2(const Expansion& p, const Expansion& q, const Expansion& r, const Expansion& s)
{
    return Add(Multiply(p, s), Negate(Multiply(q, r)));
}

// ---------------------------------------------------------------------------------------------------------------------
// 入力範囲の判定（G03）
// ---------------------------------------------------------------------------------------------------------------------
// 静的フィルタの誤差上限と展開算術の厳密性は、途中の演算でオーバーフローもアンダーフローも起きないことを前提にしています。
// ここでは入力座標の二進表現から、その前提が成り立つかを保守的に判定します。

// 入力座標の二進表現の範囲です。
struct CoordinateRange
{
    // 非ゼロ座標を「奇数 × 2^k」と書いたときの k の最小値です。すべての座標と座標差は 2^m_MinLowBitExponent の整数倍です。
    int m_MinLowBitExponent = 0;
    // 非ゼロ座標の |x| < 2^e を満たす e（std::frexp の指数）の最大値です。
    int m_MaxExponent = 0;
    bool m_HasNonZero = false;
    bool m_IsFinite = true;
};

void Accumulate(CoordinateRange& range, double value)
{
    if (std::isfinite(value) == false)
    {
        range.m_IsFinite = false;
        return;
    }
    if (value == 0)
    {
        return;
    }
    int exponent = 0;
    // fraction は [0.5, 1) で有効桁は 53 bit 以下のため、2^53 倍は 2^53 未満の整数として誤差なく表せます（非正規化数も同様）。
    const double fraction = std::frexp(std::abs(value), &exponent);
    const auto mantissa = static_cast<std::uint64_t>(std::ldexp(fraction, 53));
    const int lowBitExponent = exponent - 53 + std::countr_zero(mantissa);
    if (range.m_HasNonZero == false)
    {
        range.m_MinLowBitExponent = lowBitExponent;
        range.m_MaxExponent = exponent;
        range.m_HasNonZero = true;
        return;
    }
    range.m_MinLowBitExponent = std::min(range.m_MinLowBitExponent, lowBitExponent);
    range.m_MaxExponent = std::max(range.m_MaxExponent, exponent);
}

// 正規化数の最小指数（2^-1022）です。
constexpr int MinNormalExponent = -1022;
// オーバーフロー判定の上限です。double の最大指数 1024 から余裕を取ります。
constexpr int MaxSafeExponent = 1000;
// 行列式の項数・持ち上げ（二乗和）の項数による値の増加の上限を 2^10 と見込みます（insphere でも項数は 2^10 未満）。
constexpr int TermCountExponentMargin = 10;

// 次数 degree の多項式（座標差の degree 次式）を double の静的フィルタと展開算術で厳密に扱えるかを返します。
// - アンダーフロー: 次数 degree の項はすべて 2^(degree·k_min) の整数倍です。これが正規化数の最小値以上なら、途中の非ゼロ値は
//   すべて正規化数になり、フィルタの相対誤差モデルと TwoProduct の誤差項の表現可能性が成り立ちます。
// - オーバーフロー: 座標差は 2^(e_max + 1) 未満なので、項は 2^(degree·(e_max + 1)) 未満です。項数の分を足しても上限内か確認します。
bool IsDoubleArithmeticSafe(const CoordinateRange& range, int degree)
{
    if (range.m_HasNonZero == false)
    {
        return true;
    }
    if (degree * range.m_MinLowBitExponent < MinNormalExponent)
    {
        return false;
    }
    if (degree * (range.m_MaxExponent + 1) + TermCountExponentMargin > MaxSafeExponent)
    {
        return false;
    }
    return true;
}

// 指数だけを見る簡易判定の閾値です。最下位ビットの指数は (frexp の指数) - 53 以上なので、
// 非ゼロ座標がすべて [2^m_LowExponent, 2^(m_HighExponent + 1)) に入っていれば IsDoubleArithmeticSafe も必ず真になります。
// 通常の入力では仮数を調べずに IEEE 754 の指数フィールドの比較だけで済ませ、外れた場合だけ CoordinateRange で正確に判定します。
struct FastRange
{
    // 許容する非ゼロ座標の指数（|x| = 1.m × 2^指数）の下限と上限です。
    int m_LowExponent = 0;
    int m_HighExponent = 0;
};

// 整数の切り上げ除算（分子は負、分母は正）です。
constexpr int CeilDivide(int numerator, int denominator)
{
    return -((-numerator) / denominator);
}

constexpr FastRange MakeFastRange(int degree)
{
    // 指数 k（|x| >= 2^k）なら frexp の指数 e は k + 1 で、degree·(e - 53) >= MinNormalExponent となる最小の k を選びます。
    const int low = 53 + CeilDivide(MinNormalExponent, degree) - 1;
    // 指数 k（|x| < 2^(k + 1)）なら e = k + 1 で、degree·(e + 1) + TermCountExponentMargin <= MaxSafeExponent となる最大の k を選びます。
    const int high = (MaxSafeExponent - TermCountExponentMargin) / degree - 2;
    return FastRange{low, high};
}

// 次数 1〜5 の閾値です（添字が次数）。
constexpr std::array<FastRange, 6> FastRanges{FastRange{}, MakeFastRange(1), MakeFastRange(2), MakeFastRange(3), MakeFastRange(4), MakeFastRange(5)};

// IEEE 754 binary64 の指数フィールドの幅とバイアスです。
constexpr int ExponentBias = 1023;
constexpr std::uint64_t ExponentMask = 0x7ff;
constexpr int MantissaBits = 52;

// 座標がゼロか、指数が [m_LowExponent, m_HighExponent] の正規化数かを、分岐なしの整数演算で判定します。
// NaN / ±∞ は指数フィールドが最大値のため範囲外、非正規化数は指数フィールドが 0 のため（ゼロでなければ）範囲外になります。
bool IsWithinFastRange(const FastRange& range, double value)
{
    const std::uint64_t lowField = static_cast<std::uint64_t>(range.m_LowExponent + ExponentBias);
    const std::uint64_t width = static_cast<std::uint64_t>(range.m_HighExponent - range.m_LowExponent);
    const std::uint64_t bits = std::bit_cast<std::uint64_t>(value);
    const std::uint64_t field = (bits >> MantissaBits) & ExponentMask;
    // 符号なしの引き算で field < lowField は大きな値に回り込むため、1 回の比較で下限と上限を同時に判定できます。
    const bool isInRange = field - lowField <= width;
    const bool isZero = (bits << 1) == 0;
    return isInRange | isZero;
}

// 全入力点の全座標を判定します。座標にゼロが混ざる入力（整数格子など）でも分岐予測が外れないよう、
// 途中で抜けずに全座標をまとめて判定します。入力を配列へコピーせず、呼び出し元の点から直接読みます。
template<std::size_t N, class... TPoints>
bool AreWithinFastRange(const FastRange& range, const TPoints&... points)
{
    bool isWithin = true;
    // 座標数が 2 か 3 と小さいため、ループではなく添字を展開して判定します（短いループの分岐を避けるため）。
    const auto accumulate = [&]<std::size_t... Indices>(const DenseVector<double, N>& point, std::index_sequence<Indices...>)
    {
        ((isWithin = isWithin & IsWithinFastRange(range, point[Indices])), ...);
    };
    (accumulate(points, std::make_index_sequence<N>{}), ...);
    return isWithin;
}

// 全入力点の全座標から CoordinateRange を求めます（簡易判定で外れた場合だけ使います）。
template<std::size_t N, class... TPoints>
CoordinateRange MeasureCoordinateRange(const TPoints&... points)
{
    CoordinateRange range;
    const auto accumulate = [&](const DenseVector<double, N>& point)
    {
        for (const double value : point)
        {
            Accumulate(range, value);
        }
    };
    (accumulate(points), ...);
    return range;
}

// ---------------------------------------------------------------------------------------------------------------------
// 二進有理数（大整数）による厳密計算（G03）
// ---------------------------------------------------------------------------------------------------------------------
// 有限の double はすべて「整数 × 2^k（k >= -1074）」です。全座標を共通の 2^k_min で割ると整数になり、
// 述語の行列式は座標差の同次多項式なので、正の数 2^(degree·k_min) 倍しても符号は変わりません。
// そこで整数化した座標で行列式を大整数として計算し、符号を得ます。指数範囲に制限がないため有限入力すべてで厳密です。
// 極端な指数では整数が数千ビットになり遅くなるため、展開算術が使えない入力だけで使います。

// 符号と絶対値（32 bit の limb を下位から格納。上位のゼロ limb は持たず、ゼロは空）で表す多倍長整数です。
struct BigInteger
{
    bool m_IsNegative = false;
    std::vector<std::uint32_t> m_Magnitude;
};

void TrimMagnitude(std::vector<std::uint32_t>& magnitude)
{
    while (magnitude.empty() == false && magnitude.back() == 0)
    {
        magnitude.pop_back();
    }
}

int CompareMagnitude(const std::vector<std::uint32_t>& a, const std::vector<std::uint32_t>& b)
{
    if (a.size() != b.size())
    {
        return a.size() < b.size() ? -1 : 1;
    }
    for (std::size_t i = a.size(); i > 0; --i)
    {
        if (a[i - 1] != b[i - 1])
        {
            return a[i - 1] < b[i - 1] ? -1 : 1;
        }
    }
    return 0;
}

std::vector<std::uint32_t> AddMagnitude(const std::vector<std::uint32_t>& a, const std::vector<std::uint32_t>& b)
{
    const std::vector<std::uint32_t>& longer = a.size() >= b.size() ? a : b;
    const std::vector<std::uint32_t>& shorter = a.size() >= b.size() ? b : a;
    std::vector<std::uint32_t> result;
    result.reserve(longer.size() + 1);
    std::uint64_t carry = 0;
    for (std::size_t i = 0; i < longer.size(); ++i)
    {
        std::uint64_t sum = carry + longer[i];
        if (i < shorter.size())
        {
            sum += shorter[i];
        }
        result.push_back(static_cast<std::uint32_t>(sum));
        carry = sum >> 32;
    }
    if (carry != 0)
    {
        result.push_back(static_cast<std::uint32_t>(carry));
    }
    return result;
}

// |a| >= |b| を前提に |a| - |b| を返します。
std::vector<std::uint32_t> SubtractMagnitude(const std::vector<std::uint32_t>& a, const std::vector<std::uint32_t>& b)
{
    std::vector<std::uint32_t> result;
    result.reserve(a.size());
    std::int64_t borrow = 0;
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        std::int64_t difference = static_cast<std::int64_t>(a[i]) - borrow;
        if (i < b.size())
        {
            difference -= static_cast<std::int64_t>(b[i]);
        }
        borrow = 0;
        if (difference < 0)
        {
            difference += std::int64_t(1) << 32;
            borrow = 1;
        }
        result.push_back(static_cast<std::uint32_t>(difference));
    }
    TrimMagnitude(result);
    return result;
}

BigInteger operator+(const BigInteger& a, const BigInteger& b)
{
    if (a.m_IsNegative == b.m_IsNegative)
    {
        return BigInteger{a.m_IsNegative, AddMagnitude(a.m_Magnitude, b.m_Magnitude)};
    }
    const int comparison = CompareMagnitude(a.m_Magnitude, b.m_Magnitude);
    if (comparison == 0)
    {
        return BigInteger{};
    }
    if (comparison > 0)
    {
        return BigInteger{a.m_IsNegative, SubtractMagnitude(a.m_Magnitude, b.m_Magnitude)};
    }
    return BigInteger{b.m_IsNegative, SubtractMagnitude(b.m_Magnitude, a.m_Magnitude)};
}

BigInteger operator-(const BigInteger& a)
{
    BigInteger result = a;
    if (result.m_Magnitude.empty() == false)
    {
        result.m_IsNegative = a.m_IsNegative == false;
    }
    return result;
}

BigInteger operator-(const BigInteger& a, const BigInteger& b)
{
    return a + (-b);
}

BigInteger operator*(const BigInteger& a, const BigInteger& b)
{
    if (a.m_Magnitude.empty() == true || b.m_Magnitude.empty() == true)
    {
        return BigInteger{};
    }
    std::vector<std::uint32_t> result(a.m_Magnitude.size() + b.m_Magnitude.size(), 0);
    for (std::size_t i = 0; i < a.m_Magnitude.size(); ++i)
    {
        std::uint64_t carry = 0;
        for (std::size_t j = 0; j < b.m_Magnitude.size(); ++j)
        {
            // 32 bit × 32 bit + 32 bit + 32 bit は 2^64 未満に収まります。
            const std::uint64_t product = static_cast<std::uint64_t>(a.m_Magnitude[i]) * b.m_Magnitude[j] + result[i + j] + carry;
            result[i + j] = static_cast<std::uint32_t>(product);
            carry = product >> 32;
        }
        std::size_t k = i + b.m_Magnitude.size();
        while (carry != 0)
        {
            const std::uint64_t sum = static_cast<std::uint64_t>(result[k]) + carry;
            result[k] = static_cast<std::uint32_t>(sum);
            carry = sum >> 32;
            ++k;
        }
    }
    TrimMagnitude(result);
    return BigInteger{a.m_IsNegative != b.m_IsNegative, result};
}

int Sign(const BigInteger& value)
{
    if (value.m_Magnitude.empty() == true)
    {
        return 0;
    }
    return value.m_IsNegative == true ? -1 : 1;
}

// 有限の value を value / 2^lowBitExponent の整数として返します。value が 2^lowBitExponent の整数倍であることが前提です。
BigInteger ToScaledInteger(double value, int lowBitExponent)
{
    BigInteger result;
    if (value == 0)
    {
        return result;
    }
    int exponent = 0;
    const double fraction = std::frexp(std::abs(value), &exponent);
    std::uint64_t mantissa = static_cast<std::uint64_t>(std::ldexp(fraction, 53));
    const int trailingZeros = std::countr_zero(mantissa);
    mantissa >>= trailingZeros;
    // value = mantissa × 2^(exponent - 53 + trailingZeros) で、指数は lowBitExponent 以上です。
    const int shift = exponent - 53 + trailingZeros - lowBitExponent;
    const int limbShift = shift / 32;
    const int bitShift = shift % 32;
    result.m_Magnitude.assign(static_cast<std::size_t>(limbShift), 0);
    // 53 bit 以下の mantissa を 31 bit 以下ずらしても 84 bit 以下なので、下位 64 bit と上位分に分けて格納します。
    const std::uint64_t low = mantissa << bitShift;
    const std::uint64_t high = bitShift == 0 ? 0 : (mantissa >> (64 - bitShift));
    result.m_Magnitude.push_back(static_cast<std::uint32_t>(low));
    result.m_Magnitude.push_back(static_cast<std::uint32_t>(low >> 32));
    result.m_Magnitude.push_back(static_cast<std::uint32_t>(high));
    TrimMagnitude(result.m_Magnitude);
    result.m_IsNegative = value < 0;
    return result;
}

template<std::size_t N>
std::array<BigInteger, N> ToScaledIntegers(const DenseVector<double, N>& point, int lowBitExponent)
{
    std::array<BigInteger, N> result;
    for (std::size_t i = 0; i < N; ++i)
    {
        result[i] = ToScaledInteger(point[i], lowBitExponent);
    }
    return result;
}

// ---------------------------------------------------------------------------------------------------------------------
// 各述語の段ごとの評価
// ---------------------------------------------------------------------------------------------------------------------

// 静的フィルタで符号が確定した場合だけ値を返します。
std::optional<int> FilterOrient2D(const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c)
{
    // Shewchuk の orient2d と同じく c を原点に移した式 (a - c) × (b - c) を使います。(b - a) × (c - a) と同じ値です。
    const double detLeft = (a[0] - c[0]) * (b[1] - c[1]);
    const double detRight = (a[1] - c[1]) * (b[0] - c[0]);
    const double det = detLeft - detRight;
    const double bound = Orient2DErrorBound * (std::abs(detLeft) + std::abs(detRight));
    if (det > bound || -det > bound)
    {
        return SignOf(det);
    }
    return std::nullopt;
}

int ExpansionOrient2D(const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c)
{
    const Expansion acx = Difference(a[0], c[0]);
    const Expansion acy = Difference(a[1], c[1]);
    const Expansion bcx = Difference(b[0], c[0]);
    const Expansion bcy = Difference(b[1], c[1]);
    return Sign(Determinant2(acx, acy, bcx, bcy));
}

int BigOrient2D(const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c, int lowBitExponent)
{
    const auto ia = ToScaledIntegers(a, lowBitExponent);
    const auto ib = ToScaledIntegers(b, lowBitExponent);
    const auto ic = ToScaledIntegers(c, lowBitExponent);
    const BigInteger acx = ia[0] - ic[0];
    const BigInteger acy = ia[1] - ic[1];
    const BigInteger bcx = ib[0] - ic[0];
    const BigInteger bcy = ib[1] - ic[1];
    return Sign(acx * bcy - acy * bcx);
}

std::optional<int> FilterOrient3D(const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c, const DenseVector<double, 3>& d)
{
    // det[u, v, w]（u = b - a, v = c - a, w = d - a）= u·(v × w) です。
    const double ux = b[0] - a[0];
    const double uy = b[1] - a[1];
    const double uz = b[2] - a[2];
    const double vx = c[0] - a[0];
    const double vy = c[1] - a[1];
    const double vz = c[2] - a[2];
    const double wx = d[0] - a[0];
    const double wy = d[1] - a[1];
    const double wz = d[2] - a[2];
    const double vywz = vy * wz;
    const double vzwy = vz * wy;
    const double vzwx = vz * wx;
    const double vxwz = vx * wz;
    const double vxwy = vx * wy;
    const double vywx = vy * wx;
    const double det = ux * (vywz - vzwy) + uy * (vzwx - vxwz) + uz * (vxwy - vywx);
    // 式の形は Shewchuk の orient3d と同じ（点の名前と原点だけが異なる）ため、同じ誤差上限の係数が使えます。
    const double permanent = (std::abs(vywz) + std::abs(vzwy)) * std::abs(ux) + (std::abs(vzwx) + std::abs(vxwz)) * std::abs(uy) + (std::abs(vxwy) + std::abs(vywx)) * std::abs(uz);
    const double bound = Orient3DErrorBound * permanent;
    if (det > bound || -det > bound)
    {
        return SignOf(det);
    }
    return std::nullopt;
}

int ExpansionOrient3D(const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c, const DenseVector<double, 3>& d)
{
    const Expansion eux = Difference(b[0], a[0]);
    const Expansion euy = Difference(b[1], a[1]);
    const Expansion euz = Difference(b[2], a[2]);
    const Expansion evx = Difference(c[0], a[0]);
    const Expansion evy = Difference(c[1], a[1]);
    const Expansion evz = Difference(c[2], a[2]);
    const Expansion ewx = Difference(d[0], a[0]);
    const Expansion ewy = Difference(d[1], a[1]);
    const Expansion ewz = Difference(d[2], a[2]);
    const Expansion termX = Multiply(eux, Determinant2(evy, evz, ewy, ewz));
    const Expansion termY = Multiply(euy, Determinant2(evz, evx, ewz, ewx));
    const Expansion termZ = Multiply(euz, Determinant2(evx, evy, ewx, ewy));
    return Sign(Add(Add(termX, termY), termZ));
}

int BigOrient3D(const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c, const DenseVector<double, 3>& d, int lowBitExponent)
{
    const auto ia = ToScaledIntegers(a, lowBitExponent);
    const auto ib = ToScaledIntegers(b, lowBitExponent);
    const auto ic = ToScaledIntegers(c, lowBitExponent);
    const auto id = ToScaledIntegers(d, lowBitExponent);
    const BigInteger ux = ib[0] - ia[0];
    const BigInteger uy = ib[1] - ia[1];
    const BigInteger uz = ib[2] - ia[2];
    const BigInteger vx = ic[0] - ia[0];
    const BigInteger vy = ic[1] - ia[1];
    const BigInteger vz = ic[2] - ia[2];
    const BigInteger wx = id[0] - ia[0];
    const BigInteger wy = id[1] - ia[1];
    const BigInteger wz = id[2] - ia[2];
    const BigInteger det = ux * (vy * wz - vz * wy) + uy * (vz * wx - vx * wz) + uz * (vx * wy - vy * wx);
    return Sign(det);
}

std::optional<int> FilterInCircle(const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c, const DenseVector<double, 2>& d)
{
    // Shewchuk の incircle と同じく d を原点に移し、持ち上げ（lift = x² + y²）を使った 3×3 行列式で判定します。
    const double adx = a[0] - d[0];
    const double ady = a[1] - d[1];
    const double bdx = b[0] - d[0];
    const double bdy = b[1] - d[1];
    const double cdx = c[0] - d[0];
    const double cdy = c[1] - d[1];
    const double bdxcdy = bdx * cdy;
    const double cdxbdy = cdx * bdy;
    const double cdxady = cdx * ady;
    const double adxcdy = adx * cdy;
    const double adxbdy = adx * bdy;
    const double bdxady = bdx * ady;
    const double aLift = adx * adx + ady * ady;
    const double bLift = bdx * bdx + bdy * bdy;
    const double cLift = cdx * cdx + cdy * cdy;
    const double det = aLift * (bdxcdy - cdxbdy) + bLift * (cdxady - adxcdy) + cLift * (adxbdy - bdxady);
    const double permanent = (std::abs(bdxcdy) + std::abs(cdxbdy)) * aLift + (std::abs(cdxady) + std::abs(adxcdy)) * bLift + (std::abs(adxbdy) + std::abs(bdxady)) * cLift;
    const double bound = InCircleErrorBound * permanent;
    if (det > bound || -det > bound)
    {
        return SignOf(det);
    }
    return std::nullopt;
}

int ExpansionInCircle(const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c, const DenseVector<double, 2>& d)
{
    const Expansion eadx = Difference(a[0], d[0]);
    const Expansion eady = Difference(a[1], d[1]);
    const Expansion ebdx = Difference(b[0], d[0]);
    const Expansion ebdy = Difference(b[1], d[1]);
    const Expansion ecdx = Difference(c[0], d[0]);
    const Expansion ecdy = Difference(c[1], d[1]);
    const Expansion eaLift = Add(Multiply(eadx, eadx), Multiply(eady, eady));
    const Expansion ebLift = Add(Multiply(ebdx, ebdx), Multiply(ebdy, ebdy));
    const Expansion ecLift = Add(Multiply(ecdx, ecdx), Multiply(ecdy, ecdy));
    const Expansion termA = Multiply(eaLift, Determinant2(ebdx, ebdy, ecdx, ecdy));
    const Expansion termB = Multiply(ebLift, Determinant2(ecdx, ecdy, eadx, eady));
    const Expansion termC = Multiply(ecLift, Determinant2(eadx, eady, ebdx, ebdy));
    return Sign(Add(Add(termA, termB), termC));
}

int BigInCircle(const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c, const DenseVector<double, 2>& d, int lowBitExponent)
{
    const auto ia = ToScaledIntegers(a, lowBitExponent);
    const auto ib = ToScaledIntegers(b, lowBitExponent);
    const auto ic = ToScaledIntegers(c, lowBitExponent);
    const auto id = ToScaledIntegers(d, lowBitExponent);
    const BigInteger adx = ia[0] - id[0];
    const BigInteger ady = ia[1] - id[1];
    const BigInteger bdx = ib[0] - id[0];
    const BigInteger bdy = ib[1] - id[1];
    const BigInteger cdx = ic[0] - id[0];
    const BigInteger cdy = ic[1] - id[1];
    const BigInteger aLift = adx * adx + ady * ady;
    const BigInteger bLift = bdx * bdx + bdy * bdy;
    const BigInteger cLift = cdx * cdx + cdy * cdy;
    const BigInteger det = aLift * (bdx * cdy - cdx * bdy) + bLift * (cdx * ady - adx * cdy) + cLift * (adx * bdy - bdx * ady);
    return Sign(det);
}

// insphere の 4×4 行列式は、e を原点に移し持ち上げ lift = x² + y² + z² を使う Shewchuk の insphere と同じ式で計算します。
// この式の符号は Raven の規約（Orient3DSign が正の四面体の外接球の内側で正。MathPredicate.h の InSphere と同じ）と一致することを
// テストで確認しています。規約を変える必要が生じた場合に 1 か所で切り替えられるよう、係数として残します。
constexpr int InSphereConventionSign = 1;

std::optional<int> FilterInSphere(const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c, const DenseVector<double, 3>& d, const DenseVector<double, 3>& e)
{
    const double aex = a[0] - e[0];
    const double bex = b[0] - e[0];
    const double cex = c[0] - e[0];
    const double dex = d[0] - e[0];
    const double aey = a[1] - e[1];
    const double bey = b[1] - e[1];
    const double cey = c[1] - e[1];
    const double dey = d[1] - e[1];
    const double aez = a[2] - e[2];
    const double bez = b[2] - e[2];
    const double cez = c[2] - e[2];
    const double dez = d[2] - e[2];
    const double aexbey = aex * bey;
    const double bexaey = bex * aey;
    const double ab = aexbey - bexaey;
    const double bexcey = bex * cey;
    const double cexbey = cex * bey;
    const double bc = bexcey - cexbey;
    const double cexdey = cex * dey;
    const double dexcey = dex * cey;
    const double cd = cexdey - dexcey;
    const double dexaey = dex * aey;
    const double aexdey = aex * dey;
    const double da = dexaey - aexdey;
    const double aexcey = aex * cey;
    const double cexaey = cex * aey;
    const double ac = aexcey - cexaey;
    const double bexdey = bex * dey;
    const double dexbey = dex * bey;
    const double bd = bexdey - dexbey;
    const double aLift = aex * aex + aey * aey + aez * aez;
    const double bLift = bex * bex + bey * bey + bez * bez;
    const double cLift = cex * cex + cey * cey + cez * cez;
    const double dLift = dex * dex + dey * dey + dez * dez;
    const double det = (cLift * (dez * ab + aez * bd + bez * da) - dLift * (aez * bc - bez * ac + cez * ab)) + (aLift * (bez * cd - cez * bd + dez * bc) - bLift * (cez * da + dez * ac + aez * cd));
    const double aezPlus = std::abs(aez);
    const double bezPlus = std::abs(bez);
    const double cezPlus = std::abs(cez);
    const double dezPlus = std::abs(dez);
    const double abPlus = std::abs(aexbey) + std::abs(bexaey);
    const double bcPlus = std::abs(bexcey) + std::abs(cexbey);
    const double cdPlus = std::abs(cexdey) + std::abs(dexcey);
    const double daPlus = std::abs(dexaey) + std::abs(aexdey);
    const double acPlus = std::abs(aexcey) + std::abs(cexaey);
    const double bdPlus = std::abs(bexdey) + std::abs(dexbey);
    const double permanent = (cdPlus * bezPlus + bdPlus * cezPlus + bcPlus * dezPlus) * aLift + (daPlus * cezPlus + acPlus * dezPlus + cdPlus * aezPlus) * bLift + (abPlus * dezPlus + bdPlus * aezPlus + daPlus * bezPlus) * cLift + (bcPlus * aezPlus + acPlus * bezPlus + abPlus * cezPlus) * dLift;
    const double bound = InSphereErrorBound * permanent;
    if (det > bound || -det > bound)
    {
        return InSphereConventionSign * SignOf(det);
    }
    return std::nullopt;
}

int ExpansionInSphere(const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c, const DenseVector<double, 3>& d, const DenseVector<double, 3>& e)
{
    const Expansion aex = Difference(a[0], e[0]);
    const Expansion aey = Difference(a[1], e[1]);
    const Expansion aez = Difference(a[2], e[2]);
    const Expansion bex = Difference(b[0], e[0]);
    const Expansion bey = Difference(b[1], e[1]);
    const Expansion bez = Difference(b[2], e[2]);
    const Expansion cex = Difference(c[0], e[0]);
    const Expansion cey = Difference(c[1], e[1]);
    const Expansion cez = Difference(c[2], e[2]);
    const Expansion dex = Difference(d[0], e[0]);
    const Expansion dey = Difference(d[1], e[1]);
    const Expansion dez = Difference(d[2], e[2]);
    // xy 平面の 2×2 小行列式です（ab = aex·bey - aey·bex など）。
    const Expansion ab = Determinant2(aex, aey, bex, bey);
    const Expansion bc = Determinant2(bex, bey, cex, cey);
    const Expansion cd = Determinant2(cex, cey, dex, dey);
    const Expansion da = Determinant2(dex, dey, aex, aey);
    const Expansion ac = Determinant2(aex, aey, cex, cey);
    const Expansion bd = Determinant2(bex, bey, dex, dey);
    // 3×3 小行列式です。
    const Expansion abc = Add(Add(Multiply(aez, bc), Negate(Multiply(bez, ac))), Multiply(cez, ab));
    const Expansion bcd = Add(Add(Multiply(bez, cd), Negate(Multiply(cez, bd))), Multiply(dez, bc));
    const Expansion cda = Add(Add(Multiply(cez, da), Multiply(dez, ac)), Multiply(aez, cd));
    const Expansion dab = Add(Add(Multiply(dez, ab), Multiply(aez, bd)), Multiply(bez, da));
    const Expansion aLift = Add(Add(Multiply(aex, aex), Multiply(aey, aey)), Multiply(aez, aez));
    const Expansion bLift = Add(Add(Multiply(bex, bex), Multiply(bey, bey)), Multiply(bez, bez));
    const Expansion cLift = Add(Add(Multiply(cex, cex), Multiply(cey, cey)), Multiply(cez, cez));
    const Expansion dLift = Add(Add(Multiply(dex, dex), Multiply(dey, dey)), Multiply(dez, dez));
    const Expansion left = Add(Multiply(cLift, dab), Negate(Multiply(dLift, abc)));
    const Expansion right = Add(Multiply(aLift, bcd), Negate(Multiply(bLift, cda)));
    return InSphereConventionSign * Sign(Add(left, right));
}

int BigInSphere(const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c, const DenseVector<double, 3>& d, const DenseVector<double, 3>& e, int lowBitExponent)
{
    const auto ia = ToScaledIntegers(a, lowBitExponent);
    const auto ib = ToScaledIntegers(b, lowBitExponent);
    const auto ic = ToScaledIntegers(c, lowBitExponent);
    const auto id = ToScaledIntegers(d, lowBitExponent);
    const auto ie = ToScaledIntegers(e, lowBitExponent);
    const BigInteger aex = ia[0] - ie[0];
    const BigInteger aey = ia[1] - ie[1];
    const BigInteger aez = ia[2] - ie[2];
    const BigInteger bex = ib[0] - ie[0];
    const BigInteger bey = ib[1] - ie[1];
    const BigInteger bez = ib[2] - ie[2];
    const BigInteger cex = ic[0] - ie[0];
    const BigInteger cey = ic[1] - ie[1];
    const BigInteger cez = ic[2] - ie[2];
    const BigInteger dex = id[0] - ie[0];
    const BigInteger dey = id[1] - ie[1];
    const BigInteger dez = id[2] - ie[2];
    const BigInteger ab = aex * bey - aey * bex;
    const BigInteger bc = bex * cey - bey * cex;
    const BigInteger cd = cex * dey - cey * dex;
    const BigInteger da = dex * aey - dey * aex;
    const BigInteger ac = aex * cey - aey * cex;
    const BigInteger bd = bex * dey - bey * dex;
    const BigInteger abc = aez * bc - bez * ac + cez * ab;
    const BigInteger bcd = bez * cd - cez * bd + dez * bc;
    const BigInteger cda = cez * da + dez * ac + aez * cd;
    const BigInteger dab = dez * ab + aez * bd + bez * da;
    const BigInteger aLift = aex * aex + aey * aey + aez * aez;
    const BigInteger bLift = bex * bex + bey * bey + bez * bez;
    const BigInteger cLift = cex * cex + cey * cey + cez * cez;
    const BigInteger dLift = dex * dex + dey * dey + dez * dez;
    const BigInteger det = (cLift * dab - dLift * abc) + (aLift * bcd - bLift * cda);
    return InSphereConventionSign * Sign(det);
}

PredicateSign ToPredicateSign(int sign)
{
    if (sign > 0)
    {
        return PredicateSign::Positive;
    }
    if (sign < 0)
    {
        return PredicateSign::Negative;
    }
    return PredicateSign::Zero;
}

// 3 段（静的フィルタ → 展開算術 → 大整数）の共通の流れです。
// degree は行列式の座標差に関する次数、filter / expansion / big はそれぞれの段の評価関数、points は全入力点です。
template<std::size_t N, class TFilter, class TExpansion, class TBig, class... TPoints>
std::optional<PredicateEvaluation> EvaluateStages(int degree, TFilter&& filter, TExpansion&& expansion, TBig&& big, const TPoints&... points)
{
    const FastRange& fastRange = FastRanges[static_cast<std::size_t>(degree)];
    bool isSafe = AreWithinFastRange<N>(fastRange, points...);
    CoordinateRange range;
    if (isSafe == false)
    {
        // 簡易判定は保守的なので、外れた入力も仮数まで調べれば展開算術の前提を満たす場合があります。
        range = MeasureCoordinateRange<N>(points...);
        if (range.m_IsFinite == false)
        {
            return std::nullopt;
        }
        isSafe = IsDoubleArithmeticSafe(range, degree);
    }
    if (isSafe == true)
    {
        const std::optional<int> filtered = filter();
        if (filtered.has_value() == true)
        {
            return PredicateEvaluation{ToPredicateSign(*filtered), PredicateStage::StaticFilter};
        }
        return PredicateEvaluation{ToPredicateSign(expansion()), PredicateStage::Expansion};
    }
    // 前提を満たさない入力では、フィルタの誤差上限も展開算術の厳密性も保証されないため、どちらも使わずに大整数で計算します。
    return PredicateEvaluation{ToPredicateSign(big(range.m_MinLowBitExponent)), PredicateStage::ArbitraryPrecision};
}

int ToInt(const std::optional<PredicateEvaluation>& evaluation)
{
    if (evaluation.has_value() == false)
    {
        return 0;
    }
    return static_cast<int>(evaluation->m_Sign);
}

std::optional<PredicateSign> ToSign(const std::optional<PredicateEvaluation>& evaluation)
{
    if (evaluation.has_value() == false)
    {
        return std::nullopt;
    }
    return evaluation->m_Sign;
}

DenseVector<double, 2> ToDense2(const DVec2& value)
{
    return DenseVector<double, 2>{value.x, value.y};
}

DenseVector<double, 3> ToDense3(const DVec3& value)
{
    return DenseVector<double, 3>{value.x, value.y, value.z};
}

// 正規化した符号（基準単体の向き × 生の符号）から外接球に対する位置を返します。
CircumsphereLocation ToCircumsphereLocation(int normalizedSign)
{
    if (normalizedSign > 0)
    {
        return CircumsphereLocation::Inside;
    }
    if (normalizedSign < 0)
    {
        return CircumsphereLocation::Outside;
    }
    return CircumsphereLocation::On;
}

// ---------------------------------------------------------------------------------------------------------------------
// 重み付き点の power test（CG16）
// ---------------------------------------------------------------------------------------------------------------------
// 持ち上げの値は、基準点 o を原点に移した |p - o|² - (w_p - w_o) を使います。|p|² - w_p との差は o の座標の 1 次式
// 2 o·(p - o) と定数で、行列式の各列の 1 次結合なので行列式の値は変わりません（1D では 3 点が同一直線上のときに限り成り立ちます）。
//
// 静的フィルタの誤差上限の係数は、u = 2^-53 として次のように見積もりました（γ_k = k u / (1 - k u)）。
// - 座標差 x は 1 回、二乗和 S は γ4（1D/2D）・γ5（3D）、重み差 W は 1 回の丸め、持ち上げ L = S - W は γ6・γ7 × (S + |W|)。
// - 2D: 2×2 小行列式 γ4、持ち上げとの積 γ11、3 項の和 γ13。1D: 積 γ7、差 γ8。3D: 3×3 小行列式 γ8、積 γ16、4 項の和 γ19。
// - 上限に使う permanent（各項の絶対値の和）自体の計算誤差は高々 γ10 程度なので、係数を 12u・16u・32u とすれば上の値を上回ります。
// 係数は Shewchuk の論文の値ではなくこの実装での見積もりです。テストで大整数の結果と照合しています。
constexpr double PowerTest1DErrorBound = (12.0 + 128.0 * Epsilon) * Epsilon;
constexpr double PowerTest2DErrorBound = (16.0 + 256.0 * Epsilon) * Epsilon;
constexpr double PowerTest3DErrorBound = (32.0 + 1024.0 * Epsilon) * Epsilon;

// 重みの簡易判定の範囲です。座標の範囲 [2^L, 2^(H+1)) に対して重みを [2^(2L), 2^(2H+2)) とすれば、重み × 座標差の (degree - 2) 次式は
// 座標差の degree 次式と同じ範囲に入るため、座標と同じ前提（アンダーフロー・オーバーフローなし）が成り立ちます。
constexpr FastRange MakeWeightFastRange(int degree)
{
    const FastRange& coordinate = FastRanges[static_cast<std::size_t>(degree)];
    return FastRange{2 * coordinate.m_LowExponent, 2 * coordinate.m_HighExponent + 1};
}

// 床関数の 2 分の 1 です（負の奇数でも切り下げます）。
constexpr int FloorHalf(int value)
{
    return value >= 0 ? value / 2 : -((-value + 1) / 2);
}

// 重みの範囲（CoordinateRange を流用します）と座標の範囲から、double の静的フィルタを使えるかを返します。
bool IsPowerArithmeticSafe(const CoordinateRange& coordinates, const CoordinateRange& weights, int degree)
{
    if (IsDoubleArithmeticSafe(coordinates, degree) == false)
    {
        return false;
    }
    if (weights.m_HasNonZero == false || coordinates.m_HasNonZero == false)
    {
        // 座標がすべて 0 なら小行列式はすべて 0 で、行列式は厳密に 0 です（フィルタは符号を確定せず大整数へ進みます）。
        return coordinates.m_HasNonZero == true || weights.m_HasNonZero == false;
    }
    if (weights.m_MinLowBitExponent + (degree - 2) * coordinates.m_MinLowBitExponent < MinNormalExponent)
    {
        return false;
    }
    if (weights.m_MaxExponent + 1 + (degree - 2) * (coordinates.m_MaxExponent + 1) + TermCountExponentMargin > MaxSafeExponent)
    {
        return false;
    }
    return true;
}

// 座標を 2^k、重みを 2^(2k) で割ると整数になる k を返します。
int ComputePowerLowBitExponent(const CoordinateRange& coordinates, const CoordinateRange& weights)
{
    if (coordinates.m_HasNonZero == false)
    {
        return weights.m_HasNonZero == true ? FloorHalf(weights.m_MinLowBitExponent) : 0;
    }
    if (weights.m_HasNonZero == false)
    {
        return coordinates.m_MinLowBitExponent;
    }
    return std::min(coordinates.m_MinLowBitExponent, FloorHalf(weights.m_MinLowBitExponent));
}

// power test の 2 段（静的フィルタ → 大整数）の共通の流れです。points は全入力点、weights は全重みです。
template<std::size_t N, std::size_t WeightCount, class TFilter, class TBig, class... TPoints>
std::optional<PredicateEvaluation> EvaluatePowerStages(int degree, const std::array<double, WeightCount>& weights, TFilter&& filter, TBig&& big, const TPoints&... points)
{
    const FastRange& coordinateRange = FastRanges[static_cast<std::size_t>(degree)];
    const FastRange weightRange = MakeWeightFastRange(degree);
    bool isWithin = AreWithinFastRange<N>(coordinateRange, points...);
    for (const double weight : weights)
    {
        isWithin = isWithin & IsWithinFastRange(weightRange, weight);
    }
    CoordinateRange coordinates;
    CoordinateRange weightValues;
    bool isSafe = isWithin;
    if (isWithin == false)
    {
        coordinates = MeasureCoordinateRange<N>(points...);
        for (const double weight : weights)
        {
            Accumulate(weightValues, weight);
        }
        if (coordinates.m_IsFinite == false || weightValues.m_IsFinite == false)
        {
            return std::nullopt;
        }
        isSafe = IsPowerArithmeticSafe(coordinates, weightValues, degree);
    }
    if (isSafe == true)
    {
        const std::optional<int> filtered = filter();
        if (filtered.has_value() == true)
        {
            return PredicateEvaluation{ToPredicateSign(*filtered), PredicateStage::StaticFilter};
        }
        if (isWithin == true)
        {
            // 簡易判定で済ませた場合は、大整数の段のために範囲を正確に測ります。
            coordinates = MeasureCoordinateRange<N>(points...);
            for (const double weight : weights)
            {
                Accumulate(weightValues, weight);
            }
        }
    }
    return PredicateEvaluation{ToPredicateSign(big(ComputePowerLowBitExponent(coordinates, weightValues))), PredicateStage::ArbitraryPrecision};
}

// 1D: 直線に沿った座標の軸です（a と c の x が異なれば x）。
int SelectPowerAxis(const DenseVector<double, 2>& a, const DenseVector<double, 2>& c)
{
    return a[0] != c[0] ? 0 : 1;
}

std::optional<int> FilterPowerTest1D(const DenseVector<double, 2>& a, double weightA, const DenseVector<double, 2>& c, double weightC, const DenseVector<double, 2>& b, double weightB, int axis)
{
    const double cax = c[0] - a[0];
    const double cay = c[1] - a[1];
    const double bax = b[0] - a[0];
    const double bay = b[1] - a[1];
    const double cSquared = cax * cax + cay * cay;
    const double bSquared = bax * bax + bay * bay;
    const double cWeight = weightC - weightA;
    const double bWeight = weightB - weightA;
    const double cLift = cSquared - cWeight;
    const double bLift = bSquared - bWeight;
    const double ct = axis == 0 ? cax : cay;
    const double bt = axis == 0 ? bax : bay;
    const double left = ct * bLift;
    const double right = bt * cLift;
    const double det = left - right;
    const double permanent = std::abs(ct) * (bSquared + std::abs(bWeight)) + std::abs(bt) * (cSquared + std::abs(cWeight));
    const double bound = PowerTest1DErrorBound * permanent;
    if (det > bound || -det > bound)
    {
        // D = (t_c - t_a)(h_b - h_a) - (t_b - t_a)(h_c - h_a) が負なら、t_c > t_a のとき b は直線より下です。
        return -SignOf(det) * SignOf(ct);
    }
    return std::nullopt;
}

int BigPowerTest1D(const DenseVector<double, 2>& a, double weightA, const DenseVector<double, 2>& c, double weightC, const DenseVector<double, 2>& b, double weightB, int axis, int lowBitExponent)
{
    const auto ia = ToScaledIntegers(a, lowBitExponent);
    const auto ic = ToScaledIntegers(c, lowBitExponent);
    const auto ib = ToScaledIntegers(b, lowBitExponent);
    const int weightExponent = 2 * lowBitExponent;
    const BigInteger wa = ToScaledInteger(weightA, weightExponent);
    const BigInteger wc = ToScaledInteger(weightC, weightExponent);
    const BigInteger wb = ToScaledInteger(weightB, weightExponent);
    const BigInteger cax = ic[0] - ia[0];
    const BigInteger cay = ic[1] - ia[1];
    const BigInteger bax = ib[0] - ia[0];
    const BigInteger bay = ib[1] - ia[1];
    const BigInteger cLift = cax * cax + cay * cay - (wc - wa);
    const BigInteger bLift = bax * bax + bay * bay - (wb - wa);
    const BigInteger& ct = axis == 0 ? cax : cay;
    const BigInteger& bt = axis == 0 ? bax : bay;
    const BigInteger det = ct * bLift - bt * cLift;
    return -Sign(det) * Sign(ct);
}

std::optional<int> FilterPowerTest2D(const DenseVector<double, 2>& a, double weightA, const DenseVector<double, 2>& b, double weightB, const DenseVector<double, 2>& c, double weightC, const DenseVector<double, 2>& d, double weightD)
{
    const double adx = a[0] - d[0];
    const double ady = a[1] - d[1];
    const double bdx = b[0] - d[0];
    const double bdy = b[1] - d[1];
    const double cdx = c[0] - d[0];
    const double cdy = c[1] - d[1];
    const double bdxcdy = bdx * cdy;
    const double cdxbdy = cdx * bdy;
    const double cdxady = cdx * ady;
    const double adxcdy = adx * cdy;
    const double adxbdy = adx * bdy;
    const double bdxady = bdx * ady;
    const double aSquared = adx * adx + ady * ady;
    const double bSquared = bdx * bdx + bdy * bdy;
    const double cSquared = cdx * cdx + cdy * cdy;
    const double aWeight = weightA - weightD;
    const double bWeight = weightB - weightD;
    const double cWeight = weightC - weightD;
    const double aLift = aSquared - aWeight;
    const double bLift = bSquared - bWeight;
    const double cLift = cSquared - cWeight;
    const double det = aLift * (bdxcdy - cdxbdy) + bLift * (cdxady - adxcdy) + cLift * (adxbdy - bdxady);
    const double permanent = (aSquared + std::abs(aWeight)) * (std::abs(bdxcdy) + std::abs(cdxbdy)) + (bSquared + std::abs(bWeight)) * (std::abs(cdxady) + std::abs(adxcdy)) + (cSquared + std::abs(cWeight)) * (std::abs(adxbdy) + std::abs(bdxady));
    const double bound = PowerTest2DErrorBound * permanent;
    if (det > bound || -det > bound)
    {
        return SignOf(det);
    }
    return std::nullopt;
}

int BigPowerTest2D(const DenseVector<double, 2>& a, double weightA, const DenseVector<double, 2>& b, double weightB, const DenseVector<double, 2>& c, double weightC, const DenseVector<double, 2>& d, double weightD, int lowBitExponent)
{
    const auto ia = ToScaledIntegers(a, lowBitExponent);
    const auto ib = ToScaledIntegers(b, lowBitExponent);
    const auto ic = ToScaledIntegers(c, lowBitExponent);
    const auto id = ToScaledIntegers(d, lowBitExponent);
    const int weightExponent = 2 * lowBitExponent;
    const BigInteger wa = ToScaledInteger(weightA, weightExponent);
    const BigInteger wb = ToScaledInteger(weightB, weightExponent);
    const BigInteger wc = ToScaledInteger(weightC, weightExponent);
    const BigInteger wd = ToScaledInteger(weightD, weightExponent);
    const BigInteger adx = ia[0] - id[0];
    const BigInteger ady = ia[1] - id[1];
    const BigInteger bdx = ib[0] - id[0];
    const BigInteger bdy = ib[1] - id[1];
    const BigInteger cdx = ic[0] - id[0];
    const BigInteger cdy = ic[1] - id[1];
    const BigInteger aLift = adx * adx + ady * ady - (wa - wd);
    const BigInteger bLift = bdx * bdx + bdy * bdy - (wb - wd);
    const BigInteger cLift = cdx * cdx + cdy * cdy - (wc - wd);
    const BigInteger det = aLift * (bdx * cdy - cdx * bdy) + bLift * (cdx * ady - adx * cdy) + cLift * (adx * bdy - bdx * ady);
    return Sign(det);
}

std::optional<int> FilterPowerTest3D(const DenseVector<double, 3>& a, double weightA, const DenseVector<double, 3>& b, double weightB, const DenseVector<double, 3>& c, double weightC, const DenseVector<double, 3>& d, double weightD, const DenseVector<double, 3>& e, double weightE)
{
    const double aex = a[0] - e[0];
    const double bex = b[0] - e[0];
    const double cex = c[0] - e[0];
    const double dex = d[0] - e[0];
    const double aey = a[1] - e[1];
    const double bey = b[1] - e[1];
    const double cey = c[1] - e[1];
    const double dey = d[1] - e[1];
    const double aez = a[2] - e[2];
    const double bez = b[2] - e[2];
    const double cez = c[2] - e[2];
    const double dez = d[2] - e[2];
    const double aexbey = aex * bey;
    const double bexaey = bex * aey;
    const double ab = aexbey - bexaey;
    const double bexcey = bex * cey;
    const double cexbey = cex * bey;
    const double bc = bexcey - cexbey;
    const double cexdey = cex * dey;
    const double dexcey = dex * cey;
    const double cd = cexdey - dexcey;
    const double dexaey = dex * aey;
    const double aexdey = aex * dey;
    const double da = dexaey - aexdey;
    const double aexcey = aex * cey;
    const double cexaey = cex * aey;
    const double ac = aexcey - cexaey;
    const double bexdey = bex * dey;
    const double dexbey = dex * bey;
    const double bd = bexdey - dexbey;
    const double aSquared = aex * aex + aey * aey + aez * aez;
    const double bSquared = bex * bex + bey * bey + bez * bez;
    const double cSquared = cex * cex + cey * cey + cez * cez;
    const double dSquared = dex * dex + dey * dey + dez * dez;
    const double aWeight = weightA - weightE;
    const double bWeight = weightB - weightE;
    const double cWeight = weightC - weightE;
    const double dWeight = weightD - weightE;
    const double aLift = aSquared - aWeight;
    const double bLift = bSquared - bWeight;
    const double cLift = cSquared - cWeight;
    const double dLift = dSquared - dWeight;
    // FilterInSphere と同じ式で、持ち上げだけを重み付きにしています。
    const double det = (cLift * (dez * ab + aez * bd + bez * da) - dLift * (aez * bc - bez * ac + cez * ab)) + (aLift * (bez * cd - cez * bd + dez * bc) - bLift * (cez * da + dez * ac + aez * cd));
    const double aezPlus = std::abs(aez);
    const double bezPlus = std::abs(bez);
    const double cezPlus = std::abs(cez);
    const double dezPlus = std::abs(dez);
    const double abPlus = std::abs(aexbey) + std::abs(bexaey);
    const double bcPlus = std::abs(bexcey) + std::abs(cexbey);
    const double cdPlus = std::abs(cexdey) + std::abs(dexcey);
    const double daPlus = std::abs(dexaey) + std::abs(aexdey);
    const double acPlus = std::abs(aexcey) + std::abs(cexaey);
    const double bdPlus = std::abs(bexdey) + std::abs(dexbey);
    const double aLiftPlus = aSquared + std::abs(aWeight);
    const double bLiftPlus = bSquared + std::abs(bWeight);
    const double cLiftPlus = cSquared + std::abs(cWeight);
    const double dLiftPlus = dSquared + std::abs(dWeight);
    const double permanent = (cdPlus * bezPlus + bdPlus * cezPlus + bcPlus * dezPlus) * aLiftPlus + (daPlus * cezPlus + acPlus * dezPlus + cdPlus * aezPlus) * bLiftPlus + (abPlus * dezPlus + bdPlus * aezPlus + daPlus * bezPlus) * cLiftPlus + (bcPlus * aezPlus + acPlus * bezPlus + abPlus * cezPlus) * dLiftPlus;
    const double bound = PowerTest3DErrorBound * permanent;
    if (det > bound || -det > bound)
    {
        return InSphereConventionSign * SignOf(det);
    }
    return std::nullopt;
}

int BigPowerTest3D(const DenseVector<double, 3>& a, double weightA, const DenseVector<double, 3>& b, double weightB, const DenseVector<double, 3>& c, double weightC, const DenseVector<double, 3>& d, double weightD, const DenseVector<double, 3>& e, double weightE, int lowBitExponent)
{
    const auto ia = ToScaledIntegers(a, lowBitExponent);
    const auto ib = ToScaledIntegers(b, lowBitExponent);
    const auto ic = ToScaledIntegers(c, lowBitExponent);
    const auto id = ToScaledIntegers(d, lowBitExponent);
    const auto ie = ToScaledIntegers(e, lowBitExponent);
    const int weightExponent = 2 * lowBitExponent;
    const BigInteger wa = ToScaledInteger(weightA, weightExponent);
    const BigInteger wb = ToScaledInteger(weightB, weightExponent);
    const BigInteger wc = ToScaledInteger(weightC, weightExponent);
    const BigInteger wd = ToScaledInteger(weightD, weightExponent);
    const BigInteger we = ToScaledInteger(weightE, weightExponent);
    // BigInSphere と同じ式で、持ち上げだけを重み付きにしています。
    const BigInteger aex = ia[0] - ie[0];
    const BigInteger aey = ia[1] - ie[1];
    const BigInteger aez = ia[2] - ie[2];
    const BigInteger bex = ib[0] - ie[0];
    const BigInteger bey = ib[1] - ie[1];
    const BigInteger bez = ib[2] - ie[2];
    const BigInteger cex = ic[0] - ie[0];
    const BigInteger cey = ic[1] - ie[1];
    const BigInteger cez = ic[2] - ie[2];
    const BigInteger dex = id[0] - ie[0];
    const BigInteger dey = id[1] - ie[1];
    const BigInteger dez = id[2] - ie[2];
    const BigInteger ab = aex * bey - aey * bex;
    const BigInteger bc = bex * cey - bey * cex;
    const BigInteger cd = cex * dey - cey * dex;
    const BigInteger da = dex * aey - dey * aex;
    const BigInteger ac = aex * cey - aey * cex;
    const BigInteger bd = bex * dey - bey * dex;
    const BigInteger abc = aez * bc - bez * ac + cez * ab;
    const BigInteger bcd = bez * cd - cez * bd + dez * bc;
    const BigInteger cda = cez * da + dez * ac + aez * cd;
    const BigInteger dab = dez * ab + aez * bd + bez * da;
    const BigInteger aLift = aex * aex + aey * aey + aez * aez - (wa - we);
    const BigInteger bLift = bex * bex + bey * bey + bez * bez - (wb - we);
    const BigInteger cLift = cex * cex + cey * cey + cez * cez - (wc - we);
    const BigInteger dLift = dex * dex + dey * dey + dez * dez - (wd - we);
    const BigInteger det = (cLift * dab - dLift * abc) + (aLift * bcd - bLift * cda);
    return InSphereConventionSign * Sign(det);
}
}

std::optional<PredicateEvaluation> EvaluateOrient2D(const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c)
{
    return EvaluateStages<2>(
        2,
        [&]()
        {
            return FilterOrient2D(a, b, c);
        },
        [&]()
        {
            return ExpansionOrient2D(a, b, c);
        },
        [&](int lowBitExponent)
        {
            return BigOrient2D(a, b, c, lowBitExponent);
        },
        a, b, c);
}

std::optional<PredicateEvaluation> EvaluateOrient3D(const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c, const DenseVector<double, 3>& d)
{
    return EvaluateStages<3>(
        3,
        [&]()
        {
            return FilterOrient3D(a, b, c, d);
        },
        [&]()
        {
            return ExpansionOrient3D(a, b, c, d);
        },
        [&](int lowBitExponent)
        {
            return BigOrient3D(a, b, c, d, lowBitExponent);
        },
        a, b, c, d);
}

std::optional<PredicateEvaluation> EvaluateInCircle(const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c, const DenseVector<double, 2>& d)
{
    return EvaluateStages<2>(
        4,
        [&]()
        {
            return FilterInCircle(a, b, c, d);
        },
        [&]()
        {
            return ExpansionInCircle(a, b, c, d);
        },
        [&](int lowBitExponent)
        {
            return BigInCircle(a, b, c, d, lowBitExponent);
        },
        a, b, c, d);
}

std::optional<PredicateEvaluation> EvaluateInSphere(const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c, const DenseVector<double, 3>& d, const DenseVector<double, 3>& e)
{
    return EvaluateStages<3>(
        5,
        [&]()
        {
            return FilterInSphere(a, b, c, d, e);
        },
        [&]()
        {
            return ExpansionInSphere(a, b, c, d, e);
        },
        [&](int lowBitExponent)
        {
            return BigInSphere(a, b, c, d, e, lowBitExponent);
        },
        a, b, c, d, e);
}

int Orient2DSign(const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c)
{
    return ToInt(EvaluateOrient2D(a, b, c));
}

int Orient3DSign(const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c, const DenseVector<double, 3>& d)
{
    return ToInt(EvaluateOrient3D(a, b, c, d));
}

int InCircleSign(const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c, const DenseVector<double, 2>& d)
{
    return ToInt(EvaluateInCircle(a, b, c, d));
}

int InSphereSign(const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c, const DenseVector<double, 3>& d, const DenseVector<double, 3>& e)
{
    return ToInt(EvaluateInSphere(a, b, c, d, e));
}

std::optional<PredicateSign> Orient2DExact(const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c)
{
    return ToSign(EvaluateOrient2D(a, b, c));
}

std::optional<PredicateSign> Orient3DExact(const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c, const DenseVector<double, 3>& d)
{
    return ToSign(EvaluateOrient3D(a, b, c, d));
}

std::optional<PredicateSign> InCircleExact(const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c, const DenseVector<double, 2>& d)
{
    return ToSign(EvaluateInCircle(a, b, c, d));
}

std::optional<PredicateSign> InSphereExact(const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c, const DenseVector<double, 3>& d, const DenseVector<double, 3>& e)
{
    return ToSign(EvaluateInSphere(a, b, c, d, e));
}

std::optional<PredicateSign> Orient2DExact(const DVec2& a, const DVec2& b, const DVec2& c)
{
    return Orient2DExact(ToDense2(a), ToDense2(b), ToDense2(c));
}

std::optional<PredicateSign> Orient3DExact(const DVec3& a, const DVec3& b, const DVec3& c, const DVec3& d)
{
    return Orient3DExact(ToDense3(a), ToDense3(b), ToDense3(c), ToDense3(d));
}

std::optional<PredicateSign> InCircleExact(const DVec2& a, const DVec2& b, const DVec2& c, const DVec2& d)
{
    return InCircleExact(ToDense2(a), ToDense2(b), ToDense2(c), ToDense2(d));
}

std::optional<PredicateSign> InSphereExact(const DVec3& a, const DVec3& b, const DVec3& c, const DVec3& d, const DVec3& e)
{
    return InSphereExact(ToDense3(a), ToDense3(b), ToDense3(c), ToDense3(d), ToDense3(e));
}

std::optional<CircumsphereLocation> ClassifyInCircle(const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c, const DenseVector<double, 2>& d)
{
    const std::optional<PredicateSign> orientation = Orient2DExact(a, b, c);
    if (orientation.has_value() == false || *orientation == PredicateSign::Zero)
    {
        // 共線の 3 点には外接円がないため、無効な基準単体として扱います。
        return std::nullopt;
    }
    const std::optional<PredicateSign> raw = InCircleExact(a, b, c, d);
    if (raw.has_value() == false)
    {
        return std::nullopt;
    }
    // 頂点順序を入れ替えると Orient2D と InCircle の符号が同時に反転するため、積は頂点順序に依存しません。
    return ToCircumsphereLocation(static_cast<int>(*orientation) * static_cast<int>(*raw));
}

std::optional<CircumsphereLocation> ClassifyInSphere(const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c, const DenseVector<double, 3>& d, const DenseVector<double, 3>& e)
{
    const std::optional<PredicateSign> orientation = Orient3DExact(a, b, c, d);
    if (orientation.has_value() == false || *orientation == PredicateSign::Zero)
    {
        // 共面の 4 点には外接球が一意に定まらないため、無効な基準単体として扱います。
        return std::nullopt;
    }
    const std::optional<PredicateSign> raw = InSphereExact(a, b, c, d, e);
    if (raw.has_value() == false)
    {
        return std::nullopt;
    }
    return ToCircumsphereLocation(static_cast<int>(*orientation) * static_cast<int>(*raw));
}

std::optional<bool> AreCollinearExact(const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c)
{
    const std::optional<PredicateSign> orientation = Orient2DExact(a, b, c);
    if (orientation.has_value() == false)
    {
        return std::nullopt;
    }
    return *orientation == PredicateSign::Zero;
}

std::optional<bool> AreCollinearExact(const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c)
{
    // (b - a) × (c - a) の z, x, y 成分は、それぞれ xy, yz, zx 平面への射影の Orient2D です。
    const std::optional<PredicateSign> xy = Orient2DExact(DenseVector<double, 2>{a[0], a[1]}, DenseVector<double, 2>{b[0], b[1]}, DenseVector<double, 2>{c[0], c[1]});
    const std::optional<PredicateSign> yz = Orient2DExact(DenseVector<double, 2>{a[1], a[2]}, DenseVector<double, 2>{b[1], b[2]}, DenseVector<double, 2>{c[1], c[2]});
    const std::optional<PredicateSign> zx = Orient2DExact(DenseVector<double, 2>{a[2], a[0]}, DenseVector<double, 2>{b[2], b[0]}, DenseVector<double, 2>{c[2], c[0]});
    if (xy.has_value() == false || yz.has_value() == false || zx.has_value() == false)
    {
        return std::nullopt;
    }
    return *xy == PredicateSign::Zero && *yz == PredicateSign::Zero && *zx == PredicateSign::Zero;
}

std::optional<bool> AreCoplanarExact(const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c, const DenseVector<double, 3>& d)
{
    const std::optional<PredicateSign> orientation = Orient3DExact(a, b, c, d);
    if (orientation.has_value() == false)
    {
        return std::nullopt;
    }
    return *orientation == PredicateSign::Zero;
}

std::optional<bool> IsConvexExact(std::span<const DenseVector<double, 2>> points)
{
    // 非有限の頂点は判定結果に関わらず無効入力として扱うため、先に全頂点を確認します。
    for (const DenseVector<double, 2>& point : points)
    {
        if (std::isfinite(point[0]) == false || std::isfinite(point[1]) == false)
        {
            return std::nullopt;
        }
    }
    if (points.size() < 3)
    {
        return false;
    }
    int sign = 0;
    for (std::size_t i = 0; i < points.size(); ++i)
    {
        const std::optional<PredicateSign> turn = Orient2DExact(points[i], points[(i + 1) % points.size()], points[(i + 2) % points.size()]);
        const int next = static_cast<int>(*turn);
        if (next != 0)
        {
            if (sign != 0 && sign != next)
            {
                return false;
            }
            sign = next;
        }
    }
    return sign != 0;
}

std::optional<SimplexLocation> ClassifyPointInTriangle(const DenseVector<double, 2>& p, const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c)
{
    const std::optional<PredicateSign> orientation = Orient2DExact(a, b, c);
    const std::optional<PredicateSign> edgeA = Orient2DExact(p, b, c);
    const std::optional<PredicateSign> edgeB = Orient2DExact(a, p, c);
    const std::optional<PredicateSign> edgeC = Orient2DExact(a, b, p);
    if (orientation.has_value() == false || edgeA.has_value() == false || edgeB.has_value() == false || edgeC.has_value() == false)
    {
        return std::nullopt;
    }
    if (*orientation == PredicateSign::Zero)
    {
        return std::nullopt;
    }
    // 頂点を p に置き換えた 3 つの三角形の向きは、p の重心座標の符号に対応します。
    // 三角形の向きを掛けて正規化するため、結果は頂点順序に依存しません。
    const int reference = static_cast<int>(*orientation);
    const std::array<int, 3> normalized{reference * static_cast<int>(*edgeA), reference * static_cast<int>(*edgeB), reference * static_cast<int>(*edgeC)};
    bool hasZero = false;
    for (const int value : normalized)
    {
        if (value < 0)
        {
            return SimplexLocation::Outside;
        }
        if (value == 0)
        {
            hasZero = true;
        }
    }
    return hasZero == true ? SimplexLocation::Boundary : SimplexLocation::Inside;
}

std::optional<SimplexLocation> ClassifyPointInTetrahedron(const DenseVector<double, 3>& p, const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c, const DenseVector<double, 3>& d)
{
    const std::optional<PredicateSign> orientation = Orient3DExact(a, b, c, d);
    const std::optional<PredicateSign> faceA = Orient3DExact(p, b, c, d);
    const std::optional<PredicateSign> faceB = Orient3DExact(a, p, c, d);
    const std::optional<PredicateSign> faceC = Orient3DExact(a, b, p, d);
    const std::optional<PredicateSign> faceD = Orient3DExact(a, b, c, p);
    if (orientation.has_value() == false || faceA.has_value() == false || faceB.has_value() == false || faceC.has_value() == false || faceD.has_value() == false)
    {
        return std::nullopt;
    }
    if (*orientation == PredicateSign::Zero)
    {
        return std::nullopt;
    }
    const int reference = static_cast<int>(*orientation);
    const std::array<int, 4> normalized{reference * static_cast<int>(*faceA), reference * static_cast<int>(*faceB), reference * static_cast<int>(*faceC), reference * static_cast<int>(*faceD)};
    bool hasZero = false;
    for (const int value : normalized)
    {
        if (value < 0)
        {
            return SimplexLocation::Outside;
        }
        if (value == 0)
        {
            hasZero = true;
        }
    }
    return hasZero == true ? SimplexLocation::Boundary : SimplexLocation::Inside;
}
std::optional<PredicateEvaluation> EvaluatePowerTest1D(const DenseVector<double, 2>& a, double weightA, const DenseVector<double, 2>& c, double weightC, const DenseVector<double, 2>& b, double weightB)
{
    if (a[0] == c[0] && a[1] == c[1])
    {
        return std::nullopt;
    }
    const int axis = SelectPowerAxis(a, c);
    return EvaluatePowerStages<2>(
        3, std::array<double, 3>{weightA, weightC, weightB},
        [&]()
        {
            return FilterPowerTest1D(a, weightA, c, weightC, b, weightB, axis);
        },
        [&](int lowBitExponent)
        {
            return BigPowerTest1D(a, weightA, c, weightC, b, weightB, axis, lowBitExponent);
        },
        a, c, b);
}

std::optional<PredicateSign> PowerTest1DExact(const DenseVector<double, 2>& a, double weightA, const DenseVector<double, 2>& c, double weightC, const DenseVector<double, 2>& b, double weightB)
{
    return ToSign(EvaluatePowerTest1D(a, weightA, c, weightC, b, weightB));
}

int PowerTestSign1D(const DenseVector<double, 2>& a, double weightA, const DenseVector<double, 2>& c, double weightC, const DenseVector<double, 2>& b, double weightB)
{
    return ToInt(EvaluatePowerTest1D(a, weightA, c, weightC, b, weightB));
}

std::optional<PredicateEvaluation> EvaluatePowerTest2D(const DenseVector<double, 2>& a, double weightA, const DenseVector<double, 2>& b, double weightB, const DenseVector<double, 2>& c, double weightC, const DenseVector<double, 2>& d, double weightD)
{
    return EvaluatePowerStages<2>(
        4, std::array<double, 4>{weightA, weightB, weightC, weightD},
        [&]()
        {
            return FilterPowerTest2D(a, weightA, b, weightB, c, weightC, d, weightD);
        },
        [&](int lowBitExponent)
        {
            return BigPowerTest2D(a, weightA, b, weightB, c, weightC, d, weightD, lowBitExponent);
        },
        a, b, c, d);
}

std::optional<PredicateSign> PowerTest2DExact(const DenseVector<double, 2>& a, double weightA, const DenseVector<double, 2>& b, double weightB, const DenseVector<double, 2>& c, double weightC, const DenseVector<double, 2>& d, double weightD)
{
    return ToSign(EvaluatePowerTest2D(a, weightA, b, weightB, c, weightC, d, weightD));
}

int PowerTestSign2D(const DenseVector<double, 2>& a, double weightA, const DenseVector<double, 2>& b, double weightB, const DenseVector<double, 2>& c, double weightC, const DenseVector<double, 2>& d, double weightD)
{
    return ToInt(EvaluatePowerTest2D(a, weightA, b, weightB, c, weightC, d, weightD));
}

std::optional<PredicateEvaluation> EvaluatePowerTest3D(const DenseVector<double, 3>& a, double weightA, const DenseVector<double, 3>& b, double weightB, const DenseVector<double, 3>& c, double weightC, const DenseVector<double, 3>& d, double weightD, const DenseVector<double, 3>& e, double weightE)
{
    return EvaluatePowerStages<3>(
        5, std::array<double, 5>{weightA, weightB, weightC, weightD, weightE},
        [&]()
        {
            return FilterPowerTest3D(a, weightA, b, weightB, c, weightC, d, weightD, e, weightE);
        },
        [&](int lowBitExponent)
        {
            return BigPowerTest3D(a, weightA, b, weightB, c, weightC, d, weightD, e, weightE, lowBitExponent);
        },
        a, b, c, d, e);
}

std::optional<PredicateSign> PowerTest3DExact(const DenseVector<double, 3>& a, double weightA, const DenseVector<double, 3>& b, double weightB, const DenseVector<double, 3>& c, double weightC, const DenseVector<double, 3>& d, double weightD, const DenseVector<double, 3>& e, double weightE)
{
    return ToSign(EvaluatePowerTest3D(a, weightA, b, weightB, c, weightC, d, weightD, e, weightE));
}

int PowerTestSign3D(const DenseVector<double, 3>& a, double weightA, const DenseVector<double, 3>& b, double weightB, const DenseVector<double, 3>& c, double weightC, const DenseVector<double, 3>& d, double weightD, const DenseVector<double, 3>& e, double weightE)
{
    return ToInt(EvaluatePowerTest3D(a, weightA, b, weightB, c, weightC, d, weightD, e, weightE));
}
}
