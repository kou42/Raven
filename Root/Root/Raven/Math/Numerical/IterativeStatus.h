#pragma once
namespace Raven::math
{
// Stage 6 の反復ソルバー（非線形方程式・最適化・ODE）が共通で返す終了理由です。
// 反復アルゴリズムは「収束したか」だけでなく「なぜ止まったか」を呼び出し側が判別できるようにします。
enum class IterativeStatus
{
    // 指定した許容誤差を満たして終了しました。
    Converged,
    // 最大反復数（または最大ステップ数）に達しました。最後の反復値は結果に格納されています。
    MaxIterations,
    // Jacobian・Hessian・KKT 行列などの線形系が数値的に特異で、更新方向を求められませんでした。
    SingularMatrix,
    // 直線探索が十分減少条件を満たす刻みを見つけられませんでした。
    LineSearchFailed,
    // 関数値・勾配・状態に NaN / ∞ が現れました。
    NonFinite,
    // 許容誤差・区間・刻み幅などの引数が契約を満たしていません。
    InvalidArgument,
    // 適応刻みで刻み幅が下限を下回りました。
    StepSizeUnderflow,
};
}
