#include "Raven/Lab/UI/LabCanvas2D.h"

#include "Raven/UI/Core/UIContext.h"
#include "Raven/UI/Text/UIFontAtlas.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>

namespace Raven::lab
{
namespace
{
constexpr double PointRadius = 6.0;
constexpr double SelectedPointRadius = 9.0;
constexpr double PickRadius = 11.0;
constexpr double DragThreshold = 3.0;
constexpr double FitMargin = 48.0;
constexpr double ZoomPerStep = 1.15;
constexpr double MaximumScrollSteps = 10.0;
constexpr double MinimumGridPixels = 56.0;
constexpr double MinimumLineLength = 1.0e-2;
constexpr float AxisWidth = 2.0f;
constexpr float LabelLineHeight = 20.0f;

const math::Vec4 BackgroundColor(0.075f, 0.085f, 0.105f, 1.0f);
const math::Vec4 GridColor(0.145f, 0.16f, 0.195f, 1.0f);
const math::Vec4 AxisColor(0.32f, 0.36f, 0.44f, 1.0f);
const math::Vec4 PointColor(0.35f, 0.72f, 1.0f, 1.0f);
const math::Vec4 TeamAPointColor(1.0f, 0.38f, 0.36f, 1.0f);
const math::Vec4 TeamBPointColor(0.30f, 0.85f, 0.52f, 1.0f);
const math::Vec4 RegionColor(0.62f, 0.68f, 0.78f, 1.0f);
const math::Vec4 SelectedPointColor(1.0f, 0.72f, 0.25f, 1.0f);
const math::Vec4 MoveGuideColor(1.0f, 0.72f, 0.25f, 0.65f);
const math::Vec4 GridTextColor(0.55f, 0.60f, 0.69f, 1.0f);
const math::Vec4 PointTextColor(0.90f, 0.93f, 0.97f, 1.0f);

math::DVec2 ToDouble(const math::Vec2& value)
{
    return math::DVec2(static_cast<double>(value.x), static_cast<double>(value.y));
}

math::Vec2 ToScreen(const math::DVec2& canvasPosition, const math::Vec2& origin)
{
    return math::Vec2(origin.x + static_cast<float>(canvasPosition.x), origin.y + static_cast<float>(canvasPosition.y));
}

const math::Vec4& GetPointColor(LabTeam team)
{
    switch (team)
    {
    case LabTeam::A:
        return TeamAPointColor;
    case LabTeam::B:
        return TeamBPointColor;
    case LabTeam::None:
        break;
    }
    return PointColor;
}

double GetDistance(const math::DVec2& a, const math::DVec2& b)
{
    return std::hypot(a.x - b.x, a.y - b.y);
}

bool IsVisibleOnCanvas(const math::DVec2& position, const math::DVec2& size, double margin)
{
    return position.x >= -margin && position.y >= -margin
        && position.x <= size.x + margin && position.y <= size.y + margin;
}

std::string FormatNumber(double value)
{
    char text[32]{};
    std::snprintf(text, sizeof(text), "%.6g", value);
    return text;
}

// 表示範囲に入る目盛りの位置へ関数を適用します。浮動小数の加算を繰り返さず、番号から求めます。
template<class TFunction>
void ForEachGridLine(double minimum, double maximum, double step, const TFunction& function)
{
    if (step <= 0.0)
    {
        return;
    }
    const long long first = static_cast<long long>(std::ceil(minimum / step));
    const long long last = static_cast<long long>(std::floor(maximum / step));
    for (long long index = first; index <= last; ++index)
    {
        function(index, static_cast<double>(index) * step);
    }
}
}

// 図形だけを描きます。文字を含まないため、変更がないフレームでは描画命令を再利用できます。
class LabCanvas2D::ShapeLayer final : public UIElement
{
public:
    explicit ShapeLayer(const LabCanvas2D& canvas)
        : m_Canvas(canvas)
    {
        SetDrawListCacheEnabled(true);
    }

protected:
    bool SupportsDrawListCache() const override
    {
        return true;
    }

    void OnBuildDrawList(UIDrawList& drawList, const math::Vec2& absolutePosition) const override
    {
        const LabCanvasTransform transform = m_Canvas.GetTransform();
        const math::DVec2& size = transform.GetViewportSize();
        drawList.AddRect(absolutePosition, ToScreen(size, absolutePosition), ApplyVisualColor(BackgroundColor));
        DrawGrid(drawList, absolutePosition, transform);
        for (const LabCanvasPolygon& polygon : m_Canvas.m_Overlay.m_Polygons)
        {
            DrawPolygon(drawList, absolutePosition, transform, polygon);
        }
        for (const LabCanvasLine& line : m_Canvas.m_Overlay.m_Lines)
        {
            DrawLine(drawList, absolutePosition, transform, line);
        }
        const LabSession& session = m_Canvas.m_Session;
        DrawRegion(drawList, absolutePosition, transform, session.GetInput().m_Region);
        for (const LabCanvasMarker& marker : m_Canvas.m_Overlay.m_Markers)
        {
            DrawPoint(drawList, absolutePosition, transform, marker.m_Position, marker.m_Radius, marker.m_Color);
        }
        for (const LabPoint& point : session.GetInput().m_Points)
        {
            const math::DVec2 displayed = session.GetDisplayPosition(point);
            const bool isSelected = point.m_Id == session.GetSelectedPointId();
            if (isSelected == true && session.IsMoving() == true)
            {
                // 確定するまで計算には元の位置が使われるため、元の位置からの線を表示します。
                DrawLine(drawList, absolutePosition, transform, LabCanvasLine{ point.m_Position, displayed, MoveGuideColor });
            }
            if (isSelected == false)
            {
                DrawPoint(drawList, absolutePosition, transform, displayed, PointRadius, GetPointColor(point.m_Team));
            }
        }
        // 重なった点の中でも選択中の点が見えるように、最後に描きます。
        if (const LabPoint* pSelected = session.GetInput().Find(session.GetSelectedPointId()); pSelected != nullptr)
        {
            const math::DVec2 displayed = session.GetDisplayPosition(*pSelected);
            DrawPoint(drawList, absolutePosition, transform, displayed, SelectedPointRadius, SelectedPointColor);
            DrawPoint(drawList, absolutePosition, transform, displayed, PointRadius, GetPointColor(pSelected->m_Team));
        }
    }

private:
    void DrawGrid(UIDrawList& drawList, const math::Vec2& origin, const LabCanvasTransform& transform) const
    {
        const math::DVec2& size = transform.GetViewportSize();
        const math::DVec2 minimum = transform.ToMath(math::DVec2(0.0, size.y));
        const math::DVec2 maximum = transform.ToMath(math::DVec2(size.x, 0.0));
        const double step = SelectLabGridStep(transform.GetPixelsPerUnit(), MinimumGridPixels);
        // 軸が目盛り線に隠れないように、目盛り線をすべて描いてから軸を描きます。
        for (const bool isAxis : { false, true })
        {
            const math::Vec4 color = ApplyVisualColor(isAxis == true ? AxisColor : GridColor);
            const float width = isAxis == true ? AxisWidth : 1.0f;
            ForEachGridLine(minimum.x, maximum.x, step, [&](long long index, double value)
                {
                    if ((index == 0) == isAxis)
                    {
                        const float x = origin.x + static_cast<float>(transform.ToCanvas(math::DVec2(value, 0.0)).x);
                        drawList.AddRect(math::Vec2(x - width * 0.5f, origin.y),
                            math::Vec2(x + width * 0.5f, origin.y + static_cast<float>(size.y)), color);
                    }
                });
            ForEachGridLine(minimum.y, maximum.y, step, [&](long long index, double value)
                {
                    if ((index == 0) == isAxis)
                    {
                        const float y = origin.y + static_cast<float>(transform.ToCanvas(math::DVec2(0.0, value)).y);
                        drawList.AddRect(math::Vec2(origin.x, y - width * 0.5f),
                            math::Vec2(origin.x + static_cast<float>(size.x), y + width * 0.5f), color);
                    }
                });
        }
    }

    void DrawRegion(UIDrawList& drawList, const math::Vec2& origin, const LabCanvasTransform& transform,
        const LabRegion& region) const
    {
        const math::DVec2 lowerRight(region.m_Maximum.x, region.m_Minimum.y);
        const math::DVec2 upperLeft(region.m_Minimum.x, region.m_Maximum.y);
        DrawLine(drawList, origin, transform, LabCanvasLine{ region.m_Minimum, lowerRight, RegionColor });
        DrawLine(drawList, origin, transform, LabCanvasLine{ lowerRight, region.m_Maximum, RegionColor });
        DrawLine(drawList, origin, transform, LabCanvasLine{ region.m_Maximum, upperLeft, RegionColor });
        DrawLine(drawList, origin, transform, LabCanvasLine{ upperLeft, region.m_Minimum, RegionColor });
    }

    void DrawPolygon(UIDrawList& drawList, const math::Vec2& origin, const LabCanvasTransform& transform,
        const LabCanvasPolygon& polygon) const
    {
        std::vector<math::DVec2> canvasPoints;
        canvasPoints.reserve(polygon.m_Points.size());
        for (const math::DVec2& point : polygon.m_Points)
        {
            canvasPoints.push_back(transform.ToCanvas(point));
        }
        canvasPoints = ClipLabConvexPolygon(transform.GetViewportSize(), canvasPoints);
        if (canvasPoints.empty() == true)
        {
            return;
        }
        std::vector<math::Vec2> points;
        points.reserve(canvasPoints.size());
        for (const math::DVec2& point : canvasPoints)
        {
            points.push_back(ToScreen(point, origin));
        }
        drawList.AddPolygon(points, ApplyVisualColor(polygon.m_Color));
    }

    // UIDrawListには線の命令がないため、太さを持つ四角形として描きます。
    void DrawLine(UIDrawList& drawList, const math::Vec2& origin, const LabCanvasTransform& transform,
        const LabCanvasLine& line) const
    {
        math::DVec2 start = transform.ToCanvas(line.m_Start);
        math::DVec2 end = transform.ToCanvas(line.m_End);
        if (ClipLabSegment(transform.GetViewportSize(), start, end) == false)
        {
            return;
        }
        const double length = GetDistance(start, end);
        if (length < MinimumLineLength || line.m_Width <= 0.0f)
        {
            // 向きを決められない線は描きません。
            return;
        }
        const double scale = static_cast<double>(line.m_Width) * 0.5 / length;
        const math::DVec2 normal((start.y - end.y) * scale, (end.x - start.x) * scale);
        drawList.AddPolygon(
            {
                ToScreen(math::DVec2(start.x + normal.x, start.y + normal.y), origin),
                ToScreen(math::DVec2(end.x + normal.x, end.y + normal.y), origin),
                ToScreen(math::DVec2(end.x - normal.x, end.y - normal.y), origin),
                ToScreen(math::DVec2(start.x - normal.x, start.y - normal.y), origin)
            }, ApplyVisualColor(line.m_Color));
    }

    void DrawPoint(UIDrawList& drawList, const math::Vec2& origin, const LabCanvasTransform& transform,
        const math::DVec2& position, double radius, const math::Vec4& color) const
    {
        const math::DVec2 center = transform.ToCanvas(position);
        if (IsVisibleOnCanvas(center, transform.GetViewportSize(), radius) == true)
        {
            drawList.AddCircle(ToScreen(math::DVec2(center.x - radius, center.y - radius), origin),
                ToScreen(math::DVec2(center.x + radius, center.y + radius), origin), ApplyVisualColor(color));
        }
    }

    const LabCanvas2D& m_Canvas;
};

// 目盛りの値、計算結果の値、点のIDを描きます。文字はTextureを参照するため、描画命令の再利用の対象外です。
class LabCanvas2D::LabelLayer final : public UIElement
{
public:
    LabelLayer(const LabCanvas2D& canvas, const Ref<UIFontAtlas>& font)
        : m_Canvas(canvas)
        , m_Font(font)
    {
    }

protected:
    void OnBuildDrawList(UIDrawList& drawList, const math::Vec2& absolutePosition) const override
    {
        if (m_Font == nullptr || m_Font->GetTexture() == nullptr)
        {
            return;
        }
        const LabCanvasTransform transform = m_Canvas.GetTransform();
        const math::DVec2& size = transform.GetViewportSize();
        const math::DVec2 minimum = transform.ToMath(math::DVec2(0.0, size.y));
        const math::DVec2 maximum = transform.ToMath(math::DVec2(size.x, 0.0));
        const double step = SelectLabGridStep(transform.GetPixelsPerUnit(), MinimumGridPixels);
        ForEachGridLine(minimum.x, maximum.x, step, [&](long long, double value)
            {
                const double x = transform.ToCanvas(math::DVec2(value, 0.0)).x;
                DrawText(drawList, absolutePosition, math::DVec2(x + 4.0, size.y - 6.0), FormatNumber(value), GridTextColor);
            });
        ForEachGridLine(minimum.y, maximum.y, step, [&](long long, double value)
            {
                const double y = transform.ToCanvas(math::DVec2(0.0, value)).y;
                // 下端は横軸の値に使うため、重なる位置の値を省きます。
                if (y < size.y - static_cast<double>(LabelLineHeight) * 1.5)
                {
                    DrawText(drawList, absolutePosition, math::DVec2(4.0, y - 4.0), FormatNumber(value), GridTextColor);
                }
            });
        for (const LabCanvasText& text : m_Canvas.m_Overlay.m_Texts)
        {
            const math::DVec2 position = transform.ToCanvas(text.m_Position);
            if (IsVisibleOnCanvas(position, size, 0.0) == true)
            {
                DrawText(drawList, absolutePosition, math::DVec2(position.x + 8.0, position.y + 16.0), text.m_Text, text.m_Color);
            }
        }
        const LabSession& session = m_Canvas.m_Session;
        for (const LabPoint& point : session.GetInput().m_Points)
        {
            const math::DVec2 center = transform.ToCanvas(session.GetDisplayPosition(point));
            if (IsVisibleOnCanvas(center, size, PointRadius) == true)
            {
                DrawText(drawList, absolutePosition, math::DVec2(center.x + 10.0, center.y - 8.0),
                    std::to_string(point.m_Id.m_Value), PointTextColor);
            }
        }
    }

private:
    void DrawText(UIDrawList& drawList, const math::Vec2& origin, const math::DVec2& baseline,
        const std::string& text, const math::Vec4& color) const
    {
        m_Font->AppendText(drawList, text, ToScreen(baseline, origin), LabelLineHeight, ApplyVisualColor(color));
    }

    const LabCanvas2D& m_Canvas;
    Ref<UIFontAtlas> m_Font;
};

LabCanvas2D::LabCanvas2D(LabSession& session, const Ref<UIFontAtlas>& font)
    : m_Session(session)
{
    SetLayoutMode(UILayoutMode::Absolute);
    SetClipChildren(true);
    const auto addLayer = [this](Scope<UIElement> layer)
    {
        layer->SetHorizontalAlignment(UIAlignment::Stretch);
        layer->SetVerticalAlignment(UIAlignment::Stretch);
        layer->SetClipSelf(true);
        layer->SetClipChildren(true);
        // 入力はCanvas本体で受け取ります。
        layer->SetHitTestVisible(false);
        return AddChild(std::move(layer));
    };
    m_pShapeLayer = addLayer(CreateScope<ShapeLayer>(*this));
    m_pLabelLayer = addLayer(CreateScope<LabelLayer>(*this, font));
}

void LabCanvas2D::SetTool(LabCanvasTool tool)
{
    m_Tool = tool;
}

void LabCanvas2D::SetOverlay(LabCanvasOverlay overlay)
{
    m_Overlay = std::move(overlay);
    InvalidateLayers();
}

LabCanvasTransform LabCanvas2D::GetTransform() const
{
    LabCanvasTransform transform = m_Transform;
    transform.SetViewportSize(ToDouble(GetSize()));
    return transform;
}

void LabCanvas2D::Synchronize()
{
    if (m_IsFitPending == true && GetSize().x > 0.0f && GetSize().y > 0.0f)
    {
        m_IsFitPending = false;
        FitToRegion();
    }
    if (m_DrawnChangeSerial != m_Session.GetChangeSerial())
    {
        m_DrawnChangeSerial = m_Session.GetChangeSerial();
        InvalidateLayers();
    }
}

void LabCanvas2D::OnMouseEvent(UIMouseEvent& event)
{
    if (event.Type == UIMouseEventType::Cancel)
    {
        // Focus喪失などでMouse Upが届かない場合は、途中の移動を確定しません。
        FinishInteraction(event.Context, true);
        event.Handled = true;
        return;
    }
    math::Vec2 localPosition;
    if (TryScreenToLocalPosition(event.ScreenPosition, localPosition) == false)
    {
        return;
    }
    const math::DVec2 position = ToDouble(localPosition);
    switch (event.Type)
    {
    case UIMouseEventType::Down:
        if (m_Interaction == Interaction::None && event.Button == UIMouseButton::Left)
        {
            OnLeftButtonDown(position, event);
        }
        else if (m_Interaction == Interaction::None && event.Button == UIMouseButton::Right
            && event.Context != nullptr && event.Context->CaptureMouse(this) == true)
        {
            m_Interaction = Interaction::PanView;
            m_LastPosition = position;
        }
        event.Handled = true;
        break;
    case UIMouseEventType::Move:
        if (m_Interaction != Interaction::None)
        {
            OnPointerMove(position);
            event.Handled = true;
        }
        break;
    case UIMouseEventType::Up:
    {
        const UIMouseButton activeButton = m_Interaction == Interaction::PanView ? UIMouseButton::Right : UIMouseButton::Left;
        if (m_Interaction != Interaction::None && event.Button == activeButton)
        {
            OnPointerMove(position);
            FinishInteraction(event.Context, false);
        }
        event.Handled = true;
        break;
    }
    case UIMouseEventType::Scroll:
    {
        // 点の移動中に拡大率が変わると掴んだ位置がずれるため、操作の途中では受け付けません。
        if (m_Interaction == Interaction::None)
        {
            const double steps = std::clamp(static_cast<double>(event.ScrollDelta.y), -MaximumScrollSteps, MaximumScrollSteps);
            LabCanvasTransform transform = GetTransform();
            if (transform.ZoomAt(position, std::pow(ZoomPerStep, steps)) == true)
            {
                SetTransform(transform);
            }
        }
        event.Handled = true;
        break;
    }
    case UIMouseEventType::Cancel:
        break;
    }
}

LabPointId LabCanvas2D::FindPointAt(const math::DVec2& canvasPosition) const
{
    const LabCanvasTransform transform = GetTransform();
    LabPointId nearest;
    double nearestDistance = PickRadius;
    for (const LabPoint& point : m_Session.GetInput().m_Points)
    {
        const double distance = GetDistance(transform.ToCanvas(point.m_Position), canvasPosition);
        // 同じ距離の場合は、手前に描かれる後の点を選びます。
        if (distance <= nearestDistance)
        {
            nearest = point.m_Id;
            nearestDistance = distance;
        }
    }
    return nearest;
}

void LabCanvas2D::OnLeftButtonDown(const math::DVec2& canvasPosition, UIMouseEvent& event)
{
    const LabCanvasTransform transform = GetTransform();
    if (m_Tool == LabCanvasTool::Query)
    {
        if (m_OnQuery != nullptr)
        {
            m_OnQuery(transform.ToMath(canvasPosition));
        }
        return;
    }
    const LabPointId pointId = FindPointAt(canvasPosition);
    if (pointId.IsValid() == false)
    {
        if (m_Tool == LabCanvasTool::AddPoint)
        {
            m_Session.AddPoint(transform.ToMath(canvasPosition));
        }
        else
        {
            m_Session.SelectPoint(LabPointId{});
        }
        return;
    }
    m_Session.SelectPoint(pointId);
    if (event.Context != nullptr && event.Context->CaptureMouse(this) == true)
    {
        const math::DVec2 center = transform.ToCanvas(m_Session.GetInput().Find(pointId)->m_Position);
        m_Interaction = Interaction::PendingMove;
        m_PressedPointId = pointId;
        m_PressedPosition = canvasPosition;
        m_GrabOffset = math::DVec2(center.x - canvasPosition.x, center.y - canvasPosition.y);
    }
}

void LabCanvas2D::OnPointerMove(const math::DVec2& canvasPosition)
{
    if (m_Interaction == Interaction::PanView)
    {
        LabCanvasTransform transform = GetTransform();
        if (transform.Pan(math::DVec2(canvasPosition.x - m_LastPosition.x, canvasPosition.y - m_LastPosition.y)) == true)
        {
            SetTransform(transform);
        }
        m_LastPosition = canvasPosition;
        return;
    }
    if (m_Interaction == Interaction::PendingMove && GetDistance(canvasPosition, m_PressedPosition) >= DragThreshold)
    {
        m_Interaction = m_Session.BeginMove(m_PressedPointId) == true ? Interaction::MovePoint : Interaction::None;
    }
    if (m_Interaction == Interaction::MovePoint)
    {
        m_Session.UpdateMove(GetTransform().ToMath(
            math::DVec2(canvasPosition.x + m_GrabOffset.x, canvasPosition.y + m_GrabOffset.y)));
    }
}

void LabCanvas2D::FinishInteraction(UIContext* pContext, bool isCancelled)
{
    if (m_Interaction == Interaction::MovePoint)
    {
        if (isCancelled == true)
        {
            m_Session.CancelMove();
        }
        else
        {
            m_Session.EndMove();
        }
    }
    m_Interaction = Interaction::None;
    // Cancelの通知中は、解除をUIContextが行います。
    if (isCancelled == false && pContext != nullptr && pContext->HasMouseCapture(this) == true)
    {
        pContext->ReleaseMouseCapture(this);
    }
}

void LabCanvas2D::FitToRegion()
{
    // 点は領域の中にだけ置けるため、領域を合わせればすべての点が見えます。
    const LabRegion& region = m_Session.GetInput().m_Region;
    LabCanvasTransform transform = GetTransform();
    // 余白を取れないほど小さい場合は、余白なしで合わせます。
    if (transform.Fit(region.m_Minimum, region.m_Maximum, FitMargin) == true
        || transform.Fit(region.m_Minimum, region.m_Maximum, 0.0) == true)
    {
        SetTransform(transform);
    }
}

void LabCanvas2D::SetTransform(const LabCanvasTransform& transform)
{
    m_Transform = transform;
    InvalidateLayers();
}

void LabCanvas2D::InvalidateLayers()
{
    m_pShapeLayer->InvalidatePaint();
    m_pLabelLayer->InvalidatePaint();
}

}
