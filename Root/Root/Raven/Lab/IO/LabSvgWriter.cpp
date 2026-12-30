#include "Raven/Lab/IO/LabSvgWriter.h"

#include "Raven/Lab/IO/LabCsvWriter.h"

#include <algorithm>

namespace Raven::lab
{
namespace
{
constexpr double DrawingSize = 1000.0;
constexpr double Margin = 30.0;

std::string MakeAttribute(std::string_view name, std::string_view value)
{
    return " " + std::string(name) + "=\"" + EscapeLabXml(value) + "\"";
}

std::string MakeAttribute(std::string_view name, double value)
{
    return MakeAttribute(name, FormatLabNumber(value));
}
}

std::string EscapeLabXml(std::string_view text)
{
    std::string escaped;
    escaped.reserve(text.size());
    for (const char character : text)
    {
        switch (character)
        {
        case '&':
            escaped += "&amp;";
            break;
        case '<':
            escaped += "&lt;";
            break;
        case '>':
            escaped += "&gt;";
            break;
        case '"':
            escaped += "&quot;";
            break;
        case '\'':
            escaped += "&apos;";
            break;
        default:
            if (static_cast<unsigned char>(character) >= 0x20u || character == '\t' || character == '\n' || character == '\r')
            {
                escaped += character;
            }
            break;
        }
    }
    return escaped;
}

LabSvgWriter::LabSvgWriter(const math::DVec2& minimum, const math::DVec2& maximum, std::string_view title)
    : m_Minimum(minimum)
    , m_Maximum(maximum)
    , m_Scale(DrawingSize / std::max(maximum.x - minimum.x, maximum.y - minimum.y))
{
    const std::string width = FormatLabNumber((maximum.x - minimum.x) * m_Scale + Margin * 2.0);
    const std::string height = FormatLabNumber((maximum.y - minimum.y) * m_Scale + Margin * 2.0);
    m_Text = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<svg xmlns=\"http://www.w3.org/2000/svg\"";
    m_Text += MakeAttribute("width", width) + MakeAttribute("height", height);
    m_Text += MakeAttribute("viewBox", "0 0 " + width + " " + height) + ">\n";
    m_Text += "<title>" + EscapeLabXml(title) + "</title>\n";
    m_Text += "<rect width=\"100%\" height=\"100%\" fill=\"#ffffff\"/>\n";
}

void LabSvgWriter::AddPolygon(std::span<const math::DVec2> points, std::string_view fill, double opacity,
    std::string_view stroke, double strokeWidth)
{
    std::string positions;
    for (const math::DVec2& point : points)
    {
        const math::DVec2 converted = ToSvg(point);
        positions += positions.empty() == true ? "" : " ";
        positions += FormatLabNumber(converted.x) + "," + FormatLabNumber(converted.y);
    }
    m_Text += "<polygon" + MakeAttribute("points", positions) + MakeAttribute("fill", fill)
        + MakeAttribute("fill-opacity", opacity) + MakeAttribute("stroke", stroke)
        + MakeAttribute("stroke-width", strokeWidth) + "/>\n";
}

void LabSvgWriter::AddLine(const math::DVec2& start, const math::DVec2& end, std::string_view stroke, double strokeWidth)
{
    const math::DVec2 convertedStart = ToSvg(start);
    const math::DVec2 convertedEnd = ToSvg(end);
    m_Text += "<line" + MakeAttribute("x1", convertedStart.x) + MakeAttribute("y1", convertedStart.y)
        + MakeAttribute("x2", convertedEnd.x) + MakeAttribute("y2", convertedEnd.y)
        + MakeAttribute("stroke", stroke) + MakeAttribute("stroke-width", strokeWidth) + "/>\n";
}

void LabSvgWriter::AddCircle(const math::DVec2& center, double radius, std::string_view fill)
{
    const math::DVec2 converted = ToSvg(center);
    m_Text += "<circle" + MakeAttribute("cx", converted.x) + MakeAttribute("cy", converted.y)
        + MakeAttribute("r", radius) + MakeAttribute("fill", fill) + "/>\n";
}

void LabSvgWriter::AddText(const math::DVec2& position, const math::DVec2& offset, std::string_view text, std::string_view fill)
{
    const math::DVec2 converted = ToSvg(position);
    m_Text += "<text" + MakeAttribute("x", converted.x + offset.x) + MakeAttribute("y", converted.y + offset.y)
        + MakeAttribute("font-family", "sans-serif") + MakeAttribute("font-size", 14.0)
        + MakeAttribute("fill", fill) + ">" + EscapeLabXml(text) + "</text>\n";
}

math::DVec2 LabSvgWriter::ToSvg(const math::DVec2& position) const
{
    return math::DVec2((position.x - m_Minimum.x) * m_Scale + Margin, (m_Maximum.y - position.y) * m_Scale + Margin);
}

}
