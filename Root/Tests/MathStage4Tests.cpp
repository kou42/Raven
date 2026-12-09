#include "Raven/Math/Calculus/DifferentiationAdaptive.h"
#include "Raven/Math/Calculus/Quadrature.h"
#include "Raven/Math/Numerical/RootFinding.h"
#include "Raven/Math/Numerical/LinearAlgebra/DenseMatrix.h"
#include <cstdio>
using namespace Raven::math;
int main()
{
    const auto f=[](double x){return x*x;};
    const auto derivative=DifferentiateAdaptive(f,2.0,1e-8);
    const auto integral=IntegrateAdaptiveSimpson(f,0.0,1.0,1e-10);
    const auto root=Bisection([](double x){return x*x-2;},0.0,2.0,1e-10);
    const DenseMatrix<double,2> a{{{4,2},{2,3}}};
    const std::array<double,2> b{6,5};
    const auto x=GaussianElimination(a,b);
    const auto l=Cholesky(a);
    const auto q=SolveQuadratic(1.0,-3.0,2.0);
    if (derivative.m_Converged==false || std::abs(derivative.m_Value-4)>1e-8
        || integral.m_Converged==false || std::abs(integral.m_Value-1.0/3)>1e-10
        || std::abs(IntegrateGaussLegendre(f,0.0,1.0,5)-1.0/3)>1e-10
        || root.m_Converged==false || std::abs(root.m_Value-std::sqrt(2.0))>1e-9
        || x.has_value()==false || std::abs((*x)[0]-1)>1e-12 || std::abs((*x)[1]-1)>1e-12
        || l.has_value()==false || q.has_value()==false || std::abs((*q)[0]-1)>1e-12
        || std::abs((*q)[1]-2)>1e-12)
    {
        std::fputs("MathStage4 tests failed\n",stderr);
        return 1;
    }
    return 0;
}
