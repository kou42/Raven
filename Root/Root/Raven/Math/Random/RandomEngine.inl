#pragma once
#include <bit>
namespace Raven::math
{
// ===== SplitMix64 =====
constexpr SplitMix64::SplitMix64(std::uint64_t seed) noexcept
    : m_State(seed)
{
}

constexpr std::uint64_t SplitMix64::NextUInt64() noexcept
{
    // 黄金比由来の加算定数で状態を進め、2回の xor-shift-multiply で出力を攪拌します。
    m_State += 0x9e3779b97f4a7c15ULL;
    std::uint64_t z = m_State;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

constexpr std::uint32_t SplitMix64::NextUInt32() noexcept
{
    return static_cast<std::uint32_t>(NextUInt64() >> 32);
}

constexpr SplitMix64::result_type SplitMix64::operator()() noexcept
{
    return NextUInt64();
}

constexpr std::uint64_t SplitMix64::GetState() const noexcept
{
    return m_State;
}

constexpr void SplitMix64::SetState(std::uint64_t state) noexcept
{
    m_State = state;
}

constexpr SplitMix64::result_type SplitMix64::min() noexcept
{
    return 0;
}

constexpr SplitMix64::result_type SplitMix64::max() noexcept
{
    return std::numeric_limits<result_type>::max();
}

// ===== Pcg32 =====
constexpr Pcg32::Pcg32(std::uint64_t seed, std::uint64_t stream) noexcept
{
    Seed(seed, stream);
}

constexpr void Pcg32::Seed(std::uint64_t seed, std::uint64_t stream) noexcept
{
    // 参照実装 pcg32_srandom_r と同じ手順です。seed を加える前後で1ステップずつ進め、
    // 小さな seed でも最初の出力が seed と単純な関係を持たないようにしています。
    m_State = 0;
    m_Increment = (stream << 1) | 1;
    NextUInt32();
    m_State += seed;
    NextUInt32();
}

constexpr std::uint32_t Pcg32::NextUInt32() noexcept
{
    const std::uint64_t oldState = m_State;
    m_State = oldState * Multiplier + m_Increment;
    // XSH-RR: 上位ビットを xorshift で混ぜた後、最上位5bitで決まる量だけ右回転します。
    const std::uint32_t xorShifted = static_cast<std::uint32_t>(((oldState >> 18) ^ oldState) >> 27);
    const int rotation = static_cast<int>(oldState >> 59);
    return std::rotr(xorShifted, rotation);
}

constexpr std::uint64_t Pcg32::NextUInt64() noexcept
{
    const std::uint64_t high = NextUInt32();
    const std::uint64_t low = NextUInt32();
    return (high << 32) | low;
}

constexpr Pcg32::result_type Pcg32::operator()() noexcept
{
    return NextUInt32();
}

constexpr void Pcg32::Advance(std::uint64_t delta) noexcept
{
    // x ← a·x + c を delta 回適用した写像 x ← A·x + C を二乗法で求めます（mod 2^64 は符号なし整数の桁あふれで実現）。
    std::uint64_t currentMultiplier = Multiplier;
    std::uint64_t currentIncrement = m_Increment;
    std::uint64_t accumulatedMultiplier = 1;
    std::uint64_t accumulatedIncrement = 0;
    while (delta > 0)
    {
        if ((delta & 1) != 0)
        {
            accumulatedMultiplier *= currentMultiplier;
            accumulatedIncrement = accumulatedIncrement * currentMultiplier + currentIncrement;
        }
        currentIncrement = (currentMultiplier + 1) * currentIncrement;
        currentMultiplier *= currentMultiplier;
        delta >>= 1;
    }
    m_State = accumulatedMultiplier * m_State + accumulatedIncrement;
}

constexpr std::uint64_t Pcg32::GetState() const noexcept
{
    return m_State;
}

constexpr std::uint64_t Pcg32::GetIncrement() const noexcept
{
    return m_Increment;
}

constexpr Pcg32::result_type Pcg32::min() noexcept
{
    return 0;
}

constexpr Pcg32::result_type Pcg32::max() noexcept
{
    return std::numeric_limits<result_type>::max();
}

// ===== Xoshiro256StarStar =====
constexpr Xoshiro256StarStar::Xoshiro256StarStar(std::uint64_t seed) noexcept
{
    Seed(seed);
}

constexpr void Xoshiro256StarStar::Seed(std::uint64_t seed) noexcept
{
    SplitMix64 seeder(seed);
    for (std::uint64_t& word : m_State)
    {
        word = seeder.NextUInt64();
    }
}

constexpr std::uint64_t Xoshiro256StarStar::NextUInt64() noexcept
{
    const std::uint64_t result = std::rotl(m_State[1] * 5, 7) * 9;
    const std::uint64_t t = m_State[1] << 17;
    m_State[2] ^= m_State[0];
    m_State[3] ^= m_State[1];
    m_State[1] ^= m_State[2];
    m_State[0] ^= m_State[3];
    m_State[2] ^= t;
    m_State[3] = std::rotl(m_State[3], 45);
    return result;
}

constexpr std::uint32_t Xoshiro256StarStar::NextUInt32() noexcept
{
    return static_cast<std::uint32_t>(NextUInt64() >> 32);
}

constexpr Xoshiro256StarStar::result_type Xoshiro256StarStar::operator()() noexcept
{
    return NextUInt64();
}

constexpr void Xoshiro256StarStar::Jump() noexcept
{
    // 参照実装 xoshiro256starstar.c の jump() 多項式です。
    constexpr std::array<std::uint64_t, 4> JumpPolynomial = {0x180ec6d33cfd0abaULL, 0xd5a61266f0c9392cULL, 0xa9582618e03fc9aaULL, 0x39abdc4529b1661cULL};
    StateType jumped{};
    for (const std::uint64_t word : JumpPolynomial)
    {
        for (int bit = 0; bit < 64; ++bit)
        {
            if ((word & (std::uint64_t{1} << bit)) != 0)
            {
                for (std::size_t i = 0; i < 4; ++i)
                {
                    jumped[i] ^= m_State[i];
                }
            }
            NextUInt64();
        }
    }
    m_State = jumped;
}

constexpr const Xoshiro256StarStar::StateType& Xoshiro256StarStar::GetState() const noexcept
{
    return m_State;
}

constexpr void Xoshiro256StarStar::SetState(const StateType& state) noexcept
{
    if (state[0] == 0 && state[1] == 0 && state[2] == 0 && state[3] == 0)
    {
        // 全0状態は不動点で、以後0しか出力しないため受け付けません。
        Seed(0);
        return;
    }
    m_State = state;
}

constexpr Xoshiro256StarStar::result_type Xoshiro256StarStar::min() noexcept
{
    return 0;
}

constexpr Xoshiro256StarStar::result_type Xoshiro256StarStar::max() noexcept
{
    return std::numeric_limits<result_type>::max();
}
}
