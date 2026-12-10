#pragma once
namespace Raven::math
{
template<std::floating_point T>
Variable<T>::Variable(Tape<T>* pTape, std::size_t index, std::uint64_t generation) noexcept
    : m_pTape(pTape)
    , m_Index(index)
    , m_Generation(generation)
{
}

template<std::floating_point T>
T Variable<T>::GetValue() const noexcept
{
    if (IsValid() == false)
    {
        return std::numeric_limits<T>::quiet_NaN();
    }
    return m_pTape->GetNodeValue(m_Index);
}

template<std::floating_point T>
bool Variable<T>::IsValid() const noexcept
{
    return m_pTape != nullptr && m_pTape->Owns(*this);
}

template<std::floating_point T>
Tape<T>* Variable<T>::GetTape() const noexcept
{
    return m_pTape;
}

template<std::floating_point T>
std::size_t Variable<T>::GetIndex() const noexcept
{
    return m_Index;
}

template<std::floating_point T>
void Tape<T>::Reserve(std::size_t nodeCount)
{
    m_Nodes.reserve(nodeCount);
    m_Gradients.reserve(nodeCount);
    m_Work.reserve(nodeCount);
}

template<std::floating_point T>
void Tape<T>::Clear() noexcept
{
    m_Nodes.clear();
    m_Gradients.clear();
    m_Work.clear();
    // 世代を進め、Clear 前のハンドルが新しいノードを誤って指さないようにします。
    ++m_Generation;
}

template<std::floating_point T>
Variable<T> Tape<T>::CreateVariable(T value)
{
    ReverseNode<T> node{};
    node.m_Value = value;
    m_Nodes.push_back(node);
    return Variable<T>(this, m_Nodes.size() - 1, m_Generation);
}

template<std::floating_point T>
Variable<T> Tape<T>::Record(T value, const Variable<T>& a, T partial)
{
    if (Owns(a) == false)
    {
        return Variable<T>();
    }
    ReverseNode<T> node{};
    node.m_Value = value;
    node.m_Parents[0] = a.m_Index;
    node.m_Partials[0] = partial;
    node.m_ParentCount = 1;
    m_Nodes.push_back(node);
    return Variable<T>(this, m_Nodes.size() - 1, m_Generation);
}

template<std::floating_point T>
Variable<T> Tape<T>::Record(T value, const Variable<T>& a, T partialA, const Variable<T>& b, T partialB)
{
    if (Owns(a) == false || Owns(b) == false)
    {
        return Variable<T>();
    }
    ReverseNode<T> node{};
    node.m_Value = value;
    node.m_Parents = {a.m_Index, b.m_Index};
    node.m_Partials = {partialA, partialB};
    node.m_ParentCount = 2;
    m_Nodes.push_back(node);
    return Variable<T>(this, m_Nodes.size() - 1, m_Generation);
}

template<std::floating_point T>
bool Tape<T>::Backward(const Variable<T>& output)
{
    if (Owns(output) == false)
    {
        return false;
    }
    // 1回の逆伝播は作業領域で行い、最後に蓄積勾配へ加算します。
    // 蓄積勾配を直接伝播させると、前回の逆伝播で入った中間ノードの勾配が二重に伝播してしまうためです。
    m_Work.assign(output.m_Index + 1, T(0));
    m_Work[output.m_Index] = 1;
    // ノードは記録順＝トポロジカル順なので、逆順に1回走査すれば全経路の寄与が揃います。
    for (std::size_t i = output.m_Index + 1; i > 0;)
    {
        --i;
        const T adjoint = m_Work[i];
        if (adjoint == 0)
        {
            continue;
        }
        const ReverseNode<T>& node = m_Nodes[i];
        for (std::uint8_t k = 0; k < node.m_ParentCount; ++k)
        {
            m_Work[node.m_Parents[k]] += adjoint * node.m_Partials[k];
        }
    }
    if (m_Gradients.size() < m_Nodes.size())
    {
        m_Gradients.resize(m_Nodes.size(), T(0));
    }
    for (std::size_t i = 0; i < m_Work.size(); ++i)
    {
        m_Gradients[i] += m_Work[i];
    }
    return true;
}

template<std::floating_point T>
void Tape<T>::ClearGradients() noexcept
{
    m_Gradients.clear();
}

template<std::floating_point T>
T Tape<T>::GetGradient(const Variable<T>& variable) const noexcept
{
    if (Owns(variable) == false)
    {
        return std::numeric_limits<T>::quiet_NaN();
    }
    if (variable.m_Index >= m_Gradients.size())
    {
        return T(0);
    }
    return m_Gradients[variable.m_Index];
}

template<std::floating_point T>
bool Tape<T>::Owns(const Variable<T>& variable) const noexcept
{
    return variable.m_pTape == this && variable.m_Generation == m_Generation && variable.m_Index < m_Nodes.size();
}

template<std::floating_point T>
T Tape<T>::GetNodeValue(std::size_t index) const noexcept
{
    if (index >= m_Nodes.size())
    {
        return std::numeric_limits<T>::quiet_NaN();
    }
    return m_Nodes[index].m_Value;
}

template<std::floating_point T>
std::size_t Tape<T>::GetNodeCount() const noexcept
{
    return m_Nodes.size();
}

template<std::floating_point T>
std::size_t Tape<T>::GetCapacity() const noexcept
{
    return m_Nodes.capacity();
}

template<std::floating_point T>
std::size_t Tape<T>::GetMemoryBytes() const noexcept
{
    return m_Nodes.capacity() * sizeof(ReverseNode<T>) + (m_Gradients.capacity() + m_Work.capacity()) * sizeof(T);
}
}
