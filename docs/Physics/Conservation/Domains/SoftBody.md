# SoftBody — 分野別保存則

状態: レビュー用理論仕様案（Phase 0）

共通規約: [Balance Law](../Fundamentals/BalanceLaw.md)、[Local Conservation](../Continuum/LocalConservation.md)。

## 粒子系と弾性
M=Σm_i、P=Σm_i v_i、L_O=Σ(x_i−O)×m_i v_i。弾性エネルギー U=∫W(F)dV₀、線形弾性では W=σ:ε/2（小ひずみ）。内部力が並進・回転不変なポテンシャルから導かれる場合、合力・合トルクはゼロ。固定粒子は外部拘束として反力を扱う。
## XPBD
制約 C(x)=0、compliance α、α̃=α/h²。Δλ=(-C−α̃λ)/(Σw_i|∇_i C|²+α̃)、Δx_i=w_i∇_i C Δλ。α>0 のスカラー制約の対応ポテンシャルは C²/(2α)。λ/h² は一般化制約力の近似であり、距離制約以外では単位が異なる。位置投影・速度再構成・減衰は厳密エネルギー保存を保証しない。
四面体符号付き体積 V=(x₁−x₀)·[(x₂−x₀)×(x₃−x₀)]/6。C=V−V₀。体積拘束は質量保存と別。反転や退化を別診断する。
## Ravenと検証
XPBDDistanceConstraint.h、XPBDVolumeConstraint.h に RestLength/RestVolume、Compliance、Lambda。Volume は符号付きで step 開始時に Lambda をリセットする仕様。Dihedral、衝突、自己衝突の仕事も監査対象。自由粒子系の P,L、伸縮振動、体積誤差、固定点反力、時間刻み収束を検証。
