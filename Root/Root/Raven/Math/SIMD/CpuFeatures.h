#pragma once
#include <string_view>
namespace Raven::math::simd
{
// 実行中の CPU と OS が使える命令セットです。
struct CpuFeatures
{
    bool m_HasSse2 = false;
    bool m_HasSse41 = false;
    // AVX 系は CPU の対応に加えて、OS が YMM レジスタの状態を保存する（XGETBV で確認）場合にだけ true になります。
    bool m_HasAvx = false;
    bool m_HasAvx2 = false;
    bool m_HasFma = false;
};

// 実行時ディスパッチで選ぶ実装の段階です。値が大きいほど新しい命令セットを使います。
enum class SimdLevel
{
    // Raven::math::fast のスカラー関数を1要素ずつ呼びます。
    Scalar = 0,
    // Float4（SSE2、または移植版）を使います。
    Sse2 = 1,
    // Float4 に加えて SSE4.1 の丸め命令（roundps）を使います。
    Sse41 = 2,
    // Float8（AVX2 + FMA）を使います。積和が融合演算になるため、結果は他の段階と丸め誤差の範囲で異なります。
    Avx2 = 3,
};

// CPU の機能を cpuid 命令で調べます。結果は初回呼び出し時に計算して保持し、以後は同じ参照を返します（スレッドセーフ）。
// x86 以外、または RAVEN_SIMD_FORCE_SCALAR 定義時はすべて false です。
[[nodiscard]] const CpuFeatures& GetCpuFeatures();

// この CPU で使える最も新しい SimdLevel を返します。
[[nodiscard]] SimdLevel GetSupportedSimdLevel();

// 要求された段階がこの CPU で使えない場合は、使える最も新しい段階に下げて返します。
[[nodiscard]] SimdLevel ResolveSimdLevel(SimdLevel requested);

// ログ・ベンチマーク表示用の名前です。
[[nodiscard]] std::string_view GetSimdLevelName(SimdLevel level);
}
