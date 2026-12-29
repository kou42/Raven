#pragma once

namespace Raven::tests
{
// 天体・電磁気・熱・連続体の巻き戻しを検証します。失敗時は例外を投げます。Window/GPUは使いません。
void RunSceneRewindPhysicsSelfTests();
}
