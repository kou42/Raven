#pragma once

#include "Raven/Math/MathVector.h"

#include <array>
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

// 点の所属です。保存データにも使うため、既存の値の変更と再利用は行いません。
enum class LabTeam : std::uint64_t
{
    None = 0u,
    A = 1u,
    B = 2u
};

inline constexpr std::array<LabTeam, 3> LabTeams{ LabTeam::None, LabTeam::A, LabTeam::B };

const char* ToString(LabTeam team);

// 点の計算に使う方式です。保存データにも使うため、既存の値の変更と再利用は行いません。
enum class LabGeometryMethod : std::uint64_t
{
    BowyerWatson = 1u,
    LawsonFlip = 2u,
    DivideConquer = 3u,
    BruteForceVoronoi = 4u,
    FortuneVoronoi = 5u
};

inline constexpr std::array<LabGeometryMethod, 5> LabGeometryMethods
{
    LabGeometryMethod::BowyerWatson,
    LabGeometryMethod::LawsonFlip,
    LabGeometryMethod::DivideConquer,
    LabGeometryMethod::BruteForceVoronoi,
    LabGeometryMethod::FortuneVoronoi
};

const char* ToString(LabGeometryMethod method);

struct LabPoint
{
    LabPointId m_Id;
    // 数学座標です。Xは右、Yは上が正です。長さの単位はメートルです。
    math::DVec2 m_Position;
    LabTeam m_Team = LabTeam::None;

    bool operator==(const LabPoint&) const = default;
};

// 計算の対象にする矩形の領域です。境界上の点を含みます。
struct LabRegion
{
    math::DVec2 m_Minimum{ -60.0, -40.0 };
    math::DVec2 m_Maximum{ 60.0, 40.0 };

    bool Contains(const math::DVec2& position) const;
    bool operator==(const LabRegion&) const = default;
};

struct LabInput
{
    std::vector<LabPoint> m_Points;
    LabRegion m_Region;
    // 点の生成と挿入順序に使う乱数の種です。
    std::uint64_t m_Seed = 0u;
    LabGeometryMethod m_Method = LabGeometryMethod::BowyerWatson;

    const LabPoint* Find(LabPointId id) const;
    bool operator==(const LabInput&) const = default;
};

enum class LabCommandType
{
    AddPoint,
    MovePoint,
    RemovePoint,
    SetTeam,
    SetRegion,
    SetMethod,
    LoadExample,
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
