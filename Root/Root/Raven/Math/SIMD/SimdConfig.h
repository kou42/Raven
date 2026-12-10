#pragma once
// SIMD 実装の選択に使うマクロを定義します。
//
// RAVEN_SIMD_X86: x86 / x64 の SSE2 組み込み関数を使うかどうか（1 / 0）です。
//   x64 では SSE2 は必ず使えるため、x64 と /arch:SSE2 以上の x86 で 1 になります。
//   RAVEN_SIMD_FORCE_SCALAR を定義すると x86 でも 0 になり、Float4 等が配列による移植版（スカラーのフォールバック）になります。
//   ARM（NEON）用の実装はありません。ARM では常に移植版を使います。
#if defined(RAVEN_SIMD_FORCE_SCALAR) == false && (defined(_M_X64) || defined(__x86_64__) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2) || defined(__SSE2__))
#define RAVEN_SIMD_X86 1
#else
#define RAVEN_SIMD_X86 0
#endif

#if RAVEN_SIMD_X86
#include <immintrin.h>
#endif

// SSE4.1 / AVX2 の命令を使う関数に付ける属性です。
// gcc / clang では関数単位で target 属性を付け、ファイル全体を -mavx2 等でコンパイルしなくても AVX2 の組み込み関数を使えるようにします。
// これにより、同じバイナリ内に SSE2 版と AVX2 版を置き、実行時に CPU を判定して切り替えられます（CPU Dispatch）。
// MSVC は /arch を指定しなくても全ての組み込み関数を使えるため、属性は不要です。
// 属性付きの関数は、その命令セットに対応した CPU（GetCpuFeatures で確認）でだけ呼び出してください。対応していない CPU では不正命令で停止します。
#if RAVEN_SIMD_X86 && (defined(__GNUC__) || defined(__clang__))
#define RAVEN_SIMD_TARGET_SSE41 __attribute__((target("sse4.1")))
#define RAVEN_SIMD_TARGET_AVX2 __attribute__((target("avx2,fma")))
#else
#define RAVEN_SIMD_TARGET_SSE41
#define RAVEN_SIMD_TARGET_AVX2
#endif
