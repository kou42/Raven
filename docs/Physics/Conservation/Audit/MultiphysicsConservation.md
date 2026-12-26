# Multiphysics Conservation — Phase 1.9 既存実装監査

基準: bbede7ba06099e52384489994d792022f1a003d7。静的監査初稿。C++変更・ビルド・実行なし。
以下のソースパスは Root/Root/Raven/Physics/ 基準。

## Fluid–RigidBody
Coupling/FluidRigidBodyCoupling.cpp:150–332。Dynamicかつ正の逆質量のみ。粒子位置のみ補正後、normal/pressure/dragは粒子+J、剛体−J、buoyancyは逆方向。両側実適用時 ΔP=0。AddImpulseAtPoint は PhysicsWorldControl.cpp:60–90、適用条件と実際の受取量を診断する必要。粒子位置x_fと接触点x_cの差により ΔL_O=(x_f−x_c)×J、接線dragや浮力で残差候補。位置補正の軌道角運動量・エネルギー変化は別計測。反発・dragによる散逸の熱への自動転送は確認できず。Pressure/Buoyancyの仕事は内部エネルギー・重力収支と別途照合。

> 2026-12-27: ΔL_Oの残差と位置補正の寄与を剛体側で扱うようにした（[第8章](ConservationImplementationStatus.md#8-75の修正2026-12-27)）。

Tests/FluidRigidBodyCouplingSelfTests.cpp:38–191 にnormal/drag/pressure/buoyancyの線形運動量assert、偏心角速度、排除質量のassertあり。全体系角運動量・エネルギーの網羅テスト未確認。FluidCouplingMeasurementSelfTests.cpp:98–133 は固定step数、経過時間、scalar impulseを確認。PhysicsSimulationWorld.h:238–247 のscalar magnitudeはベクトル収支に代用不可。
FluidStaticColliderCoupling.cpp:40–150 はstatic sphere/box/SDFで粒子のみ補正・反発。境界を外部reservoirとし反作用を計上。static経路はkinematicを除外、dynamic経路もdynamic限定、別kinematic経路未確認。

## SoftBody–RigidBody
SoftBody/SoftBodySolver.cpp:514,781–795: XPBD Δx=w grad C Δλ、速度再構築から可動粒子Δp=grad C Δλ/h。反作用と接触点合計を蓄積しstep毎reset。PhysicsSimulationWorld.cpp:764–797 はw=0/1でworld変換、scale/clamp、平均接触点、AddImpulseAtPoint。scale/clamp/skipの差を非保存補正として記録。Transform scaleと物理単位を検証。一般に Σr×J≠平均r×ΣJ。現在の球法線は球中心に対し放射方向なので各トルクはゼロ、平均化が偽トルクを生成し得る（一般的な純偶力の消失例は現行球法線の直接証拠ではない）。独立した線形・角Impulse集計を候補とする。Tests/PhysicsSimulationWorldSelfTests.cpp:302–342 はscale=.5、clamp=.25と軸上角速度ゼロを検証。全体系P/L/Eは未確認。

> 2026-12-27: 平均接触点をやめ、線形と角の力積を別々に集計して剛体へ渡すようにした（[第8章](ConservationImplementationStatus.md#8-75の修正2026-12-27)）。

## EM–Thermal / Fluid–Thermal
Coupling/GridThermalCoupling.cpp:26–46 はJouleHeatをTransferGridDensityで転送、成功時generation更新。Q_J=Σ_j q_j V_j Δt、q=J·E [W/m³]。被覆外power、source側電源仕事/電磁場エネルギー減少、時間積分を別計上。定常potential結果の再利用は継続電源として扱い、同じgenerationでも別時間区間の加熱は正当。電磁側から熱量を差し引く閉鎖エネルギー連成は未確認。
同:88–218 は成功tick以下を拒否、CPU field/GPU completed velocityを固定、面速度評価/平均、温度と燃料のコピーで全substep成功後publish、温度/Joule/velocity generationとworld stamp記録。失敗時熱時計は進まないがworld tickは進む。欠落区間の再試行/skip/外部供給を明示、同じgenerationを重複と誤判定しない。GPU generationと物理時刻の一致は未保証。SampleBuoyancyAcceleration:223–248 は−β(T−Tref)g、加速度の提供であり双方向仕事収支ではない。熱移流と流体の機械仕事を区別。燃焼はfuel減少×heat per mass、化学エネルギーとの二重計上防止。

## Rigid–Thermal / Grid–ThermalBody
Thermal/ThermalSystem.cpp:42–130,134–189 はECSから熱接触再構築、明示接触優先で自動接触重複防止、manifold点数×代表面積、環境温度fieldを評価。ThermalWorld.cpp:282–370 は接触熱を集計しApplyHeat、環境対流・放射はreservoir。格子温度を環境として参照する際に格子へ逆熱量を返す経路は今回未確認。接触伝導と摩擦/非弾性衝突発熱を区別。熱Bodyと格子が同じ物質を表す場合はエネルギー重複集計を避ける。

## Astro / EM–Rigid
PhysicsSimulationWorld.cpp:443–525 はAstro重力、外部E/B、Coulombを同じRigid force accumulatorへ加算しRigid→Fluid→Soft→Thermal順。Astro/AstroWorld.cpp:29–250 は現在snapshot診断、multi-rate force cache、受力条件、double→scene変換。Astroのbody運動エネルギーはRigidと同じ自由度なので二重計上禁止。Electromagnetism/ElectromagneticSystem.cpp:107–305 はqE,q(v×B),Coulombをforceへ。外部場はreservoir、磁気力の連続仕事ゼロと離散積分誤差を区別。場への反作用/field momentumの閉鎖連成は未確認。PhysicsSimulationWorld.cpp:630–665 は天体dipole位置・回転同期、source消滅時momentゼロ、scale除外。同期は反作用の保証ではない。

## 時刻と収支設計
PhysicsSimulationWorld.cpp:443–525 は初期transform失敗で全体停止、tick/timeを先に進め、後段transform失敗はcounterのみ、熱失敗も全world rollbackなし。Fluid/Soft反作用は同step速度へ、次Rigid積分で使用。StepSimulationとSynchronizeOutputsを区別。FluidWorld:264,380–393 は粒子配列重複適用防止と固定step測定。ExchangeLedger案: exchange ID, source/target system ID, tick, interval, stage, frame/origin, quantity/unit, requested/applied source/target, external reservoir, correction reason, validity, generation。実状態差と照合し R_pair=ΔQ_A+ΔQ_B−外部供給、全体R=after−before−in+out−source。エネルギーは仕事・熱・内部貯蔵を区別。内部交換を全体sourceに二重加算しない。失敗・未適用・未知はゼロと区別。既存Coupling/Worldを維持しCollectorとLedgerを追加候補とする。

## Codex検証候補
MPX01 normal/drag/pressure/buoyancy Pベクトル、02 偏心/接線/位置補正L、03 静的境界reservoir、04 soft反作用scale/clamp/skip、05 sphere平均点偽トルクと座標scale、06 Joule被覆・power×dt、07 熱substep失敗と再試行・世代、08 熱接触重複と格子/Body逆熱量、09 機械散逸/熱/化学収支、10 Astro/EM外部場と二重計上、11 fixed-step catch-up/同期/欠落、12 全体P/L/E ledger残差。既存テストを再利用しbaseline→診断→必要修正の順。未確認は未実装断定ではない。次工程 Phase 1.10 Gap Analysis。
