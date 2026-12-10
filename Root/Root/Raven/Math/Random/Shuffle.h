#pragma once
#include "Raven/Math/Random/RandomEngine.h"
#include <span>
namespace Raven::math
{
// Fisher–Yates（Durstenfeld 版）で要素を一様ランダムに並べ替えます。n! 通りの順列がすべて等確率です。
// std::shuffle と違い、添字の選び方（RandomRangeInt による棄却法）を固定しているため、プラットフォーム間で同じ結果になります。
// 末尾から先頭へ i = n-1 .. 1 の順に、[0, i] の一様整数 j を1個ずつ消費して swap(i, j) します。
template<class TValue, RandomEngine E>
void Shuffle(E& engine, std::span<TValue> values);
}
#include "Raven/Math/Random/Shuffle.inl"
