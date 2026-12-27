#pragma once

namespace Raven::ph::tests
{
// 電磁波のデモを、通常のSceneの固定ステップで検証します。
// 失敗した項目が1つでもあればfalseを返します。
bool RunYeeWaveSceneSelfTests();
}
