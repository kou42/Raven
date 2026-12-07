# Fluid — 分野別保存則

状態: レビュー用理論仕様案（Phase 0）

共通規約: [Balance Law](../Fundamentals/BalanceLaw.md)、[Local Conservation](../Continuum/LocalConservation.md)。

## 連続体
∂tρ+div(ρv)=0、∂t(ρv)+div(ρv⊗v+pI−τ)=ρb。非圧縮条件 div v=0 は拘束。固定密度・物質領域なら体積保存。全エネルギーは運動・内部・必要な位置エネルギーを含む。粘性散逸は内部エネルギーへ変換される。
## 条件付き不変量
Kelvin 循環 Γ=∮v·dl は非粘性・barotropic・保存体積力の物質閉曲線で一定。渦度 ω=curl v は一般に保存されず、非圧縮3D Euler では Dω/Dt=(ω·∇)v。ヘリシティ ∫v·ω dV は滑らかな理想流体と適切な境界（周期等）で保存。2D 非圧縮 Euler のエンストロフィー ∫ω²/2 dA は適切な境界で保存。Ertel 渦位 (ω_absolute·∇θ)/ρ は非粘性・断熱等の仮定下で物質保存。
## 離散化とRaven
粒子質量 Σm_i と格子質量 Σρ_iV_i を区別。SPH の対称対力は P 保存に寄与し、中心力なら L も保存。PBF の位置補正は別検証。FluidParticle.h は Mass/Density/Velocity を保持。GridTransport は閉鎖面の逆符号配分、AMRFluxRegister は粗細補正。圧力投影、粒子格子転送、境界反力の保存性は未監査。検証: 閉鎖輸送、二粒子対力、非圧縮体積、周期渦、連成力積。
