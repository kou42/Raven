#pragma once

#include "Raven/Experiment/Recording/EpisodeRecord.h"

#include <memory>

namespace Raven::experiment
{
class RunStore;

class EpisodeWriter final
{
public:
    // 破棄時には未確定の .part を残す。明示的な破棄はCancel、復旧はRunStoreで行う。
    ~EpisodeWriter();
    EpisodeWriter(const EpisodeWriter&) = delete;
    EpisodeWriter& operator=(const EpisodeWriter&) = delete;

    ExperimentStatus Append(const EpisodeRecord& record);
    // 最終stepがterminalまたはtruncatedの場合のみ公開する。
    ExperimentStatus Finalize();
    // 成功済みの接頭辞を.partに残し、別ファイルに失敗理由を公開する。
    ExperimentStatus Abort(ExperimentStatus reason);
    void Cancel();

private:
    friend class RunStore;
    struct State;
    explicit EpisodeWriter(std::unique_ptr<State> state);
    std::unique_ptr<State> m_State;
};
}
