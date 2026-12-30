#pragma once

#include "Raven/Math/MathVector.h"

#include <span>
#include <string>
#include <string_view>

namespace Raven::lab
{

// XMLの文字列と属性値に使えるようにします。XML 1.0で使えない制御文字は取り除きます。
std::string EscapeLabXml(std::string_view text);

// 数学座標（Yは上が正）の図形を、SVG（Yは下が正）に書き出します。
// 色にはSVGの色の表記を指定します。
class LabSvgWriter final
{
public:
    // minimumからmaximumまでが、余白の内側にちょうど収まります。
    LabSvgWriter(const math::DVec2& minimum, const math::DVec2& maximum, std::string_view title);

    void AddPolygon(std::span<const math::DVec2> points, std::string_view fill, double opacity,
        std::string_view stroke, double strokeWidth);
    void AddLine(const math::DVec2& start, const math::DVec2& end, std::string_view stroke, double strokeWidth);
    // 半径と太さは数学座標の拡大率によらない大きさです。
    void AddCircle(const math::DVec2& center, double radius, std::string_view fill);
    // 基準の位置から右下へoffsetだけずらして文字を置きます。
    void AddText(const math::DVec2& position, const math::DVec2& offset, std::string_view text, std::string_view fill);

    math::DVec2 ToSvg(const math::DVec2& position) const;
    std::string GetText() const { return m_Text + "</svg>\n"; }

private:
    math::DVec2 m_Minimum;
    math::DVec2 m_Maximum;
    double m_Scale = 1.0;
    std::string m_Text;
};

}
