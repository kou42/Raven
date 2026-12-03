#pragma once

#include "Raven/Physics/Numerical/Operators/GridDifferential.h"

#include <vector>

namespace Raven::ph
{

enum class YeeBoundary { Periodic, PerfectConductor, Absorbing };
using YeeField = std::array<std::vector<double>, 3>;

struct YeeMedium
{
    double m_Permittivity = 1.0;
    double m_Permeability = 1.0;
};

struct YeeBoundarySettings
{
    std::array<YeeBoundary, 3> m_Axes{};
    std::uint32_t m_AbsorbingCells = 0;
    double m_MaxDampingPerSecond = 0.0;
};

struct YeePeriodicDiagnostics
{
    double m_Energy = 0.0;
    double m_MaxElectricDivergence = 0.0;
    double m_MaxMagneticDivergence = 0.0;
};

// 均質・無電荷の Yee 格子。E は辺中心、H は面中心。幅 1 の軸では場が一様と仮定する。
class YeeFDTD
{
public:
    // 初期値は E(0) と H(-dt/2)。最初の Step で時間刻みを確定する。
    static std::optional<YeeFDTD> Create(const numerical::GridGeometry& geometry, YeeMedium medium,
        YeeBoundarySettings boundary, YeeField electric, YeeField magnetic);

    double GetMaximumTimeStep() const;
    double GetTime() const;
    const YeeField& GetElectric() const;
    const YeeField& GetMagnetic() const;
    // 成功後の E は t、H は t-dt/2。失敗時は両方と時刻を保持する。
    bool Step(double dt);
    // 周期・無損失格子の離散 Gauss 誤差と leapfrog の交差項を含むエネルギー。
    std::optional<YeePeriodicDiagnostics> GetPeriodicDiagnostics() const;

private:
    using Layouts = std::array<numerical::GridLayout, 3>;
    YeeFDTD(numerical::GridGeometry geometry, YeeMedium medium, YeeBoundarySettings boundary,
        Layouts edges, Layouts faces, double maximumTimeStep, YeeField electric, YeeField magnetic);

    bool IsPeriodic(std::size_t axis) const;
    bool IsFixed(std::size_t axis, numerical::GridIndex index, bool isElectric) const;
    void NormalizeBoundaries(YeeField& field, const Layouts& layouts, bool isElectric) const;
    double Damping(const numerical::GridLayout& layout, numerical::GridIndex index, double dt) const;
    double MagneticCurl(const numerical::VectorGridView& magnetic, std::size_t axis, numerical::GridIndex index) const;

    numerical::GridGeometry m_Geometry;
    YeeMedium m_Medium;
    YeeBoundarySettings m_Boundary;
    Layouts m_Edges;
    Layouts m_Faces;
    double m_MaximumTimeStep;
    double m_Time = 0.0;
    double m_TimeStep = 0.0;
    YeeField m_Electric;
    YeeField m_Magnetic;
};

} // namespace Raven::ph
