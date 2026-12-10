#pragma once
#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>
namespace Raven::math
{
// 逆伝播モード自動微分の計算グラフ（Wengert リスト）です。
//
// Lifetime / Ownership:
// - ノードはすべて Tape が所有し、記録順（トポロジカル順）に連続配列へ格納します。
// - Variable は Tape への非所有ポインタとノード番号だけを持つ軽量ハンドルです。Tape より長く生存させてはいけません。
// - Tape::Clear() でノードを破棄すると世代番号が進み、それ以前の Variable は無効（IsValid() == false）になります。
// - Variable が Tape のアドレスを保持するため、Tape はコピー・ムーブできません。
//
// Memory Arena:
// - Clear() は要素数だけを0にし、確保済みの容量を保持します。同じ Tape を繰り返し使うと、
//   2回目以降の評価は容量を超えない限り動的確保を行いません。Reserve() で事前確保もできます。
//
// スレッド安全性: 1つの Tape を複数スレッドから同時に記録・逆伝播してはいけません。
template<std::floating_point T> class Tape;

// 計算グラフの1ノードです。最大2つの親（被演算子）と、それぞれへの局所偏微分を保持します。
template<std::floating_point T> struct ReverseNode
{
    T m_Value = 0;
    std::array<std::size_t, 2> m_Parents{};
    std::array<T, 2> m_Partials{};
    std::uint8_t m_ParentCount = 0;
};

// Tape 上のノードを指すハンドルです。既定構築・異なる Tape 同士の演算結果・Clear 前のハンドルは無効です。
template<std::floating_point T> class Variable
{
public:
    Variable() = default;

    // ノードの値を返します。無効なハンドルは NaN です。
    [[nodiscard]] T GetValue() const noexcept;

    // Tape が生存し、かつ Clear() 前に作られたハンドルなら true です（Tape の破棄は検出できません）。
    [[nodiscard]] bool IsValid() const noexcept;

    [[nodiscard]] Tape<T>* GetTape() const noexcept;
    [[nodiscard]] std::size_t GetIndex() const noexcept;

private:
    friend class Tape<T>;

    Variable(Tape<T>* pTape, std::size_t index, std::uint64_t generation) noexcept;

    Tape<T>* m_pTape = nullptr;
    std::size_t m_Index = 0;
    std::uint64_t m_Generation = 0;
};

template<std::floating_point T> class Tape
{
public:
    Tape() = default;
    Tape(const Tape&) = delete;
    Tape& operator=(const Tape&) = delete;
    Tape(Tape&&) = delete;
    Tape& operator=(Tape&&) = delete;

    // ノード用の容量を事前確保します。
    void Reserve(std::size_t nodeCount);

    // 全ノードと勾配を破棄し、既存の Variable を無効にします。確保済みの容量は保持します。
    void Clear() noexcept;

    // 独立変数（葉ノード）を記録します。
    [[nodiscard]] Variable<T> CreateVariable(T value);

    // 1項演算の結果を記録します。partial は ∂(結果)/∂a です。a が無効なら無効なハンドルを返します。
    [[nodiscard]] Variable<T> Record(T value, const Variable<T>& a, T partial);

    // 2項演算の結果を記録します。a・b のどちらかが無効、または別の Tape のものなら無効なハンドルを返します。
    [[nodiscard]] Variable<T> Record(T value, const Variable<T>& a, T partialA, const Variable<T>& b, T partialB);

    // output から逆伝播し、各ノードの ∂output/∂node を勾配へ加算します。
    // 複数回呼ぶと勾配は蓄積されます（Σ ∂output_k/∂node）。リセットは ClearGradients() で行います。
    // output がこの Tape の有効なハンドルでなければ何もせず false を返します。
    bool Backward(const Variable<T>& output);

    // 勾配だけを0に戻します。ノードは保持します。
    void ClearGradients() noexcept;

    // 蓄積済みの勾配を返します。逆伝播が届いていないノードは0、無効なハンドルは NaN です。
    [[nodiscard]] T GetGradient(const Variable<T>& variable) const noexcept;

    // variable がこの Tape の現在の世代のハンドルなら true です。
    [[nodiscard]] bool Owns(const Variable<T>& variable) const noexcept;

    [[nodiscard]] T GetNodeValue(std::size_t index) const noexcept;
    [[nodiscard]] std::size_t GetNodeCount() const noexcept;
    [[nodiscard]] std::size_t GetCapacity() const noexcept;

    // ノード・勾配・作業領域が確保しているバイト数（容量ベース）です。
    [[nodiscard]] std::size_t GetMemoryBytes() const noexcept;

private:
    std::vector<ReverseNode<T>> m_Nodes;
    std::vector<T> m_Gradients;
    std::vector<T> m_Work;
    std::uint64_t m_Generation = 1;
};
}
#include "Raven/Math/AutomaticDifferentiation/Reverse/Tape.inl"
