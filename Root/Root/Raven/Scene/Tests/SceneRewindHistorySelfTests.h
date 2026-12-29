#pragma once

namespace Raven::tests
{
// 失敗時は例外を投げるため、assertが無効なReleaseでも検証できます。Window/GPUは使いません。
void RunSceneRewindHistorySelfTests();
}
