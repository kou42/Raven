#pragma once
#include <array>
#include <concepts>
#include <cstdint>
#include <limits>
namespace Raven::math
{
// Stage 7 の乱数エンジンです。std::mt19937 などの標準エンジンと違い、状態が小さく、
// アルゴリズムと出力列が公開文献で固定されているため、コンパイラや標準ライブラリが変わっても同じ Seed から同じ列が得られます。
// いずれも暗号用途には使えません（出力から内部状態を推測できます）。
// 3つのエンジンは std::uniform_random_bit_generator を満たすため、標準アルゴリズムにも渡せます。

// 64bit の状態を持つ SplitMix64 です（Steele, Lea, Flood, "Fast Splittable Pseudorandom Number Generators", 2014）。
// 主に他エンジンの状態初期化に使います。連続した整数 Seed からでも相関の小さい初期状態を作れます。
class SplitMix64
{
public:
    using result_type = std::uint64_t;

    explicit constexpr SplitMix64(std::uint64_t seed = 0) noexcept;

    // 次の64bit値を返します。
    constexpr std::uint64_t NextUInt64() noexcept;
    // 上位32bitを返します。SplitMix64 は上位ビットの方が品質が高いためです。
    constexpr std::uint32_t NextUInt32() noexcept;
    constexpr result_type operator()() noexcept;

    [[nodiscard]] constexpr std::uint64_t GetState() const noexcept;
    constexpr void SetState(std::uint64_t state) noexcept;

    [[nodiscard]] static constexpr result_type min() noexcept;
    [[nodiscard]] static constexpr result_type max() noexcept;

private:
    std::uint64_t m_State = 0;
};

// PCG32（XSH-RR 出力、64bit 状態・32bit 出力）です（O'Neill, "PCG: A Family of Simple Fast Space-Efficient
// Statistically Good Algorithms for Random Number Generation", 2014）。
// 初期化は参照実装 pcg32_srandom_r と同じ手順のため、同じ seed / stream なら参照実装と同じ列を返します。
// stream（系列番号）が異なるエンジンは、同じ seed でも互いに重ならない別の系列になります。
class Pcg32
{
public:
    using result_type = std::uint32_t;

    // 参照実装 pcg-c-basic の PCG32_INITIALIZER と同じ既定値です。
    static constexpr std::uint64_t DefaultSeed = 0x853c49e6748fea9bULL;
    static constexpr std::uint64_t DefaultStream = 0xda3e39cb94b95bdbULL;

    explicit constexpr Pcg32(std::uint64_t seed = DefaultSeed, std::uint64_t stream = DefaultStream) noexcept;

    // seed と stream から状態を初期化し直します。
    constexpr void Seed(std::uint64_t seed, std::uint64_t stream = DefaultStream) noexcept;

    constexpr std::uint32_t NextUInt32() noexcept;
    // 2回分の32bit出力を連結します（先に生成した値が上位32bit）。
    constexpr std::uint64_t NextUInt64() noexcept;
    constexpr result_type operator()() noexcept;

    // 状態を delta ステップ進めます。LCG のジャンプを O(log delta) で計算します（Brown, "Random Number Generation with Arbitrary Strides", 1994）。
    constexpr void Advance(std::uint64_t delta) noexcept;

    [[nodiscard]] constexpr std::uint64_t GetState() const noexcept;
    [[nodiscard]] constexpr std::uint64_t GetIncrement() const noexcept;

    [[nodiscard]] static constexpr result_type min() noexcept;
    [[nodiscard]] static constexpr result_type max() noexcept;

private:
    // LCG の乗数です（参照実装の 6364136223846793005）。
    static constexpr std::uint64_t Multiplier = 6364136223846793005ULL;

    std::uint64_t m_State = 0;
    // LCG の加算定数です。常に奇数で、stream から (stream << 1) | 1 として作ります。
    std::uint64_t m_Increment = 1;
};

// xoshiro256**（256bit 状態・64bit 出力）です（Blackman, Vigna, "Scrambled Linear Pseudorandom Number Generators", 2021）。
// 整数 Seed からのコンストラクタは、参照実装の推奨どおり SplitMix64 の出力4つで状態を埋めます。
// 状態がすべて0になると0しか出力しなくなるため、SetState に全0を渡した場合は既定の Seed で初期化し直します。
class Xoshiro256StarStar
{
public:
    using result_type = std::uint64_t;
    using StateType = std::array<std::uint64_t, 4>;

    explicit constexpr Xoshiro256StarStar(std::uint64_t seed = 0) noexcept;

    constexpr void Seed(std::uint64_t seed) noexcept;

    constexpr std::uint64_t NextUInt64() noexcept;
    // 上位32bitを返します。xoshiro 系は下位ビットの線形性が比較的強いためです。
    constexpr std::uint32_t NextUInt32() noexcept;
    constexpr result_type operator()() noexcept;

    // 2^128 回の NextUInt64 呼び出しと等価なジャンプです。並列処理で互いに重ならない部分列を作るのに使います。
    constexpr void Jump() noexcept;

    [[nodiscard]] constexpr const StateType& GetState() const noexcept;
    constexpr void SetState(const StateType& state) noexcept;

    [[nodiscard]] static constexpr result_type min() noexcept;
    [[nodiscard]] static constexpr result_type max() noexcept;

private:
    StateType m_State{};
};

// Stage 7 の分布・サンプリング関数が受け取るエンジンの要件です。
template<class E>
concept RandomEngine = requires(E& engine)
{
    { engine.NextUInt32() } -> std::same_as<std::uint32_t>;
    { engine.NextUInt64() } -> std::same_as<std::uint64_t>;
};
}
#include "Raven/Math/Random/RandomEngine.inl"
