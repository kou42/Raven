// Geometry / Tensor ロードマップ T1（T01–T05 Tensor 基本代数）のテストです。
// ヘッダーのみで構成されるため、追加でリンクするソースはありません。
#include "Raven/Math/Tensor/Tensor.h"
#include "Raven/Math/Tensor/TensorOperations.h"
#include "Raven/Math/Tensor/TensorContraction.h"
#include "Raven/Math/AutomaticDifferentiation/Dual.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <random>
#include <type_traits>
using namespace Raven::math;
using namespace Raven::math::tensor;

namespace
{
int g_FailureCount = 0;

// 条件が偽なら名前を出力して失敗数を数えます。全項目を実行してから終了コードで報告します。
void Check(bool condition, const char* name)
{
    if (condition == false)
    {
        std::printf("FAILED: %s\n", name);
        ++g_FailureCount;
    }
}

bool Near(double a, double b, double tolerance)
{
    return std::abs(a - b) <= tolerance * std::max(1.0, std::max(std::abs(a), std::abs(b)));
}

template<std::size_t... Extents>
bool Near(const Tensor<double, Extents...>& a, const Tensor<double, Extents...>& b, double tolerance)
{
    for (std::size_t i = 0; i < Tensor<double, Extents...>::Size; ++i)
    {
        if (Near(a.m_Values[i], b.m_Values[i], tolerance) == false)
        {
            return false;
        }
    }
    return true;
}

template<std::size_t... Extents>
Tensor<double, Extents...> RandomTensor(std::mt19937_64& random)
{
    std::uniform_real_distribution<double> uniform(-2.0, 2.0);
    Tensor<double, Extents...> result;
    for (double& value : result.m_Values)
    {
        value = uniform(random);
    }
    return result;
}

// 0, 1, 2, ... を行優先に並べた整数 Tensor です（成分の取り違えを検出しやすくするため）。
template<std::size_t... Extents>
constexpr Tensor<int, Extents...> Iota(int offset = 0)
{
    Tensor<int, Extents...> result;
    for (std::size_t i = 0; i < Tensor<int, Extents...>::Size; ++i)
    {
        result.m_Values[i] = static_cast<int>(i) + offset;
    }
    return result;
}

// 型制約・軸制約の拒否を requires で確認するための concept です（非テンプレート文脈の requires 式では拒否を false にできないため）。
template<class T, std::size_t... Extents>
concept IsValidTensor = requires
{
    typename Tensor<T, Extents...>;
};

template<class TTensor, std::size_t AxisA, std::size_t AxisB>
concept CanContractSelf = requires(TTensor value)
{
    Contract<AxisA, AxisB>(value);
};

template<class TTensorA, class TTensorB, std::size_t AxisA, std::size_t AxisB>
concept CanContractPairOf = requires(TTensorA a, TTensorB b)
{
    Contract<AxisA, AxisB>(a, b);
};

template<class TTensor, std::size_t... Axes>
concept CanPermute = requires(TTensor value)
{
    Permute<Axes...>(value);
};

template<class TTensor, std::size_t AxisA, std::size_t AxisB>
concept CanSymmetrize = requires(TTensor value)
{
    SymmetrizeAxes<AxisA, AxisB>(value);
};

template<class TTensorA, class TTensorB>
concept CanAdd = requires(TTensorA a, TTensorB b)
{
    a + b;
};

// T01: 型・格納規約
void TestStorage()
{
    using T234 = Tensor<double, 2, 3, 4>;
    static_assert(T234::Rank == 3 && T234::Size == 24);
    static_assert(T234::Extent<0>() == 2 && T234::Extent<1>() == 3 && T234::Extent<2>() == 4);
    static_assert(std::is_same_v<T234::ValueType, double>);
    static_assert(Tensor4<float>::Size == 81 && Tensor2<double>::Rank == 2);

    // 型制約: 階数 0・次元 0・bool・非数値型は拒否されます。
    static_assert(IsValidTensor<double, 3>);
    static_assert(IsValidTensor<int, 2, 2>);
    static_assert(IsValidTensor<Dual<double>, 3, 3>);
    static_assert(IsValidTensor<double> == false);
    static_assert(IsValidTensor<double, 3, 0> == false);
    static_assert(IsValidTensor<bool, 3> == false);
    static_assert(IsValidTensor<const char*, 3> == false);

    // 既定構築はゼロ初期化です。
    const T234 zero;
    Check(std::all_of(zero.m_Values.begin(), zero.m_Values.end(), [](double value)
    {
        return value == 0.0;
    }), "Default construction is zero");
    Check(T234::Filled(1.5).m_Values[23] == 1.5, "Filled");

    // 行優先: 最後の添字の刻み幅が 1。
    Check(T234::Stride(0) == 12 && T234::Stride(1) == 4 && T234::Stride(2) == 1, "Row-major strides");
    Check(T234::LinearIndex({1, 2, 3}) == 23 && T234::LinearIndex({0, 1, 0}) == 4 && T234::LinearIndex({1, 0, 0}) == 12, "LinearIndex");

    bool isRoundTrip = true;
    for (std::size_t linear = 0; linear < T234::Size; ++linear)
    {
        isRoundTrip = isRoundTrip && T234::LinearIndex(T234::MultiIndex(linear)) == linear;
    }
    std::size_t expected = 0;
    for (std::size_t i = 0; i < 2; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            for (std::size_t k = 0; k < 4; ++k)
            {
                isRoundTrip = isRoundTrip && T234::LinearIndex({i, j, k}) == expected && T234::MultiIndex(expected) == T234::Index{i, j, k};
                ++expected;
            }
        }
    }
    Check(isRoundTrip, "LinearIndex / MultiIndex round trip (rank 3)");

    bool isRoundTrip4 = true;
    for (std::size_t linear = 0; linear < Tensor4<double>::Size; ++linear)
    {
        const auto index = Tensor4<double>::MultiIndex(linear);
        isRoundTrip4 = isRoundTrip4 && Tensor4<double>::LinearIndex(index) == linear && linear == ((index[0] * 3 + index[1]) * 3 + index[2]) * 3 + index[3];
    }
    Check(isRoundTrip4, "LinearIndex / MultiIndex round trip (rank 4, index = ((i*3+j)*3+k)*3+l)");

    T234 tensor;
    tensor(1, 2, 3) = 7.0;
    tensor[{0, 1, 2}] = 3.0;
    Check(tensor.m_Values[23] == 7.0 && tensor.m_Values[6] == 3.0 && tensor(0, 1, 2) == 3.0, "operator() / operator[]");

    // 範囲外は Contains / TryAt で値として判定します（operator() の範囲外は assert の契約）。
    Check(T234::Contains({1, 2, 3}) && T234::Contains({2, 0, 0}) == false && T234::Contains({0, 3, 0}) == false && T234::Contains({0, 0, 4}) == false, "Contains");
    Check(tensor.TryAt({1, 2, 3}) == 7.0 && tensor.TryAt({1, 2, 4}).has_value() == false, "TryAt");

    // constexpr で使えることの確認です。
    constexpr Tensor<int, 2, 2> constant(std::array<int, 4>{1, 2, 3, 4});
    static_assert(constant(1, 0) == 3 && constant.TryAt({2, 0}).has_value() == false);
    static_assert(Trace(constant) == 5);
    static_assert(Permute<1, 0>(constant)(0, 1) == 3);
    static_assert(FrobeniusInner(constant, constant) == 30);
    static_assert(TensorProduct(constant, constant)(1, 0, 0, 1) == 6);
    static_assert((constant + constant)(1, 1) == 8);

    // Vector / Matrix との相互変換: Matrix の m[i][j] と Tensor の (i, j) が対応します。
    const Matrix<double, 2, 3> matrix{1, 2, 3, 4, 5, 6};
    const Tensor<double, 2, 3> fromMatrix = ToTensor(matrix);
    Check(fromMatrix(0, 2) == 3 && fromMatrix(1, 0) == 4 && fromMatrix.m_Values == std::array<double, 6>{1, 2, 3, 4, 5, 6}, "ToTensor(Matrix) row-major");
    const Matrix<double, 2, 3> backMatrix = ToMatrix(fromMatrix);
    bool isMatrixRoundTrip = true;
    for (std::size_t row = 0; row < 2; ++row)
    {
        for (std::size_t column = 0; column < 3; ++column)
        {
            isMatrixRoundTrip = isMatrixRoundTrip && backMatrix[row][column] == matrix[row][column];
        }
    }
    Check(isMatrixRoundTrip, "ToMatrix(ToTensor(Matrix)) round trip");
    const DVec3 vector{1, -2, 3};
    Check(ToTensor(vector)(1) == -2 && ToVector(ToTensor(vector)) == vector, "Vector round trip");
    const Vec4 floatVector{1, 2, 3, 4};
    Check(ToVector(ToTensor(floatVector)) == floatVector, "float Vector round trip");
}

// T02: 基本演算
void TestBasicOperations()
{
    std::mt19937_64 random(0x7101);
    using T334 = Tensor<double, 3, 3, 4>;

    // 整数値で厳密に確認できる演算です。
    const auto a = Iota<2, 3>();
    const auto b = Iota<2, 3>(10);
    Check((a + b).m_Values == std::array<int, 6>{10, 12, 14, 16, 18, 20}, "Addition");
    Check((b - a).m_Values == std::array<int, 6>{10, 10, 10, 10, 10, 10}, "Subtraction");
    Check((-a)(1, 2) == -5 && (a * 3)(1, 2) == 15 && (3 * a)(1, 2) == 15 && (b / 2)(0, 1) == 5, "Negation / scalar multiplication / division");
    Check(HadamardProduct(a, b).m_Values == std::array<int, 6>{0, 11, 24, 39, 56, 75}, "HadamardProduct");
    Check(FrobeniusInner(a, b) == 0 * 10 + 1 * 11 + 2 * 12 + 3 * 13 + 4 * 14 + 5 * 15, "FrobeniusInner");
    auto compound = a;
    compound += b;
    compound -= a;
    compound *= 2;
    Check(compound == b * 2, "Compound assignment");
    static_assert(CanAdd<Tensor<int, 2, 3>, Tensor<int, 2, 3>>);
    static_assert(CanAdd<Tensor<int, 2, 3>, Tensor<int, 3, 2>> == false);
    static_assert(CanAdd<Tensor<int, 6>, Tensor<int, 2, 3>> == false);

    // 線形性と内積の性質（ランダム）。
    bool isLinear = true;
    for (int trial = 0; trial < 200; ++trial)
    {
        const T334 x = RandomTensor<3, 3, 4>(random);
        const T334 y = RandomTensor<3, 3, 4>(random);
        const T334 z = RandomTensor<3, 3, 4>(random);
        const double alpha = std::uniform_real_distribution<double>(-3.0, 3.0)(random);
        const double beta = std::uniform_real_distribution<double>(-3.0, 3.0)(random);
        isLinear = isLinear && Near(FrobeniusInner(x * alpha + y * beta, z), alpha * FrobeniusInner(x, z) + beta * FrobeniusInner(y, z), 1e-12);
        isLinear = isLinear && FrobeniusInner(x, y) == FrobeniusInner(y, x);
        isLinear = isLinear && Near(FrobeniusNorm(x) * FrobeniusNorm(x), FrobeniusInner(x, x), 1e-13);
        isLinear = isLinear && Near(FrobeniusNorm(x * alpha), std::abs(alpha) * FrobeniusNorm(x), 1e-13);
        isLinear = isLinear && FrobeniusNorm(x + y) <= FrobeniusNorm(x) + FrobeniusNorm(y) + 1e-12;
        isLinear = isLinear && std::abs(FrobeniusInner(x, y)) <= FrobeniusNorm(x) * FrobeniusNorm(y) + 1e-12;
        isLinear = isLinear && Near(x + y - y, x, 1e-14) && x * 2.0 == x + x;
    }
    Check(isLinear, "Linearity, symmetry, Cauchy-Schwarz, triangle inequality");

    // ノルムの既知値・ゼロ・広い指数範囲・非有限値。
    const Tensor<double, 2> threeFour(std::array<double, 2>{3, -4});
    Check(FrobeniusNorm(threeFour) == 5.0 && MaxAbs(threeFour) == 4.0, "Norm 3-4-5");
    Check(FrobeniusNorm(T334{}) == 0.0 && MaxAbs(T334{}) == 0.0 && IsFinite(T334{}), "Zero tensor");
    const Tensor<double, 2> huge(std::array<double, 2>{1e200, 1e200});
    const Tensor<double, 2> tiny(std::array<double, 2>{1e-200, 1e-200});
    Check(Near(FrobeniusNorm(huge), std::sqrt(2.0) * 1e200, 1e-15) && Near(FrobeniusNorm(tiny), std::sqrt(2.0) * 1e-200, 1e-15), "Norm without overflow / underflow");
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double infinity = std::numeric_limits<double>::infinity();
    const Tensor<double, 3> withNaN(std::array<double, 3>{1, nan, infinity});
    const Tensor<double, 3> withInfinity(std::array<double, 3>{1, -infinity, 2});
    Check(std::isnan(FrobeniusNorm(withNaN)) && std::isnan(MaxAbs(withNaN)) && IsFinite(withNaN) == false, "NaN propagates");
    Check(FrobeniusNorm(withInfinity) == infinity && MaxAbs(withInfinity) == infinity && IsFinite(withInfinity) == false, "Infinity gives +inf");
    Check(std::isnan((withNaN + Tensor<double, 3>::Filled(1.0))(1)) && (withInfinity * 0.0).m_Values[1] != (withInfinity * 0.0).m_Values[1], "Non-finite values propagate through IEEE 754 operations");

    // float と Matrix 版。
    const Tensor<float, 2, 2> floatTensor(std::array<float, 4>{3, 0, 0, -4});
    Check(FrobeniusNorm(floatTensor) == 5.0f && FrobeniusInner(floatTensor, floatTensor) == 25.0f, "float norm");
    const DMat3 matrixA{1, 2, 3, 4, 5, 6, 7, 8, 10};
    const DMat3 matrixB{2, 0, 1, 1, 3, 0, 0, 1, 4};
    Check(FrobeniusInner(matrixA, matrixB) == FrobeniusInner(ToTensor(matrixA), ToTensor(matrixB)) && FrobeniusInner(matrixA, matrixB) == (matrixA.Transposed() * matrixB).Trace(), "Matrix FrobeniusInner = tr(A^T B)");
    Check(Near(FrobeniusNorm(matrixA), FrobeniusNorm(ToDense(matrixA)), 1e-15), "Matrix FrobeniusNorm matches DenseMatrix FrobeniusNorm");

    // Dual 成分（VectorElement）でも型を保つ演算が使えます: d/dt (A(t):A(t)) = 2 A:A'。
    Tensor<Dual<double>, 2> dualTensor;
    dualTensor(0) = Dual<double>(3.0, 1.0);
    dualTensor(1) = Dual<double>(4.0, 2.0);
    const Dual<double> dualInner = FrobeniusInner(dualTensor, dualTensor);
    Check(dualInner.m_Value == 25.0 && dualInner.m_Derivative == 2.0 * (3.0 * 1.0 + 4.0 * 2.0), "Dual FrobeniusInner derivative");
}

// T03: テンソル積
void TestTensorProduct()
{
    std::mt19937_64 random(0x7103);
    const auto a = Iota<2, 3>(1);
    const auto b = Iota<4>(-2);
    const auto product = TensorProduct(a, b);
    static_assert(std::is_same_v<std::remove_const_t<decltype(product)>, Tensor<int, 2, 3, 4>>);
    bool isComponentwise = true;
    for (std::size_t i = 0; i < 2; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            for (std::size_t k = 0; k < 4; ++k)
            {
                isComponentwise = isComponentwise && product(i, j, k) == a(i, j) * b(k);
            }
        }
    }
    Check(isComponentwise, "TensorProduct components (2x3 ⊗ 4)");

    const auto reversed = TensorProduct(b, a);
    static_assert(std::is_same_v<std::remove_const_t<decltype(reversed)>, Tensor<int, 4, 2, 3>>);
    Check(reversed(3, 1, 2) == b(3) * a(1, 2) && Permute<1, 2, 0>(reversed) == product, "TensorProduct order of axes");

    // 双線形性（整数で厳密）。
    const auto c = Iota<2, 3>(5);
    Check(TensorProduct(a * 3 + c, b) == TensorProduct(a, b) * 3 + TensorProduct(c, b), "Bilinear in first argument");
    Check(TensorProduct(a, b * -2 + Iota<4>(7)) == TensorProduct(a, b) * -2 + TensorProduct(a, Iota<4>(7)), "Bilinear in second argument");

    // 既存 OuterProduct との一致（異なる次元）。
    const DVec3 u{1.5, -2, 0.25};
    const DVec2 v{4, -3};
    const Matrix<double, 3, 2> outer = OuterProduct(u, v);
    Check(TensorProduct(u, v) == ToTensor(outer), "TensorProduct(Vector) matches OuterProduct");

    // 行列同士 (A⊗B)ijkl = Aij Bkl。
    bool isMatrixProduct = true;
    for (int trial = 0; trial < 20; ++trial)
    {
        const DMat3 left = ToMatrix(RandomTensor<3, 3>(random));
        const Matrix<double, 2, 3> right = ToMatrix(RandomTensor<2, 3>(random));
        const auto matrixProduct = TensorProduct(left, right);
        static_assert(std::is_same_v<std::remove_const_t<decltype(matrixProduct)>, Tensor<double, 3, 3, 2, 3>>);
        for (std::size_t linear = 0; linear < matrixProduct.Size; ++linear)
        {
            const auto index = matrixProduct.MultiIndex(linear);
            isMatrixProduct = isMatrixProduct && matrixProduct.m_Values[linear] == left[index[0]][index[1]] * right[index[2]][index[3]];
        }
    }
    Check(isMatrixProduct, "TensorProduct(Matrix, Matrix)");
}

// T04: 縮約
void TestContraction()
{
    std::mt19937_64 random(0x7104);

    // 二つの Tensor 間の縮約 <1, 0> は行列積、<0, 0> は内積、行列とベクトルの <1, 0> は Matrix * Vector です。
    const Matrix<double, 2, 3> left{1, 2, 3, 4, 5, 6};
    const Matrix<double, 3, 4> right{1, 0, 2, -1, 3, 1, 0, 2, -2, 4, 1, 0};
    const auto contracted = Contract<1, 0>(ToTensor(left), ToTensor(right));
    static_assert(std::is_same_v<std::remove_const_t<decltype(contracted)>, Tensor<double, 2, 4>>);
    Check(contracted == ToTensor(left * right), "Contract<1, 0> equals matrix product");
    const auto transposedProduct = Contract<0, 0>(ToTensor(left), ToTensor(Matrix<double, 2, 2>{1, 2, 3, 4}));
    Check(transposedProduct == ToTensor(left.Transposed() * Matrix<double, 2, 2>{1, 2, 3, 4}), "Contract<0, 0> equals A^T B");
    const DVec3 x{1, -2, 0.5};
    const DVec3 y{3, 4, -8};
    const double dot = Contract<0, 0>(ToTensor(x), ToTensor(y));
    Check(dot == DVec3::Dot(x, y), "Contract of vectors equals dot product");
    const DMat3 matrix{1, 2, 3, 4, 5, 6, 7, 8, 10};
    Check(ToVector(Contract<1, 0>(ToTensor(matrix), ToTensor(x))) == matrix * x, "Contract<1, 0> equals Matrix * Vector");
    Check(Trace(ToTensor(matrix)) == matrix.Trace() && Contract<1, 0>(ToTensor(matrix)) == matrix.Trace(), "Trace");

    // 単一 Tensor の縮約と明示ループ。
    const auto rank3 = Iota<3, 2, 3>();
    const auto traced = Contract<0, 2>(rank3);
    static_assert(std::is_same_v<std::remove_const_t<decltype(traced)>, Tensor<int, 2>>);
    bool isExplicit = true;
    for (std::size_t j = 0; j < 2; ++j)
    {
        int sum = 0;
        for (std::size_t k = 0; k < 3; ++k)
        {
            sum += rank3(k, j, k);
        }
        isExplicit = isExplicit && traced(j) == sum;
    }
    Check(isExplicit && Contract<2, 0>(rank3) == traced, "Contract<0, 2> of rank 3 equals explicit loop (axis order irrelevant)");

    // 四階 Tensor の部分 Trace と、二つの四階 Tensor の縮約を明示ループで確認します。
    const auto c4 = RandomTensor<3, 3, 3, 3>(random);
    const auto partial = Contract<1, 2>(c4);
    bool isPartial = true;
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t l = 0; l < 3; ++l)
        {
            double sum = 0;
            for (std::size_t k = 0; k < 3; ++k)
            {
                sum += c4(i, k, k, l);
            }
            isPartial = isPartial && Near(partial(i, l), sum, 1e-14);
        }
    }
    Check(isPartial, "Contract<1, 2> of rank 4");
    const auto d3 = RandomTensor<3, 2, 3>(random);
    const auto pair = Contract<3, 0>(c4, d3);
    static_assert(std::is_same_v<std::remove_const_t<decltype(pair)>, Tensor<double, 3, 3, 3, 2, 3>>);
    bool isPair = true;
    for (std::size_t linear = 0; linear < pair.Size; ++linear)
    {
        const auto index = pair.MultiIndex(linear);
        double sum = 0;
        for (std::size_t m = 0; m < 3; ++m)
        {
            sum += c4(index[0], index[1], index[2], m) * d3(m, index[3], index[4]);
        }
        isPair = isPair && Near(pair.m_Values[linear], sum, 1e-14);
    }
    Check(isPair, "Contract<3, 0> of rank 4 and rank 3");

    // 軸の重複・範囲外・次元不一致は拒否されます。
    static_assert(CanContractSelf<Tensor<double, 3, 3>, 0, 1>);
    static_assert(CanContractSelf<Tensor<double, 3, 3>, 0, 0> == false);
    static_assert(CanContractSelf<Tensor<double, 3, 3>, 0, 2> == false);
    static_assert(CanContractSelf<Tensor<double, 2, 3>, 0, 1> == false);
    static_assert(CanContractSelf<Tensor<double, 3>, 0, 0> == false);
    static_assert(CanContractPairOf<Tensor<double, 2, 3>, Tensor<double, 3, 4>, 1, 0>);
    static_assert(CanContractPairOf<Tensor<double, 2, 3>, Tensor<double, 3, 4>, 0, 0> == false);
    static_assert(CanContractPairOf<Tensor<double, 2, 3>, Tensor<double, 3, 4>, 2, 0> == false);
    static_assert(CanContractPairOf<Tensor<double, 2, 3>, Tensor<double, 3, 4>, 1, 2> == false);
}

// T05: 二重縮約・置換
void TestDoubleContractionAndPermutation()
{
    std::mt19937_64 random(0x7105);
    const auto c4 = RandomTensor<3, 3, 3, 3>(random);
    const auto d4 = RandomTensor<3, 3, 3, 3>(random);
    const auto x = RandomTensor<3, 3>(random);

    bool isRight = true;
    bool isLeft = true;
    const auto cx = DoubleContract(c4, x);
    const auto xc = DoubleContract(x, c4);
    for (std::size_t i = 0; i < 3; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            double right = 0;
            double left = 0;
            for (std::size_t k = 0; k < 3; ++k)
            {
                for (std::size_t l = 0; l < 3; ++l)
                {
                    right += c4(i, j, k, l) * x(k, l);
                    left += x(k, l) * c4(k, l, i, j);
                }
            }
            isRight = isRight && Near(cx(i, j), right, 1e-14);
            isLeft = isLeft && Near(xc(i, j), left, 1e-14);
        }
    }
    Check(isRight, "(C:X)ij = Σkl Cijkl Xkl");
    Check(isLeft, "(X:C)kl = Σij Xij Cijkl");
    Check(Near(cx, Contract<2, 3>(Contract<3, 1>(c4, x)), 1e-13), "C:X equals two single contractions");
    Check(Near(FrobeniusInner(x, cx), FrobeniusInner(xc, x), 1e-13), "X:(C:X) = (X:C):X");

    bool isFourth = true;
    const auto cd = DoubleContract(c4, d4);
    for (std::size_t linear = 0; linear < cd.Size; ++linear)
    {
        const auto index = cd.MultiIndex(linear);
        double sum = 0;
        for (std::size_t k = 0; k < 3; ++k)
        {
            for (std::size_t l = 0; l < 3; ++l)
            {
                sum += c4(index[0], index[1], k, l) * d4(k, l, index[2], index[3]);
            }
        }
        isFourth = isFourth && Near(cd.m_Values[linear], sum, 1e-14);
    }
    Check(isFourth, "(C:D)ijmn = Σkl Cijkl Dklmn");
    Check(Near(DoubleContract(cd, x), DoubleContract(c4, DoubleContract(d4, x)), 1e-13), "(C:D):X = C:(D:X)");
    Check(ToTensor(DoubleContract(c4, ToMatrix(x))) == cx && ToTensor(DoubleContract(ToMatrix(x), c4)) == xc, "Matrix overloads");

    // 非正方形の組み合わせ (2×3×4×5):(4×5)。
    const auto rectangular = RandomTensor<2, 3, 4, 5>(random);
    const auto rectangularX = RandomTensor<4, 5>(random);
    const auto rectangularResult = DoubleContract(rectangular, rectangularX);
    bool isRectangular = true;
    for (std::size_t i = 0; i < 2; ++i)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            double sum = 0;
            for (std::size_t k = 0; k < 4; ++k)
            {
                for (std::size_t l = 0; l < 5; ++l)
                {
                    sum += rectangular(i, j, k, l) * rectangularX(k, l);
                }
            }
            isRectangular = isRectangular && Near(rectangularResult(i, j), sum, 1e-14);
        }
    }
    Check(isRectangular, "DoubleContract rectangular");

    // 等方弾性の例 Cijkl = λ δij δkl + μ (δik δjl + δil δjk) では、対称 ε に対し C:ε = λ tr(ε) I + 2μ ε です。
    const double lambda = 1.25;
    const double mu = 0.75;
    Tensor4<double> isotropic;
    for (std::size_t linear = 0; linear < isotropic.Size; ++linear)
    {
        const auto index = isotropic.MultiIndex(linear);
        const auto delta = [](std::size_t a, std::size_t b)
        {
            return a == b ? 1.0 : 0.0;
        };
        isotropic.m_Values[linear] = lambda * delta(index[0], index[1]) * delta(index[2], index[3]) + mu * (delta(index[0], index[2]) * delta(index[1], index[3]) + delta(index[0], index[3]) * delta(index[1], index[2]));
    }
    const auto strain = SymmetrizeAxes<0, 1>(x);
    const auto stress = DoubleContract(isotropic, strain);
    const auto expectedStress = ToTensor(DMat3::Identity()) * (lambda * Trace(strain)) + strain * (2.0 * mu);
    Check(Near(stress, expectedStress, 1e-14), "Isotropic elasticity C:eps = lambda tr(eps) I + 2 mu eps");

    // 置換: 定義 B[i] = A[j]、j[Pk] = ik を明示ループで確認し、逆置換で往復します。
    const auto source = Iota<2, 3, 4, 5>();
    const auto permuted = Permute<2, 0, 3, 1>(source);
    static_assert(std::is_same_v<std::remove_const_t<decltype(permuted)>, Tensor<int, 4, 2, 5, 3>>);
    bool isPermutation = true;
    for (std::size_t linear = 0; linear < source.Size; ++linear)
    {
        const auto j = source.MultiIndex(linear);
        isPermutation = isPermutation && permuted(j[2], j[0], j[3], j[1]) == source.m_Values[linear];
    }
    Check(isPermutation, "Permute<2, 0, 3, 1> definition");
    Check(InversePermute<2, 0, 3, 1>(permuted) == source, "InversePermute round trip");
    Check(Permute<1, 3, 0, 2>(permuted) == source, "Permute by inverse permutation round trip");
    Check(Permute<0, 1, 2, 3>(source) == source, "Identity permutation");
    Check(Permute<1, 2, 0>(Permute<1, 2, 0>(Permute<1, 2, 0>(Iota<2, 3, 4>()))) == Iota<2, 3, 4>(), "Cyclic permutation cubed is identity");
    static_assert(CanPermute<Tensor<int, 2, 3, 4>, 2, 0, 1>);
    static_assert(CanPermute<Tensor<int, 2, 3, 4>, 0, 0, 1> == false);
    static_assert(CanPermute<Tensor<int, 2, 3, 4>, 0, 1> == false);
    static_assert(CanPermute<Tensor<int, 2, 3, 4>, 0, 1, 3> == false);

    // 転置は既存 Matrix::Transposed と一致し、対称化は対称・冪等です。
    const Matrix<double, 2, 3> rectangularMatrix{1, 2, 3, 4, 5, 6};
    Check(Transpose(ToTensor(rectangularMatrix)) == ToTensor(rectangularMatrix.Transposed()), "Transpose matches Matrix::Transposed");
    const auto symmetric = SymmetrizeAxes<0, 1>(x);
    Check(symmetric == Transpose(symmetric) && SymmetrizeAxes<0, 1>(symmetric) == symmetric, "SymmetrizeAxes is symmetric and idempotent");
    Check(Near(symmetric, (x + Transpose(x)) * 0.5, 1e-15), "SymmetrizeAxes = (A + A^T) / 2");
    const auto minor = SymmetrizeAxes<0, 1>(c4);
    Check(minor == Permute<1, 0, 2, 3>(minor) && Near(minor, (c4 + Permute<1, 0, 2, 3>(c4)) * 0.5, 1e-15), "SymmetrizeAxes on rank 4");
    Check(SymmetrizeAxes<0, 1>(isotropic) == isotropic && SymmetrizeAxes<2, 3>(isotropic) == isotropic, "Isotropic tensor has minor symmetries");
    static_assert(CanSymmetrize<Tensor<double, 3, 3>, 0, 1>);
    static_assert(CanSymmetrize<Tensor<double, 2, 3>, 0, 1> == false);
    static_assert(CanSymmetrize<Tensor<int, 3, 3>, 0, 1> == false);
}
}

int main()
{
    TestStorage();
    TestBasicOperations();
    TestTensorProduct();
    TestContraction();
    TestDoubleContractionAndPermutation();
    if (g_FailureCount != 0)
    {
        std::printf("MathTensorAlgebra tests failed: %d\n", g_FailureCount);
        return 1;
    }
    std::printf("MathTensorAlgebra tests passed\n");
    return 0;
}
