#include "Support/LinearSolverFixture.h"

#include "Raven/Math/Numerical/LinearAlgebra/MatrixFreeSolver.h"
#include "Raven/Physics/Numerical/Linear/LinearOperatorConcept.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <random>
#include <utility>

namespace Raven::tests
{

std::vector<LinearSolverFixture> MakeLinearSolverFixtures()
{
    std::vector<LinearSolverFixture> fixtures;
    auto add = [&](const char* pName, std::size_t size, std::vector<double> matrix)
    {
        LinearSolverFixture fixture{pName, std::move(matrix), {}, {}, {}, {}};
        fixture.m_Exact.resize(size);
        fixture.m_Rhs.resize(size);
        fixture.m_ZeroInitial.resize(size);
        fixture.m_NonzeroInitial.resize(size, 0.25);
        for (std::size_t i = 0; i < size; ++i)
        {
            const double magnitude = static_cast<double>(i % 7 + 1);
            fixture.m_Exact[i] = i % 2 == 0 ? magnitude : -magnitude;
        }

        // Solver 用の Apply を使わず、行列の列を足し合わせて b = A*x_exact を作ります。
        for (std::size_t column = 0; column < size; ++column)
        {
            for (std::size_t row = 0; row < size; ++row)
            {
                fixture.m_Rhs[row] += fixture.m_Matrix[row * size + column] * fixture.m_Exact[column];
            }
        }
        fixtures.push_back(std::move(fixture));
    };

    add("scalar", 1, {2});
    add("diagonal", 4, {2, 0, 0, 0, 0, 3, 0, 0, 0, 0, 5, 0, 0, 0, 0, 7});
    add("coupled 3x3", 3, {4, -1, 0, -1, 5, -1, 0, -1, 6});

    auto addPoisson = [&](const char* pName, std::size_t nx, std::size_t ny, std::size_t nz, int dimensions)
    {
        const std::size_t size = nx * ny * nz;
        std::vector<double> matrix(size * size);
        auto connect = [&](std::size_t left, std::size_t right)
        {
            matrix[left * size + right] = -1;
            matrix[right * size + left] = -1;
        };
        for (std::size_t z = 0; z < nz; ++z)
        {
            for (std::size_t y = 0; y < ny; ++y)
            {
                for (std::size_t x = 0; x < nx; ++x)
                {
                    const std::size_t row = x + nx * (y + ny * z);
                    // 外側は同次 Dirichlet。未知点がない方向でも対角に寄与を残します。
                    matrix[row * size + row] = 2.0 * dimensions;
                    if (x + 1 < nx)
                    {
                        connect(row, row + 1);
                    }
                    if (y + 1 < ny)
                    {
                        connect(row, row + nx);
                    }
                    if (z + 1 < nz)
                    {
                        connect(row, row + nx * ny);
                    }
                }
            }
        }
        add(pName, size, std::move(matrix));
    };
    addPoisson("Poisson 1D", 8, 1, 1, 1);
    addPoisson("Poisson 2D", 4, 3, 1, 2);
    addPoisson("Poisson 3D", 4, 3, 3, 3);

    constexpr std::size_t size = 6;
    constexpr double lambda = 2.0;
    constexpr std::uint32_t seed = 0x43535630u;
    std::mt19937 random(seed);
    std::vector<double> factors(size * size);
    for (double& value : factors)
    {
        // エンジン出力から直接整数へ写像し、標準ライブラリの分布実装に依存しないようにします。
        value = static_cast<int>(random() % 9u) - 4;
    }
    std::vector<double> matrix(size * size);
    for (std::size_t row = 0; row < size; ++row)
    {
        for (std::size_t column = 0; column < size; ++column)
        {
            for (std::size_t k = 0; k < size; ++k)
            {
                matrix[row * size + column] += factors[k * size + row] * factors[k * size + column];
            }
        }
        matrix[row * size + row] += lambda;
    }
    add("seeded Gram + shift", size, std::move(matrix));
    return fixtures;
}

LinearSolverFixtureOperator::LinearSolverFixtureOperator(const LinearSolverFixture& fixture)
    : m_Fixture(fixture)
{
}

bool LinearSolverFixtureOperator::Apply(std::span<const double> input, std::span<double> output) const
{
    const std::size_t size = GetSize();
    if (input.size() != size || output.size() != size)
    {
        return false;
    }
    for (std::size_t row = 0; row < size; ++row)
    {
        double value = 0.0;
        for (std::size_t column = 0; column < size; ++column)
        {
            value += m_Fixture.m_Matrix[row * size + column] * input[column];
        }
        output[row] = value;
    }
    return true;
}

bool LinearSolverFixtureOperator::GetDiagonal(std::span<double> output) const
{
    const std::size_t size = GetSize();
    if (output.size() != size)
    {
        return false;
    }
    for (std::size_t i = 0; i < size; ++i)
    {
        output[i] = m_Fixture.m_Matrix[i * (size + 1)];
    }
    return true;
}

} // namespace Raven::tests


namespace
{
using Raven::tests::LinearSolverFixture;
using Raven::tests::LinearSolverFixtureOperator;

static_assert(Raven::math::MatrixFreeOperator<LinearSolverFixtureOperator, double>);
static_assert(Raven::ph::numerical::LinearOperatorLike<LinearSolverFixtureOperator>);

bool Check(bool isValid, const LinearSolverFixture& fixture, const char* pDescription)
{
    if (isValid == false)
    {
        std::fprintf(stderr, "%s: %s\n", fixture.m_pName, pDescription);
    }
    return isValid;
}

bool CheckDenseReference(const LinearSolverFixture& fixture)
{
    const std::size_t size = fixture.m_Exact.size();
    std::vector<double> lower(size * size);
    // CG / PCG と独立した Cholesky 分解で、格納行列の対称性と正のピボットを検証します。
    for (std::size_t row = 0; row < size; ++row)
    {
        for (std::size_t column = 0; column <= row; ++column)
        {
            double value = fixture.m_Matrix[row * size + column];
            if (Check(value == fixture.m_Matrix[column * size + row], fixture, "matrix symmetry") == false)
            {
                return false;
            }
            for (std::size_t k = 0; k < column; ++k)
            {
                value -= lower[row * size + k] * lower[column * size + k];
            }
            if (row == column)
            {
                if (Check(std::isfinite(value) && value > 0.0, fixture, "positive Cholesky pivot") == false)
                {
                    return false;
                }
                lower[row * size + column] = std::sqrt(value);
            }
            else
            {
                lower[row * size + column] = value / lower[column * size + column];
            }
        }
    }

    // L*y=b と L^T*x=y を順に解き、生成時に与えた既知解と照合します。
    std::vector<double> solution = fixture.m_Rhs;
    for (std::size_t row = 0; row < size; ++row)
    {
        for (std::size_t column = 0; column < row; ++column)
        {
            solution[row] -= lower[row * size + column] * solution[column];
        }
        solution[row] /= lower[row * size + row];
    }
    for (std::size_t index = size; index > 0; --index)
    {
        const std::size_t row = index - 1;
        for (std::size_t column = row + 1; column < size; ++column)
        {
            solution[row] -= lower[column * size + row] * solution[column];
        }
        solution[row] /= lower[row * size + row];
    }
    // 小規模な基準問題の直接解法に対する絶対誤差。CSV01 の反復停止閾値とは独立です。
    constexpr double referenceTolerance = 1e-12;
    return Check(std::ranges::equal(solution, fixture.m_Exact, [](double actual, double expected)
    {
        return std::abs(actual - expected) <= referenceTolerance;
    }), fixture, "Cholesky solution matches known solution");
}
} // namespace

int main()
{
    const auto fixtures = Raven::tests::MakeLinearSolverFixtures();
    constexpr std::array<std::size_t, 7> expectedSizes{1, 4, 3, 8, 12, 36, 6};
    if (fixtures.size() != expectedSizes.size())
    {
        std::fprintf(stderr, "Unexpected number of SPD fixtures\n");
        return 1;
    }

    bool isValid = true;
    for (std::size_t index = 0; index < fixtures.size(); ++index)
    {
        const LinearSolverFixture& fixture = fixtures[index];
        const LinearSolverFixtureOperator op(fixture);
        const std::size_t size = expectedSizes[index];
        if (Check(op.GetSize() == size && fixture.m_Matrix.size() == size * size &&
                  fixture.m_Rhs.size() == size && fixture.m_ZeroInitial.size() == size &&
                  fixture.m_NonzeroInitial.size() == size, fixture, "fixture dimensions") == false)
        {
            return 1;
        }
        std::vector<double> output(size);
        std::vector<double> diagonal(size);
        isValid &= Check(op.IsSymmetricPositiveDefinite(), fixture, "SPD declaration");
        isValid &= Check(op.Apply(fixture.m_Exact, output) && output == fixture.m_Rhs,
                         fixture, "operator reproduces independently generated RHS");
        isValid &= Check(op.GetDiagonal(diagonal), fixture, "operator supplies diagonal");
        for (std::size_t i = 0; i < size; ++i)
        {
            isValid &= Check(diagonal[i] == fixture.m_Matrix[i * (size + 1)] && diagonal[i] > 0.0,
                             fixture, "positive diagonal matches matrix");
        }
        isValid &= Check(op.Apply(fixture.m_ZeroInitial, output) &&
                         std::ranges::all_of(output, [](double value) { return value == 0.0; }),
                         fixture, "zero initial iterate");
        isValid &= Check(std::ranges::all_of(fixture.m_NonzeroInitial, [](double value) { return value == 0.25; }),
                         fixture, "nonzero initial iterate");
        isValid &= CheckDenseReference(fixture);
    }
    // x 方向の行末と次の行頭、および 3D の層末と次の層頭を結ばないことを確認します。
    const LinearSolverFixture& poisson2D = fixtures[4];
    const LinearSolverFixture& poisson3D = fixtures[5];
    isValid &= Check(poisson2D.m_Matrix[3 * 12 + 4] == 0.0 &&
                     poisson2D.m_Matrix[4] == -1.0 && poisson2D.m_Matrix[0] == 4.0,
                     poisson2D, "2D Dirichlet stencil");
    isValid &= Check(poisson3D.m_Matrix[11 * 36 + 12] == 0.0 &&
                     poisson3D.m_Matrix[12] == -1.0 && poisson3D.m_Matrix[0] == 6.0,
                     poisson3D, "3D Dirichlet stencil");
    if (isValid == false)
    {
        return 1;
    }
    std::printf("Linear solver CSV00: %zu SPD fixtures verified.\n", fixtures.size());
    return 0;
}
