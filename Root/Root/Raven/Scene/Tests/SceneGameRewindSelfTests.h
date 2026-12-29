#pragma once

#include <memory>

#include "Raven/Core/Base.h"
#include "Raven/Core/Input.h"

namespace Raven
{
class Application;
class Layer;
}

namespace Raven::tests
{
// 通常起動と同じ構成（SceneGame、キャラクター、布、ゼリー、CPU流体）で、巻き戻しと再計算の一致を確認します。
// Windowと描画の初期化が必要なため、Applicationの起動後に実行します。

// 先に作られたInputが使われるため、Applicationより前に生成し、Applicationの終了後まで保持してください。
std::unique_ptr<Input> CreateSceneGameRewindInput();

// 結果をhasPassedへ書き、終わるとApplicationを終了します。
Scope<Layer> CreateSceneGameRewindTestLayer(Application& application, Input& input, bool& hasPassed);
}
