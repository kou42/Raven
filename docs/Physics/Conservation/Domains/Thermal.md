# Thermal — 分野別保存則

状態: レビュー用理論仕様案（Phase 0）

共通規約: [Balance Law](../Fundamentals/BalanceLaw.md)、[Local Conservation](../Continuum/LocalConservation.md)。

## 第一・第二法則
閉鎖系 ΔE=Q_in−W_out。内部エネルギー U と温度 T は別量。静止・一定容積熱容量 C_v のモデルで U−U_ref=∫C_v(T−T_ref)dV。熱流束 q=−k∇T、C_v∂tT=div(k∇T)+r。断熱境界 q·n=0、熱源なしなら U 一定。固定温度境界は熱交換を許す。
局所平衡の熱伝導では entropy production q·∇(1/T)=k|∇T|²/T²≥0。孤立系 dS/dt≥0、孤立系で内部エントロピー生成がゼロなら等号。閉鎖系の可逆断熱過程も等エントロピー。温度の単純合計は一般に保存量でない。
## 化学・連成
化学種収支 ∂tρ_k+div(ρ_k v+j_k)=s_k。質量保存反応では Σs_k=0、元素量も保存。燃焼熱は化学エネルギーからの変換。Joule 熱 J·E は適切な導電モデルで場から物質への仕事。潜熱や可変熱容量は温度だけでなく内部エネルギー/enthalpy のモデルが必要。
## Ravenと検証
GridTemperatureField.cpp の GetTotalEnergy は ΣT×セル熱容量。GridThermalCoupling の tick/generation は同期に利用候補。燃焼・境界熱・Joule 入力の実収支は未監査。検証: 断熱拡散、既知熱源、境界流束、燃焼化学エネルギー、正温度でのエントロピー増加。
