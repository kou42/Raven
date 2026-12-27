#pragma once

namespace Raven::ph::tests
{
// ジュール熱のデモと格子温度の断面表示を、通常のSceneの固定ステップで検証します。
// 失敗した項目が1つでもあればfalseを返します。
bool RunJouleHeatingSceneSelfTests();
}
