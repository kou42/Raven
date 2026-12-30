#pragma once

#include "Raven/Lab/Core/LabCommand.h"
#include "Raven/Lab/Core/LabResultSnapshot.h"
#include "Raven/Lab/Core/LabToolId.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <vector>

namespace Raven::lab
{

// Labの入力値、選択、履歴、計算結果を所有します。UI、Application、GPUには依存しません。
//
// 確定した入力だけがRevisionを進めます。ドラッグ中の位置は未確定の値として分けて持つため、
// 計算側は操作の途中の値を読みません。拒否した操作は、入力、履歴、Revisionのどれも変えません。
class LabSession final
{
public:
    static constexpr std::size_t s_MaxPointCount = 100u;
    static constexpr std::size_t s_MaxHistoryCount = 100u;
    // 座標の絶対値の上限です。表示の拡大率と組み合わせても有限の範囲に収まるように制限します。
    static constexpr double s_MaxCoordinate = 1.0e9;
    // 領域の幅と高さの下限です。面積の計算が桁落ちするほど小さい領域を拒否します。
    static constexpr double s_MinRegionSize = 1.0e-3;
    // JSONの数値として読み書きしても値が変わらない最大の整数です（2^53 - 1）。
    static constexpr std::uint64_t s_MaxPointId = 9007199254740991u;
    static constexpr std::uint64_t s_MaxSeed = s_MaxPointId;

    LabSession();

    static bool IsValidPosition(const math::DVec2& position);
    static bool IsValidRegion(const LabRegion& region);
    // 点数、ID、座標、領域、種、列挙値をまとめて検証します。領域外の点は拒否します。
    static bool IsValidInput(const LabInput& input);

    LabToolId GetToolId() const { return m_ToolId; }
    const LabInput& GetInput() const { return m_Input; }
    std::uint64_t GetRevision() const { return m_Revision; }
    // 未確定の移動や選択も含め、表示に関わる変更のたびに進みます。画面の更新判定に使います。
    std::uint64_t GetChangeSerial() const { return m_ChangeSerial; }
    LabStatus GetLastStatus() const { return m_LastStatus; }
    const std::string& GetLastMessage() const { return m_LastMessage; }

    LabPointId GetSelectedPointId() const { return m_SelectedPointId; }
    // 無効なIDで選択を解除します。存在しないIDは拒否し、現在の選択を残します。
    bool SelectPoint(LabPointId id);

    // 追加した点は選択状態になります。
    bool AddPoint(const math::DVec2& position);
    bool MovePoint(LabPointId id, const math::DVec2& position);
    bool RemovePoint(LabPointId id);
    bool SetPointTeam(LabPointId id, LabTeam team);
    // 点が外へ出る領域は拒否します。点を黙って削除しません。
    bool SetRegion(const LabRegion& region);
    bool SetMethod(LabGeometryMethod method);
    // 例示用の点へ戻します。計算方式は変えません。Undoできます。
    bool ResetToExample();
    // 例題の点へ新しいIDを割り当てて置き換えます。渡したIDは使いません。計算方式は変えません。
    bool LoadExample(LabInput input);
    // 外部から渡された入力を検証し、全体を置き換えます。
    bool ReplaceInput(const LabInput& input);

    // ドラッグ操作です。EndMoveで1件の履歴として確定します。
    // 途中では領域の外も通れますが、領域の外で確定した移動は拒否し、元の位置へ戻します。
    bool BeginMove(LabPointId id);
    bool UpdateMove(const math::DVec2& position);
    bool EndMove();
    void CancelMove();
    bool IsMoving() const { return m_MovingPoint.has_value(); }
    // 移動中の点は未確定の位置を、それ以外の点は確定した位置を返します。
    math::DVec2 GetDisplayPosition(const LabPoint& point) const;

    bool CanUndo() const { return m_UndoCommands.empty() == false && IsMoving() == false; }
    bool CanRedo() const { return m_RedoCommands.empty() == false && IsMoving() == false; }
    bool Undo();
    bool Redo();

    // 現在の入力から計算した結果だけを受け取ります。古いRevisionの結果は破棄してfalseを返します。
    bool PublishResult(LabResultSnapshot result);
    const std::optional<LabResultSnapshot>& GetResult() const { return m_Result; }
    // 結果を受け取った後に入力が変わった場合はfalseです。
    bool IsResultCurrent() const;

private:
    bool Commit(LabCommandType type, LabInput next, LabPointId selectedPointId);
    bool Reject(std::string message);
    bool CheckEditablePosition(const math::DVec2& position);
    void ApplyInput(const LabInput& input, std::string message);
    LabInput CreateExampleInput();
    void MarkChanged();

    LabToolId m_ToolId = LabToolId::Geometry;
    LabInput m_Input;
    LabPointId m_SelectedPointId;
    std::optional<LabPoint> m_MovingPoint;
    std::deque<LabCommand> m_UndoCommands;
    std::vector<LabCommand> m_RedoCommands;
    std::optional<LabResultSnapshot> m_Result;
    std::uint64_t m_NextPointId = 1u;
    std::uint64_t m_Revision = 1u;
    std::uint64_t m_ChangeSerial = 1u;
    LabStatus m_LastStatus = LabStatus::Ready;
    std::string m_LastMessage;
};

}
