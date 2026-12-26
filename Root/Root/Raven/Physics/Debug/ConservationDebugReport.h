#pragma once

#include "Raven/Physics/PhysicsConservationMonitor.h"

#include <string>

namespace Raven::ph
{
// 監視の結果を読むだけで、監視と物理の状態は変えない。
const char* GetMonitorDomainName(MonitorDomain domain);
const char* GetMonitorReasonName(MonitorReason reason);
const char* GetConservationVerdictName(conservation::ConservationVerdict verdict);

// 判定、採取したstepの前後のtickと時刻、記録件数、評価しなかった理由。
std::string FormatConservationReport(const ConservationMonitorReport& report);
// 量、単位、前後の値、正味の交換、残差のノルム、しきい値、有効性、判定、計測範囲、理由。
// 計測していない値は0にせず「-」と書く。
std::string FormatConservationRow(const ConservationMonitorRow& row);

// 判定ごとの行数、記録件数、系全体の残差をProfilerへ渡す。1フレームに1回だけ呼ぶ。
// 残差は、評価できた量だけを出力する。
void RecordConservationCounters(const ConservationMonitorReport& report);
}
