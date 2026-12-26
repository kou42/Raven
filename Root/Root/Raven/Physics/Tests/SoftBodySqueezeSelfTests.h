#pragma once

namespace Raven::ph::tests
{

void RunSoftBodyVolumeConstraintSelfTests();
void RunSoftBodyJellySelfTests();
void RunSoftBodyJellySurfaceSelfTests();

// 静的Capsule、外部加速度、球形の初期配置と、球が柱の隙間を通り抜ける動作を検証します。
// assertで判定するため、Debug構成で実行します。
void RunSoftBodySqueezeSelfTests();

} // namespace Raven::ph::tests
