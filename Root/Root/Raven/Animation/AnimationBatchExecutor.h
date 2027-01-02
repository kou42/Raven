#pragma once

#include "Raven/Animation/AnimationSystem.h"

#include <cstddef>
#include <span>

namespace Raven
{

class JobSystem;

struct AnimationBatchExecutionSettings
{
    // 1つのJobが担当する最小の対象数です。0は1として扱います。
    // 対象数がこの2倍に満たない場合は、Jobの起動と待機を避けて呼び出し元で評価します。
    //
    // 既定値は、Transformだけの軽い対象でも逐次より大きく遅くならない値です。Linuxの4 Workerでは、
    // 軽い対象は約1000件まで並列化の効果がなく、50 Boneの対象は32件から短縮しました。
    // Skeletonを持つ対象が中心なら、実機で計測したうえで8〜16程度まで下げてください。
    std::size_t MinTargetsPerJob = 512;
};

struct AnimationBatchExecutionResult
{
    AnimationBatchResult Batch;

    // 実行したJob数です。0は、すべて呼び出し元のスレッドで評価したことを示します。
    std::size_t JobCount = 0;
};

// ============================================================================
// AnimationBatchExecutor
// ============================================================================
// AnimationSystemのBatch評価をJobSystemへ割り当てる統合側の入口です。
// CPU Animation RuntimeはJobSystemを知らず、依存はこのクラスに閉じます。
//
// 並列に実行できる根拠:
//  - 書き込み: Animator（再生状態・Pose）、StateMachine（状態名・Parameter・Trigger）、対象ごとの出力。
//    更新先Animatorの重複は実行前に拒否するため、各書き込み先は1つのJobだけが扱います。
//  - 読み取りのみ: AnimationClip、BlendTree1D、Skeleton。複数の対象で共有できます。
//
// TryUpdateBatchが戻るまで、対象・StateMachineが参照するAnimator・共有データ・出力を生存させ、
// 読み取りのみのデータも含めて、ほかから変更しないでください。
class AnimationBatchExecutor
{
public:
    // JobSystemは借用します。このオブジェクトより長く生存させてください。
    explicit AnimationBatchExecutor(JobSystem& jobs, AnimationBatchExecutionSettings settings = {});

    // 契約と結果はAnimationSystem::TryUpdateBatchと同じです。全Jobの完了を待ってから戻ります。
    //
    // 対象が少ない、Workerが1つ、同じPoolのWorkerから呼ばれた、またはJobSystemが受付を
    // 拒否した場合は、呼び出し元で逐次評価します。Graphは全Jobを一括で受け付けるため、
    // 一部だけ実行された後に逐次評価へ切り替わることはありません。
    //
    // 評価中の例外は、全Jobの完了後に再送出します。複数の例外では、入力順で先の区間を優先します。
    // 更新済みの対象と出力は元へ戻しません。逐次評価と異なり、例外より後の対象も更新され得ます。
    AnimationBatchExecutionResult TryUpdateBatch(
        std::span<const AnimationUpdateTarget> targets,
        std::span<TransformPose> outPoses);

private:
    JobSystem& m_Jobs;
    AnimationBatchExecutionSettings m_Settings;
};

} // namespace Raven
