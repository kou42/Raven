#pragma once

#include <string_view>

namespace Raven::ph::tests
{

bool RunElectromagneticGridSelfTests();
bool RunYeeFDTDSelfTests();
// 磁場中の速度更新を、Sceneの固定ステップで解析解と比べます。
bool RunMagneticForceModeSelfTests();
int RunElectrostaticGridBenchmark(std::string_view sizeArgument);

// クーロン力の向き・距離依存・作用反作用をassertで確認します。
void RunElectromagnetismSelfTests();

} // namespace Raven::ph::tests
