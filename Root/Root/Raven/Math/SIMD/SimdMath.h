#pragma once
#include "Raven/Math/SIMD/Float4.h"
#include "Raven/Math/SIMD/Float8.h"
#include <cstddef>
namespace Raven::math::simd
{
// SoA（成分ごとに SIMD 値を持つ）形式の 3 次元ベクトルの束です。TFloat が Float4 なら 4 本、Float8 なら 8 本のベクトルを同時に扱います。
template<class TFloat>
struct SimdVector3
{
    TFloat m_X;
    TFloat m_Y;
    TFloat m_Z;
};

template<class TFloat>
struct SimdSinCosResult
{
    TFloat m_Sin;
    TFloat m_Cos;
};

// 行優先の 4×4 行列の積 out = a·b を Float4 の行演算で計算します（各 16 要素、Raven::math::Mat4::m と同じ並び）。
// out が a または b と同じ領域でも正しく計算します（結果を一時領域に作ってから書き込むため）。
inline void MultiplyMatrix4(const float* pA, const float* pB, float* pOut) noexcept;

// 以下の関数は SimdMath.inl で命令セットごとの名前空間に定義します（定義の複製方法は SimdKernels.inl の説明を参照）。
//   sse2::  Float4 版（SSE2、または移植版）。どの CPU でも呼び出せます。
//   sse41:: Float4 版で丸めに SSE4.1 の roundps を使います。SSE4.1 対応 CPU でだけ呼び出せます（x86 のみ）。
//   avx2::  Float8 版（AVX2 + FMA）。AVX2 と FMA に対応した CPU でだけ呼び出せます（x86 のみ）。
// 各名前空間の関数:
//   SinCos / Sin / Cos / Exp / Log: fast::FastSinCos 等と同じアルゴリズム・係数・特殊値契約の float 版です。
//     sse2 / sse41 は fast:: の float 版と同じ演算順序のため結果は一致し、avx2 は融合積和のため丸め誤差の範囲で異なります。
//   Dot / Cross / Length / Normalize: SimdVector3 の演算です。Normalize は長さ 0 の要素で 0 ベクトルを返します。
//   TransformPoint / TransformDirection: 行優先 4×4 行列（列ベクトル規約）によるアフィン変換です。
//   ApplyToArray / DotArray / NormalizeArray / TransformPointArray: 配列版の内部実装です（SimdDispatch.h の関数から使います）。
// sse2:: と avx2:: の要素関数は using 宣言で Raven::math::simd にも導入しており、simd::Sin(Float4) / simd::Sin(Float8) のように呼べます。
}
#include "Raven/Math/SIMD/SimdMath.inl"
