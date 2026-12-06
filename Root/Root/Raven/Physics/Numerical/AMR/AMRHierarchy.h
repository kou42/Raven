#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace Raven::ph::numerical
{

struct AMRLevel1D
{
    std::size_t m_FirstParentCell = 0;
    std::vector<double> m_Values;
};

struct AMRLevelAdvance1D
{
    std::size_t m_Substeps = 0;
    // この階層の外側2面を横切る正軸方向の積分流束。最粗階層の物理端はゼロ。
    double m_LeftFlux = 0.0;
    double m_RightFlux = 0.0;
};

class AMRHierarchy1D
{
public:
    // 最粗階層から順にコピーする。各子パッチの左右には親の未被覆セルが1個以上必要。
    static std::optional<AMRHierarchy1D> Create(std::span<const AMRLevel1D> levels, double rootWidth);

    // 共通時刻で最細階層に子を追加する。指定は現在の最細階層内の粗セル範囲。
    bool RefineFinest(std::size_t firstParentCell, std::size_t parentCellCount);
    // 最細階層を親セル平均へ戻してから取り除く。
    bool CoarsenFinest();
    // 現在の最細パッチを移動・拡縮する。重なった細セルは移行する。
    bool RegridFinest(std::size_t firstParentCell, std::size_t parentCellCount);
    // 対象は最細階層、またはその親。しきい値はセル値の差を親セル幅で割った単位。
    bool RegridByGradient(std::size_t parentLevel, double refineThreshold, double coarsenThreshold);

    // 非所有参照。時間更新や階層の変更に成功した後は取り直す。
    std::span<const AMRLevel1D> GetLevels() const;
    double GetTime() const;
    // 閉領域の拡散。成功時に全階層を同時に公開する。失敗時は値と時刻を保持する。
    std::optional<std::vector<AMRLevelAdvance1D>> Advance(double diffusivity, double dt);

private:
    AMRHierarchy1D(std::span<const AMRLevel1D> levels, double rootWidth);

    std::vector<AMRLevel1D> m_Levels;
    double m_RootWidth;
    double m_Time = 0.0;
};

} // namespace Raven::ph::numerical
