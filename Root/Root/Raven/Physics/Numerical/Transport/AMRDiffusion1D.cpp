#include "Raven/Physics/Numerical/Transport/AMRDiffusion1D.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <numeric>
#include <vector>

namespace Raven::ph::numerical
{
namespace
{
bool Overlaps(std::span<const double> a, std::span<const double> b)
{
    const std::less<const double*> before;
    return before(a.data(), b.data() + b.size()) && before(b.data(), a.data() + a.size());
}

bool IsFinite(std::span<const double> values)
{
    return std::all_of(values.begin(), values.end(), [](double value) { return std::isfinite(value); });
}
}

bool ProlongateAMR1D(std::span<const double> coarse, std::span<double> fine)
{
    if (coarse.empty() || fine.size() % 2 != 0 || fine.size() / 2 != coarse.size() ||
        Overlaps(coarse, fine) || IsFinite(coarse) == false)
    {
        return false;
    }
    std::vector<double> values(fine.size());
    for (std::size_t i = 0; i < coarse.size(); ++i)
    {
        // 片側／中央差分の傾きで線形場を再現し、左右の増減の平均をゼロにする。
        const auto left = i == 0 ? i : i - 1;
        const auto right = i + 1 == coarse.size() ? i : i + 1;
        const double quarterSlope = right == left ? 0.0 :
            (coarse[right] * 0.25 - coarse[left] * 0.25) / static_cast<double>(right - left);
        values[2 * i] = coarse[i] - quarterSlope;
        values[2 * i + 1] = coarse[i] + quarterSlope;
    }
    if (IsFinite(values) == false)
    {
        return false;
    }
    std::copy(values.begin(), values.end(), fine.begin());
    return true;
}

std::optional<AMRFluxIntegral1D> AdvanceAMRDiffusion1D(std::span<double> coarse, std::span<double> fine,
    std::size_t firstCoarseCell, double coarseWidth, double diffusivity, double dt)
{
    if (coarse.empty() || fine.empty() || fine.size() % 2 != 0 || firstCoarseCell > coarse.size() ||
        fine.size() / 2 > coarse.size() - firstCoarseCell || Overlaps(coarse, fine) ||
        std::isfinite(coarseWidth) == false || coarseWidth <= 0.0 || std::isfinite(diffusivity) == false ||
        diffusivity < 0.0 || std::isfinite(dt) == false || dt <= 0.0 || IsFinite(fine) == false)
    {
        return std::nullopt;
    }
    const auto past = firstCoarseCell + fine.size() / 2;
    if (IsFinite(coarse.first(firstCoarseCell)) == false || IsFinite(coarse.subspan(past)) == false)
    {
        return std::nullopt;
    }
    const double fineWidth = coarseWidth * 0.5;
    // 細格子では時間刻みとセル幅を両方半分にするため、内部面の積分流束係数は共通。
    const double internalFlow = (dt * diffusivity) / coarseWidth;
    // 粗細セル中心の間隔は 3/4 h。線形補間の共通勾配から片方の面流束を求める。
    const double interfaceFlow = (dt * diffusivity * 0.5) / (0.75 * coarseWidth);
    if (fineWidth == 0.0 || std::isfinite(internalFlow) == false || 2.0 * (internalFlow / fineWidth) > 1.0)
    {
        return std::nullopt;
    }

    std::vector<double> nextCoarse(coarse.begin(), coarse.end());
    std::vector<double> currentFine(fine.begin(), fine.end());
    std::vector<double> nextFine(fine.size());
    for (std::size_t i = 0; i + 1 < coarse.size(); ++i)
    {
        if (i + 1 < firstCoarseCell || i >= past)
        {
            const double flux = (internalFlow / coarseWidth) * (coarse[i] - coarse[i + 1]);
            nextCoarse[i] -= flux;
            nextCoarse[i + 1] += flux;
        }
    }
    AMRFluxIntegral1D integral;
    for (int substep = 0; substep < 2; ++substep)
    {
        nextFine = currentFine;
        for (std::size_t i = 0; i + 1 < currentFine.size(); ++i)
        {
            const double flux = (internalFlow / fineWidth) * (currentFine[i] - currentFine[i + 1]);
            nextFine[i] -= flux;
            nextFine[i + 1] += flux;
        }
        if (firstCoarseCell > 0)
        {
            const double flux = interfaceFlow * (coarse[firstCoarseCell - 1] - currentFine.front());
            integral.m_Left += flux;
            nextFine.front() += flux / fineWidth;
        }
        if (past < coarse.size())
        {
            const double flux = interfaceFlow * (currentFine.back() - coarse[past]);
            integral.m_Right += flux;
            nextFine.back() -= flux / fineWidth;
        }
        currentFine.swap(nextFine);
    }
    // 粗格子側に別の界面近似を足さず、細格子が使った積分流束を逆符号で適用する。
    if (firstCoarseCell > 0)
    {
        nextCoarse[firstCoarseCell - 1] -= integral.m_Left / coarseWidth;
    }
    if (past < coarse.size())
    {
        nextCoarse[past] += integral.m_Right / coarseWidth;
    }
    for (std::size_t i = firstCoarseCell; i < past; ++i)
    {
        const auto j = 2 * (i - firstCoarseCell);
        nextCoarse[i] = std::midpoint(currentFine[j], currentFine[j + 1]);
    }
    if (IsFinite(nextCoarse) == false || IsFinite(currentFine) == false)
    {
        return std::nullopt;
    }
    std::copy(nextCoarse.begin(), nextCoarse.end(), coarse.begin());
    std::copy(currentFine.begin(), currentFine.end(), fine.begin());
    return integral;
}

} // namespace Raven::ph::numerical
