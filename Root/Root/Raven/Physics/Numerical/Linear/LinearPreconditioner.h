#pragma once

#include <span>

namespace Raven::ph::numerical::linear
{

// 検証済みの対角を Workspace から借用する。PCG では全対角が有限かつ正でなければならない。
class JacobiPreconditioner
{
public:
    explicit JacobiPreconditioner(std::span<const double> diagonal) : m_Diagonal(diagonal) {}
    double Apply(std::size_t index, double value) const { return value / m_Diagonal[index]; }

private:
    std::span<const double> m_Diagonal;
};

} // namespace Raven::ph::numerical::linear
