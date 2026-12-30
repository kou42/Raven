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
    void Cancel();

private:
    friend class RunStore;
    struct State;
    explicit EpisodeWriter(std::unique_ptr<State> state);
    std::unique_ptr<State> m_State;
};
}
