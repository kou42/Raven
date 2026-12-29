#include "Raven/Core/Jobs/Graph/JobGraphProfile.h"

#include <string_view>

namespace Raven
{

namespace
{
std::string_view GetStatusName(JobGraphNodeStatus status)
{
    switch (status)
    {
    case JobGraphNodeStatus::Completed:
        return "Completed";
    case JobGraphNodeStatus::Failed:
        return "Failed";
    case JobGraphNodeStatus::Skipped:
        return "Skipped";
    }
    return "Unknown";
}

std::string_view GetStatusColor(JobGraphNodeStatus status)
{
    switch (status)
    {
    case JobGraphNodeStatus::Completed:
        return "palegreen";
    case JobGraphNodeStatus::Failed:
        return "salmon";
    case JobGraphNodeStatus::Skipped:
        return "lightgray";
    }
    return "white";
}

void AppendJsonString(std::string& output, std::string_view text)
{
    constexpr std::string_view digits = "0123456789abcdef";
    output += '"';
    for (const char character : text)
    {
        const auto value = static_cast<unsigned char>(character);
        if (character == '"' || character == '\\')
        {
            output += '\\';
            output += character;
        }
        else if (value < 0x20u)
        {
            output += "\\u00";
            output += digits[value >> 4u];
            output += digits[value & 0x0fu];
        }
        else
        {
            output += character;
        }
    }
    output += '"';
}

void AppendDotText(std::string& output, std::string_view text)
{
    for (const char character : text)
    {
        if (character == '"' || character == '\\')
        {
            output += '\\';
            output += character;
        }
        else if (static_cast<unsigned char>(character) < 0x20u)
        {
            // DOTには制御文字の共通表記がないため、空白に置き換えて1行を保つ。
            output += ' ';
        }
        else
        {
            output += character;
        }
    }
}

void AppendJsonTime(std::string& output, std::string_view name, std::chrono::nanoseconds value)
{
    output += ",\"";
    output += name;
    output += "\":";
    output += std::to_string(value.count());
}
}

std::chrono::nanoseconds JobGraphNodeProfile::GetDependencyWait() const noexcept
{
    return m_ReadyAt;
}

std::chrono::nanoseconds JobGraphNodeProfile::GetQueueWait() const noexcept
{
    return m_StartedAt - m_ReadyAt;
}

std::chrono::nanoseconds JobGraphNodeProfile::GetExecutionTime() const noexcept
{
    return m_FinishedAt - m_StartedAt;
}

std::chrono::nanoseconds JobGraphProfile::GetTotalExecutionTime() const noexcept
{
    std::chrono::nanoseconds total{};
    for (const auto& node : m_Nodes)
    {
        total += node.GetExecutionTime();
    }
    return total;
}

double JobGraphProfile::GetWorkerUtilization() const noexcept
{
    const double available = static_cast<double>(m_Makespan.count()) * static_cast<double>(m_WorkerCount);
    if (available <= 0.0)
    {
        return 0.0;
    }
    return static_cast<double>(GetTotalExecutionTime().count()) / available;
}

std::string ToDot(const JobGraphProfile& profile)
{
    std::string output = "digraph JobGraph {\n  node [shape=box, style=filled];\n";
    for (std::size_t index = 0; index < profile.m_Nodes.size(); ++index)
    {
        const auto& node = profile.m_Nodes[index];
        output += "  n" + std::to_string(index) + " [label=\"";
        AppendDotText(output, node.m_Name);
        output += "\\n";
        output += GetStatusName(node.m_Status);
        if (node.m_WorkerIndex.has_value() == true)
        {
            output += "\\nworker " + std::to_string(*node.m_WorkerIndex);
            output += "\\nqueue " + std::to_string(node.GetQueueWait().count()) + " ns";
            output += "\\nrun " + std::to_string(node.GetExecutionTime().count()) + " ns";
        }
        output += "\", fillcolor=";
        output += GetStatusColor(node.m_Status);
        output += "];\n";
    }
    for (std::size_t index = 0; index < profile.m_Nodes.size(); ++index)
    {
        for (const auto successor : profile.m_Nodes[index].m_Successors)
        {
            output += "  n" + std::to_string(index) + " -> n" + std::to_string(successor) + ";\n";
        }
    }
    output += "}\n";
    return output;
}

std::string ToJson(const JobGraphProfile& profile)
{
    std::string output = "{\"runId\":" + std::to_string(profile.m_RunId);
    output += ",\"nodeCount\":" + std::to_string(profile.m_Nodes.size());
    output += ",\"arcCount\":" + std::to_string(profile.m_ArcCount);
    output += ",\"workerCount\":" + std::to_string(profile.m_WorkerCount);
    AppendJsonTime(output, "compileNs", profile.m_CompileTime);
    AppendJsonTime(output, "prepareNs", profile.m_PrepareTime);
    AppendJsonTime(output, "makespanNs", profile.m_Makespan);
    output += ",\"nodes\":[";
    for (std::size_t index = 0; index < profile.m_Nodes.size(); ++index)
    {
        const auto& node = profile.m_Nodes[index];
        if (index != 0)
        {
            output += ',';
        }
        output += "{\"index\":" + std::to_string(index) + ",\"name\":";
        AppendJsonString(output, node.m_Name);
        output += ",\"status\":\"";
        output += GetStatusName(node.m_Status);
        output += "\",\"worker\":";
        output += node.m_WorkerIndex.has_value() ? std::to_string(*node.m_WorkerIndex) : std::string("null");
        AppendJsonTime(output, "readyNs", node.m_ReadyAt);
        AppendJsonTime(output, "startedNs", node.m_StartedAt);
        AppendJsonTime(output, "finishedNs", node.m_FinishedAt);
        output += ",\"successors\":[";
        for (std::size_t edge = 0; edge < node.m_Successors.size(); ++edge)
        {
            if (edge != 0)
            {
                output += ',';
            }
            output += std::to_string(node.m_Successors[edge]);
        }
        output += "]}";
    }
    output += "]}";
    return output;
}

} // namespace Raven
