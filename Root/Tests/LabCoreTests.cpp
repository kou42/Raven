// Lab/Coreの値、履歴、座標変換をCPUだけで検証します。UI、Application、GPUはリンクしません。
// Windowsでは scripts/test-windows-lab.ps1 を使います。Linuxではリポジトリ直下で次を実行します。
// g++ -std=c++23 -Wall -Wextra -Werror -IRoot/Root Root/Tests/LabCoreTests.cpp Root/Root/Raven/Lab/Core/*.cpp -o LabCoreTests
#include "Raven/Lab/Core/LabCanvasTransform.h"
#include "Raven/Lab/Core/LabSession.h"
#include "Raven/Lab/Core/LabToolDescriptor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace
{
namespace Lab = Raven::lab;
namespace Experiment = Raven::experiment;
using MathDVec2 = Raven::math::DVec2;

int g_Checks = 0;

void Check(bool passed, int line)
{
    ++g_Checks;
    if (passed == false)
    {
        throw std::runtime_error("LabCoreTests.cpp:" + std::to_string(line));
    }
}

#define CHECK(condition) Check((condition), __LINE__)

bool IsNear(const MathDVec2& a, const MathDVec2& b, double tolerance)
{
    return std::abs(a.x - b.x) <= tolerance && std::abs(a.y - b.y) <= tolerance;
}

Lab::LabInput MakeInput(std::vector<Lab::LabPoint> points)
{
    Lab::LabInput input;
    input.m_Points = std::move(points);
    return input;
}

// 領域の制約を受けずに履歴を検証するための広い領域です。
Lab::LabRegion MakeWideRegion()
{
    return { MathDVec2(-2000.0, -2000.0), MathDVec2(2000.0, 2000.0) };
}

// 拒否された操作が、入力、選択、履歴、Revisionを変えないことを確認するための写しです。
struct SessionState
{
    Lab::LabInput m_Input;
    Lab::LabPointId m_Selected;
    std::uint64_t m_Revision = 0u;
    bool m_CanUndo = false;
    bool m_CanRedo = false;

    bool operator==(const SessionState&) const = default;
};

SessionState Capture(const Lab::LabSession& session)
{
    return { session.GetInput(), session.GetSelectedPointId(), session.GetRevision(), session.CanUndo(), session.CanRedo() };
}

void TestDescriptorsAndStatus()
{
    std::set<std::uint64_t> ids;
    for (const Lab::LabToolDescriptor& descriptor : Lab::GetLabToolDescriptors())
    {
        CHECK(descriptor.m_Name.empty() == false);
        CHECK(ids.insert(static_cast<std::uint64_t>(descriptor.m_Id)).second);
        CHECK(Lab::FindLabToolDescriptor(descriptor.m_Id) == &descriptor);
    }
    CHECK(Lab::FindLabToolDescriptor(static_cast<Lab::LabToolId>(9999u)) == nullptr);

    using ExperimentStatus = Experiment::ExperimentStatus;
    CHECK(Lab::ToLabStatus(ExperimentStatus::Success) == Lab::LabStatus::Succeeded);
    CHECK(Lab::ToLabStatus(ExperimentStatus::Partial) == Lab::LabStatus::Partial);
    CHECK(Lab::ToLabStatus(ExperimentStatus::InvalidInput) == Lab::LabStatus::InvalidInput);
    CHECK(Lab::ToLabStatus(ExperimentStatus::Unsupported) == Lab::LabStatus::Unsupported);
    CHECK(Lab::ToLabStatus(ExperimentStatus::Cancelled) == Lab::LabStatus::Cancelled);
    for (const ExperimentStatus status : { ExperimentStatus::LimitReached, ExperimentStatus::StaleResult,
        ExperimentStatus::NumericalFailure, ExperimentStatus::IOFailure })
    {
        CHECK(Lab::ToLabStatus(status) == Lab::LabStatus::Failed);
    }
}

void TestPointIdentity()
{
    Lab::LabSession session;
    CHECK(Lab::LabSession::IsValidInput(session.GetInput()));
    CHECK(session.AddPoint(MathDVec2(-1.5, 2.5)));
    const Lab::LabPointId first = session.GetSelectedPointId();
    CHECK(session.AddPoint(MathDVec2(3.0, -4.0)));
    const Lab::LabPointId second = session.GetSelectedPointId();
    CHECK(first.IsValid() && second.IsValid() && (first == second) == false);

    // 前の点を削除して配列の位置がずれても、IDは同じ点を指します。
    CHECK(session.RemovePoint(first));
    CHECK(session.GetInput().Find(first) == nullptr);
    CHECK(session.GetSelectedPointId() == second);
    CHECK(IsNear(session.GetInput().Find(second)->m_Position, MathDVec2(3.0, -4.0), 0.0));

    // Undoで消えた点のIDは再利用しません。
    CHECK(session.AddPoint(MathDVec2(0.0, 0.0)));
    const Lab::LabPointId undone = session.GetSelectedPointId();
    CHECK(session.Undo());
    CHECK(session.GetSelectedPointId().IsValid() == false);
    CHECK(session.AddPoint(MathDVec2(0.0, 0.0)));
    CHECK((session.GetSelectedPointId() == undone) == false);

    // Resetの点も新しいIDになります。
    const Lab::LabInput before = session.GetInput();
    CHECK(session.ResetToExample());
    for (const Lab::LabPoint& point : session.GetInput().m_Points)
    {
        CHECK(before.Find(point.m_Id) == nullptr);
    }
}

void TestUndoRedo()
{
    Lab::LabSession session;
    std::mt19937 random(42u);
    std::uniform_real_distribution<double> coordinate(-1000.0, 1000.0);
    CHECK(session.SetRegion(MakeWideRegion()));
    std::vector<Lab::LabInput> states{ session.GetInput() };
    for (int step = 0; step < 80; ++step)
    {
        const MathDVec2 position(coordinate(random), coordinate(random));
        const std::vector<Lab::LabPoint>& points = session.GetInput().m_Points;
        const unsigned int operation = random() % 4u;
        if (operation == 0u || points.empty() == true)
        {
            CHECK(session.AddPoint(position));
        }
        else if (operation == 1u)
        {
            CHECK(session.RemovePoint(points[random() % points.size()].m_Id));
        }
        else if (operation == 2u)
        {
            CHECK(session.MovePoint(points[random() % points.size()].m_Id, position));
        }
        else
        {
            CHECK(session.BeginMove(points[random() % points.size()].m_Id));
            CHECK(session.UpdateMove(MathDVec2(0.0, 0.0)));
            CHECK(session.UpdateMove(position));
            CHECK(session.EndMove());
        }
        states.push_back(session.GetInput());
    }
    for (std::size_t index = states.size() - 1u; index > 0u; --index)
    {
        const std::uint64_t revision = session.GetRevision();
        CHECK(session.GetInput() == states[index]);
        CHECK(session.Undo());
        CHECK(session.GetRevision() > revision);
    }
    CHECK(session.GetInput() == states.front());
    // 最初に広げた領域も1件の履歴として戻ります。
    CHECK(session.Undo());
    CHECK(session.GetInput().m_Region == Lab::LabRegion{});
    CHECK(session.Undo() == false);
    CHECK(session.Redo());
    for (std::size_t index = 1u; index < states.size(); ++index)
    {
        CHECK(session.Redo());
        CHECK(session.GetInput() == states[index]);
    }
    CHECK(session.Redo() == false);

    // Undo後の新しい編集はRedoの履歴を捨てます。
    CHECK(session.Undo());
    CHECK(session.CanRedo());
    CHECK(session.AddPoint(MathDVec2(1.0, 1.0)));
    CHECK(session.CanRedo() == false);

    // 履歴の上限を超えると、最も古いものから捨てます。
    Lab::LabSession limited;
    CHECK(limited.SetRegion(MakeWideRegion()));
    const Lab::LabPointId id = limited.GetInput().m_Points.front().m_Id;
    for (std::size_t index = 0u; index < Lab::LabSession::s_MaxHistoryCount + 5u; ++index)
    {
        CHECK(limited.MovePoint(id, MathDVec2(1000.0 + static_cast<double>(index), 0.0)));
    }
    std::size_t undoCount = 0u;
    while (limited.Undo() == true)
    {
        ++undoCount;
    }
    CHECK(undoCount == Lab::LabSession::s_MaxHistoryCount);
    CHECK(limited.GetInput().Find(id)->m_Position.x == 1004.0);
}

void TestMove()
{
    Lab::LabSession session;
    const Lab::LabPoint original = session.GetInput().m_Points.front();
    const SessionState before = Capture(session);

    CHECK(session.UpdateMove(MathDVec2(1.0, 1.0)) == false);
    CHECK(session.EndMove() == false);
    CHECK(session.BeginMove(Lab::LabPointId{ 9999u }) == false);
    CHECK(session.BeginMove(original.m_Id));
    CHECK(session.BeginMove(original.m_Id) == false);
    const std::uint64_t serial = session.GetChangeSerial();
    CHECK(session.UpdateMove(MathDVec2(7.0, 8.0)));
    CHECK(session.GetChangeSerial() > serial);

    // 移動中は表示位置だけが変わり、確定した入力とRevisionは変わりません。
    CHECK(session.GetInput() == before.m_Input);
    CHECK(session.GetRevision() == before.m_Revision);
    CHECK(IsNear(session.GetDisplayPosition(original), MathDVec2(7.0, 8.0), 0.0));
    CHECK(session.CanUndo() == false && session.Undo() == false);
    CHECK(session.AddPoint(MathDVec2(0.0, 0.0)) == false);
    CHECK(session.RemovePoint(original.m_Id) == false);
    CHECK(session.MovePoint(original.m_Id, MathDVec2(0.0, 0.0)) == false);
    CHECK(session.ResetToExample() == false);
    CHECK(session.ReplaceInput(Lab::LabInput{}) == false);

    // 不正な位置は無視し、直前の未確定の位置を保ちます。
    CHECK(session.UpdateMove(MathDVec2(std::numeric_limits<double>::quiet_NaN(), 0.0)) == false);
    CHECK(IsNear(session.GetDisplayPosition(original), MathDVec2(7.0, 8.0), 0.0));

    session.CancelMove();
    CHECK(session.IsMoving() == false);
    CHECK(session.GetInput() == before.m_Input);
    CHECK(session.GetRevision() == before.m_Revision);
    CHECK(session.CanUndo() == false);

    // 位置が変わらない移動は履歴を作りません。
    CHECK(session.BeginMove(original.m_Id));
    CHECK(session.EndMove());
    CHECK(session.GetRevision() == before.m_Revision && session.CanUndo() == false);

    // 複数回の更新を含むドラッグは1回のUndoで戻ります。
    CHECK(session.BeginMove(original.m_Id));
    for (int step = 1; step <= 20; ++step)
    {
        CHECK(session.UpdateMove(MathDVec2(step, -step)));
    }
    CHECK(session.EndMove());
    CHECK(session.GetRevision() == before.m_Revision + 1u);
    CHECK(IsNear(session.GetInput().Find(original.m_Id)->m_Position, MathDVec2(20.0, -20.0), 0.0));
    CHECK(session.Undo());
    CHECK(session.GetInput() == before.m_Input);

    // 別の点を選ぶと、未確定の移動は取り消されます。
    CHECK(session.BeginMove(original.m_Id));
    CHECK(session.UpdateMove(MathDVec2(1.0, 1.0)));
    CHECK(session.SelectPoint(session.GetInput().m_Points.back().m_Id));
    CHECK(session.IsMoving() == false && session.GetInput() == before.m_Input);
}

void TestRejection()
{
    constexpr double Infinity = std::numeric_limits<double>::infinity();
    constexpr double NaN = std::numeric_limits<double>::quiet_NaN();
    constexpr double TooLarge = Lab::LabSession::s_MaxCoordinate * 1.001;
    Lab::LabSession session;
    CHECK(session.AddPoint(MathDVec2(1.0, 2.0)));
    CHECK(session.AddPoint(MathDVec2(3.0, 4.0)));
    CHECK(session.Undo());
    const Lab::LabPointId id = session.GetInput().m_Points.front().m_Id;
    CHECK(session.SelectPoint(id));
    const SessionState before = Capture(session);

    for (const MathDVec2& position : { MathDVec2(NaN, 0.0), MathDVec2(0.0, Infinity), MathDVec2(-Infinity, 0.0),
        MathDVec2(TooLarge, 0.0), MathDVec2(0.0, -TooLarge) })
    {
        CHECK(session.AddPoint(position) == false);
        CHECK(session.GetLastStatus() == Lab::LabStatus::InvalidInput);
        CHECK(session.GetLastMessage().empty() == false);
        CHECK(session.MovePoint(id, position) == false);
        CHECK(session.ReplaceInput(MakeInput({ Lab::LabPoint{ Lab::LabPointId{ 1u }, position } })) == false);
    }
    CHECK(session.MovePoint(Lab::LabPointId{ 9999u }, MathDVec2(0.0, 0.0)) == false);
    CHECK(session.RemovePoint(Lab::LabPointId{}) == false);
    CHECK(session.SelectPoint(Lab::LabPointId{ 9999u }) == false);

    const Lab::LabPoint valid{ Lab::LabPointId{ 5u }, MathDVec2(0.0, 0.0) };
    CHECK(session.ReplaceInput(MakeInput({ valid, valid })) == false);
    CHECK(session.ReplaceInput(MakeInput({ Lab::LabPoint{} })) == false);
    CHECK(session.ReplaceInput(MakeInput({ Lab::LabPoint{
        Lab::LabPointId{ Lab::LabSession::s_MaxPointId + 1u }, MathDVec2(0.0, 0.0) } })) == false);
    Lab::LabInput oversized;
    for (std::uint64_t index = 1u; index <= Lab::LabSession::s_MaxPointCount + 1u; ++index)
    {
        oversized.m_Points.push_back(Lab::LabPoint{ Lab::LabPointId{ index }, MathDVec2(0.0, 0.0) });
    }
    CHECK(session.ReplaceInput(oversized) == false);
    CHECK(Capture(session) == before);

    // 上限ちょうどは受け付け、その次の追加だけを拒否します。
    oversized.m_Points.pop_back();
    CHECK(session.ReplaceInput(oversized));
    const SessionState full = Capture(session);
    CHECK(session.AddPoint(MathDVec2(0.0, 0.0)) == false);
    CHECK(Capture(session) == full);

    // 置き換えた入力の最大IDより後から採番します。IDを使い切った後の追加とResetは拒否します。
    CHECK(session.ReplaceInput(MakeInput({ Lab::LabPoint{ Lab::LabPointId{ 500u }, MathDVec2(0.0, 0.0) } })));
    CHECK(session.AddPoint(MathDVec2(1.0, 0.0)));
    CHECK(session.GetSelectedPointId().m_Value == 501u);
    CHECK(session.ReplaceInput(MakeInput({ Lab::LabPoint{
        Lab::LabPointId{ Lab::LabSession::s_MaxPointId }, MathDVec2(0.0, 0.0) } })));
    CHECK(session.AddPoint(MathDVec2(1.0, 0.0)) == false);
    CHECK(session.ResetToExample() == false);
}

void TestRegionTeamAndMethod()
{
    Lab::LabSession session;
    const Lab::LabPoint first = session.GetInput().m_Points.front();
    const SessionState before = Capture(session);

    // 領域の外への追加と移動は、理由を残して拒否します。境界上は受け付けます。
    CHECK(session.AddPoint(MathDVec2(60.001, 0.0)) == false);
    CHECK(session.GetLastMessage() == "Position is outside the region");
    CHECK(session.MovePoint(first.m_Id, MathDVec2(0.0, -40.001)) == false);
    CHECK(session.BeginMove(first.m_Id));
    CHECK(session.UpdateMove(MathDVec2(500.0, 0.0)));
    CHECK(session.EndMove() == false);
    CHECK(session.IsMoving() == false && session.GetInput() == before.m_Input);
    CHECK(session.GetLastStatus() == Lab::LabStatus::InvalidInput);
    CHECK(session.GetRevision() == before.m_Revision && session.CanUndo() == false);
    CHECK(session.AddPoint(MathDVec2(60.0, 40.0)));
    CHECK(session.Undo());

    // 点が外へ出る領域、向きが逆の領域、小さすぎる領域は拒否します。
    const std::uint64_t revision = session.GetRevision();
    CHECK(session.SetRegion({ MathDVec2(0.0, 0.0), MathDVec2(60.0, 40.0) }) == false);
    CHECK(session.SetRegion({ MathDVec2(60.0, 40.0), MathDVec2(-60.0, -40.0) }) == false);
    CHECK(session.SetRegion({ MathDVec2(-60.0, 0.0), MathDVec2(60.0, 0.0) }) == false);
    CHECK(session.SetRegion({ MathDVec2(std::numeric_limits<double>::quiet_NaN(), 0.0), MathDVec2(1.0, 1.0) }) == false);
    CHECK(session.SetPointTeam(first.m_Id, static_cast<Lab::LabTeam>(9u)) == false);
    CHECK(session.SetPointTeam(Lab::LabPointId{ 9999u }, Lab::LabTeam::A) == false);
    CHECK(session.SetMethod(static_cast<Lab::LabGeometryMethod>(99u)) == false);
    CHECK(session.GetRevision() == revision && session.GetInput() == before.m_Input);

    CHECK(session.SetPointTeam(first.m_Id, Lab::LabTeam::B));
    CHECK(session.GetInput().Find(first.m_Id)->m_Team == Lab::LabTeam::B);
    CHECK(session.SetMethod(Lab::LabGeometryMethod::LawsonFlip));
    CHECK(session.GetRevision() == revision + 2u);
    CHECK(session.Undo() && session.Undo());
    CHECK(session.GetInput() == before.m_Input);

    // 例題には新しいIDを割り当て、計算方式を引き継ぎます。渡したIDは使いません。
    CHECK(session.SetMethod(Lab::LabGeometryMethod::DivideConquer));
    const std::uint64_t largestId = session.GetInput().m_Points.back().m_Id.m_Value;
    CHECK(session.LoadExample(MakeInput({ first, first })));
    CHECK(session.GetInput().m_Points.size() == 2u);
    CHECK(session.GetInput().m_Points[0].m_Id.m_Value > largestId);
    CHECK(session.GetInput().m_Points[0].m_Id != session.GetInput().m_Points[1].m_Id);
    CHECK(session.GetInput().m_Method == Lab::LabGeometryMethod::DivideConquer);
    CHECK(session.LoadExample(MakeInput({ Lab::LabPoint{ {}, MathDVec2(100.0, 0.0) } })) == false);

    // 種はJSONで正確に表せる範囲だけを受け付けます。
    Lab::LabInput seeded = session.GetInput();
    seeded.m_Seed = Lab::LabSession::s_MaxSeed;
    CHECK(session.ReplaceInput(seeded));
    seeded.m_Seed = Lab::LabSession::s_MaxSeed + 1u;
    CHECK(session.ReplaceInput(seeded) == false);
}

void TestResults()
{
    Lab::LabSession session;
    CHECK(session.GetResult().has_value() == false && session.IsResultCurrent() == false);
    Lab::LabResultSnapshot result;
    result.m_Status = Lab::LabStatus::Succeeded;
    result.m_Run.m_RunId.m_Value = "run-1";
    result.m_Run.m_InputRevision = session.GetRevision();
    CHECK(session.PublishResult(result));
    CHECK(session.IsResultCurrent());

    // 入力が変わると前回の結果は残りますが、現在の結果とは区別されます。
    CHECK(session.AddPoint(MathDVec2(9.0, 9.0)));
    CHECK(session.GetResult().has_value() && session.IsResultCurrent() == false);
    Lab::LabResultSnapshot stale = result;
    stale.m_Run.m_RunId.m_Value = "stale";
    CHECK(session.PublishResult(stale) == false);
    CHECK(session.GetResult()->m_Run.m_RunId.m_Value == "run-1");
    // 値が同じ入力へ戻っても、別のRevisionとして扱います。
    CHECK(session.Undo());
    CHECK(session.IsResultCurrent() == false);
}

void TestTransform()
{
    Lab::LabCanvasTransform transform;
    CHECK(transform.SetViewportSize(MathDVec2(800.0, 600.0)));
    CHECK(transform.SetView(MathDVec2(10.0, -20.0), 4.0));
    CHECK(IsNear(transform.ToCanvas(MathDVec2(10.0, -20.0)), MathDVec2(400.0, 300.0), 0.0));
    // 数学座標の上方向は、Canvas座標では小さいYになります。
    CHECK(IsNear(transform.ToCanvas(MathDVec2(11.0, -19.0)), MathDVec2(404.0, 296.0), 0.0));

    std::mt19937 random(7u);
    std::uniform_real_distribution<double> unit(-1.0, 1.0);
    for (const double scale : { Lab::LabCanvasTransform::s_MinPixelsPerUnit, 1.0e-3, 1.0, 37.5, Lab::LabCanvasTransform::s_MaxPixelsPerUnit })
    {
        for (const double center : { 0.0, -1234.5, 1.0e9 })
        {
            CHECK(transform.SetView(MathDVec2(center, -center), scale));
            for (int index = 0; index < 50; ++index)
            {
                const MathDVec2 canvas(400.0 + unit(random) * 400.0, 300.0 + unit(random) * 300.0);
                const MathDVec2 position = transform.ToMath(canvas);
                const double magnitude = std::max({ 1.0, std::abs(position.x), std::abs(position.y), std::abs(center) });
                // 許容誤差は、座標の大きさに対するdoubleの丸めと画面上の1e-9 pixelから決めます。
                const double tolerance = magnitude * 1.0e-15 + 1.0e-9 / scale;
                CHECK(IsNear(transform.ToMath(transform.ToCanvas(position)), position, tolerance));
                CHECK(IsNear(transform.ToCanvas(position), canvas, tolerance * scale));
            }
        }
    }

    CHECK(transform.SetView(MathDVec2(-5.0, 3.0), 2.0));
    const MathDVec2 pointer(123.0, 456.0);
    const MathDVec2 anchor = transform.ToMath(pointer);
    CHECK(transform.ZoomAt(pointer, 1.7));
    CHECK(IsNear(transform.ToMath(pointer), anchor, 1.0e-9));
    CHECK(transform.Pan(MathDVec2(30.0, -12.0)));
    CHECK(IsNear(transform.ToCanvas(anchor), MathDVec2(153.0, 444.0), 1.0e-9));
    CHECK(transform.ZoomAt(pointer, 1.0e300));
    CHECK(transform.GetPixelsPerUnit() == Lab::LabCanvasTransform::s_MaxPixelsPerUnit);
    CHECK(transform.ZoomAt(pointer, 1.0e-300));
    CHECK(transform.GetPixelsPerUnit() == Lab::LabCanvasTransform::s_MinPixelsPerUnit);

    // 大きさを変えても表示の中心と拡大率は変わりません。
    CHECK(transform.SetView(MathDVec2(1.0, 2.0), 3.0));
    CHECK(transform.SetViewportSize(MathDVec2(320.0, 200.0)));
    CHECK(IsNear(transform.ToMath(MathDVec2(160.0, 100.0)), MathDVec2(1.0, 2.0), 0.0));

    CHECK(transform.Fit(MathDVec2(-10.0, -5.0), MathDVec2(30.0, 15.0), 20.0));
    CHECK(IsNear(transform.ToCanvas(MathDVec2(10.0, 5.0)), MathDVec2(160.0, 100.0), 1.0e-9));
    CHECK(transform.ToCanvas(MathDVec2(-10.0, 0.0)).x >= 20.0 - 1.0e-9);
    CHECK(transform.ToCanvas(MathDVec2(0.0, 15.0)).y >= 20.0 - 1.0e-9);
    CHECK(transform.Fit(MathDVec2(4.0, 4.0), MathDVec2(4.0, 4.0), 20.0));
    CHECK(IsNear(transform.GetCenter(), MathDVec2(4.0, 4.0), 0.0));
    CHECK(transform.Fit(MathDVec2(0.0, 4.0), MathDVec2(28.0, 4.0), 20.0));
    CHECK(std::abs(transform.GetPixelsPerUnit() - 10.0) < 1.0e-12);

    // 不正な値は状態を変えません。
    const MathDVec2 center = transform.GetCenter();
    const double scale = transform.GetPixelsPerUnit();
    constexpr double NaN = std::numeric_limits<double>::quiet_NaN();
    CHECK(transform.SetViewportSize(MathDVec2(-1.0, 10.0)) == false);
    CHECK(transform.SetView(MathDVec2(NaN, 0.0), 1.0) == false);
    CHECK(transform.SetView(MathDVec2(0.0, 0.0), 0.0) == false);
    CHECK(transform.ZoomAt(pointer, 0.0) == false);
    CHECK(transform.ZoomAt(MathDVec2(NaN, 0.0), 2.0) == false);
    CHECK(transform.Pan(MathDVec2(NaN, 0.0)) == false);
    CHECK(transform.Fit(MathDVec2(1.0, 0.0), MathDVec2(0.0, 1.0), 0.0) == false);
    CHECK(transform.Fit(MathDVec2(0.0, 0.0), MathDVec2(1.0, 1.0), 500.0) == false);
    CHECK(IsNear(transform.GetCenter(), center, 0.0) && transform.GetPixelsPerUnit() == scale);
}

void TestGridAndClipping()
{
    for (const double scale : { 1.0e-7, 0.03, 1.0, 4.0, 7.3, 1.0e6 })
    {
        const double step = Lab::SelectLabGridStep(scale, 50.0);
        CHECK(step * scale >= 50.0 * (1.0 - 1.0e-12) && step * scale <= 125.0 * (1.0 + 1.0e-12));
    }
    CHECK(Lab::SelectLabGridStep(5.0, 50.0) == 10.0);
    CHECK(Lab::SelectLabGridStep(0.0, 50.0) == 0.0);

    const MathDVec2 size(100.0, 50.0);
    MathDVec2 start(-1.0e12, 25.0);
    MathDVec2 end(1.0e12, 25.0);
    CHECK(Lab::ClipLabSegment(size, start, end));
    CHECK(IsNear(start, MathDVec2(0.0, 25.0), 1.0e-3) && IsNear(end, MathDVec2(100.0, 25.0), 1.0e-3));
    start = MathDVec2(-10.0, -10.0);
    end = MathDVec2(20.0, 20.0);
    CHECK(Lab::ClipLabSegment(size, start, end));
    CHECK(IsNear(start, MathDVec2(0.0, 0.0), 1.0e-12) && IsNear(end, MathDVec2(20.0, 20.0), 1.0e-12));
    start = MathDVec2(-10.0, 5.0);
    end = MathDVec2(5.0, -20.0);
    CHECK(Lab::ClipLabSegment(size, start, end) == false);
    start = MathDVec2(10.0, 60.0);
    end = MathDVec2(90.0, 60.0);
    CHECK(Lab::ClipLabSegment(size, start, end) == false);

    const std::vector<MathDVec2> inside{ { 10.0, 10.0 }, { 30.0, 10.0 }, { 20.0, 30.0 } };
    CHECK(Lab::ClipLabConvexPolygon(size, inside).size() == 3u);
    const std::vector<MathDVec2> covering{ { -1000.0, -1000.0 }, { 1000.0, -1000.0 }, { 1000.0, 1000.0 }, { -1000.0, 1000.0 } };
    const std::vector<MathDVec2> clipped = Lab::ClipLabConvexPolygon(size, covering);
    CHECK(clipped.size() == 4u);
    for (const MathDVec2& corner : { MathDVec2(0.0, 0.0), MathDVec2(100.0, 0.0), MathDVec2(100.0, 50.0), MathDVec2(0.0, 50.0) })
    {
        CHECK(std::any_of(clipped.begin(), clipped.end(),
            [&corner](const MathDVec2& point) { return IsNear(point, corner, 1.0e-9); }));
    }
    const std::vector<MathDVec2> outside{ { 200.0, 0.0 }, { 300.0, 0.0 }, { 250.0, 40.0 } };
    CHECK(Lab::ClipLabConvexPolygon(size, outside).empty());
    const std::vector<MathDVec2> flat{ { 0.0, 10.0 }, { 50.0, 10.0 }, { 90.0, 10.0 } };
    CHECK(Lab::ClipLabConvexPolygon(size, flat).empty());
    CHECK(Lab::ClipLabConvexPolygon(size, { { 0.0, 0.0 }, { 1.0, 1.0 } }).empty());
}
}

int main()
{
    try
    {
        TestDescriptorsAndStatus();
        TestPointIdentity();
        TestUndoRedo();
        TestMove();
        TestRejection();
        TestRegionTeamAndMethod();
        TestResults();
        TestTransform();
        TestGridAndClipping();
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAILED: " << error.what() << " after " << g_Checks << " checks\n";
        return 1;
    }
    std::cout << "LabCoreTests: " << g_Checks << " checks, 0 failures\n";
    return 0;
}
