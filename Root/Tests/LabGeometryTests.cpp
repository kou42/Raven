// Lab/Geometryの計算アダプター、例題、方式の比較をCPUだけで検証します。UI、Application、GPUはリンクしません。
// ビルドに必要なソースの一覧は scripts/test-windows-lab.ps1 にあります。
#include "Raven/Geometry/Core/GeometryResult.h"
#include "Raven/Lab/Geometry/GeometryLabAdapter.h"
#include "Raven/Lab/Geometry/GeometryLabComparison.h"
#include "Raven/Lab/Geometry/GeometryLabPresets.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
namespace Lab = Raven::lab;
namespace Geo = Raven::geometry;
using MathDVec2 = Raven::math::DVec2;

int g_Checks = 0;

void Check(bool passed, int line)
{
    ++g_Checks;
    if (passed == false)
    {
        throw std::runtime_error("LabGeometryTests.cpp:" + std::to_string(line));
    }
}

#define CHECK(condition) Check((condition), __LINE__)

Lab::LabInput MakeInput(const std::vector<MathDVec2>& positions)
{
    Lab::LabInput input;
    for (const MathDVec2& position : positions)
    {
        const Lab::LabPointId id{ input.m_Points.size() + 1u };
        input.m_Points.push_back(Lab::LabPoint{ id, position });
    }
    return input;
}

Lab::GeometryLabResult Solve(Lab::LabInput input, Lab::LabGeometryMethod method)
{
    input.m_Method = method;
    return Lab::SolveGeometryLab({ input, 7u });
}

double Dot(const MathDVec2& a, const MathDVec2& b)
{
    return a.x * b.x + a.y * b.y;
}

// 有効な結果が必ず満たす条件です。計算方式と点の配置によりません。
void CheckInvariants(const Lab::GeometryLabResult& result)
{
    CHECK(result.HasGeometry() == true);
    CHECK(result.m_Error.has_value() == false);
    CHECK(result.m_Summary.m_Run.m_InputRevision == 7u);
    CHECK(result.m_PointLinks.size() == result.m_Input.m_Points.size());
    CHECK(result.m_Cells.size() + result.m_DuplicateCount == result.m_Input.m_Points.size());
    if (result.m_Cells.empty() == false)
    {
        CHECK(std::abs(result.m_CellAreaSum - result.m_RegionArea)
            <= Lab::GetLabAreaTolerance(result.m_CellAreaSum, result.m_RegionArea));
    }
    for (const Lab::GeometryLabCell& cell : result.m_Cells)
    {
        const Lab::LabPoint* pPoint = result.m_Input.Find(cell.m_PointId);
        CHECK(pPoint != nullptr);
        CHECK(cell.m_IsEmpty == false);
        CHECK(cell.m_Area > 0.0);
        CHECK(result.m_Input.m_Region.Contains(cell.m_Centroid) == true);
        // セルの頂点から見て、セルの点より近い点は存在しません。
        for (const MathDVec2& corner : cell.m_Polygon)
        {
            const MathDVec2 own = corner - pPoint->m_Position;
            for (const Lab::LabPoint& other : result.m_Input.m_Points)
            {
                const MathDVec2 difference = corner - other.m_Position;
                CHECK(Dot(own, own) <= Dot(difference, difference) + 1.0e-6);
            }
        }
        for (const Lab::LabPointId neighbor : cell.m_Neighbors)
        {
            const Lab::GeometryLabCell* pOther = result.FindCell(neighbor);
            CHECK(pOther != nullptr);
            CHECK(neighbor != cell.m_PointId);
            CHECK(std::find(pOther->m_Neighbors.begin(), pOther->m_Neighbors.end(), cell.m_PointId) != pOther->m_Neighbors.end());
        }
    }
}

void TestSmallInputs()
{
    for (const Lab::LabGeometryMethod method : Lab::LabGeometryMethods)
    {
        const Lab::GeometryLabResult empty = Solve(MakeInput({}), method);
        CHECK(empty.m_Summary.m_Status == Lab::LabStatus::Succeeded);
        CheckInvariants(empty);
        CHECK(empty.m_Cells.empty() == true);
        CHECK(empty.m_Edges.empty() == true);
        CHECK(empty.m_Hull.empty() == true);

        const Lab::GeometryLabResult single = Solve(MakeInput({ { 3.0, 4.0 } }), method);
        CheckInvariants(single);
        CHECK(single.m_Cells.size() == 1u);
        CHECK(std::abs(single.m_Cells[0].m_Area - 120.0 * 80.0) <= 1.0e-6);
        CHECK(single.m_Cells[0].m_Neighbors.empty() == true);
        CHECK(single.m_Triangles.empty() == true);

        // 垂直二等分線がx=0になるため、面積は半分ずつです。
        const Lab::GeometryLabResult pair = Solve(MakeInput({ { -10.0, 0.0 }, { 10.0, 0.0 } }), method);
        CheckInvariants(pair);
        CHECK(pair.m_Cells.size() == 2u);
        CHECK(std::abs(pair.m_Cells[0].m_Area - 4800.0) <= 1.0e-6);
        CHECK(std::abs(pair.m_Cells[0].m_Centroid.x + 30.0) <= 1.0e-9);
        CHECK(pair.m_Cells[0].m_Neighbors == std::vector<Lab::LabPointId>{ Lab::LabPointId{ 2u } });
        CHECK(pair.m_Hull.size() == 2u);
        CHECK(pair.m_Edges.size() == (pair.m_HasTriangulation == true ? 1u : 0u));
    }
}

void TestPresets()
{
    for (const Lab::GeometryLabPreset preset : Lab::GeometryLabPresets)
    {
        const Lab::LabInput input = Lab::CreateGeometryLabPreset(preset);
        CHECK(Lab::LabSession::IsValidInput(input) == true);
        for (const Lab::LabGeometryMethod method : Lab::LabGeometryMethods)
        {
            CheckInvariants(Solve(input, method));
        }
    }

    const Lab::GeometryLabResult pitch = Solve(Lab::CreateGeometryLabPreset(Lab::GeometryLabPreset::Pitch),
        Lab::LabGeometryMethod::BowyerWatson);
    CHECK(pitch.m_Summary.m_Status == Lab::LabStatus::Succeeded);
    CHECK(pitch.m_Cells.size() == 22u);
    CHECK(std::abs(pitch.m_RegionArea - 105.0 * 68.0) <= 1.0e-9);
    // 三角形分割のEulerの関係です。
    CHECK(pitch.m_Triangles.size() == 2u * 22u - 2u - pitch.m_Hull.size());
    CHECK(pitch.m_Edges.size() == 3u * 22u - 3u - pitch.m_Hull.size());
    CHECK(std::count_if(pitch.m_Input.m_Points.begin(), pitch.m_Input.m_Points.end(),
        [](const Lab::LabPoint& point) { return point.m_Team == Lab::LabTeam::A; }) == 11);

    const Lab::LabInput collinear = Lab::CreateGeometryLabPreset(Lab::GeometryLabPreset::Collinear);
    for (const Lab::LabGeometryMethod method : { Lab::LabGeometryMethod::BowyerWatson, Lab::LabGeometryMethod::DivideConquer })
    {
        const Lab::GeometryLabResult result = Solve(collinear, method);
        CHECK(result.m_Triangles.empty() == true);
        CHECK(result.m_Edges.size() == 5u);
        CHECK(result.m_Hull.size() == 2u);
    }

    const Lab::LabInput cocircular = Lab::CreateGeometryLabPreset(Lab::GeometryLabPreset::Cocircular);
    for (const Lab::LabPoint& point : cocircular.m_Points)
    {
        CHECK(Dot(point.m_Position, point.m_Position) == 625.0);
    }
    CHECK(Solve(cocircular, Lab::LabGeometryMethod::LawsonFlip).m_Triangles.size() == 6u);
}

void TestDuplicates()
{
    const Lab::LabInput input = Lab::CreateGeometryLabPreset(Lab::GeometryLabPreset::Duplicates);
    for (const Lab::LabGeometryMethod method : Lab::LabGeometryMethods)
    {
        const Lab::GeometryLabResult result = Solve(input, method);
        CHECK(result.m_Summary.m_Status == Lab::LabStatus::Partial);
        CHECK(result.m_Completeness == Geo::Completeness::Partial);
        CHECK(result.m_DuplicateCount == 3u);
        CHECK(result.m_Cells.size() == 4u);
        CHECK(result.FindLink(Lab::LabPointId{ 1u })->IsDuplicate() == false);
        CHECK(result.FindLink(Lab::LabPointId{ 3u })->m_RepresentativeId == Lab::LabPointId{ 1u });
        CHECK(result.FindLink(Lab::LabPointId{ 6u })->m_RepresentativeId == Lab::LabPointId{ 2u });
        CHECK(result.FindCell(Lab::LabPointId{ 3u }) == result.FindCell(Lab::LabPointId{ 1u }));
        CHECK(result.FindCell(Lab::LabPointId{ 99u }) == nullptr);
    }
}

void TestInvalidInputs()
{
    for (const Lab::LabGeometryMethod method : Lab::LabGeometryMethods)
    {
        for (const double value : { std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity() })
        {
            const Lab::GeometryLabResult result = Solve(MakeInput({ { 0.0, 0.0 }, { value, 1.0 } }), method);
            CHECK(result.HasGeometry() == false);
            CHECK(result.m_Summary.m_Status == Lab::LabStatus::InvalidInput);
            CHECK(result.m_Error.has_value() == true);
            CHECK(result.m_Error->m_Status == Geo::GeometryStatus::NonFiniteInput);
            CHECK(result.m_ErrorPointId == Lab::LabPointId{ 2u });
            CHECK(result.m_Cells.empty() == true);
        }
        Lab::LabInput inverted = MakeInput({ { 0.0, 0.0 } });
        inverted.m_Region = { MathDVec2(10.0, -10.0), MathDVec2(-10.0, 10.0) };
        CHECK(Solve(inverted, method).m_Summary.m_Status == Lab::LabStatus::InvalidInput);
        const Lab::GeometryLabResult outside = Solve(MakeInput({ { 0.0, 0.0 }, { 500.0, 0.0 } }), method);
        CHECK(outside.m_Summary.m_Status == Lab::LabStatus::InvalidInput);
        CHECK(outside.m_ErrorPointId == Lab::LabPointId{ 2u });
    }
    CHECK(Solve(MakeInput({ { 0.0, 0.0 } }), static_cast<Lab::LabGeometryMethod>(99)).HasGeometry() == false);
}

void TestRandom()
{
    const Lab::LabRegion region;
    const Lab::LabInput first = Lab::CreateRandomGeometryLabInput(region, 100u, 42u);
    CHECK(first == Lab::CreateRandomGeometryLabInput(region, 100u, 42u));
    CHECK(first != Lab::CreateRandomGeometryLabInput(region, 100u, 43u));
    CHECK(first.m_Points.size() == 100u);
    CHECK(Lab::CreateRandomGeometryLabInput(region, 1000u, 1u).m_Points.size() == Lab::LabSession::s_MaxPointCount);

    // 全点と比べる参照実装、最近傍の全探索と、多数の配置で突き合わせます。
    for (std::uint64_t seed = 0u; seed < 40u; ++seed)
    {
        const Lab::LabInput input = Lab::CreateRandomGeometryLabInput(region, 1u + seed * 99u / 39u, seed);
        CHECK(Lab::LabSession::IsValidInput(input) == true);
        for (const Lab::GeometryLabComparisonRow& row : Lab::CompareGeometryLabMethods(input))
        {
            CHECK(row.m_Status == Lab::LabStatus::Succeeded);
            CHECK(row.m_IsConsistent == true);
            CHECK(row.m_DifferentNeighborCount == 0u);
            CHECK(row.m_DifferentEdgeCount == 0u);
        }
        CheckInvariants(Solve(input, Lab::LabGeometryMethod::DivideConquer));
        for (const Lab::LabPoint& query : Lab::CreateRandomGeometryLabInput(region, 20u, seed + 1000u).m_Points)
        {
            const Lab::LabPointId nearest = Lab::FindNearestLabPoint(input, query.m_Position);
            const Lab::LabPoint* pNearest = input.Find(nearest);
            CHECK(pNearest != nullptr);
            const MathDVec2 difference = query.m_Position - pNearest->m_Position;
            for (const Lab::LabPoint& point : input.m_Points)
            {
                const MathDVec2 other = query.m_Position - point.m_Position;
                CHECK(Dot(difference, difference) <= Dot(other, other));
            }
        }
    }
    CHECK(Lab::FindNearestLabPoint(MakeInput({}), { 0.0, 0.0 }).IsValid() == false);
    CHECK(Lab::FindNearestLabPoint(first, { std::numeric_limits<double>::quiet_NaN(), 0.0 }).IsValid() == false);
    const Lab::LabInput duplicates = Lab::CreateGeometryLabPreset(Lab::GeometryLabPreset::Duplicates);
    CHECK(Lab::FindNearestLabPoint(duplicates, { -30.0, -15.0 }) == Lab::LabPointId{ 1u });
}

void TestComparison()
{
    for (const Lab::GeometryLabPreset preset : Lab::GeometryLabPresets)
    {
        const auto rows = Lab::CompareGeometryLabMethods(Lab::CreateGeometryLabPreset(preset));
        CHECK(rows.size() == Lab::LabGeometryMethods.size());
        for (const Lab::GeometryLabComparisonRow& row : rows)
        {
            CHECK(row.m_IsConsistent == true);
        }
        CHECK(rows[0].m_DifferentEdgeCount == 0u);
        CHECK(rows[3].m_HasTriangulation == false);
        CHECK(rows[4].m_HasTriangulation == false);
    }
    Lab::LabInput invalid = MakeInput({ { 500.0, 0.0 } });
    for (const Lab::GeometryLabComparisonRow& row : Lab::CompareGeometryLabMethods(invalid))
    {
        CHECK(row.m_Status == Lab::LabStatus::InvalidInput);
        CHECK(row.m_IsConsistent == false);
    }
    for (const Lab::GeometryLabComparisonRow& row : Lab::CompareGeometryLabMethods(MakeInput({})))
    {
        CHECK(row.m_IsConsistent == true);
    }
}

void TestRunner()
{
    Lab::LabSession session;
    Lab::GeometryLabRunner runner(session);
    CHECK(runner.IsResultCurrent() == false);
    CHECK(runner.Update() == true);
    CHECK(runner.Update() == false);
    CHECK(runner.IsResultCurrent() == true);
    CHECK(session.IsResultCurrent() == true);
    CHECK(session.GetResult()->m_Run.m_RunId.m_Value == "geometry-1");

    // 移動中は計算せず、前回の結果を古い結果として残します。
    const Lab::LabPointId id = session.GetInput().m_Points.front().m_Id;
    const MathDVec2 before = session.GetInput().m_Points.front().m_Position;
    CHECK(session.BeginMove(id) == true);
    CHECK(session.UpdateMove(before + MathDVec2(1.0, 0.5)) == true);
    CHECK(runner.Update() == false);
    CHECK(runner.IsResultCurrent() == false);
    CHECK(runner.GetResult().has_value() == true);
    CHECK(session.EndMove() == true);
    CHECK(runner.IsResultCurrent() == false);
    CHECK(runner.GetResult()->m_Input.Find(id)->m_Position == before);
    CHECK(runner.Update() == true);
    CHECK(runner.IsResultCurrent() == true);
    CHECK(runner.GetResult()->m_Input == session.GetInput());

    // 取り消した移動では入力が変わらないため、再計算しません。
    CHECK(session.BeginMove(id) == true);
    CHECK(session.UpdateMove({ 0.0, 0.0 }) == true);
    session.CancelMove();
    CHECK(runner.Update() == false);
    CHECK(runner.IsResultCurrent() == true);

    CHECK(session.Undo() == true);
    CHECK(runner.IsResultCurrent() == false);
    CHECK(runner.Update() == true);
    CHECK(runner.GetResult()->m_Input.Find(id)->m_Position == before);
}
}

int main()
{
    try
    {
        TestSmallInputs();
        TestPresets();
        TestDuplicates();
        TestInvalidInputs();
        TestRandom();
        TestComparison();
        TestRunner();
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAILED: " << error.what() << " after " << g_Checks << " checks\n";
        return 1;
    }
    std::cout << "LabGeometryTests: " << g_Checks << " checks, 0 failures\n";
    return 0;
}
