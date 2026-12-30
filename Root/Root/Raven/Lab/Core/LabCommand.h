#pragma once

#include "Raven/Math/MathVector.h"

#include <cstdint>
#include <vector>

namespace Raven::lab
{

// 点の安定したIDです。0は無効値です。配列の位置とは関係なく、削除後も再利用しません。
struct LabPointId
{
    std::uint64_t m_Value = 0u;

    bool IsValid() const { return m_Value != 0u; }
    bool operator==(const LabPointId&) const = default;
};

struct LabPoint
{
    LabPointId m_Id;
    // 数学座標です。Xは右、Yは上が正です。
    math::DVec2 m_Position;

    bool operator==(const LabPoint&) const = default;
};

struct LabInput
{
    std::vector<LabPoint> m_Points;

    const LabPoint* Find(LabPointId id) const;
    bool operator==(const LabInput&) const = default;
};

enum class LabCommandType
{
    AddPoint,
    MovePoint,
    RemovePoint,
    Reset,
    ReplaceInput
};

const char* ToString(LabCommandType type);

// Undo / Redoの1件です。点数に上限があるため、差分ではなく前後の入力値を保持します。
// 差分の逆演算を持たないので、元に戻した入力は操作前の値と完全に一致します。
struct LabCommand
{
    LabCommandType m_Type = LabCommandType::AddPoint;
    LabInput m_Before;
    LabInput m_After;
};

}
