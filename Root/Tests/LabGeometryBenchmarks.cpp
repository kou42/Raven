// Geometry Labの計算、結果の作成、Canvasの描画リスト作成を分けて計測します。
// scripts/test-windows-lab.ps1 -Configuration Release -Benchmark で実行します。
// RAVEN_LAB_CANVAS_BENCHMARKを定義した場合だけ、UIを含むRavenのLibraryとリンクして描画リストも計測します。
#include "Raven/Lab/Core/LabSession.h"
#include "Raven/Lab/Geometry/GeometryLabAdapter.h"
#include "Raven/Lab/Geometry/GeometryLabPresets.h"

#ifdef RAVEN_LAB_CANVAS_BENCHMARK
#include "Raven/Lab/UI/LabCanvas2D.h"
#include "Raven/Lab/UI/Panels/GeometryLabPanel.h"
#include "Raven/UI/Core/UIDrawList.h"
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <utility>
#include <vector>

namespace
{
namespace Lab = Raven::lab;

constexpr std::size_t WarmupCount = 50u;
constexpr std::size_t SampleCount = 1000u;

// 標本を小さい順に並べたときの、指定した割合の位置の値です（最近順位法）。
double GetPercentile(std::vector<double> samples, double ratio)
{
    std::sort(samples.begin(), samples.end());
    const auto rank = static_cast<std::size_t>(std::ceil(ratio * static_cast<double>(samples.size())));
    return samples[std::max<std::size_t>(rank, 1u) - 1u];
}

void Print(const char* pMethod, std::size_t pointCount, const char* pStage, const std::vector<double>& samples)
{
    std::printf("%s,%zu,%s,%zu,%.6f,%.6f,%.6f\n", pMethod, pointCount, pStage, samples.size(),
        GetPercentile(samples, 0.5), GetPercentile(samples, 0.95), GetPercentile(samples, 1.0));
}

void MeasureGeometry(const Lab::LabInput& input)
{
    std::vector<double> solve;
    std::vector<double> snapshot;
    std::vector<double> total;
    for (std::size_t iteration = 0u; iteration < WarmupCount + SampleCount; ++iteration)
    {
        const Lab::GeometryLabResult result = Lab::SolveGeometryLab({ input, iteration });
        if (result.HasGeometry() == false)
        {
            std::fprintf(stderr, "Geometry failed\n");
            std::exit(1);
        }
        if (iteration >= WarmupCount)
        {
            solve.push_back(result.m_SolveMilliseconds);
            snapshot.push_back(result.m_SnapshotMilliseconds);
            total.push_back(result.m_Summary.m_Run.m_ElapsedMilliseconds);
        }
    }
    const char* pMethod = Lab::ToString(input.m_Method);
    Print(pMethod, input.m_Points.size(), "solve", solve);
    Print(pMethod, input.m_Points.size(), "result", snapshot);
    Print(pMethod, input.m_Points.size(), "solve+result", total);
}

#ifdef RAVEN_LAB_CANVAS_BENCHMARK
double GetMilliseconds(std::chrono::steady_clock::time_point start)
{
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

// 文字にはGPUのTextureが必要なため、Fontなしで図形だけを計測します。
// 毎回選択を変えて描画命令の再利用を無効にし、すべてを作り直す場合の時間を測ります。
void MeasureCanvas(const Lab::LabInput& input)
{
    Lab::LabSession session;
    Lab::GeometryLabRunner runner(session);
    Lab::GeometryLabPanel panel(session, runner);
    Lab::LabCanvas2D canvas(session, nullptr);
    canvas.SetSize(Raven::math::Vec2(1440.0f, 730.0f));
    if (session.ReplaceInput(input) == false || runner.Update() == false)
    {
        std::fprintf(stderr, "Canvas input failed\n");
        std::exit(1);
    }
    std::vector<double> overlaySamples;
    std::vector<double> drawSamples;
    Raven::UIDrawList drawList;
    for (std::size_t iteration = 0u; iteration < WarmupCount + SampleCount; ++iteration)
    {
        session.SelectPoint(input.m_Points[iteration % input.m_Points.size()].m_Id);
        const auto overlayStart = std::chrono::steady_clock::now();
        std::optional<Lab::LabCanvasOverlay> overlay = panel.TakeChangedOverlay();
        canvas.SetOverlay(std::move(*overlay));
        const double overlayMilliseconds = GetMilliseconds(overlayStart);
        canvas.Synchronize();
        drawList.Clear();
        const auto drawStart = std::chrono::steady_clock::now();
        canvas.BuildDrawList(drawList);
        const double drawMilliseconds = GetMilliseconds(drawStart);
        if (iteration >= WarmupCount)
        {
            overlaySamples.push_back(overlayMilliseconds);
            drawSamples.push_back(drawMilliseconds);
        }
    }
    const char* pMethod = Lab::ToString(input.m_Method);
    Print(pMethod, input.m_Points.size(), "overlay", overlaySamples);
    Print(pMethod, input.m_Points.size(), "drawlist", drawSamples);
}
#endif
}

int main()
{
    std::printf("method,points,stage,samples,p50_ms,p95_ms,max_ms\n");
    for (const std::size_t pointCount : { 10u, 22u, 50u, 100u })
    {
        Lab::LabInput input = Lab::CreateRandomGeometryLabInput(Lab::LabRegion{}, pointCount, 42u);
        for (const Lab::LabGeometryMethod method : Lab::LabGeometryMethods)
        {
            input.m_Method = method;
            MeasureGeometry(input);
        }
#ifdef RAVEN_LAB_CANVAS_BENCHMARK
        input.m_Method = Lab::LabGeometryMethod::BowyerWatson;
        MeasureCanvas(input);
#endif
    }
    return 0;
}
