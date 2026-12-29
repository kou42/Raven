#pragma once

namespace Raven::tests
{
// 失敗時は例外を投げるため、assertが無効なReleaseでも検証できます。Window/GPUは使いません。
// 歩行アニメーションの試験がGLBを読むため、作業ディレクトリはRoot/Rootにしてください。
void RunSceneRewindParticipantSelfTests();
}
