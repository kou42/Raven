#pragma once

namespace Raven::tests
{
// 巻き戻しのPanelの操作と、画面配置の互換性を検証します。失敗時は例外を投げます。Window/GPUは使いません。
void RunRewindRavenPanelSelfTests();
}
