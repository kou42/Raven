#include "AiTestSupport.h"
#include "Raven/AI/Numerics/AiKernels.h"
#include "Raven/AI/Numerics/BatchMatrix.h"
#include "Raven/AI/Numerics/StableMath.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
#include "Raven/Math/Random/RandomDistribution.h"

#include <array>
#include <limits>
#include <type_traits>

namespace
{
namespace Ai = Raven::ai;
namespace Math = Raven::math;
using AiTest::Check;
using AiTest::CheckStatus;
using AiTest::Near;
using AiStatus = Ai::AiStatus;
using TensorShape = Ai::TensorShape;

template<class T>
Ai::BatchMatrix<T> Make(std::size_t rows, std::size_t columns, std::initializer_list<T> values)
{
    Ai::BatchMatrix<T> matrix;
    CheckStatus(matrix.Assign(TensorShape{ rows, columns }, std::span<const T>(values.begin(), values.size())),
        AiStatus::Success, "matrix fixture");
    return matrix;
}

template<class T>
bool HasValues(const Ai::BatchMatrix<T>& matrix, std::initializer_list<T> expected)
{
    const std::span<const T> values = matrix.GetValues();
    return std::equal(values.begin(), values.end(), expected.begin(), expected.end());
}

void TestShapeAndStorage()
{
    std::size_t count = 123;
    CheckStatus(TensorShape{ 0, 3 }.ComputeElementCount(8, count), AiStatus::InvalidInput, "zero rows");
    CheckStatus(TensorShape{ 3, 0 }.ComputeElementCount(8, count), AiStatus::InvalidInput, "zero columns");
    constexpr std::size_t huge = std::numeric_limits<std::size_t>::max();
    CheckStatus(TensorShape{ huge, 2 }.ComputeElementCount(8, count), AiStatus::LimitReached, "row overflow");
    CheckStatus(TensorShape{ huge / 2 + 1, 2 }.ComputeElementCount(8, count), AiStatus::LimitReached, "product wraps to zero");
    CheckStatus(TensorShape{ 1, huge / 8 + 1 }.ComputeElementCount(8, count), AiStatus::LimitReached, "byte overflow");
    Check(count == 123, "rejected shape keeps output");
    const std::size_t limit = TensorShape::s_MaxBytes / 8;
    CheckStatus(TensorShape{ 1, limit }.ComputeElementCount(8, count), AiStatus::Success, "limit is allowed");
    Check(count == limit, "limit count");
    CheckStatus(TensorShape{ 1, limit + 1 }.ComputeElementCount(8, count), AiStatus::LimitReached, "limit + 1");

    auto matrix = Make<double>(2, 2, { 1, 2, 3, 4 });
    CheckStatus(matrix.Resize(TensorShape{ huge, huge }), AiStatus::LimitReached, "resize limit");
    CheckStatus(matrix.Resize(TensorShape{ 0, 1 }), AiStatus::InvalidInput, "resize empty");
    const std::array<double, 3> tooFew{};
    CheckStatus(matrix.Assign(TensorShape{ 2, 2 }, tooFew), AiStatus::ShapeMismatch, "assign count");
    Check(matrix.GetShape() == TensorShape{ 2, 2 } && HasValues(matrix, { 1.0, 2.0, 3.0, 4.0 }), "failed resize keeps matrix");
    CheckStatus(matrix.Assign(TensorShape{ 1, 2 }, matrix.GetValues().subspan(2)), AiStatus::Success, "assign from itself");
    Check(HasValues(matrix, { 3.0, 4.0 }), "assign from itself values");
    CheckStatus(matrix.Resize(TensorShape{ 2, 1 }), AiStatus::Success, "resize");
    Check(HasValues(matrix, { 0.0, 0.0 }), "resize clears");

    double value = 0.0;
    Check(Ai::MatrixView<double>().IsValid() == false, "default view");
    Check(Ai::MatrixView<double>(&value, 1, 1).IsValid(), "single view");
    Check(Ai::MatrixView<double>(nullptr, 1, 1).IsValid() == false, "null view");
    Check(Ai::MatrixView<double>(&value, 2, 2, 1).IsValid() == false, "short stride");
    Check(Ai::MatrixView<double>(&value, huge, 2, 2).IsValid() == false, "view overflow");
    // 隣り合うだけの領域は重なりではありません。1要素でも共有すれば重なりです。
    std::array<double, 4> storage{};
    const Ai::MatrixView<double> front(storage.data(), 1, 2);
    Check(Ai::Overlaps(front, Ai::MatrixView<double>(storage.data() + 2, 1, 2)) == false, "adjacent views");
    Check(Ai::Overlaps(Ai::MatrixView<double>(storage.data() + 2, 1, 2), front) == false, "adjacent views reversed");
    Check(Ai::Overlaps(front, Ai::MatrixView<double>(storage.data() + 1, 1, 2)), "shared element");
    static_assert(std::is_convertible_v<Ai::MatrixView<double>, Ai::ConstMatrixView<double>>);
    static_assert(std::is_convertible_v<Ai::ConstMatrixView<double>, Ai::MatrixView<double>> == false);
}

template<class T>
void TestKernels()
{
    const auto left = Make<T>(2, 3, { 1, 2, 3, 4, 5, 6 });
    const auto right = Make<T>(3, 2, { 7, 8, 9, 10, 11, 12 });
    Ai::BatchMatrix<T> output;
    CheckStatus(output.Resize(TensorShape{ 2, 2 }), AiStatus::Success, "output");
    CheckStatus(Ai::MatMul(left.GetView(), right.GetView(), output.GetView()), AiStatus::Success, "MatMul");
    Check(HasValues<T>(output, { 58, 64, 139, 154 }), "MatMul hand calculation");
    CheckStatus(Ai::MatMulTransposeRight(left.GetView(), left.GetView(), output.GetView()), AiStatus::Success, "A·Aᵀ");
    Check(HasValues<T>(output, { 14, 32, 32, 77 }), "A·Aᵀ hand calculation");
    CheckStatus(Ai::MatMulTransposeLeft(right.GetView(), right.GetView(), output.GetView()), AiStatus::Success, "BᵀB");
    Check(HasValues<T>(output, { 251, 278, 278, 308 }), "BᵀB hand calculation");

    Ai::BatchMatrix<T> transposed;
    CheckStatus(transposed.Resize(TensorShape{ 3, 2 }), AiStatus::Success, "transpose output");
    CheckStatus(Ai::Transpose(left.GetView(), transposed.GetView()), AiStatus::Success, "transpose");
    Check(HasValues<T>(transposed, { 1, 4, 2, 5, 3, 6 }), "transpose values");

    auto values = Make<T>(2, 2, { 1, 2, 3, 4 });
    const auto bias = Make<T>(1, 2, { 10, 20 });
    CheckStatus(Ai::AddBias(bias.GetView(), values.GetView()), AiStatus::Success, "bias");
    Check(HasValues<T>(values, { 11, 22, 13, 24 }), "bias values");
    auto sum = Make<T>(1, 2, { 0, 0 });
    CheckStatus(Ai::SumRows(values.GetView(), sum.GetView()), AiStatus::Success, "sum rows");
    Check(HasValues<T>(sum, { 24, 46 }), "sum rows values");
    CheckStatus(Ai::AddScaled(-2, bias.GetView(), sum.GetView()), AiStatus::Success, "add scaled");
    Check(HasValues<T>(sum, { 4, 6 }), "add scaled values");
    CheckStatus(Ai::Transform(sum.GetView(), [](T value) { return value * value; }, sum.GetView()), AiStatus::Success, "in-place");
    Check(HasValues<T>(sum, { 16, 36 }), "in-place values");

    T scalar = 0;
    CheckStatus(Ai::Dot(bias.GetView(), sum.GetView(), scalar), AiStatus::Success, "dot");
    Check(scalar == T(880), "dot value");
    const auto prediction = Make<T>(2, 2, { 1, 2, 3, 4 });
    const auto target = Make<T>(2, 2, { 0, 0, 3, 1 });
    CheckStatus(Ai::MeanSquaredError(prediction.GetView(), target.GetView(), scalar), AiStatus::Success, "mse");
    Check(scalar == T(7), "mse divides by rows only");
}

// 固定サイズの既存実装を参照値として、乱数の行列で比べます。
template<class T>
void TestAgainstDenseMultiply(T tolerance)
{
    Math::Xoshiro256StarStar engine(20261230);
    Math::DenseMatrixRect<T, 5, 7> denseLeft{};
    Math::DenseMatrixRect<T, 7, 4> denseRight{};
    Ai::BatchMatrix<T> left;
    Ai::BatchMatrix<T> right;
    Ai::BatchMatrix<T> output;
    Ai::BatchMatrix<T> rightTransposed;
    Ai::BatchMatrix<T> leftTransposed;
    CheckStatus(left.Resize(TensorShape{ 5, 7 }), AiStatus::Success, "left");
    CheckStatus(right.Resize(TensorShape{ 7, 4 }), AiStatus::Success, "right");
    CheckStatus(output.Resize(TensorShape{ 5, 4 }), AiStatus::Success, "output");
    CheckStatus(rightTransposed.Resize(TensorShape{ 4, 7 }), AiStatus::Success, "right transposed");
    CheckStatus(leftTransposed.Resize(TensorShape{ 7, 5 }), AiStatus::Success, "left transposed");
    for (std::size_t inner = 0; inner < 7; ++inner)
    {
        for (std::size_t row = 0; row < 5; ++row)
        {
            denseLeft[row][inner] = Math::SampleUniform(engine, T(-2), T(2));
            left(row, inner) = denseLeft[row][inner];
        }
        for (std::size_t column = 0; column < 4; ++column)
        {
            denseRight[inner][column] = Math::SampleUniform(engine, T(-2), T(2));
            right(inner, column) = denseRight[inner][column];
        }
    }
    const auto expected = Math::DenseMultiply(denseLeft, denseRight);
    const auto matches = [&]()
    {
        for (std::size_t row = 0; row < 5; ++row)
        {
            for (std::size_t column = 0; column < 4; ++column)
            {
                if (std::abs(output(row, column) - expected[row][column]) > tolerance)
                {
                    return false;
                }
            }
        }
        return true;
    };
    CheckStatus(Ai::MatMul(left.GetView(), right.GetView(), output.GetView()), AiStatus::Success, "reference MatMul");
    Check(matches(), "MatMul matches DenseMultiply");
    output.Fill(0);
    CheckStatus(Ai::Transpose(right.GetView(), rightTransposed.GetView()), AiStatus::Success, "transpose right");
    CheckStatus(Ai::MatMulTransposeRight(left.GetView(), rightTransposed.GetView(), output.GetView()), AiStatus::Success, "right");
    Check(matches(), "MatMulTransposeRight matches DenseMultiply");
    output.Fill(0);
    CheckStatus(Ai::Transpose(left.GetView(), leftTransposed.GetView()), AiStatus::Success, "transpose left");
    CheckStatus(Ai::MatMulTransposeLeft(leftTransposed.GetView(), right.GetView(), output.GetView()), AiStatus::Success, "left");
    Check(matches(), "MatMulTransposeLeft matches DenseMultiply");
}

void TestStride()
{
    // 幅4の領域の左2列だけを参照します。右2列は番兵で、読み書きされないことを確認します。
    std::array<double, 8> input{ 1, 2, std::nan(""), std::nan(""), 3, 4, std::nan(""), std::nan("") };
    std::array<double, 8> output{ 0, 0, -7, -7, 0, 0, -7, -7 };
    const Ai::MatrixView<double> inputView(input.data(), 2, 2, 4);
    const Ai::MatrixView<double> outputView(output.data(), 2, 2, 4);
    CheckStatus(Ai::MatMul(inputView, inputView, outputView), AiStatus::Success, "strided MatMul");
    Check((output == std::array<double, 8>{ 7, 10, -7, -7, 15, 22, -7, -7 }), "stride gap untouched");
    CheckStatus(Ai::Transpose(inputView, outputView), AiStatus::Success, "strided transpose");
    Check((output == std::array<double, 8>{ 1, 3, -7, -7, 2, 4, -7, -7 }), "strided transpose values");
}

// すべてのkernelで、拒否したときに出力先が変わらないことを確認します。
template<class TCall>
void CheckRejected(TCall call, AiStatus expected, const char* pName)
{
    auto output = Make<double>(2, 2, { -1, -2, -3, -4 });
    CheckStatus(call(output.GetView()), expected, pName);
    Check(HasValues(output, { -1.0, -2.0, -3.0, -4.0 }), pName);
}

void TestRejection()
{
    using View = Ai::MatrixView<double>;
    const auto square = Make<double>(2, 2, { 1, 2, 3, 4 });
    const auto wide = Make<double>(3, 3, { 1, 2, 3, 4, 5, 6, 7, 8, 9 });
    const auto good = square.GetView();
    const Ai::ConstMatrixView<double> empty;
    for (const double invalid : { std::nan(""), std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity() })
    {
        const auto badMatrix = Make<double>(2, 2, { 1, 2, 3, invalid });
        const auto bad = badMatrix.GetView();
        const auto badRow = Make<double>(1, 2, { 1, invalid });
        CheckRejected([&](View out) { return Ai::MatMul(bad, good, out); }, AiStatus::NonFiniteInput, "MatMul left nonfinite");
        CheckRejected([&](View out) { return Ai::MatMul(good, bad, out); }, AiStatus::NonFiniteInput, "MatMul right nonfinite");
        CheckRejected([&](View out) { return Ai::MatMulTransposeRight(good, bad, out); }, AiStatus::NonFiniteInput, "right nonfinite");
        CheckRejected([&](View out) { return Ai::MatMulTransposeLeft(bad, good, out); }, AiStatus::NonFiniteInput, "left nonfinite");
        CheckRejected([&](View out) { return Ai::Transpose(bad, out); }, AiStatus::NonFiniteInput, "transpose nonfinite");
        CheckRejected([&](View out) { return Ai::AddBias(badRow.GetView(), out); }, AiStatus::NonFiniteInput, "bias nonfinite");
        CheckRejected([&](View out) { return Ai::AddScaled(1.0, bad, out); }, AiStatus::NonFiniteInput, "scaled nonfinite");
        CheckRejected([&](View out) { return Ai::AddScaled(invalid, good, out); }, AiStatus::NonFiniteInput, "scale nonfinite");
        CheckRejected([&](View out) { return Ai::SumRows(bad, View(out.GetData(), 1, 2)); }, AiStatus::NonFiniteInput, "sum nonfinite");
        CheckRejected([&](View out) { return Ai::Transform(bad, [](double x) { return x; }, out); }, AiStatus::NonFiniteInput, "transform nonfinite");
        double scalar = -5.0;
        CheckStatus(Ai::Dot(good, bad, scalar), AiStatus::NonFiniteInput, "dot nonfinite");
        CheckStatus(Ai::MeanSquaredError(bad, good, scalar), AiStatus::NonFiniteInput, "mse nonfinite");
        Check(scalar == -5.0, "scalar unchanged");
    }
    const auto mismatch = wide.GetView();
    CheckRejected([&](View out) { return Ai::MatMul(good, mismatch, out); }, AiStatus::ShapeMismatch, "MatMul inner");
    CheckRejected([&](View out) { return Ai::MatMul(mismatch, mismatch, out); }, AiStatus::ShapeMismatch, "MatMul output");
    CheckRejected([&](View out) { return Ai::MatMulTransposeRight(good, mismatch, out); }, AiStatus::ShapeMismatch, "right shape");
    CheckRejected([&](View out) { return Ai::MatMulTransposeLeft(good, mismatch, out); }, AiStatus::ShapeMismatch, "left shape");
    CheckRejected([&](View out) { return Ai::Transpose(mismatch, out); }, AiStatus::ShapeMismatch, "transpose shape");
    CheckRejected([&](View out) { return Ai::AddBias(good, out); }, AiStatus::ShapeMismatch, "bias rows");
    CheckRejected([&](View out) { return Ai::AddScaled(1.0, mismatch, out); }, AiStatus::ShapeMismatch, "scaled shape");
    CheckRejected([&](View out) { return Ai::SumRows(good, out); }, AiStatus::ShapeMismatch, "sum rows output");
    CheckRejected([&](View out) { return Ai::MatMul(empty, good, out); }, AiStatus::InvalidInput, "MatMul empty");
    CheckRejected([&](View out) { return Ai::Transpose(empty, out); }, AiStatus::InvalidInput, "transpose empty");
    CheckRejected([&](View out) { return Ai::AddBias(empty, out); }, AiStatus::InvalidInput, "bias empty");
    CheckRejected([&](View out) { return Ai::AddScaled(1.0, empty, out); }, AiStatus::InvalidInput, "scaled empty");
    CheckRejected([&](View out) { return Ai::MatMul(good, good, View(out.GetData(), 2, 2, 1)); }, AiStatus::InvalidInput, "bad stride");
    CheckRejected([&](View out) { return Ai::MatMul(out, good, out); }, AiStatus::AliasedOutput, "MatMul alias left");
    CheckRejected([&](View out) { return Ai::MatMul(good, out, out); }, AiStatus::AliasedOutput, "MatMul alias right");
    CheckRejected([&](View out) { return Ai::Transpose(out, out); }, AiStatus::AliasedOutput, "transpose alias");
    CheckRejected([&](View out) { return Ai::AddScaled(1.0, out, out); }, AiStatus::AliasedOutput, "scaled alias");
    CheckRejected([&](View out) { return Ai::AddBias(View(out.GetData() + 2, 1, 2), out); }, AiStatus::AliasedOutput, "bias alias");
    // 1要素だけずれた重なりは、その場の更新として許可しません。
    CheckRejected([&](View out)
        {
            return Ai::Transform(View(out.GetData(), 1, 3), [](double x) { return x + 1.0; }, View(out.GetData() + 1, 1, 3));
        }, AiStatus::AliasedOutput, "transform shifted alias");

    const auto large = Make<double>(2, 2, { 1e200, 1e200, 1e200, 1e200 });
    Ai::BatchMatrix<double> output;
    CheckStatus(output.Resize(TensorShape{ 2, 2 }), AiStatus::Success, "overflow output");
    CheckStatus(Ai::MatMul(large.GetView(), large.GetView(), output.GetView()), AiStatus::NumericalFailure, "MatMul overflow");
    double scalar = -5.0;
    CheckStatus(Ai::Dot(large.GetView(), large.GetView(), scalar), AiStatus::NumericalFailure, "dot overflow");
    CheckStatus(Ai::MeanSquaredError(large.GetView(), good, scalar), AiStatus::NumericalFailure, "mse overflow");
    CheckStatus(Ai::Dot(good, mismatch, scalar), AiStatus::ShapeMismatch, "dot shape");
    CheckStatus(Ai::MeanSquaredError(good, empty, scalar), AiStatus::InvalidInput, "mse empty");
    Check(scalar == -5.0, "scalar unchanged after overflow");
}

template<class T>
void TestStableMath(double tolerance)
{
    Check(Ai::Sigmoid(T(0)) == T(0.5), "sigmoid 0");
    Check(Near(Ai::Sigmoid(T(2)), 0.88079707797788243, tolerance), "sigmoid 2");
    Check(Near(Ai::Sigmoid(T(-2)), 0.11920292202211757, tolerance), "sigmoid -2");
    Check(Ai::Sigmoid(T(1000)) == T(1) && Ai::Sigmoid(T(-1000)) == T(0), "sigmoid extreme");
    Check(Near(Ai::Softplus(T(0)), 0.69314718055994529, tolerance), "softplus 0");
    Check(Ai::Softplus(T(1000)) == T(1000) && Ai::Softplus(T(-1000)) == T(0), "softplus extreme");
    Check(Near(Ai::BinaryCrossEntropyWithLogit(T(2), T(1)), 0.12692801104297250, tolerance), "bce positive");
    Check(Near(Ai::BinaryCrossEntropyWithLogit(T(2), T(0)), 2.1269280110429727, tolerance * 4), "bce negative");
    Check(Near(Ai::BinaryCrossEntropyWithLogit(T(-2), T(0.25)), 0.62692801104297250, tolerance), "bce soft target");
    Check(Ai::BinaryCrossEntropyWithLogit(T(1000), T(1)) == T(0), "bce extreme correct");
    Check(Ai::BinaryCrossEntropyWithLogit(T(1000), T(0)) == T(1000), "bce extreme wrong");
    Check(Ai::BinaryCrossEntropyWithLogit(T(-1000), T(1)) == T(1000), "bce extreme missed");

    const std::array<T, 3> logits{ T(1000), T(1000), T(-1000) };
    T value = 0;
    CheckStatus(Ai::LogSumExp(std::span<const T>(logits), value), AiStatus::Success, "logsumexp");
    Check(Near(value, 1000.6931471805599, tolerance * 1000), "logsumexp value");
    std::array<T, 3> probabilities{};
    CheckStatus(Ai::Softmax(std::span<const T>(logits), {}, std::span<T>(probabilities)), AiStatus::Success, "softmax");
    Check(probabilities[0] == T(0.5) && probabilities[1] == T(0.5) && probabilities[2] == T(0), "softmax extreme");
    const std::array<T, 3> ordinary{ T(1), T(2), T(3) };
    CheckStatus(Ai::Softmax(std::span<const T>(ordinary), {}, std::span<T>(probabilities)), AiStatus::Success, "softmax ordinary");
    Check(Near(probabilities[2], 0.66524095577482187, tolerance), "softmax value");
    Check(Near(double(probabilities[0]) + double(probabilities[1]) + double(probabilities[2]), 1.0, tolerance * 3), "softmax sum");
    const std::array<bool, 3> mask{ true, true, false };
    CheckStatus(Ai::Softmax(std::span<const T>(ordinary), std::span<const bool>(mask), std::span<T>(probabilities)),
        AiStatus::Success, "softmax mask");
    Check(probabilities[2] == T(0) && Near(probabilities[1], 0.73105857863000490, tolerance), "softmax mask value");

    const auto before = probabilities;
    const std::array<bool, 3> none{};
    CheckStatus(Ai::Softmax(std::span<const T>(ordinary), std::span<const bool>(none), std::span<T>(probabilities)),
        AiStatus::InvalidInput, "softmax all masked");
    const std::array<T, 3> bad{ T(1), T(2), std::numeric_limits<T>::quiet_NaN() };
    CheckStatus(Ai::Softmax(std::span<const T>(bad), std::span<const bool>(mask), std::span<T>(probabilities)),
        AiStatus::NonFiniteInput, "softmax masked nan");
    CheckStatus(Ai::Softmax(std::span<const T>(ordinary), {}, std::span<T>(probabilities).first(2)), AiStatus::ShapeMismatch, "softmax size");
    CheckStatus(Ai::Softmax(std::span<const T>(probabilities), {}, std::span<T>(probabilities)), AiStatus::AliasedOutput, "softmax alias");
    Check(probabilities == before, "softmax rejection keeps output");
    const T oldValue = value;
    CheckStatus(Ai::LogSumExp(std::span<const T>(), value), AiStatus::InvalidInput, "logsumexp empty");
    CheckStatus(Ai::LogSumExp(std::span<const T>(bad), value), AiStatus::NonFiniteInput, "logsumexp nan");
    Check(value == oldValue, "logsumexp rejection keeps output");
}

template<class T>
void TestCategorical(double tolerance)
{
    const std::array<T, 3> logits{ T(1), T(2), T(3) };
    std::array<T, 3> gradient{};
    T loss = 0;
    CheckStatus(Ai::CategoricalCrossEntropyWithLogits(std::span<const T>(logits), 1, loss, std::span<T>(gradient)),
        AiStatus::Success, "cross entropy");
    // log(e + e² + e³) - 2 と、softmaxから正解だけ1を引いた値です。
    Check(Near(loss, 1.4076059644443804, tolerance * 4), "cross entropy value");
    Check(Near(gradient[0], 0.090030573170380458, tolerance) && Near(gradient[1], 0.24472847105479764 - 1.0, tolerance)
        && Near(gradient[2], 0.66524095577482178, tolerance), "cross entropy gradient");

    // 選択肢が2個で片方のlogitが0なら、二値交差エントロピーと同じ式になります。
    for (const T value : { T(-30), T(-0.5), T(0), T(2), T(30) })
    {
        const std::array<T, 2> pair{ T(0), value };
        std::array<T, 2> pairGradient{};
        for (const std::size_t target : { std::size_t(0), std::size_t(1) })
        {
            CheckStatus(Ai::CategoricalCrossEntropyWithLogits(std::span<const T>(pair), target, loss, std::span<T>(pairGradient)),
                AiStatus::Success, "two categories");
            const T expected = Ai::BinaryCrossEntropyWithLogit(value, T(target));
            Check(std::abs(loss - expected) <= T(tolerance) * std::max(T(4) * expected, std::numeric_limits<T>::min()),
                "two categories match binary");
            Check(Near(pairGradient[1], Ai::Sigmoid(value) - T(target), tolerance * 2), "two categories gradient");
        }
    }

    const std::array<T, 3> extreme{ T(1000), T(-1000), T(0) };
    CheckStatus(Ai::CategoricalCrossEntropyWithLogits(std::span<const T>(extreme), 1, loss, std::span<T>(gradient)),
        AiStatus::Success, "extreme cross entropy");
    Check(loss == T(2000) && gradient[0] == T(1) && gradient[1] == T(-1), "extreme cross entropy value");
    CheckStatus(Ai::CategoricalCrossEntropyWithLogits(std::span<const T>(logits), 3, loss, std::span<T>(gradient)),
        AiStatus::InvalidInput, "category out of range");
    CheckStatus(Ai::CategoricalCrossEntropyWithLogits(std::span<const T>(logits), 0, loss, std::span<T>(gradient).first(2)),
        AiStatus::ShapeMismatch, "gradient size");
    const std::array<T, 2> overflow{ std::numeric_limits<T>::max(), std::numeric_limits<T>::lowest() };
    CheckStatus(Ai::CategoricalCrossEntropyWithLogits(std::span<const T>(overflow), 1, loss, std::span<T>(gradient).first(2)),
        AiStatus::NumericalFailure, "cross entropy overflow");
    Check(loss == T(2000), "rejected cross entropy keeps loss");

    std::size_t category = 9;
    const std::array<T, 4> tied{ T(1), T(5), T(5), T(-2) };
    CheckStatus(Ai::SelectCategory(std::span<const T>(tied), {}, category), AiStatus::Success, "select");
    Check(category == 1, "tie selects smaller index");
    const std::array<bool, 4> allowed{ true, false, false, true };
    CheckStatus(Ai::SelectCategory(std::span<const T>(tied), std::span<const bool>(allowed), category), AiStatus::Success, "select allowed");
    Check(category == 0, "masked maximum is not selected");
    const std::array<bool, 4> none{};
    CheckStatus(Ai::SelectCategory(std::span<const T>(tied), std::span<const bool>(none), category), AiStatus::InvalidInput, "no allowed category");
    CheckStatus(Ai::SelectCategory(std::span<const T>(tied), std::span<const bool>(none).first(3), category), AiStatus::ShapeMismatch, "mask size");
    CheckStatus(Ai::SelectCategory(std::span<const T>{}, {}, category), AiStatus::InvalidInput, "no category");
    const std::array<T, 4> broken{ T(1), std::numeric_limits<T>::quiet_NaN(), T(0), T(0) };
    CheckStatus(Ai::SelectCategory(std::span<const T>(broken), std::span<const bool>(allowed), category), AiStatus::NonFiniteInput, "masked nan");
    Check(category == 0, "rejected selection keeps output");
}
}

int main()
{
    TestCategorical<float>(2e-7);
    TestCategorical<double>(1e-15);
    TestShapeAndStorage();
    TestKernels<float>();
    TestKernels<double>();
    TestAgainstDenseMultiply<float>(2e-5f);
    TestAgainstDenseMultiply<double>(1e-13);
    TestStride();
    TestRejection();
    TestStableMath<float>(2e-7);
    TestStableMath<double>(1e-15);
    return AiTest::Report("AiNumericsTests");
}
