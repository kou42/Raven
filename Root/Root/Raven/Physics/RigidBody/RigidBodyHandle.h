#pragma once

#include <cstdint>
#include <limits>

namespace Raven::ph
{

// ============================================================================
// RigidBodyId / RigidBodyJointId
// ============================================================================
// RigidBodyWorldへ登録した剛体と関節を指す番号です。Scene Entityとは無関係です。
// Indexは削除後に別の登録へ再利用され、Generationは削除のたびに進みます。WorldIdはプロセス内で
// Worldごとに異なります。そのため、削除前のIDと別のWorldのIDは、どちらも無効と判定できます。
// 保存データへ書き出して、別の実行で使うための番号ではありません。
struct RigidBodyId
{
    static constexpr std::uint32_t InvalidIndex = std::numeric_limits<std::uint32_t>::max();

    std::uint32_t Index = InvalidIndex;
    std::uint32_t Generation = 0;
    std::uint64_t WorldId = 0;

    // 値の形式だけの確認です。登録中かどうかはRigidBodyWorld::IsAlive()で確認します。
    constexpr bool IsValid() const
    {
        return Index != InvalidIndex && Generation != 0 && WorldId != 0;
    }

    constexpr bool operator==(const RigidBodyId& other) const = default;
};

// 剛体のIDと取り違えないように、別の型にします。
struct RigidBodyJointId
{
    static constexpr std::uint32_t InvalidIndex = std::numeric_limits<std::uint32_t>::max();

    std::uint32_t Index = InvalidIndex;
    std::uint32_t Generation = 0;
    std::uint64_t WorldId = 0;

    constexpr bool IsValid() const
    {
        return Index != InvalidIndex && Generation != 0 && WorldId != 0;
    }

    constexpr bool operator==(const RigidBodyJointId& other) const = default;
};

} // namespace Raven::ph
