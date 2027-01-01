#include "Raven/Physics/Electromagnetism/ElectromagneticWorld.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <vector>

namespace Raven::ph
{
namespace
{
struct Double3
{
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

Double3 ToDouble3(const math::Vec3& value)
{
    return { value.x, value.y, value.z };
}

Double3 operator+(const Double3& a, const Double3& b)
{
    return { a.x + b.x, a.y + b.y, a.z + b.z };
}

Double3 operator*(const Double3& value, double scale)
{
    return { value.x * scale, value.y * scale, value.z * scale };
}

double Dot(const Double3& a, const Double3& b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

Double3 Cross(const Double3& a, const Double3& b)
{
    return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}

bool IsFinite(const ChargedBodyState& body)
{
    return std::isfinite(body.Position.x) == true && std::isfinite(body.Position.y) == true
        && std::isfinite(body.Position.z) == true && std::isfinite(body.ChargeCoulombs) == true;
}
}

bool ElectromagneticWorld::RegisterElectricField(const ElectricField& electricField)
{
    if (ContainsElectricField(electricField) == true)
    {
        return false;
    }

    m_ElectricFields.push_back(&electricField);
    return true;
}

bool ElectromagneticWorld::UnregisterElectricField(const ElectricField& electricField)
{
    const auto iterator = std::find(m_ElectricFields.begin(), m_ElectricFields.end(), &electricField);
    if (iterator == m_ElectricFields.end())
    {
        return false;
    }

    m_ElectricFields.erase(iterator);
    return true;
}

void ElectromagneticWorld::ClearElectricFields()
{
    // ElectricFieldの所有権は呼び出し側に残るため、Registryの非所有参照だけを解除します。
    m_ElectricFields.clear();
}

bool ElectromagneticWorld::ContainsElectricField(const ElectricField& electricField) const
{
    return std::find(m_ElectricFields.begin(), m_ElectricFields.end(), &electricField) != m_ElectricFields.end();
}

bool ElectromagneticWorld::RegisterMagneticField(const MagneticField& magneticField)
{
    if (ContainsMagneticField(magneticField) == true)
    {
        return false;
    }

    m_MagneticFields.push_back(&magneticField);
    return true;
}

bool ElectromagneticWorld::UnregisterMagneticField(const MagneticField& magneticField)
{
    const auto iterator = std::find(m_MagneticFields.begin(), m_MagneticFields.end(), &magneticField);
    if (iterator == m_MagneticFields.end())
    {
        return false;
    }

    m_MagneticFields.erase(iterator);
    return true;
}

void ElectromagneticWorld::ClearMagneticFields()
{
    // MagneticFieldの所有権は呼び出し側に残るため、Registryの非所有参照だけを解除します。
    m_MagneticFields.clear();
}

bool ElectromagneticWorld::ContainsMagneticField(const MagneticField& magneticField) const
{
    return std::find(m_MagneticFields.begin(), m_MagneticFields.end(), &magneticField)
        != m_MagneticFields.end();
}

math::Vec3 ElectromagneticWorld::ComputeElectricFieldForce(const ChargedBodyState& body) const
{
    // Maxwell方程式が線形である範囲では電場は重ね合わせ可能です。
    // 先に全FieldのEを合成してからF=qEを1度だけ評価し、Force経路を単純に保ちます。
    math::Vec3 combinedElectricField{};
    for (const ElectricField* electricField : m_ElectricFields)
    {
        if (electricField == nullptr)
        {
            continue;
        }
        combinedElectricField += electricField->Evaluate(body.Position);
    }
    return ComputeElectricForce(body.ChargeCoulombs, combinedElectricField);
}

math::Vec3 ElectromagneticWorld::EvaluateMagneticField(const math::Vec3& worldPosition) const
{
    math::Vec3 combinedMagneticField{};
    for (const MagneticField* magneticField : m_MagneticFields)
    {
        if (magneticField == nullptr)
        {
            continue;
        }
        combinedMagneticField += magneticField->Evaluate(worldPosition);
    }
    return combinedMagneticField;
}

math::Vec3 ElectromagneticWorld::ComputeMagneticFieldForce(const ChargedBodyState& body) const
{
    // 磁場も線形に重ね合わせてからローレンツ力へ変換します。
    return ComputeMagneticForce(body.ChargeCoulombs, body.Velocity, EvaluateMagneticField(body.Position));
}

bool ElectromagneticWorld::TryComputeBorisForce(const ChargedBodyState& body, const math::Vec3& magneticField,
    const math::Vec3& acceleration, float fixedDeltaTime, math::Vec3& outForce)
{
    if (std::isfinite(fixedDeltaTime) == false || fixedDeltaTime <= 0.0f
        || std::isfinite(body.InverseMass) == false || body.InverseMass <= 0.0f)
    {
        return false;
    }

    // 回転の前後で速さを保つため、差を取る前の計算をdoubleで行います。
    const Double3 halfTurn = ToDouble3(magneticField)
        * (0.5 * body.ChargeCoulombs * body.InverseMass * fixedDeltaTime);
    const Double3 before = ToDouble3(body.Velocity) + ToDouble3(acceleration) * (0.5 * fixedDeltaTime);
    const Double3 middle = before + Cross(before, halfTurn);
    const double scale = 2.0 / (1.0 + Dot(halfTurn, halfTurn));
    const Double3 change = Cross(middle, halfTurn) * scale;

    // 利用側は v += F / m * dt で積分します。回転による速度変化がそのまま加わる力へ戻します。
    const Double3 equivalent = change * (1.0 / (static_cast<double>(body.InverseMass) * fixedDeltaTime));
    const math::Vec3 force{ static_cast<float>(equivalent.x), static_cast<float>(equivalent.y),
        static_cast<float>(equivalent.z) };
    if (std::isfinite(force.x) == false || std::isfinite(force.y) == false || std::isfinite(force.z) == false)
    {
        return false;
    }
    outForce = force;
    return true;
}

bool ElectromagneticWorld::ComputeCoulombForces(
    std::span<const ChargedBodyState> bodies, std::vector<math::Vec3>& outForces)
{
    if (std::all_of(bodies.begin(), bodies.end(), IsFinite) == false)
    {
        outForces.clear();
        return false;
    }
    ComputeCollectedCoulombForces(bodies, outForces);
    return true;
}

void ElectromagneticWorld::ComputeCollectedCoulombForces(
    std::span<const ChargedBodyState> bodies, std::vector<math::Vec3>& outForces)
{
    m_Statistics.Clear();
    m_Statistics.ActiveChargedBodyCount = static_cast<std::uint64_t>(bodies.size());

    using Clock = std::chrono::steady_clock;
    const bool useBarnesHut = ShouldUseBarnesHut(bodies.size());
    outForces.assign(bodies.size(), math::Vec3{});

    const auto solveBegin = Clock::now();
    if (useBarnesHut == true)
    {
        std::vector<CoulombOctreeBody> solverBodies;
        solverBodies.reserve(bodies.size());
        for (const ChargedBodyState& body : bodies)
        {
            CoulombOctreeBody solverBody{};
            solverBody.Position = {
                static_cast<double>(body.Position.x),
                static_cast<double>(body.Position.y),
                static_cast<double>(body.Position.z)
            };
            solverBody.ChargeCoulombs = body.ChargeCoulombs;
            solverBodies.push_back(solverBody);
        }

        m_BarnesHutCoulombSolver.SetTheta(m_CoulombSolverSelectionSettings.BarnesHutTheta);
        CoulombBarnesHutStatistics solverStatistics{};
        m_BarnesHutCoulombSolver.ComputeForces(
            solverBodies,
            m_CoulombForceSettings,
            outForces,
            &solverStatistics);
        m_Statistics.CoulombSolver = CoulombSolverKind::BarnesHut;
        m_Statistics.CoulombPairCandidateCount = solverStatistics.PairCandidateCount;
        m_Statistics.CoulombForceEvaluationCount = solverStatistics.ForceEvaluationCount;
        m_Statistics.CoulombVisitedNodeCount = solverStatistics.VisitedNodeCount;
        m_Statistics.CoulombAcceptedAggregateNodeCount =
            solverStatistics.AcceptedAggregateNodeCount;
        m_Statistics.CoulombTreeBuildTimeMs = solverStatistics.TreeBuildTimeMs;
    }
    else
    {
        m_Statistics.CoulombSolver = CoulombSolverKind::Direct;
        // Direct法は各pairを1度だけ評価し、作用反作用を同じ計算結果から同時に加えます。
        // Barnes-Hutとの比較Referenceでもあるため、この対称な経路は維持します。
        for (std::size_t i = 0u; i < bodies.size(); ++i)
        {
            for (std::size_t j = i + 1; j < bodies.size(); ++j)
            {
                const ChargedBodyState& a = bodies[i];
                const ChargedBodyState& b = bodies[j];
                ++m_Statistics.CoulombPairCandidateCount;

                const math::Vec3 forceOnB = ComputeCoulombForce(
                    a.Position,
                    a.ChargeCoulombs,
                    b.Position,
                    b.ChargeCoulombs,
                    m_CoulombForceSettings);
                outForces[i] -= forceOnB;
                outForces[j] += forceOnB;
                if (forceOnB.LengthSq() > 0.0f)
                {
                    ++m_Statistics.CoulombForceEvaluationCount;
                }
            }
        }
    }
    const auto solveEnd = Clock::now();
    m_Statistics.CoulombSolveTimeMs =
        std::chrono::duration<double, std::milli>(solveEnd - solveBegin).count();
}

void ElectromagneticWorld::SetCoulombSolverSelectionSettings(
    const CoulombSolverSelectionSettings& settings)
{
    m_CoulombSolverSelectionSettings = settings;
    if (std::isfinite(m_CoulombSolverSelectionSettings.BarnesHutTheta) == false
        || m_CoulombSolverSelectionSettings.BarnesHutTheta <= 0.0)
    {
        m_CoulombSolverSelectionSettings.BarnesHutTheta = 0.25;
    }
    if (m_CoulombSolverSelectionSettings.DirectBodyThreshold
        > m_CoulombSolverSelectionSettings.BarnesHutBodyThreshold)
    {
        m_CoulombSolverSelectionSettings.DirectBodyThreshold =
            m_CoulombSolverSelectionSettings.BarnesHutBodyThreshold;
    }

    m_AutomaticUsingBarnesHut = false;
}

bool ElectromagneticWorld::ShouldUseBarnesHut(std::size_t bodyCount)
{
    if (m_CoulombSolverSelectionSettings.Mode == CoulombSolverMode::BarnesHut)
    {
        return true;
    }
    if (m_CoulombSolverSelectionSettings.Mode == CoulombSolverMode::Direct)
    {
        return false;
    }

    if (m_AutomaticUsingBarnesHut == true)
    {
        m_AutomaticUsingBarnesHut =
            bodyCount >= m_CoulombSolverSelectionSettings.DirectBodyThreshold;
    }
    else
    {
        m_AutomaticUsingBarnesHut =
            bodyCount >= m_CoulombSolverSelectionSettings.BarnesHutBodyThreshold;
    }
    return m_AutomaticUsingBarnesHut;
}

} // namespace Raven::ph
