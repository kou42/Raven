# Electromagnetism — 分野別保存則

状態: レビュー用理論仕様案（Phase 0）

共通規約: [Balance Law](../Fundamentals/BalanceLaw.md)、[Local Conservation](../Continuum/LocalConservation.md)。

## 電荷・場の収支
Maxwell の div D=ρ_free、curl H=J_free+∂tD から ∂tρ_free+div J_free=0。真空では u=(ε₀E²+B²/μ₀)/2、S=E×B/μ₀、∂tu+div S=−J·E。場の運動量密度 g=ε₀E×B、Maxwell 応力 T=ε₀(EEᵀ−E²I/2)+(BBᵀ−B²I/2)/μ₀。∂tg−div T=−(ρE+J×B)。場と物質を合わせて収支を評価する。角運動量密度 r×g。媒質では物質側の運動量・エネルギー定義との整合が必要。
## 制約と不変量
div B=0 は拘束。適合する離散 curl/div で伝播を検証する。理想 MHD の磁束凍結は完全導電等の仮定下。磁気ヘリシティ ∫A·B dV は適切な境界・ゲージ条件で保存。吸収境界では場エネルギー流出を計上する。
## Ravenと検証
ElectricCharge.h の ChargeCoulombs、YeeFDTD.h の周期エネルギー・発散診断を再利用候補。時間スタガードの離散エネルギーを連続式で置換しない。電荷保存型粒子 deposition、場運動量、吸収境界の収支は未確認。検証: 周期波、Gauss 拘束、境界 Poynting 流束、Joule 交換、電荷連続残差。
