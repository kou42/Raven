// Geometry / Tensor ロードマップ T13 の接線作用素の計測です。合否判定は行わず、計測結果を表示します（正しさは MathFourthOrderTensorTests で確認します）。
// ヘッダーのみで構成されるため、追加でリンクするソースはありません。
// 性能の数値は Release 相当の最適化（-O2 / /O2）でビルドした場合だけ意味があります。表示されるコンパイラ・最適化の条件と合わせて記録してください。
// 計測はシングルスレッドで、他のプロセスの負荷や CPU の周波数変動の影響を受けます。各項目は 5 回計測した最小値を表示します。
// メモリは各表現が保持する成分の sizeof だけを表示します（いずれも動的確保は行いません）。
#include "Raven/Math/Tensor/TangentOperator.h"
#include "Raven/Math/Tensor/TensorAutoDiff.h"
#include "Raven/Math/Tensor/TensorContraction.h"
#include "Raven/Math/Tensor/TensorInvariants.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>
using namespace Raven::math;
using namespace Raven::math::tensor;

namespace
{
// 計算結果を volatile に書き込み、最適化で計測対象の計算が消えるのを防ぎます。
volatile double g_Sink = 0;

constexpr int RepeatCount = 5;
constexpr std::size_t InputCount = 1024;
constexpr int Passes = 200;

template<class TFunction>
double MeasureMinimumSeconds(TFunction&& function)
{
    double best = 1e30;
    for (int repeat = 0; repeat < RepeatCount; ++repeat)
    {
        const auto start = std::chrono::steady_clock::now();
        function();
        const auto end = std::chrono::steady_clock::now();
        best = std::min(best, std::chrono::duration<double>(end - start).count());
    }
    return best;
}

void PrintEnvironment()
{
    std::printf("== Environment ==\n");
#if defined(__clang__)
    std::printf("Compiler: clang %s\n", __clang_version__);
#elif defined(__GNUC__)
    std::printf("Compiler: gcc %s\n", __VERSION__);
#elif defined(_MSC_VER)
    std::printf("Compiler: MSVC %d\n", _MSC_FULL_VER);
#endif
#if defined(__OPTIMIZE__) || defined(NDEBUG)
    std::printf("Optimization: enabled (__OPTIMIZE__ or NDEBUG)\n");
#else
    std::printf("Optimization: disabled (performance numbers are not meaningful)\n");
#endif
}

// InputCount 個の入力それぞれに action を Passes 回適用し、1 回あたりのナノ秒を表示します。
template<class TAction>
void MeasureAction(const char* name, const std::vector<DMat3>& inputs, TAction&& action)
{
    const double seconds = MeasureMinimumSeconds([&]()
    {
        double sum = 0;
        for (int pass = 0; pass < Passes; ++pass)
        {
            for (const DMat3& input : inputs)
            {
                sum += action(input)[1][2];
            }
        }
        g_Sink = sum;
    });
    std::printf("%-44s %8.2f ns/op\n", name, seconds * 1e9 / (static_cast<double>(InputCount) * Passes));
}
}

int main()
{
    PrintEnvironment();
    std::mt19937_64 random(0x7313);
    std::uniform_real_distribution<double> uniform(-1.0, 1.0);
    std::vector<DMat3> inputs(InputCount);
    for (DMat3& input : inputs)
    {
        for (std::size_t i = 0; i < 3; ++i)
        {
            for (std::size_t j = 0; j < 3; ++j)
            {
                input[i][j] = uniform(random);
            }
        }
    }

    const double lambda = 1.5;
    const double mu = 0.25;
    // 行列非構築型の作用は λ と μ の 2 つの値だけを保持します（値でキャプチャ）。
    const auto matrixFree = [lambda, mu](const DMat3& x)
    {
        return DMat3::Identity() * (lambda * x.Trace()) + (x + x.Transposed()) * mu;
    };
    const Tensor4<double> tensor = AssembleTangentTensor<double>(matrixFree);
    const DenseMatrix<double, 9> matrix = AssembleTangentMatrix<double>(matrixFree);

    std::printf("\n== Memory (stored components) ==\n");
    std::printf("Tensor4<double>                              %8zu bytes\n", sizeof(tensor));
    std::printf("DenseMatrix<double, 9>                       %8zu bytes\n", sizeof(matrix));
    std::printf("Matrix-free (captures lambda, mu)            %8zu bytes\n", sizeof(matrixFree));

    std::printf("\n== Action A:X (isotropic elasticity) ==\n");
    MeasureAction("DoubleContract(Tensor4, Matrix)", inputs, [&](const DMat3& x)
    {
        return DoubleContract(tensor, x);
    });
    MeasureAction("ApplyTangentMatrix(9x9, Matrix)", inputs, [&](const DMat3& x)
    {
        return ApplyTangentMatrix(matrix, x);
    });
    MeasureAction("Matrix-free lambda tr(X) I + mu (X + X^T)", inputs, matrixFree);

    std::printf("\n== Assembly and automatic differentiation ==\n");
    const auto neoHookean = [&](const auto& f)
    {
        const auto logJ = Log(ThirdInvariant(f));
        return FrobeniusInner(f, f) * (mu / 2) - mu * 1.5 - logJ * mu + logJ * logJ * (lambda / 2);
    };
    std::vector<DMat3> deformations(InputCount);
    for (std::size_t index = 0; index < InputCount; ++index)
    {
        deformations[index] = DMat3::Identity() + inputs[index] * 0.2;
    }
    MeasureAction("AssembleTangentMatrix (9 actions)", inputs, [&](const DMat3& x)
    {
        // x * 0.0 を加えるのは、入力に依存させてループ外への巻き上げ（1 回だけの組み立て）を防ぐためです。
        const auto assembled = AssembleTangentMatrix<double>([&](const DMat3& y)
        {
            return matrixFree(y) + x * 0.0;
        });
        return UnflattenNine(assembled[0]);
    });
    MeasureAction("EnergyGradient (neo-Hookean, 9 Dual evals)", deformations, [&](const DMat3& f)
    {
        return EnergyGradient(neoHookean, f).m_Gradient;
    });
    MeasureAction("EnergyHessianAction (9 HyperDual evals)", deformations, [&](const DMat3& f)
    {
        return EnergyHessianAction(neoHookean, f, f);
    });
    MeasureAction("EnergyHessianMatrix (45 HyperDual evals)", deformations, [&](const DMat3& f)
    {
        return UnflattenNine(EnergyHessianMatrix(neoHookean, f)[5]);
    });
    return 0;
}
