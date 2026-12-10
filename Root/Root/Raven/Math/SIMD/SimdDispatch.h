#pragma once
#include "Raven/Math/SIMD/CpuFeatures.h"
#include "Raven/Math/SIMD/SimdLayout.h"
#include <span>
namespace Raven::math::simd
{
// 配列全体に SIMD 演算を適用する関数です。level には使いたい段階を渡し、CPU が対応していない場合は ResolveSimdLevel で
// 使える段階まで自動的に下げます（既定値は GetSupportedSimdLevel、すなわちこの CPU で最速の段階）。
// 要素数が SIMD 幅の倍数でない場合、端数は一時バッファで処理し、配列の範囲外は読み書きしません。
// 入力と出力の長さ（SoA では 3 成分すべて）が一致しない場合は何もせず false を返します。
// 入力と出力が同じ配列でも構いません（要素ごとに読み込んでから書き込むため）。部分的に重なる場合の結果は規定しません。
//
// 精度と特殊値は fast::FastSin 等（FastMath.h）の float 版と同じ契約です。Scalar / Sse2 / Sse41 の結果は一致し、
// Avx2 は融合積和のため丸め誤差の範囲で異なります（同じ入力でも CPU によって結果のビット列が変わり得るため、決定論が必要な計算には使わないでください）。
// Scalar との一致は既定のコンパイル設定での話で、コンパイラが a·b + c を融合積和へ縮約する設定（-ffp-contract=fast、FMA を有効にした -march、
// MSVC の /fp:contract 等）では Scalar 側の結果も丸め誤差の範囲で変わります。

bool SinArray(std::span<const float> input, std::span<float> output, SimdLevel level = GetSupportedSimdLevel());
bool CosArray(std::span<const float> input, std::span<float> output, SimdLevel level = GetSupportedSimdLevel());
bool ExpArray(std::span<const float> input, std::span<float> output, SimdLevel level = GetSupportedSimdLevel());
bool LogArray(std::span<const float> input, std::span<float> output, SimdLevel level = GetSupportedSimdLevel());

// output[i] = dot(a[i], b[i]) です。
bool DotArray(const SoAVector3View& a, const SoAVector3View& b, std::span<float> output, SimdLevel level = GetSupportedSimdLevel());

// output[i] = normalize(input[i]) です。長さ 0 のベクトルは 0 ベクトルになります。
bool NormalizeArray(const SoAVector3View& input, const SoAVector3Span& output, SimdLevel level = GetSupportedSimdLevel());

// 行優先 4×4 行列 matrix（列ベクトル規約、Raven::math::Mat4::m と同じ並び）で点を変換します（w = 1、w 除算なし）。
bool TransformPointArray(std::span<const float, 16> matrix, const SoAVector3View& input, const SoAVector3Span& output, SimdLevel level = GetSupportedSimdLevel());
}
