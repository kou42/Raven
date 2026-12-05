#pragma once

namespace Raven::ph::numerical
{

// 固定 Sparse 参照経路で、非アクティブなタイルと領域外の面を埋める背景値。
// 物理モデルが選択する Dirichlet 境界値とは独立した設定。
struct ZeroSparseTileBackground
{
    static constexpr double s_Value = 0.0;
};

} // namespace Raven::ph::numerical
