#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

#include "Raven/Physics/RigidBody/ContactConstraint.h"

namespace Raven::ph
{

// ============================================================================
// 剛体のSleepの判定
// ============================================================================
// 接触や関節でつながるDynamicを1つの組とし、組の全員が静止した場合だけ、まとめてSleepにします。
// 1つずつSleepにすると、起きている相手との接触計算がSleep中の剛体を起こし、Sleepと起床を繰り返すためです。
// StaticとKinematicは組をつなぎません。同じ床に載る離れた剛体は、別々にSleepします。
//
// 1Stepの呼び出し順は Reset -> SetBody -> Connect / ConnectContacts -> WakeDisturbedIslands -> 拘束の計算と積分
// -> UpdateSleep です。剛体は呼び出し側が決めた番号で扱い、渡した参照はUpdateSleepまで有効である必要があります。
class RigidBodySleepIslands
{
public:
    // 剛体の状態を持たない相手（動かない形状）を表す番号です。
    static constexpr std::uint32_t NoBody = std::numeric_limits<std::uint32_t>::max();

    // 前のStepの組を捨て、0からbodyCount - 1までの番号を使えるようにします。
    void Reset(std::size_t bodyCount);
    void SetBody(std::uint32_t index, RigidBodyState& state);

    // 2つの剛体をつなぎます。登録していない番号とNoBodyは、動かない相手として扱います。
    // 動いているKinematicにつながるDynamicは、静止していてもSleepにしません。
    void Connect(std::uint32_t a, std::uint32_t b);

    // 支えが動いた、なくなったなどの理由で、次のWakeDisturbedIslands()で起こす剛体を指定します。
    void Disturb(std::uint32_t index);

    // 起きている剛体か、Disturb()で指定した剛体を含む組の全員を起こします。
    void WakeDisturbedIslands();

    // 静止時間を進め、全員の静止時間が閾値を超えた組をSleepにします。Sleep中の速度は0にします。
    void UpdateSleep(float dt);

    // Sleep中のDynamicが1つでもあればtrueです。
    bool HasSleepingBody() const;
    bool IsSleeping(std::uint32_t index) const;
    // 起きているDynamicならtrueです。
    bool IsAwake(std::uint32_t index) const;

    std::size_t GetAllocatedBytes() const;

private:
    struct Node
    {
        RigidBodyState* pState = nullptr;
        std::uint32_t Parent = 0;
        bool IsDisturbed = false;
        // 動いているKinematicにつながっています。
        bool IsCarried = false;
        // 組の代表だけが使う、組の全員から集めた結果です。
        bool IsFlagged = false;
    };

    const RigidBodyState* FindDynamic(std::uint32_t index) const;
    std::uint32_t FindRoot(std::uint32_t index);
    void ClearFlags();

    std::vector<Node> m_Nodes;
};

// 接触でつながる剛体を組にし、Sleep中の剛体の接触が前のStepから変わっていれば、その剛体を起こす対象にします。
// Sleep中の剛体は動かないため、接触が変わるのは相手が動いた、消えた、形が変わった場合です。Triggerは無視します。
// getIndex(const ContactType& contact, bool isA)は、接触の片方の剛体の番号かNoBodyを返します。
template <class ContactType, class GetIndex>
void ConnectContacts(
    RigidBodySleepIslands& islands,
    const std::vector<ContactType>& current,
    const std::vector<ContactType>& previous,
    GetIndex&& getIndex);

// WakeDisturbedIslands()の後に呼び、次のStepの比較のため、両側とも起きていない接触へ印を付けます。
template <class ContactType, class GetIndex>
void MarkSleepingContacts(const RigidBodySleepIslands& islands, std::vector<ContactType>& contacts, GetIndex&& getIndex);

// Sleep中の剛体の接触が、前のStepと同じとみなせなければtrueです。
bool HasSleepingContactChanged(
    const ContactConstraintData& current,
    const ContactConstraintData& previous,
    bool isSameOrder);

} // namespace Raven::ph

#include "Raven/Physics/RigidBody/RigidBodySleep.inl"
