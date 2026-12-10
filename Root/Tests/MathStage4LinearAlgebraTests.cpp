#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseQR.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseEigen.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseSVD.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseIterativeSolver.h"
#include <cstdio>
using namespace Raven::math;

namespace
{
int g_FailureCount = 0;

// 条件が偽なら名前を出力して失敗数を数えます。全項目を実行してから終了コードで報告します。
void Check(bool condition, const char* name)
{
    if (condition == false)
    {
        std::fprintf(stderr, "MathStage4LinearAlgebra failed: %s\n", name);
        ++g_FailureCount;
    }
}

bool Near(double actual, double expected, double tolerance)
{
    return std::abs(actual - expected) <= tolerance;
}

template<std::size_t Rows, std::size_t Cols>
bool NearMatrix(const DenseMatrixRect<double, Rows, Cols>& a, const DenseMatrixRect<double, Rows, Cols>& b, double tolerance)
{
    for (std::size_t i = 0; i < Rows; ++i)
    {
        for (std::size_t j = 0; j < Cols; ++j)
        {
            if (Near(a[i][j], b[i][j], tolerance) == false)
            {
                return false;
            }
        }
    }
    return true;
}

template<std::size_t N>
bool NearVector(const DenseVector<double, N>& a, const DenseVector<double, N>& b, double tolerance)
{
    for (std::size_t i = 0; i < N; ++i)
    {
        if (Near(a[i], b[i], tolerance) == false)
        {
            return false;
        }
    }
    return true;
}

const DenseMatrix<double, 3> g_General{{{2, 1, 1}, {4, -6, 0}, {-2, 7, 2}}};
const DenseMatrix<double, 3> g_SymmetricPositive{{{4, 1, 0}, {1, 3, 1}, {0, 1, 2}}};

void TestBasicOperations()
{
    Check(Trace(g_General) == -2, "trace");
    Check(Near(FrobeniusNorm(DenseMatrix<double, 2>{{{3, 0}, {0, 4}}}), 5, 1e-15), "frobenius norm");
    Check(Norm1(g_General) == 14 && NormInfinity(g_General) == 11, "norm 1 and infinity");
    Check(Near(DenseNorm2(DenseVector<double, 2>{3e300, 4e300}), 5e300, 1e286), "vector norm without overflow");
    const DenseMatrixRect<double, 2, 3> wide{{{1, 2, 3}, {4, 5, 6}}};
    const auto product = DenseMultiply(wide, DenseTranspose(wide));
    Check(NearMatrix(product, DenseMatrix<double, 2>{{{14, 32}, {32, 77}}}, 0), "matrix product and transpose");
    Check(NearVector(DenseMultiply(wide, DenseVector<double, 3>{1, 0, -1}), DenseVector<double, 2>{-2, -2}, 0), "matrix vector product");
    Check(NearMatrix(DenseMultiply(g_General, DenseIdentity<double, 3>()), g_General, 0), "identity");
}

void TestDirectSolvers()
{
    const DenseVector<double, 3> b{5, -2, 9};
    const auto x = GaussianElimination(g_General, b);
    Check(x.has_value() && NearVector(*x, DenseVector<double, 3>{1, 1, 2}, 1e-12), "gaussian elimination");
    const auto determinant = Determinant(g_General);
    Check(determinant.has_value() && Near(*determinant, -16, 1e-12), "determinant");
    const DenseMatrix<double, 3> singular{{{1, 2, 3}, {2, 4, 6}, {1, 1, 1}}};
    const auto singularDeterminant = Determinant(singular);
    Check(singularDeterminant.has_value() && Near(*singularDeterminant, 0, 1e-12), "singular determinant");
    Check(GaussianElimination(singular, b).has_value() == false, "singular solve rejected");
    DenseMatrix<double, 3> invalid = g_General;
    invalid[1][1] = std::numeric_limits<double>::quiet_NaN();
    Check(Determinant(invalid).has_value() == false, "determinant nan rejected");
    const auto inverse = DenseInverse(g_General);
    Check(inverse.has_value() && NearMatrix(DenseMultiply(g_General, *inverse), DenseIdentity<double, 3>(), 1e-14), "inverse");
    Check(Near(ConditionNumber1(DenseMatrix<double, 2>{{{1, 0}, {0, 1e-3}}}), 1e3, 1e-9), "condition number 1");
    Check(std::isinf(ConditionNumber1(singular)), "condition number singular");

    const auto l = Cholesky(g_SymmetricPositive);
    Check(l.has_value() && NearMatrix(DenseMultiply(*l, DenseTranspose(*l)), g_SymmetricPositive, 1e-14), "cholesky");
    const DenseVector<double, 3> spdRhs = DenseMultiply(g_SymmetricPositive, DenseVector<double, 3>{1, -1, 2});
    const auto choleskyX = l.has_value() ? CholeskySolve(*l, spdRhs) : std::nullopt;
    Check(choleskyX.has_value() && NearVector(*choleskyX, DenseVector<double, 3>{1, -1, 2}, 1e-14), "cholesky solve");
    Check(Cholesky(DenseMatrix<double, 2>{{{1, 2}, {2, 1}}}).has_value() == false, "cholesky indefinite rejected");

    // 不定値の対称行列でも LDLᵀ は分解できます。
    const DenseMatrix<double, 2> indefinite{{{1, 2}, {2, 1}}};
    const auto ldlt = LDLTDecompose(indefinite);
    Check(ldlt.has_value() && Near(ldlt->m_Diagonal[0], 1, 0) && Near(ldlt->m_Diagonal[1], -3, 1e-15), "ldlt indefinite");
    const auto ldltX = ldlt.has_value() ? LDLTSolve(*ldlt, DenseVector<double, 2>{3, 3}) : std::nullopt;
    Check(ldltX.has_value() && NearVector(*ldltX, DenseVector<double, 2>{1, 1}, 1e-15), "ldlt solve");
    Check(LDLTDecompose(g_General).has_value() == false, "ldlt non symmetric rejected");
    Check(LDLTDecompose(DenseMatrix<double, 2>{{{0, 1}, {1, 0}}}).has_value() == false, "ldlt zero pivot rejected");
}

void TestQR()
{
    const DenseMatrixRect<double, 4, 2> a{{{1, 0}, {1, 1}, {1, 2}, {1, 3}}};
    const auto qr = QRDecompose(a);
    Check(qr.has_value(), "qr decompose");
    if (qr.has_value())
    {
        Check(NearMatrix(DenseMultiply(DenseTranspose(qr->m_Q), qr->m_Q), DenseIdentity<double, 4>(), 1e-14), "qr orthogonal");
        Check(NearMatrix(DenseMultiply(qr->m_Q, qr->m_R), a, 1e-14), "qr reconstruct");
        Check(qr->m_R[1][0] == 0 && qr->m_R[2][1] == 0 && qr->m_R[3][1] == 0, "qr upper triangular");
    }
    const auto square = QRDecompose(g_General);
    Check(square.has_value() && NearMatrix(DenseMultiply(square->m_Q, square->m_R), g_General, 1e-14), "qr square");

    // y = 1 + 2x の近傍点に直線を当てはめ、正規方程式の解と比較します。
    const DenseVector<double, 4> y{1.1, 2.9, 5.2, 6.8};
    const auto fit = LeastSquares(a, y);
    const auto normal = GaussianElimination(DenseMultiply(DenseTranspose(a), a), DenseMultiply(DenseTranspose(a), y));
    Check(fit.has_value() && normal.has_value() && NearVector(fit->m_Solution, *normal, 1e-13), "least squares");
    if (fit.has_value())
    {
        const auto fitted = DenseMultiply(a, fit->m_Solution);
        DenseVector<double, 4> residual{};
        for (std::size_t i = 0; i < 4; ++i)
        {
            residual[i] = fitted[i] - y[i];
        }
        Check(Near(fit->m_ResidualNorm, DenseNorm2(residual), 1e-14), "least squares residual norm");
    }
    const DenseMatrixRect<double, 3, 2> deficient{{{1, 2}, {2, 4}, {3, 6}}};
    Check(LeastSquares(deficient, DenseVector<double, 3>{1, 2, 3}).has_value() == false, "least squares rank deficient rejected");
}

void TestEigen()
{
    const DenseMatrix<double, 2> a{{{2, 1}, {1, 3}}};
    const double dominant = (5 + std::sqrt(5.0)) / 2;
    const auto power = PowerIteration(a, DenseVector<double, 2>{1, 0}, 1e-12);
    Check(power.m_Converged && Near(power.m_Value, dominant, 1e-11), "power iteration");
    const auto negative = PowerIteration(DenseMatrix<double, 2>{{{-3, 0}, {0, 1}}}, DenseVector<double, 2>{1, 1}, 1e-12);
    Check(negative.m_Converged && Near(negative.m_Value, -3, 1e-11), "power iteration negative eigenvalue");
    Check(PowerIteration(a, DenseVector<double, 2>{0, 0}, 1e-12).m_Converged == false, "power iteration zero vector");
    Check(PowerIteration(DenseMatrix<double, 2>{{{1, 0}, {0, -1}}}, DenseVector<double, 2>{1, 1}, 1e-12, 100).m_Converged == false, "power iteration tied magnitude");

    const auto eigen = JacobiEigenvalue(g_SymmetricPositive, 1e-14);
    Check(eigen.has_value() && eigen->m_Converged, "jacobi eigenvalue converged");
    if (eigen.has_value())
    {
        Check(eigen->m_Values[0] <= eigen->m_Values[1] && eigen->m_Values[1] <= eigen->m_Values[2], "jacobi eigenvalue sorted");
        Check(Near(eigen->m_Values[0] + eigen->m_Values[1] + eigen->m_Values[2], Trace(g_SymmetricPositive), 1e-13), "jacobi eigenvalue trace");
        for (std::size_t k = 0; k < 3; ++k)
        {
            DenseVector<double, 3> v{};
            for (std::size_t i = 0; i < 3; ++i)
            {
                v[i] = eigen->m_Vectors[i][k];
            }
            const auto av = DenseMultiply(g_SymmetricPositive, v);
            DenseVector<double, 3> lv{};
            for (std::size_t i = 0; i < 3; ++i)
            {
                lv[i] = eigen->m_Values[k] * v[i];
            }
            Check(NearVector(av, lv, 1e-13) && Near(DenseNorm2(v), 1, 1e-14), "jacobi eigenvector");
        }
    }
    Check(JacobiEigenvalue(g_General, 1e-12).has_value() == false, "jacobi non symmetric rejected");
}

void TestSVD()
{
    const DenseMatrixRect<double, 3, 2> a{{{3, 0}, {4, 5}, {0, 0}}};
    const auto svd = SingularValueDecompose(a);
    Check(svd.has_value() && svd->m_Converged, "svd converged");
    if (svd.has_value())
    {
        // AᵀA = [[25,20],[20,25]] の固有値は 45 と 5 です。
        Check(Near(svd->m_Singular[0], std::sqrt(45.0), 1e-13) && Near(svd->m_Singular[1], std::sqrt(5.0), 1e-13), "svd singular values");
        DenseMatrixRect<double, 3, 2> us{};
        for (std::size_t i = 0; i < 3; ++i)
        {
            for (std::size_t j = 0; j < 2; ++j)
            {
                us[i][j] = svd->m_U[i][j] * svd->m_Singular[j];
            }
        }
        Check(NearMatrix(DenseMultiply(us, DenseTranspose(svd->m_V)), a, 1e-13), "svd reconstruct");
        Check(NearMatrix(DenseMultiply(DenseTranspose(svd->m_V), svd->m_V), DenseIdentity<double, 2>(), 1e-14), "svd v orthogonal");
    }
    const DenseMatrix<double, 3> rankOne{{{1, 2, 3}, {2, 4, 6}, {3, 6, 9}}};
    Check(Rank(rankOne).value_or(99) == 1, "rank of rank-one matrix");
    Check(Rank(g_General).value_or(0) == 3, "rank of full matrix");
    Check(Rank(DenseMatrixRect<double, 2, 3>{{{1, 2, 3}, {2, 4, 6}}}).value_or(99) == 1, "rank of wide matrix");

    const auto pinv = PseudoInverse(rankOne);
    Check(pinv.has_value() && NearMatrix(DenseMultiply(DenseMultiply(rankOne, *pinv), rankOne), rankOne, 1e-12), "pseudo inverse rank deficient");
    const DenseMatrixRect<double, 2, 3> wide{{{1, 0, 1}, {0, 1, 1}}};
    const auto pinvWide = PseudoInverse(wide);
    Check(pinvWide.has_value() && NearMatrix(DenseMultiply(wide, *pinvWide), DenseIdentity<double, 2>(), 1e-14), "pseudo inverse wide");
    const auto pinvSquare = PseudoInverse(g_General);
    const auto inverse = DenseInverse(g_General);
    Check(pinvSquare.has_value() && inverse.has_value() && NearMatrix(*pinvSquare, *inverse, 1e-13), "pseudo inverse equals inverse");
    Check(Near(ConditionNumber2(DenseMatrix<double, 2>{{{1, 0}, {0, 10}}}), 10, 1e-13), "condition number 2");
    Check(std::isinf(ConditionNumber2(DenseMatrix<double, 2>{{{1, 0}, {0, 0}}})), "condition number 2 singular");
}

void TestIterativeSolvers()
{
    const DenseMatrix<double, 3> dominant{{{10, -1, 2}, {-1, 11, -1}, {2, -1, 10}}};
    const DenseVector<double, 3> expected{1, 2, -1};
    const DenseVector<double, 3> b = DenseMultiply(dominant, expected);
    const DenseVector<double, 3> zero{};
    IterativeSolveOptions<double> options;
    options.m_Tolerance = 1e-12;
    const auto jacobi = SolveJacobi(dominant, b, zero, options);
    Check(jacobi.m_Converged && NearVector(jacobi.m_Solution, expected, 1e-11), "jacobi iteration");
    const auto gaussSeidel = SolveGaussSeidel(dominant, b, zero, options);
    Check(gaussSeidel.m_Converged && NearVector(gaussSeidel.m_Solution, expected, 1e-11) && gaussSeidel.m_Iterations <= jacobi.m_Iterations, "gauss-seidel iteration");
    const auto cg = SolveConjugateGradient(g_SymmetricPositive, DenseMultiply(g_SymmetricPositive, expected), zero, options);
    Check(cg.m_Converged && NearVector(cg.m_Solution, expected, 1e-12) && cg.m_Iterations <= 3, "conjugate gradient");
    const auto preconditioner = MakeJacobiPreconditioner(g_SymmetricPositive);
    Check(preconditioner.has_value(), "jacobi preconditioner");
    if (preconditioner.has_value())
    {
        const auto pcg = SolvePreconditionedConjugateGradient(g_SymmetricPositive, DenseMultiply(g_SymmetricPositive, expected), zero, *preconditioner, options);
        Check(pcg.m_Converged && NearVector(pcg.m_Solution, expected, 1e-12), "preconditioned conjugate gradient");
    }
    IterativeSolveOptions<double> limited = options;
    limited.m_MaxIterations = 1;
    Check(SolveJacobi(dominant, b, zero, limited).m_Converged == false, "jacobi iteration limit");
    Check(SolveJacobi(DenseMatrix<double, 2>{{{0, 1}, {1, 0}}}, DenseVector<double, 2>{1, 1}, DenseVector<double, 2>{}, options).m_Converged == false, "jacobi zero diagonal");
    const auto indefinite = SolveConjugateGradient(DenseMatrix<double, 2>{{{1, 0}, {0, -1}}}, DenseVector<double, 2>{1, 1}, DenseVector<double, 2>{}, options);
    Check(indefinite.m_Converged == false, "conjugate gradient indefinite");
    IterativeSolveOptions<double> invalid;
    invalid.m_Tolerance = 0;
    Check(SolveGaussSeidel(dominant, b, zero, invalid).m_Converged == false, "invalid tolerance");
    const auto homogeneous = SolveConjugateGradient(g_SymmetricPositive, zero, zero, options);
    Check(homogeneous.m_Converged && homogeneous.m_Iterations == 0, "zero right hand side");
}

void TestFloatInstantiation()
{
    const DenseMatrix<float, 2> a{{{4, 1}, {1, 3}}};
    const auto x = GaussianElimination(a, DenseVector<float, 2>{5, 4});
    Check(x.has_value() && std::abs((*x)[0] - 1) < 1e-6f, "float gaussian elimination");
    const auto svd = SingularValueDecompose(a);
    Check(svd.has_value() && svd->m_Converged, "float svd");
    const auto eigen = JacobiEigenvalue(a, 1e-6f);
    Check(eigen.has_value() && eigen->m_Converged, "float jacobi eigenvalue");
    const auto cg = SolveConjugateGradient(a, DenseVector<float, 2>{5, 4}, DenseVector<float, 2>{});
    Check(cg.m_Converged, "float conjugate gradient");
    const auto ls = LeastSquares(a, DenseVector<float, 2>{5, 4});
    Check(ls.has_value(), "float least squares");
}
}

int main()
{
    TestBasicOperations();
    TestDirectSolvers();
    TestQR();
    TestEigen();
    TestSVD();
    TestIterativeSolvers();
    TestFloatInstantiation();
    if (g_FailureCount != 0)
    {
        std::fprintf(stderr, "MathStage4LinearAlgebra tests failed: %d\n", g_FailureCount);
        return 1;
    }
    std::puts("MathStage4LinearAlgebra tests passed");
    return 0;
}
