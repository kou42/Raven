#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace Raven::lab
{

// 倍精度の値を、読み戻すと完全に一致する最短の10進数にします。地域の設定には依存しません。
std::string FormatLabNumber(double value);

// RFC 4180に沿ったUTF-8のCSVを作ります。改行はCRLFです。
class LabCsvWriter final
{
public:
    explicit LabCsvWriter(const std::vector<std::string>& columnNames);

    // 列の数が見出しと違う行は追加せず、falseを返します。
    bool AddRow(const std::vector<std::string>& cells);
    const std::string& GetText() const { return m_Text; }

private:
    void Append(const std::vector<std::string>& cells);

    std::size_t m_ColumnCount = 0u;
    std::string m_Text;
};

}
