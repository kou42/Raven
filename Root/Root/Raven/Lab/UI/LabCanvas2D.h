#pragma once

#include "Raven/Core/Base.h"
#include "Raven/Lab/Core/LabCanvasTransform.h"
#include "Raven/Lab/Core/LabSession.h"
#include "Raven/UI/Core/UIElement.h"

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace Raven
{
class UIFontAtlas;
}

namespace Raven::lab
{

enum class LabCanvasTool
{
    Select,
    AddPoint,
    // クリックした位置を通知します。点の選択と編集は行いません。
    Query
};

struct LabCanvasLine
{
    math::DVec2 m_Start;
    math::DVec2 m_End;
    math::Vec4 m_Color{ 1.0f, 1.0f, 1.0f, 1.0f };
    // 拡大率によらない画面上の太さです。
    float m_Width = 1.5f;
};

struct LabCanvasPolygon
{
    // 凸多角形の頂点です。
    std::vector<math::DVec2> m_Points;
    math::Vec4 m_Color{ 1.0f, 1.0f, 1.0f, 0.25f };
};

struct LabCanvasMarker
{
    math::DVec2 m_Position;
    math::Vec4 m_Color{ 1.0f, 1.0f, 1.0f, 1.0f };
    // 拡大率によらない画面上の半径です。
    double m_Radius = 3.0;
};

struct LabCanvasText
{
    math::DVec2 m_Position;
    std::string m_Text;
    math::Vec4 m_Color{ 1.0f, 1.0f, 1.0f, 1.0f };
};

// 点の下に重ねる計算結果の図形です。座標は数学座標で指定します。
struct LabCanvasOverlay
{
    std::vector<LabCanvasPolygon> m_Polygons;
    std::vector<LabCanvasLine> m_Lines;
    std::vector<LabCanvasMarker> m_Markers;
    std::vector<LabCanvasText> m_Texts;
};

// LabSessionの点を表示し、マウス操作をSessionへの編集要求に変換するWidgetです。
// 入力値は所有せず、Sessionを借用します。SessionはこのWidgetより長く生存する必要があります。
//
// 左ボタンは選択、追加、移動、右ボタンは表示位置の移動、ホイールは拡大と縮小に使います。
class LabCanvas2D final : public UIElement
{
public:
    LabCanvas2D(LabSession& session, const Ref<UIFontAtlas>& font);

    void SetTool(LabCanvasTool tool);
    LabCanvasTool GetTool() const { return m_Tool; }
    // 多角形、線、印、点の順に重ねて描画します。
    void SetOverlay(LabCanvasOverlay overlay);
    // Queryでクリックした位置を数学座標で受け取ります。
    void SetOnQuery(std::function<void(const math::DVec2&)> handler) { m_OnQuery = std::move(handler); }
    // 領域の全体が見えるように表示範囲を合わせます。大きさが未確定の場合は確定後に行います。
    void RequestFit() { m_IsFitPending = true; }
    // Sessionや表示範囲が変わった場合だけ再描画を要求します。毎フレーム、UIの描画前に呼びます。
    void Synchronize();

    // 現在の大きさを反映した変換です。
    LabCanvasTransform GetTransform() const;

protected:
    void OnMouseEvent(UIMouseEvent& event) override;

private:
    class ShapeLayer;
    class LabelLayer;

    enum class Interaction
    {
        None,
        // 左ボタンを押した後、移動とみなす距離までは点を動かしません。
        PendingMove,
        MovePoint,
        PanView
    };

    LabPointId FindPointAt(const math::DVec2& canvasPosition) const;
    void OnLeftButtonDown(const math::DVec2& canvasPosition, UIMouseEvent& event);
    void OnPointerMove(const math::DVec2& canvasPosition);
    void FinishInteraction(UIContext* pContext, bool isCancelled);
    void FitToRegion();
    void SetTransform(const LabCanvasTransform& transform);
    void InvalidateLayers();

    LabSession& m_Session;
    LabCanvasTransform m_Transform;
    LabCanvasOverlay m_Overlay;
    std::function<void(const math::DVec2&)> m_OnQuery;
    LabCanvasTool m_Tool = LabCanvasTool::Select;
    Interaction m_Interaction = Interaction::None;
    LabPointId m_PressedPointId;
    math::DVec2 m_PressedPosition{ 0.0, 0.0 };
    math::DVec2 m_LastPosition{ 0.0, 0.0 };
    // 点の中心からずれた位置を押しても、押した瞬間に点が動かないようにします。
    math::DVec2 m_GrabOffset{ 0.0, 0.0 };
    std::uint64_t m_DrawnChangeSerial = 0u;
    bool m_IsFitPending = true;
    // 所有権はUIElementの子が持ちます。
    UIElement* m_pShapeLayer = nullptr;
    UIElement* m_pLabelLayer = nullptr;
};

}
