#pragma once

namespace Raven::ph::tests
{
bool RunPhysicsConservationMonitorSelfTests();
// 10000 stepの収支。Debugの起動時の試験には含めない。
bool RunPhysicsConservationMonitorLongTests();
// 承認済みの性能予算（docs/Physics/Architecture/PhysicsSubsystemIntegrationADR.md）と比べ、超えた場合はfalse。
bool RunPhysicsConservationMonitorBenchmark();
}
