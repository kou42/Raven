#include "Raven/Math/Numerical/LinearAlgebra/PolarDecomposition.h"
#include "Raven/Math/Rotation/QuaternionOperations.h"
#include "Raven/Math/Statistics/PCA.h"
#include "Raven/Math/Statistics/PointAlignment.h"

#include <array>
#include <cstdio>

namespace
{
using namespace Raven::math;
int g_Failures = 0;

void Check(bool isValid, const char* pDescription)
{
    if (isValid == false)
    {
        std::fprintf(stderr, "Math expansion phase 1 failed: %s\n", pDescription);
        ++g_Failures;
    }
}

template<class T>
bool Near(const Matrix<T, 3>& a, const Matrix<T, 3>& b, T tolerance)
{
    for (std::size_t row = 0; row < 3; ++row)
    {
        for (std::size_t column = 0; column < 3; ++column)
        {
            if ((std::abs(a.m[row][column] - b.m[row][column]) <= tolerance) == false)
            {
                return false;
            }
        }
    }
    return true;
}

template<std::floating_point T>
void TestPolarAndAlignment()
{
    using V = Vector<T, 3>;
    using M = Matrix<T, 3>;
    using Q = Quaternion<T>;
    constexpr T tolerance = T{256} * std::numeric_limits<T>::epsilon();
    const M identity = M::Identity();
    const M rotation = Q::FromEulerXYZ(T(0.2), T(-0.4), T(0.8)).ToMat3();
    const M stretch{4, 1, 0, 1, 3, 1, 0, 1, 2};
    const M input = rotation * stretch;
    const auto polar = PolarDecompose(input);
    Check(polar.has_value() && polar->m_Rank == 3 &&
          Near(polar->m_Orthogonal * polar->m_Stretch, input, tolerance * T{8}) &&
          Near(polar->m_Orthogonal.Transposed() * polar->m_Orthogonal, identity, tolerance) &&
          Near(polar->m_Stretch, stretch, tolerance * T{8}), "polar decomposition");
    const M reflection{-3, 0, 0, 0, 2, 0, 0, 0, 1};
    const auto reflectedPolar = PolarDecompose(reflection);
    const auto projected = ClosestRotation(reflection);
    Check(reflectedPolar.has_value() && reflectedPolar->m_Orthogonal.Determinant() < T{} &&
          Near(reflectedPolar->m_Orthogonal * reflectedPolar->m_Stretch, reflection, tolerance),
          "polar retains reflection");
    Check(projected.has_value() && projected->m_HasReflectionCorrection &&
          Near(projected->m_Rotation, M{-1, 0, 0, 0, 1, 0, 0, 0, -1}, tolerance),
          "SO(3) corrects smallest singular direction");
    const M rankOne = OuterProduct(V{1, 2, 3}, V{2, 0, -1});
    const auto singular = PolarDecompose(rankOne);
    Check(singular.has_value() && singular->m_Rank == 1 &&
          Near(singular->m_Orthogonal * singular->m_Stretch, rankOne, tolerance * T{8}) &&
          Near(singular->m_Orthogonal.Transposed() * singular->m_Orthogonal, identity, tolerance),
          "rank-deficient polar completion");
    const auto zero = ClosestRotation(M{});
    Check(zero.has_value() && zero->m_Rank == 0 && Near(zero->m_Rotation, identity, tolerance),
          "zero matrix uses identity");
    const auto large = ClosestRotation(rotation * (std::numeric_limits<T>::max() / T{8}));
    Check(large.has_value() && Near(large->m_Rotation, rotation, tolerance), "scaled large SVD input");
    M invalid;
    invalid[1][2] = std::numeric_limits<T>::infinity();
    Check(PolarDecompose(invalid).has_value() == false && ClosestRotation(input, T{}).has_value() == false,
          "invalid polar input");

    const std::array source{V{0, 0, 0}, V{2, 0, 0}, V{0, 1, 0}, V{0, 0, 3}, V{1, -2, 4}};
    const V translation{3, -2, 5};
    auto target = source;
    for (std::size_t i = 0; i < source.size(); ++i)
    {
        target[i] = rotation * source[i] + translation;
    }
    const auto fit = Kabsch<T>(source, target);
    Check(fit.has_value() && fit->m_Rank == 3 &&
          Near(fit->m_Orthogonal, rotation, tolerance) &&
          V::Distance(fit->m_Translation, translation) <= tolerance * T{8}, "Kabsch recovers rigid transform");
    const M mirror{-1, 0, 0, 0, 1, 0, 0, 0, 1};
    for (std::size_t i = 0; i < source.size(); ++i)
    {
        target[i] = mirror * source[i] + translation;
    }
    const auto procrustes = OrthogonalProcrustes<T>(source, target);
    const auto properFit = Kabsch<T>(source, target);
    Check(procrustes.has_value() && Near(procrustes->m_Orthogonal, mirror, tolerance) &&
          V::Distance(procrustes->m_Translation, translation) <= tolerance * T{8} &&
          properFit.has_value() && std::abs(properFit->m_Orthogonal.Determinant() - T{1}) <= tolerance,
          "reflection allowed by Procrustes and constrained by Kabsch");
    const std::array line{V{}, V{1, 0, 0}, V{2, 0, 0}};
    const std::array movedLine{V{1, 2, 3}, V{1, 3, 3}, V{1, 4, 3}};
    const auto lineFit = Kabsch<T>(line, movedLine);
    Check(lineFit.has_value() && lineFit->m_Rank == 1 &&
          V::Distance(lineFit->m_Orthogonal * line[2] + lineFit->m_Translation, movedLine[2]) <= tolerance,
          "collinear alignment");
    Check(Kabsch<T>(source, movedLine).has_value() == false, "mismatched correspondences");
}

template<std::floating_point T>
void TestPointStatistics()
{
    using V = Vector<T, 3>;
    using M = Matrix<T, 3>;
    using Q = Quaternion<T>;
    constexpr T tolerance = T{256} * std::numeric_limits<T>::epsilon();
    const std::array rectangle{V{-3, -1, 0}, V{3, -1, 0}, V{3, 1, 0}, V{-3, 1, 0}};
    const auto covariance = CovarianceMatrix<T>(rectangle);
    Check(covariance.has_value() && Near(*covariance, M{9, 0, 0, 0, 1, 0, 0, 0, 0}, tolerance),
          "population covariance");
    auto translated = rectangle;
    const T distant = T{1} / std::numeric_limits<T>::epsilon();
    for (auto& point : translated)
    {
        point += V{distant, -distant, distant};
    }
    const auto distantCovariance = CovarianceMatrix<T>(translated);
    Check(distantCovariance.has_value() && Near(*distantCovariance, M{9, 0, 0, 0, 1, 0, 0, 0, 0}, tolerance),
          "population covariance at large translations");
    const M rotation = Q::FromEulerXYZ(T(0.21), T(-0.57), T(0.9)).ToMat3();
    const V center{2, 3, -5};
    auto rotated = rectangle;
    for (std::size_t i = 0; i < rectangle.size(); ++i)
    {
        rotated[i] = rotation * rectangle[i] + center;
    }
    const auto pca = PrincipalComponentAnalysis<T>(rotated);
    const auto plane = FitPlanePCA<T>(rotated);
    const auto box = FitOrientedBoxPCA<T>(rotated);
    Check(pca.has_value() && pca->m_Rank == 2 &&
          std::abs(pca->m_Axes.Determinant() - T{1}) <= tolerance &&
          V::Distance(pca->m_Variances, V{9, 1, 0}) <= tolerance * T{8}, "PCA order and handedness");
    Check(plane.has_value() && V::Distance(plane->m_Point, center) <= tolerance &&
          std::abs(std::abs(V::Dot(plane->m_Normal, rotation.Column(2))) - T{1}) <= tolerance,
          "PCA plane fit");
    Check(box.has_value() && V::Distance(box->m_Center, center) <= tolerance &&
          V::Distance(box->m_HalfExtents, V{3, 1, 0}) <= tolerance, "PCA oriented box");
    const std::array line{V{}, V{1, 0, 0}, V{2, 0, 0}};
    const std::array isotropic{V{1, 0, 0}, V{-1, 0, 0}, V{0, 1, 0}, V{0, -1, 0}, V{0, 0, 1}, V{0, 0, -1}};
    const std::array invalid{V{0, std::numeric_limits<T>::quiet_NaN(), 0}};
    Check(FitPlanePCA<T>(line).has_value() == false && FitPlanePCA<T>(isotropic).has_value() == false &&
          PrincipalComponentAnalysis<T>(invalid).has_value() == false && CovarianceMatrix<T>({}).has_value() == false,
          "degenerate planes and invalid point sets");
}

template<std::floating_point T>
void TestQuaternionOperations()
{
    using V = Vector<T, 3>;
    using Q = Quaternion<T>;
    constexpr T tolerance = T{256} * std::numeric_limits<T>::epsilon();
    const Q halfTurn{0, -1, 0, 0};
    const auto log = QuaternionLog(halfTurn);
    const auto oppositeLog = QuaternionLog(halfTurn * T{-1});
    const auto roundTrip = log.has_value() ? QuaternionExp(*log) : std::nullopt;
    Check(log.has_value() && oppositeLog.has_value() && log->y > T{} &&
          V::Distance(*log, *oppositeLog) <= tolerance && roundTrip.has_value() &&
          std::abs(std::abs(Q::Dot(*roundTrip, halfTurn)) - T{1}) <= tolerance, "half turn log and exp");
    const V tiny{std::numeric_limits<T>::epsilon() * T{2}, 0, 0};
    const auto tinyRotation = QuaternionExp(tiny);
    const auto tinyLog = tinyRotation.has_value() ? QuaternionLog(*tinyRotation) : std::nullopt;
    Check(tinyLog.has_value() && tinyLog->x > T{} && std::abs(tinyLog->x / tiny.x - T{1}) <= tolerance,
          "small exp and log");
    const Q swing = Q::FromAxisAngle({1, 0, 0}, T(0.7));
    const Q twist = Q::FromAxisAngle({0, 0, 1}, T(-0.4));
    const Q combined = swing * twist;
    const auto split = DecomposeSwingTwist(combined, V{0, 0, 2});
    const auto reversed = DecomposeSwingTwist(combined, V{0, 0, -2});
    Check(split.has_value() && split->m_IsTwistUnique && reversed.has_value() &&
          std::abs(split->m_TwistAngle - T(-0.4)) <= tolerance &&
          std::abs(reversed->m_TwistAngle - T(0.4)) <= tolerance &&
          std::abs(std::abs(Q::Dot(split->m_Swing * split->m_Twist, combined)) - T{1}) <= tolerance,
          "swing twist reconstruction and signed angle");
    const auto ambiguous = DecomposeSwingTwist(halfTurn, V{1, 0, 0});
    Check(ambiguous.has_value() && ambiguous->m_IsTwistUnique == false && ambiguous->m_Twist.w == T{1},
          "half-turn ambiguous twist uses identity");
    const Q start = Q::Identity();
    const Q end = Q::FromAxisAngle({0, 0, 1}, T(0.6));
    const Q previous = Q::FromAxisAngle({0, 0, 1}, T(-0.6));
    const Q next = Q::FromAxisAngle({0, 0, 1}, T(1.2));
    const auto a = SquadControl(previous, start, end);
    const auto b = SquadControl(start, end, next * T{-1});
    if (a.has_value() && b.has_value())
    {
        for (const T t : {T{}, T{0.5}, T{1}})
        {
            const auto sample = Squad(start, end, *a, *b, t);
            const auto reference = Q::FromAxisAngle({0, 0, 1}, t * T(0.6));
            Check(sample.has_value() && std::abs(std::abs(Q::Dot(*sample, reference)) - T{1}) <= tolerance,
                  "SQUAD constant speed and endpoints");
        }
    }
    else
    {
        Check(false, "SQUAD control construction");
    }
    Check(QuaternionLog(Q{0, 0, 0, 0}).has_value() == false &&
          DecomposeSwingTwist(combined, V{}).has_value() == false &&
          Squad(start, end, start, end, T{2}).has_value() == false, "invalid quaternion operations");
}
}

int main()
{
    TestPolarAndAlignment<float>();
    TestPolarAndAlignment<double>();
    TestPointStatistics<float>();
    TestPointStatistics<double>();
    TestQuaternionOperations<float>();
    TestQuaternionOperations<double>();
    if (g_Failures == 0)
    {
        std::puts("Math expansion phase 1 tests passed");
    }
    return g_Failures == 0 ? 0 : 1;
}
