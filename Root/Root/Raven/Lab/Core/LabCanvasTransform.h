#pragma once

#include "Raven/Math/MathVector.h"

#include <vector>

namespace Raven::lab
{

// 数学座標とCanvas座標の変換です。数学座標はY上向き、Canvas座標は左上原点でY下向きです。
// Y軸の反転、表示位置、拡大率はこの型だけで扱います。
// Canvas座標はUIの論理座標なので、DPI倍率は含みません。
class LabCanvasTransform final
{
public:
    static constexpr double s_MinPixelsPerUnit = 1.0e-7;
    static constexpr double s_MaxPixelsPerUnit = 1.0e6;
    static constexpr double s_MaxCenter = 1.0e9;

    // 不正な値はすべて拒否し、直前の状態を残します。
    bool SetViewportSize(const math::DVec2& size);
    bool SetView(const math::DVec2& center, double pixelsPerUnit);
    // Canvas座標の移動量だけ、表示内容をポインターと同じ向きに動かします。
    bool Pan(const math::DVec2& canvasDelta);
    // 指定したCanvas座標にある数学座標を動かさずに拡大率を変えます。
    // 表示の中心が上限に達した場合だけ、その座標は動きます。
    bool ZoomAt(const math::DVec2& canvasPosition, double factor);
    // 指定した範囲が余白を含めて収まるように表示します。
    bool Fit(const math::DVec2& minimum, const math::DVec2& maximum, double marginPixels);

    math::DVec2 ToCanvas(const math::DVec2& position) const;
    math::DVec2 ToMath(const math::DVec2& canvasPosition) const;

    const math::DVec2& GetViewportSize() const { return m_ViewportSize; }
    const math::DVec2& GetCenter() const { return m_Center; }
    double GetPixelsPerUnit() const { return m_PixelsPerUnit; }

private:
    math::DVec2 m_ViewportSize{ 0.0, 0.0 };
    math::DVec2 m_Center{ 0.0, 0.0 };
    double m_PixelsPerUnit = 5.0;
};

// 目盛りの間隔を1、2、5と10の累乗の積から選びます。結果はminimumPixels以上の幅になります。
double SelectLabGridStep(double pixelsPerUnit, double minimumPixels);

// 描画はfloatで行うため、拡大時に画面外の大きな座標を渡すと形が崩れます。
// 次の関数は、doubleのまま(0, 0)からsizeまでの範囲へ切り取ります。
bool ClipLabSegment(const math::DVec2& size, math::DVec2& start, math::DVec2& end);
// 凸多角形だけに対応します。範囲外、または面積が残らない場合は空を返します。
std::vector<math::DVec2> ClipLabConvexPolygon(const math::DVec2& size, const std::vector<math::DVec2>& polygon);

}
