#pragma once

#include <cstddef>

#include "Raven/Physics/Thermal/ThermalBody.h"

namespace Raven::ph
{
class ThermalWorld;

// 剛体の接触から熱接触を作るための近似の値です。接触には面積がないため、接触点の数×代表面積で近似します。
struct RigidThermalContactSettings
{
    float NominalContactAreaPerPoint = 1.0e-4f; // 接触点1つあたりの代表面積 [m^2]
    float ConductionDistance = 1.0e-2f;         // 有効伝導距離 [m]
    float ConductivityScale = 1.0f;             // 無次元補正係数
};

struct RigidThermalSide
{
    ThermalBody& Body;
    RigidThermalContactSettings Settings{};
};

// 触れている2つの剛体の熱接触をthermalWorldへ登録します。Triggerの接触は呼び出し側で除いてください。
// 同じ組の熱接触が既にあればそちらを正とし、登録しません。接触点がない場合、面積か距離が0以下の場合、
// 倍率が負の場合、どちらかの物体が未登録の場合もfalseを返します。
bool AppendRigidThermalContact(ThermalWorld& thermalWorld, const RigidThermalSide& a, const RigidThermalSide& b,
    std::size_t pointCount);

} // namespace Raven::ph
