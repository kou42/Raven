#include "Raven/Lab/IO/LabSessionSerializer.h"

#include "Raven/Data/DataDocument.h"
#include "Raven/Data/DataElement.h"
#include "Raven/Data/Formats/Json/JsonParser.h"
#include "Raven/Data/Formats/Json/JsonWriter.h"
#include "Raven/Lab/Core/LabSession.h"
#include "Raven/Lab/Core/LabToolId.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <system_error>
#include <utility>

namespace Raven::lab
{
namespace
{
constexpr std::string_view DocumentType = "RavenLabSession";
constexpr std::string_view LengthUnit = "m";
constexpr std::size_t MaxFileNameBytes = 100u;
constexpr std::uint32_t RootMemberCount = 8u;
constexpr std::uint32_t RegionMemberCount = 4u;
constexpr std::uint32_t PointMemberCount = 4u;

void WriteNumber(Data::JsonWriter& writer, std::string_view key, double value)
{
    writer.WriteKey(key);
    writer.WriteFloat64(value);
}

void WriteInteger(Data::JsonWriter& writer, std::string_view key, std::uint64_t value)
{
    writer.WriteKey(key);
    writer.WriteUInt64(value);
}

void WriteText(Data::JsonWriter& writer, std::string_view key, std::string_view value)
{
    writer.WriteKey(key);
    writer.WriteString(value);
}

bool IsText(const Data::DataElement& parent, std::string_view key, std::string_view expected)
{
    Data::DataElement element;
    std::string text;
    return parent.TryFind(key, element) == true && element.TryGetDecodedString(text) == true && text == expected;
}

bool TryReadInteger(const Data::DataElement& parent, std::string_view key, std::uint64_t& outValue)
{
    Data::DataElement element;
    return parent.TryFind(key, element) == true && element.TryGetUInt64(outValue) == true;
}

bool TryReadNumber(const Data::DataElement& parent, std::string_view key, double& outValue)
{
    Data::DataElement element;
    return parent.TryFind(key, element) == true && element.TryGetFloat64(outValue) == true;
}

// 未知の項目を黙って捨てると再保存で失われるため、項目の数も一致する場合だけ受け入れます。
bool IsObjectWithCount(const Data::DataElement& element, std::uint32_t expectedCount)
{
    std::uint32_t count = 0u;
    return element.IsType(Data::DataType::Object) == true && element.TryGetCount(count) == true && count == expectedCount;
}

bool TryReadRegion(const Data::DataElement& root, LabRegion& outRegion)
{
    Data::DataElement element;
    return root.TryFind("region", element) == true && IsObjectWithCount(element, RegionMemberCount) == true
        && TryReadNumber(element, "minX", outRegion.m_Minimum.x) == true
        && TryReadNumber(element, "minY", outRegion.m_Minimum.y) == true
        && TryReadNumber(element, "maxX", outRegion.m_Maximum.x) == true
        && TryReadNumber(element, "maxY", outRegion.m_Maximum.y) == true;
}

bool TryReadPoint(const Data::DataElement& element, LabPoint& outPoint)
{
    std::uint64_t team = 0u;
    if (IsObjectWithCount(element, PointMemberCount) == false
        || TryReadInteger(element, "id", outPoint.m_Id.m_Value) == false
        || TryReadNumber(element, "x", outPoint.m_Position.x) == false
        || TryReadNumber(element, "y", outPoint.m_Position.y) == false
        || TryReadInteger(element, "team", team) == false)
    {
        return false;
    }
    outPoint.m_Team = static_cast<LabTeam>(team);
    return true;
}

bool IsReservedDeviceName(std::string_view name)
{
    // Windowsでは、拡張子が付いていても最初の点より前の名前で判定されます。
    std::string base(name.substr(0u, name.find('.')));
    // 末尾の空白も無視されます。
    while (base.empty() == false && base.back() == ' ')
    {
        base.pop_back();
    }
    std::transform(base.begin(), base.end(), base.begin(),
        [](unsigned char character) { return static_cast<char>(std::toupper(character)); });
    constexpr std::array<std::string_view, 6> reservedNames{ "CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$" };
    if (std::find(reservedNames.begin(), reservedNames.end(), base) != reservedNames.end())
    {
        return true;
    }
    return base.size() == 4u && (base.starts_with("COM") == true || base.starts_with("LPT") == true)
        && base[3] >= '0' && base[3] <= '9';
}
}

std::optional<std::string> SerializeLabInput(const LabInput& input, std::string& outError)
{
    if (LabSession::IsValidInput(input) == false)
    {
        outError = "Input is invalid";
        return std::nullopt;
    }
    Data::JsonWriter writer;
    writer.BeginObject();
    WriteText(writer, "type", DocumentType);
    WriteInteger(writer, "schemaVersion", LabSessionSchemaVersion);
    WriteInteger(writer, "tool", static_cast<std::uint64_t>(LabToolId::Geometry));
    WriteText(writer, "lengthUnit", LengthUnit);
    WriteInteger(writer, "method", static_cast<std::uint64_t>(input.m_Method));
    WriteInteger(writer, "seed", input.m_Seed);
    writer.WriteKey("region");
    writer.BeginObject();
    WriteNumber(writer, "minX", input.m_Region.m_Minimum.x);
    WriteNumber(writer, "minY", input.m_Region.m_Minimum.y);
    WriteNumber(writer, "maxX", input.m_Region.m_Maximum.x);
    WriteNumber(writer, "maxY", input.m_Region.m_Maximum.y);
    writer.EndObject();
    writer.WriteKey("points");
    writer.BeginArray();
    for (const LabPoint& point : input.m_Points)
    {
        writer.BeginObject();
        WriteInteger(writer, "id", point.m_Id.m_Value);
        WriteNumber(writer, "x", point.m_Position.x);
        WriteNumber(writer, "y", point.m_Position.y);
        WriteInteger(writer, "team", static_cast<std::uint64_t>(point.m_Team));
        writer.EndObject();
    }
    writer.EndArray();
    writer.EndObject();
    // 途中の失敗はWriterが保持し、Finishで報告されます。
    std::string text;
    if (writer.Finish(text) == false)
    {
        outError = "JSON could not be written";
        return std::nullopt;
    }
    return text;
}

std::optional<LabInput> DeserializeLabInput(std::string_view text, std::string& outError)
{
    Data::DataLimits limits;
    limits.MaxInputBytes = static_cast<std::uint32_t>(MaxLabSessionFileBytes);
    Data::DataDocument document;
    Data::DataError error;
    if (Data::JsonParser::Parse(text, document, &error, limits) == false)
    {
        outError = "JSON is broken at byte " + std::to_string(error.Offset);
        return std::nullopt;
    }
    const Data::DataElement root = document.GetRoot();
    if (IsText(root, "type", DocumentType) == false)
    {
        outError = "File is not a Raven Lab session";
        return std::nullopt;
    }
    std::uint64_t version = 0u;
    if (TryReadInteger(root, "schemaVersion", version) == false || version != LabSessionSchemaVersion)
    {
        outError = "Schema version is not supported";
        return std::nullopt;
    }
    std::uint64_t tool = 0u;
    if (TryReadInteger(root, "tool", tool) == false || tool != static_cast<std::uint64_t>(LabToolId::Geometry))
    {
        outError = "Tool is not supported";
        return std::nullopt;
    }
    LabInput input;
    std::uint64_t method = 0u;
    Data::DataElement points;
    std::uint32_t pointCount = 0u;
    if (IsObjectWithCount(root, RootMemberCount) == false || IsText(root, "lengthUnit", LengthUnit) == false
        || TryReadInteger(root, "method", method) == false || TryReadInteger(root, "seed", input.m_Seed) == false
        || TryReadRegion(root, input.m_Region) == false || root.TryFind("points", points) == false
        || points.IsType(Data::DataType::Array) == false || points.TryGetCount(pointCount) == false)
    {
        outError = "Fields are missing, unknown or have a wrong type";
        return std::nullopt;
    }
    if (pointCount > LabSession::s_MaxPointCount)
    {
        outError = "Too many points";
        return std::nullopt;
    }
    input.m_Method = static_cast<LabGeometryMethod>(method);
    for (Data::DataElement element = points.GetFirstChild(); element.IsValid() == true; element = element.GetNextSibling())
    {
        LabPoint point;
        if (TryReadPoint(element, point) == false)
        {
            outError = "Point " + std::to_string(input.m_Points.size() + 1u) + " is broken";
            return std::nullopt;
        }
        input.m_Points.push_back(point);
    }
    // 値の範囲、IDの重複、領域外の点は、画面からの編集と同じ規則で検証します。
    if (LabSession::IsValidInput(input) == false)
    {
        outError = "Values are out of range or point IDs are duplicated";
        return std::nullopt;
    }
    return input;
}

bool IsValidLabFileName(std::string_view name)
{
    if (name.empty() == true || name.size() > MaxFileNameBytes || name.front() == ' ' || name.front() == '.'
        || name.back() == ' ' || name.back() == '.' || IsReservedDeviceName(name) == true)
    {
        return false;
    }
    constexpr std::string_view forbidden = "<>:\"/\\|?*";
    return std::none_of(name.begin(), name.end(), [forbidden](char character)
        {
            const auto value = static_cast<unsigned char>(character);
            return value < 0x20u || value == 0x7Fu || forbidden.find(character) != std::string_view::npos;
        });
}

std::filesystem::path MakeLabFilePath(const std::filesystem::path& directory, std::string_view name, std::string_view extension)
{
    // Windowsの既定の文字コードに変換されないように、UTF-8であることを型で示します。
    std::u8string fileName(name.begin(), name.end());
    fileName.append(extension.begin(), extension.end());
    return directory / std::filesystem::path(fileName);
}

LabFileSaveResult SaveLabTextFile(const std::filesystem::path& path, std::string_view text, bool canOverwrite, std::string& outError)
{
    std::error_code error;
    if (canOverwrite == false && std::filesystem::exists(path, error) == true)
    {
        outError = "File already exists";
        return LabFileSaveResult::AlreadyExists;
    }
    if (path.has_parent_path() == true)
    {
        std::filesystem::create_directories(path.parent_path(), error);
        if (error)
        {
            outError = "Folder could not be created";
            return LabFileSaveResult::Failed;
        }
    }
    std::filesystem::path temporaryPath = path;
    temporaryPath += ".tmp";
    {
        std::ofstream stream(temporaryPath, std::ios::binary | std::ios::trunc);
        stream.write(text.data(), static_cast<std::streamsize>(text.size()));
        stream.close();
        if (stream.fail() == true)
        {
            std::filesystem::remove(temporaryPath, error);
            outError = "File could not be written";
            return LabFileSaveResult::Failed;
        }
    }
    std::filesystem::rename(temporaryPath, path, error);
    if (error)
    {
        std::error_code removeError;
        std::filesystem::remove(temporaryPath, removeError);
        outError = "File could not be replaced";
        return LabFileSaveResult::Failed;
    }
    return LabFileSaveResult::Saved;
}

std::optional<std::string> LoadLabTextFile(const std::filesystem::path& path, std::string& outError)
{
    std::error_code error;
    if (std::filesystem::is_regular_file(path, error) == false)
    {
        outError = "File does not exist";
        return std::nullopt;
    }
    const std::uintmax_t size = std::filesystem::file_size(path, error);
    if (error || size > MaxLabSessionFileBytes)
    {
        outError = "File is too large";
        return std::nullopt;
    }
    std::string text(static_cast<std::size_t>(size), '\0');
    std::ifstream stream(path, std::ios::binary);
    stream.read(text.data(), static_cast<std::streamsize>(text.size()));
    if (stream.fail() == true)
    {
        outError = "File could not be read";
        return std::nullopt;
    }
    return text;
}

}
