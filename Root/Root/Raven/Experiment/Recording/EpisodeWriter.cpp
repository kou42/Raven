#include "Raven/Experiment/Recording/EpisodeWriter.h"
#include "Raven/Experiment/Recording/EpisodeReader.h"

#include "Raven/Data/Formats/Json/JsonWriter.h"

#include <charconv>
#include <limits>

namespace Raven::experiment::detail
{
namespace
{
// 範囲のない観測はnullで表す。キーの構成は範囲がある場合と変えない。
void WriteLimit(Data::JsonWriter& writer, bool isBounded, double value)
{
    if (isBounded)
    {
        writer.WriteFloat64(value);
    }
    else
    {
        writer.WriteNull();
    }
}

template<class TSpec>
void WriteSpecs(Data::JsonWriter& writer, std::string_view key, const std::vector<TSpec>& specs)
{
    writer.WriteKey(key);
    writer.BeginArray();
    for (const auto& spec : specs)
    {
        writer.BeginObject();
        writer.WriteKey("name");
        writer.WriteString(spec.m_Name);
        writer.WriteKey("unit");
        writer.WriteString(spec.m_Unit);
        writer.WriteKey("frame");
        writer.WriteString(spec.m_Frame);
        writer.WriteKey("dtype");
        writer.WriteString("float64");
        writer.WriteKey("dimension");
        writer.WriteUInt64(spec.m_Dimension);
        writer.WriteKey("min");
        WriteLimit(writer, spec.m_IsBounded, spec.m_Minimum);
        writer.WriteKey("max");
        WriteLimit(writer, spec.m_IsBounded, spec.m_Maximum);
        writer.EndObject();
    }
    writer.EndArray();
}

void WriteValues(Data::JsonWriter& writer, std::string_view key, const std::vector<double>& values)
{
    writer.WriteKey(key);
    writer.BeginArray();
    for (const double value : values)
    {
        writer.WriteFloat64(value);
    }
    writer.EndArray();
}

ExperimentStatus Finish(Data::JsonWriter& writer, std::string& output)
{
    // JsonWriterは最初の失敗を保持する。完成した行だけをファイルに渡す。
    if (writer.EndObject() && writer.Finish(output))
    {
        return output.size() <= MaxLineBytes ? ExperimentStatus::Success : ExperimentStatus::LimitReached;
    }
    return writer.GetError().Code == Data::DataErrorCode::LimitExceeded
        ? ExperimentStatus::LimitReached : ExperimentStatus::InvalidInput;
}

void CsvText(std::string& csv, std::string_view value, bool isIdentifier)
{
    csv += '"';
    const auto first = value.find_first_not_of(" \t\r\n");
    // 引用符だけでは表計算の式評価を防げない。IDは先頭ゼロや日付への自動変換も抑止する。
    if (isIdentifier || (first != std::string_view::npos && std::string_view("=+-@").find(value[first]) != std::string_view::npos)
        || value.starts_with('\t') || value.starts_with('\r') || value.starts_with('\n'))
    {
        csv += '\'';
    }
    for (const char character : value)
    {
        if (character == '"')
        {
            csv += '"';
        }
        csv += character;
    }
    csv += '"';
}

void CsvNumber(std::string& csv, double value)
{
    char buffer[64];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value,
        std::chars_format::general, std::numeric_limits<double>::max_digits10);
    csv.append(buffer, result.ptr);
}

template<class TSpec>
void CsvHeaders(std::string& csv, std::string_view kind, const std::vector<TSpec>& specs)
{
    for (const auto& spec : specs)
    {
        for (std::uint32_t index = 0; index < spec.m_Dimension; ++index)
        {
            csv += ',';
            CsvText(csv, std::string(kind) + "." + spec.m_Name + "[" + std::to_string(index)
                + "] (" + spec.m_Unit + ", " + spec.m_Frame + ")", false);
        }
    }
}
}

ExperimentStatus EncodeFailure(const EpisodeFailure& failure, std::string& output)
{
    Data::JsonWriter writer;
    writer.BeginObject();
    writer.WriteKey("version");
    writer.WriteUInt64(ExperimentSchema::s_Version);
    writer.WriteKey("nextIndex");
    writer.WriteUInt64(failure.m_NextIndex);
    writer.WriteKey("status");
    writer.WriteUInt64(static_cast<std::uint64_t>(failure.m_Status));
    return Finish(writer, output);
}

ExperimentStatus EncodeManifest(const RunManifest& manifest, std::string& output)
{
    Data::DataWriteLimits limits;
    limits.MaxOutputBytes = MaxLineBytes;
    Data::JsonWriter writer(limits);
    writer.BeginObject();
    writer.WriteKey("version");
    writer.WriteUInt64(manifest.m_Schema.m_Version);
    writer.WriteKey("run");
    writer.WriteString(manifest.m_RunId.m_Value);
    writer.WriteKey("environment");
    writer.WriteString(manifest.m_Environment);
    writer.WriteKey("randomEngine");
    writer.WriteString(manifest.m_RandomEngine);
    writer.WriteKey("seed");
    writer.WriteUInt64(manifest.m_Seed);
    writer.WriteKey("fixedDeltaSeconds");
    writer.WriteFloat64(manifest.m_FixedDeltaSeconds);
    writer.WriteKey("maxSteps");
    writer.WriteUInt64(manifest.m_MaxSteps);
    writer.WriteKey("maxEpisodeBytes");
    writer.WriteUInt64(manifest.m_MaxEpisodeBytes);
    WriteSpecs(writer, "features", manifest.m_Schema.m_Features);
    WriteSpecs(writer, "actions", manifest.m_Schema.m_Actions);
    if (manifest.m_ReplayIdentity)
    {
        const auto& identity = *manifest.m_ReplayIdentity;
        writer.WriteKey("identity");
        writer.BeginObject();
        writer.WriteKey("implementation");
        writer.WriteString(identity.m_Implementation);
        writer.WriteKey("asset");
        writer.WriteString(identity.m_Asset);
        writer.WriteKey("model");
        writer.WriteString(identity.m_Model);
        writer.WriteKey("execution");
        writer.WriteString(identity.m_Execution);
        writer.EndObject();
    }
    if (manifest.m_ReplayReport)
    {
        const auto& report = *manifest.m_ReplayReport;
        writer.WriteKey("replayReport");
        writer.BeginObject();
        writer.WriteKey("run");
        writer.WriteString(report.m_SourceRun.m_Value);
        writer.WriteKey("episode");
        writer.WriteString(report.m_SourceEpisode.m_Value);
        writer.WriteKey("status");
        writer.WriteUInt64(static_cast<std::uint64_t>(report.m_Status));
        writer.WriteKey("steps");
        writer.WriteUInt64(report.m_ComparedSteps);
        writer.WriteKey("tick");
        writer.WriteUInt64(report.m_FirstMismatchTick);
        writer.WriteKey("field");
        writer.WriteString(report.m_FirstMismatchField);
        writer.WriteKey("maxError");
        writer.WriteFloat64(report.m_MaxAbsoluteError);
        writer.WriteKey("absolute");
        writer.WriteFloat64(report.m_Tolerance.m_Absolute);
        writer.WriteKey("relative");
        writer.WriteFloat64(report.m_Tolerance.m_Relative);
        writer.WriteKey("scale");
        writer.WriteFloat64(report.m_Tolerance.m_Scale);
        writer.WriteKey("bitwise");
        writer.WriteBool(report.m_Tolerance.m_Bitwise);
        writer.EndObject();
    }
    return Finish(writer, output);
}

ExperimentStatus EncodeRecord(const EpisodeRecord& record, std::string& output)
{
    Data::JsonWriter writer;
    writer.BeginObject();
    writer.WriteKey("version");
    writer.WriteUInt64(ExperimentSchema::s_Version);
    writer.WriteKey("run");
    writer.WriteString(record.m_RunId.m_Value);
    writer.WriteKey("episode");
    writer.WriteString(record.m_EpisodeId.m_Value);
    writer.WriteKey("branch");
    writer.WriteString(record.m_BranchId.m_Value);
    writer.WriteKey("parent");
    if (record.m_Parent)
    {
        writer.BeginObject();
        writer.WriteKey("episode");
        writer.WriteString(record.m_Parent->m_EpisodeId.m_Value);
        writer.WriteKey("branch");
        writer.WriteString(record.m_Parent->m_BranchId.m_Value);
        writer.WriteKey("index");
        writer.WriteUInt64(record.m_Parent->m_Index);
        writer.EndObject();
    }
    else
    {
        writer.WriteNull();
    }
    writer.WriteKey("index");
    writer.WriteUInt64(record.m_Index);
    writer.WriteKey("decisionTick");
    writer.WriteUInt64(record.m_Result.m_DecisionTick);
    writer.WriteKey("physicsTick");
    writer.WriteUInt64(record.m_Result.m_PhysicsTick);
    writer.WriteKey("reward");
    writer.WriteFloat64(record.m_Result.m_Reward);
    writer.WriteKey("terminal");
    writer.WriteBool(record.m_Result.m_Terminal);
    writer.WriteKey("truncated");
    writer.WriteBool(record.m_Result.m_Truncated);
    WriteValues(writer, "action", record.m_Action.m_Values);
    WriteValues(writer, "observation", record.m_Result.m_Observation.m_Values);
    writer.WriteKey("missing");
    writer.BeginArray();
    for (const bool isMissing : record.m_Result.m_Observation.m_Missing)
    {
        writer.WriteBool(isMissing);
    }
    writer.EndArray();
    if (record.m_Replay)
    {
        const auto& replay = *record.m_Replay;
        writer.WriteKey("replay");
        writer.BeginObject();
        writer.WriteKey("version");
        writer.WriteUInt64(1);
        writer.WriteKey("seed");
        writer.WriteUInt64(replay.m_Seed);
        writer.WriteKey("stateSummary");
        writer.WriteUInt64(replay.m_StateSummary);
        writer.WriteKey("status");
        writer.WriteUInt64(static_cast<std::uint64_t>(record.m_Result.m_Status));
        WriteValues(writer, "before", replay.m_Before.m_Values);
        WriteValues(writer, "requested", replay.m_RequestedAction.m_Values);
        writer.EndObject();
    }
    return Finish(writer, output);
}

ExperimentStatus EncodeCsv(const RunManifest& manifest, const Episode& episode, std::string& output)
{
    std::string csv = "run,episode,branch,index,decisionTick,physicsTick,reward,terminal,truncated";
    CsvHeaders(csv, "action", manifest.m_Schema.m_Actions);
    CsvHeaders(csv, "observation", manifest.m_Schema.m_Features);
    csv += "\r\n";
    for (const auto& record : episode)
    {
        const auto& result = record.m_Result;
        CsvText(csv, record.m_RunId.m_Value, true);
        csv += ',';
        CsvText(csv, record.m_EpisodeId.m_Value, true);
        csv += ',';
        CsvText(csv, record.m_BranchId.m_Value, true);
        csv += ',' + std::to_string(record.m_Index);
        csv += ',' + std::to_string(result.m_DecisionTick);
        csv += ',' + std::to_string(result.m_PhysicsTick);
        csv += ',';
        CsvNumber(csv, result.m_Reward);
        csv += result.m_Terminal ? ",1" : ",0";
        csv += result.m_Truncated ? ",1" : ",0";
        for (const auto& values : {&record.m_Action.m_Values, &result.m_Observation.m_Values})
        {
            for (const double value : *values)
            {
                csv += ',';
                CsvNumber(csv, value);
            }
        }
        csv += "\r\n";
        if (csv.size() > RunManifest::s_MaxEpisodeBytes)
        {
            return ExperimentStatus::LimitReached;
        }
    }
    output.swap(csv);
    return ExperimentStatus::Success;
}
}
