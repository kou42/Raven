#pragma once

#include "Raven/AI/Core/Policy.h"
#include "Raven/AI/Core/PolicySchema.h"

namespace Raven::ai
{
// 水平面で目標を追う課題のschemaです。
// 観測: 目標の相対位置[m]の2成分、速度[m/s]の2成分。行動: 移動方向の2成分、走行の有無。
// 座標はすべてWorldのXZです。カメラ基準への変換は含まないため、カメラ変換後の入力と同じ意味になります。
[[nodiscard]] PolicySchema CreateTrackingPolicySchema();

struct TrackingRuleConfig
{
    // 目標までの距離がこの値以下なら停止します。
    double m_ArrivalRadius = 0.25;
    // 距離がこの値を超えたら走ります。
    double m_RunDistance = 4.0;
    // 相対位置[m]を移動入力へ変換する係数です。
    double m_PositionGain = 1.0;
    // 目標を行き過ぎないよう、現在の速度を打ち消す係数です。
    double m_VelocityDamping = 0.25;

    [[nodiscard]] bool IsValid() const;
};

// 学習を使わない基準の方策です。モデルの比較対象と、合成した教師データの生成に使います。
class RulePolicy
{
public:
    explicit RulePolicy(const TrackingRuleConfig& config = {});

    [[nodiscard]] PolicyResult Evaluate(const experiment::Observation& observation) const;

private:
    TrackingRuleConfig m_Config;
    PolicySchema m_Schema;
};
}
