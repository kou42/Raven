#include "Raven/Lab/Core/LabCanvasTransform.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

namespace Raven::lab
{
namespace
{
constexpr double MinimumPolygonArea = 1.0e-3;

bool IsFinite(const math::DVec2& value)
{
    return std::isfinite(value.x) == true && std::isfinite(value.y) == true;
}

double GetAxis(const math::DVec2& value, std::size_t axis)
{
    return axis == 0u ? value.x : value.y;
}
}

bool LabCanvasTransform::SetViewportSize(const math::DVec2& size)
{
    if (IsFinite(size) == false || size.x < 0.0 || size.y < 0.0)
    {
        return false;
    }
    m_ViewportSize = size;
    return true;
}

bool LabCanvasTransform::SetView(const math::DVec2& center, double pixelsPerUnit)
{
    if (IsFinite(center) == false || std::isfinite(pixelsPerUnit) == false
        || std::abs(center.x) > s_MaxCenter || std::abs(center.y) > s_MaxCenter
        || pixelsPerUnit < s_MinPixelsPerUnit || pixelsPerUnit > s_MaxPixelsPerUnit)
    {
        return false;
    }
    m_Center = center;
    m_PixelsPerUnit = pixelsPerUnit;
    return true;
}

bool LabCanvasTransform::Pan(const math::DVec2& canvasDelta)
{
    return SetView(math::DVec2(m_Center.x - canvasDelta.x / m_PixelsPerUnit,
        m_Center.y + canvasDelta.y / m_PixelsPerUnit), m_PixelsPerUnit);
}

bool LabCanvasTransform::ZoomAt(const math::DVec2& canvasPosition, double factor)
{
    if (IsFinite(canvasPosition) == false || std::isfinite(factor) == false || factor <= 0.0)
    {
        return false;
    }
    const math::DVec2 anchor = ToMath(canvasPosition);
    const double next = std::clamp(m_PixelsPerUnit * factor, s_MinPixelsPerUnit, s_MaxPixelsPerUnit);
    // 縮小の限界付近では中心が範囲を超えることがあります。操作を止めず、中心を範囲の端に合わせます。
    const math::DVec2 center(
        std::clamp(anchor.x - (canvasPosition.x - m_ViewportSize.x * 0.5) / next, -s_MaxCenter, s_MaxCenter),
        std::clamp(anchor.y + (canvasPosition.y - m_ViewportSize.y * 0.5) / next, -s_MaxCenter, s_MaxCenter));
    return SetView(center, next);
}

bool LabCanvasTransform::Fit(const math::DVec2& minimum, const math::DVec2& maximum, double marginPixels)
{
    if (IsFinite(minimum) == false || IsFinite(maximum) == false || std::isfinite(marginPixels) == false
        || minimum.x > maximum.x || minimum.y > maximum.y || marginPixels < 0.0)
    {
        return false;
    }
    const double width = m_ViewportSize.x - marginPixels * 2.0;
    const double height = m_ViewportSize.y - marginPixels * 2.0;
    if (width <= 0.0 || height <= 0.0)
    {
        return false;
    }
    const double spanX = maximum.x - minimum.x;
    const double spanY = maximum.y - minimum.y;
    // 1点や水平、垂直に並ぶ点では、幅のない軸から拡大率を決めません。
    double pixelsPerUnit = m_PixelsPerUnit;
    if (spanX > 0.0 && spanY > 0.0)
    {
        pixelsPerUnit = std::min(width / spanX, height / spanY);
    }
    else if (spanX > 0.0)
    {
        pixelsPerUnit = width / spanX;
    }
    else if (spanY > 0.0)
    {
        pixelsPerUnit = height / spanY;
    }
    return SetView(math::DVec2(minimum.x + spanX * 0.5, minimum.y + spanY * 0.5),
        std::clamp(pixelsPerUnit, s_MinPixelsPerUnit, s_MaxPixelsPerUnit));
}

math::DVec2 LabCanvasTransform::ToCanvas(const math::DVec2& position) const
{
    return math::DVec2(m_ViewportSize.x * 0.5 + (position.x - m_Center.x) * m_PixelsPerUnit,
        m_ViewportSize.y * 0.5 - (position.y - m_Center.y) * m_PixelsPerUnit);
}

math::DVec2 LabCanvasTransform::ToMath(const math::DVec2& canvasPosition) const
{
    return math::DVec2(m_Center.x + (canvasPosition.x - m_ViewportSize.x * 0.5) / m_PixelsPerUnit,
        m_Center.y - (canvasPosition.y - m_ViewportSize.y * 0.5) / m_PixelsPerUnit);
}

double SelectLabGridStep(double pixelsPerUnit, double minimumPixels)
{
    if (std::isfinite(pixelsPerUnit) == false || std::isfinite(minimumPixels) == false
        || pixelsPerUnit <= 0.0 || minimumPixels <= 0.0)
    {
        return 0.0;
    }
    const double target = minimumPixels / pixelsPerUnit;
    const double base = std::pow(10.0, std::floor(std::log10(target)));
    for (const double multiplier : { 1.0, 2.0, 5.0 })
    {
        if (base * multiplier >= target)
        {
            return base * multiplier;
        }
    }
    return base * 10.0;
}

bool ClipLabSegment(const math::DVec2& size, math::DVec2& start, math::DVec2& end)
{
    if (IsFinite(size) == false || IsFinite(start) == false || IsFinite(end) == false)
    {
        return false;
    }
    // Liang–Barsky法です。線分上の割合で、4辺の内側に残る区間を求めます。
    const math::DVec2 delta(end.x - start.x, end.y - start.y);
    double enter = 0.0;
    double leave = 1.0;
    for (std::size_t axis = 0u; axis < 2u; ++axis)
    {
        const double direction = GetAxis(delta, axis);
        const double origin = GetAxis(start, axis);
        const double limit = GetAxis(size, axis);
        if (direction == 0.0)
        {
            if (origin < 0.0 || origin > limit)
            {
                return false;
            }
            continue;
        }
        const double first = (0.0 - origin) / direction;
        const double second = (limit - origin) / direction;
        enter = std::max(enter, std::min(first, second));
        leave = std::min(leave, std::max(first, second));
    }
    if (enter > leave)
    {
        return false;
    }
    const math::DVec2 origin = start;
    start = math::DVec2(origin.x + delta.x * enter, origin.y + delta.y * enter);
    end = math::DVec2(origin.x + delta.x * leave, origin.y + delta.y * leave);
    return true;
}

std::vector<math::DVec2> ClipLabConvexPolygon(const math::DVec2& size, const std::vector<math::DVec2>& polygon)
{
    if (IsFinite(size) == false || polygon.size() < 3u
        || std::all_of(polygon.begin(), polygon.end(), IsFinite) == false)
    {
        return {};
    }
    // Sutherland–Hodgman法です。左、右、上、下の順に外側を切り落とします。
    std::vector<math::DVec2> result = polygon;
    for (std::size_t edge = 0u; edge < 4u && result.empty() == false; ++edge)
    {
        const std::size_t axis = edge / 2u;
        const double limit = edge % 2u == 0u ? 0.0 : GetAxis(size, axis);
        const double sign = edge % 2u == 0u ? 1.0 : -1.0;
        const std::vector<math::DVec2> source = std::move(result);
        result.clear();
        for (std::size_t index = 0u; index < source.size(); ++index)
        {
            const math::DVec2& current = source[index];
            const math::DVec2& next = source[(index + 1u) % source.size()];
            const double currentDistance = (GetAxis(current, axis) - limit) * sign;
            const double nextDistance = (GetAxis(next, axis) - limit) * sign;
            if (currentDistance >= 0.0)
            {
                result.push_back(current);
            }
            if ((currentDistance > 0.0 && nextDistance < 0.0) || (currentDistance < 0.0 && nextDistance > 0.0))
            {
                const double ratio = currentDistance / (currentDistance - nextDistance);
                result.push_back(math::DVec2(current.x + (next.x - current.x) * ratio,
                    current.y + (next.y - current.y) * ratio));
            }
        }
    }
    double doubledArea = 0.0;
    for (std::size_t index = 0u; index < result.size(); ++index)
    {
        const math::DVec2& current = result[index];
        const math::DVec2& next = result[(index + 1u) % result.size()];
        doubledArea += current.x * next.y - next.x * current.y;
    }
    if (result.size() < 3u || std::abs(doubledArea) * 0.5 < MinimumPolygonArea)
    {
        return {};
    }
    return result;
}

}
