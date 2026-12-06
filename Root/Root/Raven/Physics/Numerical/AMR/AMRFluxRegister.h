#pragma once

#include <cstddef>
#include <map>
#include <span>

namespace Raven::ph::numerical
{

enum class AMRInterfaceSide { Lower, Upper };

// 粗細界面の流束差を、補正先の粗セル番号ごとに蓄積する。
class AMRFluxRegister
{
public:
    // side は細パッチの面。両流束は同じ単位の正軸方向積分値。
    bool Accumulate(std::size_t coarseCell, AMRInterfaceSide side, double fineFlux, double coarseFlux = 0.0);

    // 積分値を粗セル体積で割って加算する。体積で正規化済みなら単位体積を渡す。
    // 成功時だけ蓄積を消費する。失敗時は粗セルと蓄積を保持する。
    bool Reflux(std::span<double> coarse, double coarseVolume);

private:
    std::map<std::size_t, double> m_Corrections;
};

} // namespace Raven::ph::numerical
