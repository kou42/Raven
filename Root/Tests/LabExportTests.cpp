// Labの保存、読込、CSV、SVGをCPUだけで検証します。UI、Application、GPUはリンクしません。
// ビルドに必要なソースの一覧は scripts/test-windows-lab.ps1 にあります。
#include "Raven/Lab/Core/LabSession.h"
#include "Raven/Lab/Geometry/GeometryLabAdapter.h"
#include "Raven/Lab/Geometry/GeometryLabExport.h"
#include "Raven/Lab/Geometry/GeometryLabPresets.h"
#include "Raven/Lab/IO/LabCsvWriter.h"
#include "Raven/Lab/IO/LabSessionSerializer.h"
#include "Raven/Lab/IO/LabSvgWriter.h"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
namespace Lab = Raven::lab;
using MathDVec2 = Raven::math::DVec2;

int g_Checks = 0;

void Check(bool passed, int line)
{
    ++g_Checks;
    if (passed == false)
    {
        throw std::runtime_error("LabExportTests.cpp:" + std::to_string(line));
    }
}

#define CHECK(condition) Check((condition), __LINE__)

std::string Replace(std::string text, const std::string& from, const std::string& to)
{
    const std::size_t position = text.find(from);
    CHECK(position != std::string::npos);
    return text.replace(position, from.size(), to);
}

std::size_t Count(const std::string& text, const std::string& pattern)
{
    std::size_t count = 0u;
    for (std::size_t position = text.find(pattern); position != std::string::npos; position = text.find(pattern, position + 1u))
    {
        ++count;
    }
    return count;
}

// 引用符と改行を含むセルにも対応する、検証用のCSV読み取りです。
std::vector<std::vector<std::string>> ParseCsv(const std::string& text)
{
    std::vector<std::vector<std::string>> rows;
    std::vector<std::string> row;
    std::string cell;
    bool isQuoted = false;
    for (std::size_t index = 0u; index < text.size(); ++index)
    {
        const char character = text[index];
        if (isQuoted == true)
        {
            if (character != '"')
            {
                cell += character;
            }
            else if (index + 1u < text.size() && text[index + 1u] == '"')
            {
                cell += '"';
                ++index;
            }
            else
            {
                isQuoted = false;
            }
        }
        else if (character == '"')
        {
            isQuoted = true;
        }
        else if (character == ',' || character == '\r')
        {
            row.push_back(cell);
            cell.clear();
            if (character == '\r')
            {
                CHECK(text.at(index + 1u) == '\n');
                ++index;
                rows.push_back(row);
                row.clear();
            }
        }
        else
        {
            cell += character;
        }
    }
    CHECK(isQuoted == false && cell.empty() == true && row.empty() == true);
    return rows;
}

// 開始と終了の対応、属性の引用符、文字参照だけを見る、検証用の簡単なXML検査です。
bool IsWellFormedXml(const std::string& text)
{
    std::vector<std::string> openTags;
    std::size_t rootCount = 0u;
    std::size_t position = 0u;
    while (position < text.size())
    {
        const std::size_t begin = text.find('<', position);
        const std::string content = text.substr(position, begin == std::string::npos ? std::string::npos : begin - position);
        if (content.find('>') != std::string::npos)
        {
            return false;
        }
        if (begin == std::string::npos)
        {
            break;
        }
        const std::size_t end = text.find('>', begin);
        if (end == std::string::npos)
        {
            return false;
        }
        const std::string tag = text.substr(begin + 1u, end - begin - 1u);
        if (Count(tag, "\"") % 2u != 0u || tag.find('<') != std::string::npos)
        {
            return false;
        }
        const std::string name = tag.substr(0u, tag.find_first_of(" /", 1u));
        if (tag.front() == '/')
        {
            if (openTags.empty() == true || "/" + openTags.back() != tag)
            {
                return false;
            }
            openTags.pop_back();
        }
        else if (tag.front() != '?' && tag.back() != '/')
        {
            rootCount += openTags.empty() == true ? 1u : 0u;
            openTags.push_back(name);
        }
        position = end + 1u;
    }
    for (std::size_t index = text.find('&'); index != std::string::npos; index = text.find('&', index + 1u))
    {
        bool isKnown = false;
        for (const std::string reference : { "&amp;", "&lt;", "&gt;", "&quot;", "&apos;" })
        {
            isKnown = isKnown || text.compare(index, reference.size(), reference) == 0;
        }
        if (isKnown == false)
        {
            return false;
        }
    }
    return openTags.empty() == true && rootCount == 1u;
}

bool IsSameGeometry(const Lab::GeometryLabResult& a, const Lab::GeometryLabResult& b)
{
    if (a.m_Input != b.m_Input || a.m_Summary.m_Status != b.m_Summary.m_Status || a.m_Triangles != b.m_Triangles
        || a.m_Edges != b.m_Edges || a.m_Hull != b.m_Hull || a.m_Cells.size() != b.m_Cells.size()
        || a.m_CellAreaSum != b.m_CellAreaSum)
    {
        return false;
    }
    for (std::size_t index = 0u; index < a.m_Cells.size(); ++index)
    {
        const Lab::GeometryLabCell& cellA = a.m_Cells[index];
        const Lab::GeometryLabCell& cellB = b.m_Cells[index];
        if (cellA.m_PointId != cellB.m_PointId || cellA.m_Polygon != cellB.m_Polygon || cellA.m_Area != cellB.m_Area
            || cellA.m_Centroid != cellB.m_Centroid || cellA.m_Neighbors != cellB.m_Neighbors)
        {
            return false;
        }
    }
    return true;
}

std::string Serialize(const Lab::LabInput& input)
{
    std::string error;
    const std::optional<std::string> text = Lab::SerializeLabInput(input, error);
    CHECK(text.has_value() == true);
    return *text;
}

void TestRoundTrip()
{
    std::vector<Lab::LabInput> inputs{ Lab::LabInput{}, Lab::CreateRandomGeometryLabInput(Lab::LabRegion{}, 100u, 123u) };
    for (const Lab::GeometryLabPreset preset : Lab::GeometryLabPresets)
    {
        inputs.push_back(Lab::CreateGeometryLabPreset(preset));
    }
    for (Lab::LabInput& input : inputs)
    {
        for (const Lab::LabGeometryMethod method : Lab::LabGeometryMethods)
        {
            input.m_Method = method;
            std::string error;
            const std::string text = Serialize(input);
            const std::optional<Lab::LabInput> loaded = Lab::DeserializeLabInput(text, error);
            CHECK(loaded.has_value() == true);
            CHECK(*loaded == input);
            CHECK(Serialize(*loaded) == text);
            CHECK(IsSameGeometry(Lab::SolveGeometryLab({ input, 1u }), Lab::SolveGeometryLab({ *loaded, 1u })));
        }
    }

    // 端の値でも、読み戻した値が完全に一致します。
    Lab::LabInput extreme;
    extreme.m_Region = { MathDVec2(-1.0e9, -1.0e9), MathDVec2(1.0e9, 1.0e9) };
    extreme.m_Seed = Lab::LabSession::s_MaxSeed;
    extreme.m_Points =
    {
        { Lab::LabPointId{ Lab::LabSession::s_MaxPointId }, MathDVec2(0.1, 1.0 / 3.0), Lab::LabTeam::B },
        { Lab::LabPointId{ 1u }, MathDVec2(std::numeric_limits<double>::denorm_min(), -1.0e-300), Lab::LabTeam::A },
        { Lab::LabPointId{ 5u }, MathDVec2(-1.0e9, std::nextafter(1.0e9, 0.0)), Lab::LabTeam::None }
    };
    std::string error;
    const std::optional<Lab::LabInput> loaded = Lab::DeserializeLabInput(Serialize(extreme), error);
    CHECK(loaded.has_value() == true);
    CHECK(*loaded == extreme);
    // 整数で書かれた座標も読み込めます。
    const std::string integers = Replace(Serialize(Lab::CreateGeometryLabPreset(Lab::GeometryLabPreset::Rectangle)), "-30.0", "-30");
    CHECK(Lab::DeserializeLabInput(integers, error).has_value() == true);

    Lab::LabInput invalid;
    invalid.m_Points = { { Lab::LabPointId{ 1u }, MathDVec2(std::numeric_limits<double>::infinity(), 0.0), Lab::LabTeam::None } };
    CHECK(Lab::SerializeLabInput(invalid, error).has_value() == false);
}

void TestRejection()
{
    const Lab::LabInput input = Lab::CreateGeometryLabPreset(Lab::GeometryLabPreset::Rectangle);
    const std::string text = Serialize(input);
    const auto isRejected = [](const std::string& broken)
    {
        std::string error;
        const bool hasValue = Lab::DeserializeLabInput(broken, error).has_value();
        return hasValue == false && error.empty() == false;
    };
    // 途中で切れたファイルは、どの位置で切れても拒否します。
    for (std::size_t length = 0u; length + 2u < text.size(); ++length)
    {
        CHECK(isRejected(text.substr(0u, length)) == true);
    }
    for (const std::string broken : { "", "null", "[]", "{}", "1", "{\"type\":1}" })
    {
        CHECK(isRejected(broken) == true);
    }
    CHECK(isRejected(Replace(text, "\"schemaVersion\":1", "\"schemaVersion\":2")) == true);
    CHECK(isRejected(Replace(text, "\"schemaVersion\":1", "\"schemaVersion\":\"1\"")) == true);
    CHECK(isRejected(Replace(text, "RavenLabSession", "Other")) == true);
    CHECK(isRejected(Replace(text, "\"tool\":1", "\"tool\":9")) == true);
    CHECK(isRejected(Replace(text, "\"lengthUnit\":\"m\"", "\"lengthUnit\":\"ft\"")) == true);
    CHECK(isRejected(Replace(text, "\"method\":1", "\"method\":0")) == true);
    CHECK(isRejected(Replace(text, "\"method\":1", "\"method\":1.5")) == true);
    CHECK(isRejected(Replace(text, "\"seed\":0", "\"seed\":-1")) == true);
    CHECK(isRejected(Replace(text, "\"seed\":0", "\"seed\":9007199254740992")) == true);
    CHECK(isRejected(Replace(text, "\"seed\":0", "\"seed\":0,\"extra\":1")) == true);
    CHECK(isRejected(Replace(text, "\"seed\":0", "\"seed\":0,\"seed\":0")) == true);
    CHECK(isRejected(Replace(text, "\"seed\":0,", "")) == true);
    CHECK(isRejected(Replace(text, "\"id\":2", "\"id\":1")) == true);
    CHECK(isRejected(Replace(text, "\"id\":2", "\"id\":0")) == true);
    CHECK(isRejected(Replace(text, "\"id\":2", "\"id\":-2")) == true);
    CHECK(isRejected(Replace(text, "\"team\":0", "\"team\":3")) == true);
    CHECK(isRejected(Replace(text, "\"x\":-30.0", "\"x\":NaN")) == true);
    CHECK(isRejected(Replace(text, "\"x\":-30.0", "\"x\":1e999")) == true);
    CHECK(isRejected(Replace(text, "\"x\":-30.0", "\"x\":\"-30\"")) == true);
    CHECK(isRejected(Replace(text, "\"x\":-30.0", "\"x\":-300.0")) == true);
    CHECK(isRejected(Replace(text, "\"maxX\":60.0", "\"maxX\":-60.0")) == true);

    std::string points;
    for (std::size_t index = 0u; index <= Lab::LabSession::s_MaxPointCount; ++index)
    {
        points += (index == 0u ? "" : ",") + std::string("{\"id\":") + std::to_string(index + 1u) + ",\"team\":0,\"x\":0,\"y\":0}";
    }
    const std::string empty = Serialize(Lab::LabInput{});
    CHECK(isRejected(Replace(empty, "\"points\":[]", "\"points\":[" + points + "]")) == true);
    CHECK(isRejected(std::string(Lab::MaxLabSessionFileBytes, ' ') + text) == true);

    // 読み込んだ入力を渡したSessionは、IDを引き継ぎ、次の点に使われていないIDを付けます。
    std::string error;
    Lab::LabSession session;
    Lab::LabInput renamed = input;
    renamed.m_Points[0].m_Id = Lab::LabPointId{ 500u };
    CHECK(session.ReplaceInput(*Lab::DeserializeLabInput(Serialize(renamed), error)) == true);
    CHECK(session.GetInput() == renamed);
    CHECK(session.AddPoint({ 0.0, 0.0 }) == true);
    CHECK(session.GetInput().m_Points.back().m_Id == Lab::LabPointId{ 501u });
}

void TestFiles()
{
    for (const std::string name : { "session", "a.b", "\xE8\xA9\xA6\xE5\x90\x88 1", "COM", "console", "x&y" })
    {
        CHECK(Lab::IsValidLabFileName(name) == true);
    }
    for (const std::string name : { "", ".", "..", "../a", "a/b", "a\\b", "C:a", "a*", "a?", "a\"", "a<b", "a|b", " a", "a ", "a.",
        ".a", "con", "NUL", "nul.txt", "COM1", "lpt9.a", "aux .b", "a\nb", "a\x7F" })
    {
        CHECK(Lab::IsValidLabFileName(name) == false);
    }
    CHECK(Lab::IsValidLabFileName(std::string(100u, 'a')) == true);
    CHECK(Lab::IsValidLabFileName(std::string(101u, 'a')) == false);

    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path directory = std::filesystem::temp_directory_path() / ("raven-lab-test-" + std::to_string(stamp));
    // 日本語のファイル名と、まだ存在しないFolderを使います。
    const std::filesystem::path path = Lab::MakeLabFilePath(directory / "nested", "\xE8\xA9\xA6\xE5\x90\x88", Lab::LabSessionFileExtension);
    CHECK(path.filename().u8string() == u8"\u8A66\u5408.ravenlab.json");
    const std::string first = Serialize(Lab::CreateGeometryLabPreset(Lab::GeometryLabPreset::Pitch));
    const std::string second = Serialize(Lab::LabInput{});
    std::string error;
    CHECK(Lab::LoadLabTextFile(path, error).has_value() == false);
    CHECK(Lab::SaveLabTextFile(path, first, false, error) == Lab::LabFileSaveResult::Saved);
    CHECK(Lab::LoadLabTextFile(path, error) == first);
    CHECK(Lab::SaveLabTextFile(path, second, false, error) == Lab::LabFileSaveResult::AlreadyExists);
    CHECK(Lab::LoadLabTextFile(path, error) == first);
    CHECK(Lab::SaveLabTextFile(path, second, true, error) == Lab::LabFileSaveResult::Saved);
    CHECK(Lab::LoadLabTextFile(path, error) == second);
    // 一時ファイルは残しません。
    CHECK(std::distance(std::filesystem::directory_iterator(path.parent_path()), std::filesystem::directory_iterator()) == 1);
    // ファイルをFolderとして使う保存先は失敗し、元のファイルは変わりません。
    CHECK(Lab::SaveLabTextFile(path / "child.csv", "x", true, error) == Lab::LabFileSaveResult::Failed);
    CHECK(Lab::LoadLabTextFile(path, error) == second);
    CHECK(Lab::LoadLabTextFile(path.parent_path(), error).has_value() == false);
    CHECK(Lab::SaveLabTextFile(path, std::string(Lab::MaxLabSessionFileBytes + 1u, ' '), true, error) == Lab::LabFileSaveResult::Saved);
    CHECK(Lab::LoadLabTextFile(path, error).has_value() == false);
    std::filesystem::remove_all(directory);
}

void TestCsv()
{
    Lab::LabCsvWriter writer({ "a", "b" });
    CHECK(writer.AddRow({ "1" }) == false);
    CHECK(writer.AddRow({ "x,\"y\"\r\nz", "\xE7\x82\xB9" }) == true);
    CHECK(writer.GetText() == "a,b\r\n\"x,\"\"y\"\"\r\nz\",\xE7\x82\xB9\r\n");
    CHECK(Lab::FormatLabNumber(0.1) == "0.1");
    CHECK(std::stod(Lab::FormatLabNumber(1.0 / 3.0)) == 1.0 / 3.0);

    Lab::LabInput input = Lab::CreateGeometryLabPreset(Lab::GeometryLabPreset::Duplicates);
    input.m_Points[0].m_Team = Lab::LabTeam::A;
    Lab::GeometryLabResult result = Lab::SolveGeometryLab({ input, 12u });
    result.m_Summary.m_Run.m_RunId.m_Value = "geometry-3";
    const auto rows = ParseCsv(*Lab::CreateGeometryLabCsv(result));
    CHECK(rows.size() == input.m_Points.size() + 1u);
    CHECK((rows[0] == std::vector<std::string>{ "run_id", "revision", "method", "point_id", "x_m", "y_m", "team", "status",
        "representative_id", "area_m2", "centroid_x_m", "centroid_y_m", "neighbor_ids" }));
    double areaSum = 0.0;
    for (std::size_t index = 0u; index < input.m_Points.size(); ++index)
    {
        const std::vector<std::string>& row = rows[index + 1u];
        const Lab::LabPoint& point = input.m_Points[index];
        CHECK(row.size() == rows[0].size());
        CHECK(row[0] == "geometry-3");
        CHECK(row[1] == "12");
        CHECK(row[3] == std::to_string(point.m_Id.m_Value));
        CHECK(std::stod(row[4]) == point.m_Position.x);
        CHECK(std::stod(row[5]) == point.m_Position.y);
        CHECK(row[6] == Lab::ToString(point.m_Team));
        if (row[7] == "cell")
        {
            CHECK(row[8] == row[3]);
            CHECK(std::stod(row[9]) == result.FindCell(point.m_Id)->m_Area);
            CHECK(row[12].empty() == false);
            areaSum += std::stod(row[9]);
        }
        else
        {
            CHECK(row[7] == "duplicate");
            CHECK(row[8] != row[3]);
            CHECK(row[9].empty() == true && row[10].empty() == true && row[11].empty() == true && row[12].empty() == true);
        }
    }
    CHECK(std::abs(areaSum - result.m_RegionArea) <= Lab::GetLabAreaTolerance(areaSum, result.m_RegionArea));
    CHECK(rows[3][7] == "duplicate" && rows[3][8] == "1");
}

void TestSvg()
{
    CHECK(Lab::EscapeLabXml("<a&\"b'>\x01\xE7\x82\xB9") == "&lt;a&amp;&quot;b&apos;&gt;\xE7\x82\xB9");
    CHECK(IsWellFormedXml("<a><b/></a>") == true);
    CHECK(IsWellFormedXml("<a><b></a></b>") == false);
    CHECK(IsWellFormedXml("<a>&x</a>") == false);

    Lab::LabSvgWriter writer({ -10.0, -5.0 }, { 30.0, 15.0 }, "<title> & \xE7\x82\xB9");
    // 左上が原点側になり、Yが反転します。縦横比は保ちます。
    CHECK(writer.ToSvg({ -10.0, 15.0 }) == MathDVec2(30.0, 30.0));
    CHECK(writer.ToSvg({ 30.0, -5.0 }) == MathDVec2(1030.0, 530.0));
    writer.AddText({ 0.0, 0.0 }, { 0.0, 0.0 }, "</text><script>", "\"red\"");
    CHECK(IsWellFormedXml(writer.GetText()) == true);
    CHECK(Count(writer.GetText(), "<script>") == 0u);

    Lab::GeometryLabDisplayOptions options;
    options.m_IsHullVisible = true;
    options.m_IsCentroidVisible = true;
    options.m_IsAreaVisible = true;
    const Lab::GeometryLabResult result = Lab::SolveGeometryLab({ Lab::CreateGeometryLabPreset(Lab::GeometryLabPreset::Pitch), 1u });
    const std::string svg = *Lab::CreateGeometryLabSvg(result, options);
    CHECK(IsWellFormedXml(svg) == true);
    CHECK(Count(svg, "<polygon") == result.m_Cells.size() + 1u);
    CHECK(Count(svg, "<line") == result.m_Edges.size() + result.m_Hull.size());
    CHECK(Count(svg, "<circle") == result.m_Cells.size() + result.m_Input.m_Points.size());
    CHECK(Count(svg, "<text") == result.m_Cells.size() + result.m_Input.m_Points.size());
    CHECK(Count(svg, "nan") == 0u && Count(svg, "inf") == 0u);
    options = { false, false, false, false, false };
    const std::string pointsOnly = *Lab::CreateGeometryLabSvg(result, options);
    CHECK(Count(pointsOnly, "<polygon") == 1u);
    CHECK(Count(pointsOnly, "<line") == 0u);

    Lab::LabInput invalid;
    invalid.m_Points = { { Lab::LabPointId{ 1u }, MathDVec2(500.0, 0.0), Lab::LabTeam::None } };
    const Lab::GeometryLabResult failed = Lab::SolveGeometryLab({ invalid, 1u });
    CHECK(Lab::CreateGeometryLabSvg(failed, options).has_value() == false);
    CHECK(Lab::CreateGeometryLabCsv(failed).has_value() == false);
}
}

int main()
{
    try
    {
        TestRoundTrip();
        TestRejection();
        TestFiles();
        TestCsv();
        TestSvg();
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAILED: " << error.what() << " after " << g_Checks << " checks\n";
        return 1;
    }
    std::cout << "LabExportTests: " << g_Checks << " checks, 0 failures\n";
    return 0;
}
