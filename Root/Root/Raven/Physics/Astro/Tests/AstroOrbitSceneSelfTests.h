#pragma once

namespace Raven::ph::tests
{

// 軌道デモを通常のSceneの固定ステップで600秒進め、保存量、天体間の距離、リセットを検証します。
// assertを使わず結果を返すため、Debug / Releaseのどちらでも実行できます。
bool RunAstroOrbitSceneSelfTests();

} // namespace Raven::ph::tests
