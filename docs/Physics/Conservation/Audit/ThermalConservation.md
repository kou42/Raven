# Thermal Conservation — Phase 1.5 既存実装監査

状態: 静的監査初稿（実行検証未実施）
基準コミット: 77ca76274700d9ead30b05490dc025c51298e854

## 証拠
structure.txt、Root/Root/Raven/Physics/ 以下を確認。
- Thermal/ThermalBody.h:19–123: 質量、比熱、相率、顕熱・潜熱更新。
- Thermal/ThermalWorld.cpp:152–370: 伝導、対流、放射、substep、熱量蓄積。
- Thermal/ThermalSystem.cpp:76–188: ECS環境・機械接触から熱接触を生成。
- Thermal/GridTemperatureField.cpp:21–233: AMR、格子熱容量、保存輸送、発熱、燃焼。
- Coupling/GridThermalCoupling.cpp:26–254: Joule転送、速度入力、燃焼、tick単位の公開。
- Tests/ThermalWorldSelfTests.cpp:26–110,192–243,419–804: 伝導保存、相転移、格子熱収支、転送、失敗時rollback、燃焼のテスト。

## 集中熱容量
C=mc、ΔU=Q、ΔT=Q/C（定比熱・相変化なし）。相転移有効時の基準エネルギー候補: 固相 U=mc_s T、融点 U=mc_s T_m+mfL、液相 U=mc_s T_m+mL+mc_l(T−T_m)。相転移無効時は固相比熱モデルを使用。0 K基準は形式的な定比熱モデルであり第三法則の物理モデルではない。相状態の整合性を検証し、GetInternalEnergy等の集計候補を設計する。現在相のC*Tでは潜熱と基準差が欠落する。ApplyHeatの0 K clamp、無効液相比熱、相状態不整合、丸めによる未適用熱を残差として扱う。
伝導 Q=G(T_B−T_A)dt をA/Bに反対符号で蓄積。同一substep開始温度を使用。相転移なしの平衡温度=(C_A T_A+C_B T_B)/(C_A+C_B)。相転移中はエネルギー基準で平衡を求める。substepは開始時のCと総G、放射接線Gから決定し上限あり。相変化、放射非線形、複数接触、上限到達時の安定性を追加検証。
対流 Q=hA(T_env−T)dt、放射 Q=εσA(T_env^4−T^4)dt。環境は無限reservoirとしてBody側のみ更新。実際にclampされた熱量を境界収支へ記録する。

## 格子
C_cell=V c_vol、U=Σ C_cell T。GetTotalEnergy実装済み。定数体積熱容量でComputeClosedGridTransportを利用、共有面の移流・拡散を相殺、外境界は閉鎖。熱伝導率k、拡散率α=k/c_vol。AMR 1D熱伝導もαで既存階層を利用。異種熱容量や可変密度では温度ではなくエネルギー密度の保存形が必要。速度場の非圧縮性は別条件。熱源r [W/m³] と粒子P [W] の投入は dt ΣrV+dt ΣP_in。領域外粒子は投入されない。非負熱源のみ、冷却源は別設計。微小負温度丸めclampの寄与も計測。失敗時温度は公開しない。

## 燃焼・Joule・連成
燃料密度f、消費量Δf=min(f,rate*dt)（着火温度以上）、r=Δf H/dt。固定格子では U_chem=ΣfHV と U_thermal の和が反応で保存されるモデル。燃料移流、生成物、酸化剤、元素質量、反応エントロピーは確認したモデルにない。JouleHeatを重なり体積で転送、全被覆なら積分電力一致、部分被覆なら未転送電力を別収支。電源仕事・電磁側のエネルギー減少を別途集計。CPU速度またはGPU完了速度を面へ変換、世代を記録。温度・燃料は全substep成功時のみ公開、成功tick重複を拒否。速度世代の鮮度と時間積分の整合を監査する。
格子温度を環境FieldとしてBody対流に使う経路はBody側の熱量更新のみ確認。有限格子とBodyを一つの閉系とする場合、格子側に逆熱量が必要。無限reservoirとして扱う場合は外部収支。熱浮力 a=−β(T−T_ref)g は力学仕事の収支を別途計測し、熱エネルギーから自動的に差し引くと仮定しない。

## エントロピー
閉系の第二法則 ΔS≥0。定比熱・正温度で ΔS=mc ln(T2/T1)、可逆融解 ΔS=mL/T_m。伝導の生成率 G(T_B−T_A)(1/T_A−1/T_B)≥0。連続体 k|grad T|²/T²。開系では境界熱/物質のエントロピー流を区別。0 Kに対して対数式を評価しない。現行の統合エントロピー診断は今回未確認。

## Codex向け検証候補
TH01 顕熱収支、TH02 潜熱含む往復相転移、TH03 0 K clamp/無効相状態、TH04 閉鎖多体伝導、TH05 substep上限・相変化・放射、TH06 対流/放射reservoir収支、TH07 格子熱伝導/移流、TH08 熱源/領域外粒子、TH09 AMR熱収支、TH10 Joule全/部分被覆、TH11 燃料化学エネルギー、TH12 rollback/重複tick/世代、TH13 格子–Body逆熱量、TH14 熱浮力仕事、TH15 エントロピー非減少。既存テストを再利用し独立集計と絶対/相対許容誤差を設定。実行合格は未確認。
C++変更なし。次工程: Electromagnetic Conservation。
