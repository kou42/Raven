#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace Raven
{

// ParticipantがSceneの外に持つ値の、ある時点のコピーです。Participantごとに派生させます。
class SceneRewindState
{
public:
    virtual ~SceneRewindState() = default;

    virtual std::unique_ptr<SceneRewindState> Clone() const = 0;
    // 確保済みの領域の概算byte数です。履歴の容量の上限に数えます。
    virtual std::size_t GetAllocatedBytes() const = 0;
};

// Entity・Component・剛体物理以外の値を、Sceneと一緒に過去へ戻すための窓口です。
// Scene::RegisterRewindParticipant()で登録し、戻り値のSceneRewindRegistrationを保持します。
//
// 各関数へ渡すstateは、必ず同じParticipantのCreateRewindState()が作った型です。
// 関数の中で、Sceneの変更とParticipantの登録・解除を行わないでください。
class SceneRewindParticipant
{
public:
    // 復元を拒否した理由の表示に使います。解除後も参照されるため、文字列リテラルを返してください。
    virtual const char* GetRewindName() const = 0;

    virtual std::unique_ptr<SceneRewindState> CreateRewindState() const = 0;
    // 毎フレーム呼ばれます。stateの以前の内容を上書きし、確保済みの領域を再利用してください。
    virtual void CaptureRewindState(SceneRewindState& state) const = 0;
    // 参照先のResourceを差し替えた後など、保存した値が現在の構成に合わない場合にfalseを返します。
    // falseの場合は、Sceneを含むすべての復元を中止します。
    virtual bool CanRestoreRewindState(const SceneRewindState& state) const = 0;
    // stateは復元用の複製なので、内容を移動または交換して構いません。
    // ほかの復元と混ざった状態を残さないよう、失敗する処理は行えません。
    virtual void RestoreRewindState(SceneRewindState& state) noexcept = 0;

protected:
    // 登録した側が所有するため、この型を通した破棄は行いません。
    ~SceneRewindParticipant() = default;
};

// 登録順に並ぶParticipantの一覧です。Sceneが所有し、SceneRewindRegistrationが弱参照で解除します。
struct SceneRewindParticipantList
{
    struct Entry
    {
        // 解除後に同じアドレスへ作られた別のParticipantと区別するため、番号は使い回しません。
        uint64_t Id = 0;
        SceneRewindParticipant* pParticipant = nullptr;
    };
    std::vector<Entry> Entries;
};

// 登録を表す所有権です。破棄すると解除されます。Sceneが先に破棄されても安全です。
class SceneRewindRegistration final
{
public:
    SceneRewindRegistration() = default;
    ~SceneRewindRegistration();
    SceneRewindRegistration(const SceneRewindRegistration&) = delete;
    SceneRewindRegistration& operator=(const SceneRewindRegistration&) = delete;
    SceneRewindRegistration(SceneRewindRegistration&& other) noexcept;
    SceneRewindRegistration& operator=(SceneRewindRegistration&& other) noexcept;

    void Reset() noexcept;
    bool IsRegistered() const;

private:
    friend class Scene;
    SceneRewindRegistration(std::weak_ptr<SceneRewindParticipantList> list, uint64_t id) noexcept;

    std::weak_ptr<SceneRewindParticipantList> m_List;
    uint64_t m_Id = 0;
};

}
