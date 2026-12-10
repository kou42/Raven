#include "Raven/Math/Precision/RobustPredicate.h"
#include "Raven/Math/Precision/DoubleWord.h"
#include <cmath>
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
}

int Orient2DSign(const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c)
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
    const Expansion acx = Difference(a[0], c[0]);
    const Expansion acy = Difference(a[1], c[1]);
    const Expansion bcx = Difference(b[0], c[0]);
    const Expansion bcy = Difference(b[1], c[1]);
    return Sign(Determinant2(acx, acy, bcx, bcy));
}

int Orient3DSign(const DenseVector<double, 3>& a, const DenseVector<double, 3>& b, const DenseVector<double, 3>& c, const DenseVector<double, 3>& d)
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

int InCircleSign(const DenseVector<double, 2>& a, const DenseVector<double, 2>& b, const DenseVector<double, 2>& c, const DenseVector<double, 2>& d)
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
}
