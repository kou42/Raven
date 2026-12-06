#pragma once

#include <cstddef>
#include <optional>
#include <span>

namespace Raven::ph::numerical
{

// 固定 2:1 の一次元パッチが覆う半開区間。格子データや参照は保持しない。
class AMRPatch final
{
public:
    // coarse は領域全体、fine は被覆する粗セルの倍の長さ。領域は互いに重ならない。
    static std::optional<AMRPatch> Create(std::span<const double> coarse, std::span<const double> fine,
        std::size_t firstCoarseCell);

    std::size_t GetFirstCoarseCell() const;
    std::size_t GetPastCoarseCell() const;

private:
    AMRPatch(std::size_t first, std::size_t past);

    std::size_t m_FirstCoarseCell;
    std::size_t m_PastCoarseCell;
};

} // namespace Raven::ph::numerical
