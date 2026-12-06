#pragma once

#include <array>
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

using AMRIndex2D = std::array<std::size_t, 2>;

// 固定 2:1 の二次元パッチの半開矩形。格子への参照は保持しない。
class AMRPatch2D final
{
public:
    static std::optional<AMRPatch2D> Create(std::span<const double> coarse, AMRIndex2D coarseExtent,
        std::span<const double> fine, AMRIndex2D fineExtent, AMRIndex2D firstCoarseCell);

    AMRIndex2D GetPastCoarseCell() const;
    bool Contains(AMRIndex2D coarseCell) const;

private:
    AMRPatch2D(AMRIndex2D first, AMRIndex2D past);

    AMRIndex2D m_First;
    AMRIndex2D m_Past;
};

using AMRIndex3D = std::array<std::size_t, 3>;

// 固定 2:1 の三次元パッチの半開直方体。格子への参照は保持しない。
class AMRPatch3D final
{
public:
    static std::optional<AMRPatch3D> Create(std::span<const double> coarse, AMRIndex3D coarseExtent,
        std::span<const double> fine, AMRIndex3D fineExtent, AMRIndex3D firstCoarseCell);

    AMRIndex3D GetPastCoarseCell() const;
    bool Contains(AMRIndex3D coarseCell) const;

private:
    AMRPatch3D(AMRIndex3D first, AMRIndex3D past);

    AMRIndex3D m_First;
    AMRIndex3D m_Past;
};

} // namespace Raven::ph::numerical
