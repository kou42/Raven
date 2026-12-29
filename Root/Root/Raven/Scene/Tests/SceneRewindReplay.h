#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <iterator>
#include <vector>

#include "Raven/Scene/Scene.h"
#include "Raven/Scene/SceneSnapshot.h"

namespace Raven::tests
{

// Sceneを進めながら各フレームの状態を記録し、途中へ戻して同じ操作を繰り返した時に全フレームが一致するかを返します。
// applyInput(frame)は更新の直前に呼びます。戻した後も、同じフレームには同じ操作を行ってください。
template<class TApplyInput, class TRead>
bool IsReproducedAfterRewind(Scene& scene, TApplyInput&& applyInput, TRead&& read)
{
    constexpr std::size_t FrameCount = 120u;
    // 戻った後に60フレーム以上を再計算する位置と、最後の直前を選びます。
    constexpr std::size_t SavedFrames[] = { 59u, 97u, 118u };
    SceneSnapshot snapshots[std::size(SavedFrames)];
    std::vector<decltype(read())> frames;
    const auto advance = [&](std::size_t frame)
    {
        applyInput(frame);
        scene.OnUpdate(scene.GetFixedPhysicsDeltaTime());
        return read();
    };
    for (std::size_t frame = 0u; frame < FrameCount; ++frame)
    {
        frames.push_back(advance(frame));
        for (std::size_t index = 0u; index < std::size(SavedFrames); ++index)
        {
            if (SavedFrames[index] == frame && snapshots[index].Capture(scene).IsSucceeded() == false)
            {
                return false;
            }
        }
    }
    // 状態が変わらないSceneでは、復元しなくても一致してしまいます。
    if (frames[SavedFrames[0]] == frames.back())
    {
        return false;
    }
    SceneSnapshot workspace;
    for (std::size_t index = 0u; index < std::size(SavedFrames); ++index)
    {
        if (snapshots[index].Restore(scene, workspace).IsSucceeded() == false || read() != frames[SavedFrames[index]])
        {
            return false;
        }
        for (std::size_t frame = SavedFrames[index] + 1u; frame < FrameCount; ++frame)
        {
            if (advance(frame) != frames[frame])
            {
                return false;
            }
        }
    }
    return true;
}

// 現在の1フレームの容量と、保存・復元の時間を出力します。上限の検査は行いません。
inline void PrintSnapshotCost(Scene& scene, const char* pName)
{
    using Clock = std::chrono::steady_clock;
    constexpr std::size_t SampleCount = 100u;
    SceneSnapshot snapshot;
    SceneSnapshot workspace;
    std::vector<double> captureTimes;
    std::vector<double> restoreTimes;
    for (std::size_t sample = 0u; sample < SampleCount; ++sample)
    {
        const Clock::time_point start = Clock::now();
        const bool isCaptured = snapshot.Capture(scene).IsSucceeded();
        const Clock::time_point captured = Clock::now();
        const bool isRestored = isCaptured == true && snapshot.Restore(scene, workspace).IsSucceeded() == true;
        const Clock::time_point restored = Clock::now();
        if (isRestored == false)
        {
            std::printf("rewind_cost,%s,failed\n", pName);
            return;
        }
        captureTimes.push_back(std::chrono::duration<double, std::milli>(captured - start).count());
        restoreTimes.push_back(std::chrono::duration<double, std::milli>(restored - captured).count());
    }
    std::sort(captureTimes.begin(), captureTimes.end());
    std::sort(restoreTimes.begin(), restoreTimes.end());
    constexpr std::size_t P95 = SampleCount * 95u / 100u;
    std::printf("rewind_cost,%s,bytes=%zu,capture_p95_ms=%.4f,restore_p95_ms=%.4f\n", pName, snapshot.GetAllocatedBytes(),
        captureTimes[P95], restoreTimes[P95]);
}

}
