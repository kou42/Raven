#include "Raven/Lab/IO/LabCsvWriter.h"

#include <charconv>
#include <system_error>

namespace Raven::lab
{

std::string FormatLabNumber(double value)
{
    char buffer[64]{};
    const std::to_chars_result result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    return result.ec == std::errc{} ? std::string(buffer, result.ptr) : std::string();
}

LabCsvWriter::LabCsvWriter(const std::vector<std::string>& columnNames)
    : m_ColumnCount(columnNames.size())
{
    Append(columnNames);
}

bool LabCsvWriter::AddRow(const std::vector<std::string>& cells)
{
    if (cells.size() != m_ColumnCount)
    {
        return false;
    }
    Append(cells);
    return true;
}

void LabCsvWriter::Append(const std::vector<std::string>& cells)
{
    for (std::size_t index = 0u; index < cells.size(); ++index)
    {
        if (index > 0u)
        {
            m_Text += ',';
        }
        const std::string& cell = cells[index];
        if (cell.find_first_of(",\"\r\n") == std::string::npos)
        {
            m_Text += cell;
            continue;
        }
        m_Text += '"';
        for (const char character : cell)
        {
            if (character == '"')
            {
                m_Text += '"';
            }
            m_Text += character;
        }
        m_Text += '"';
    }
    m_Text += "\r\n";
}

}
