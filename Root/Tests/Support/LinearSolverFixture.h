#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace Raven::tests
{

struct LinearSolverFixture
{
    // 行優先の正方行列。小規模な基準問題なので、参照解法でも扱える密行列を保持します。
    const char* m_pName;
    std::vector<double> m_Matrix;
    std::vector<double> m_Rhs;
    std::vector<double> m_Exact;
    std::vector<double> m_ZeroInitial;
    std::vector<double> m_NonzeroInitial;
};

std::vector<LinearSolverFixture> MakeLinearSolverFixtures();

class LinearSolverFixtureOperator
{
public:
    // fixture の格納領域を借りるため、演算子の使用中は fixture の破棄や移動を避けます。
    explicit LinearSolverFixtureOperator(const LinearSolverFixture& fixture);
    LinearSolverFixtureOperator(const LinearSolverFixture&&) = delete;

    std::size_t GetSize() const { return m_Fixture.m_Exact.size(); }
    bool IsSymmetricPositiveDefinite() const { return true; }

    // 両 Solver の演算子契約に従い、入力と出力には別の領域を渡します。
    bool Apply(std::span<const double> input, std::span<double> output) const;
    bool GetDiagonal(std::span<double> output) const;

private:
    const LinearSolverFixture& m_Fixture;
};

} // namespace Raven::tests
