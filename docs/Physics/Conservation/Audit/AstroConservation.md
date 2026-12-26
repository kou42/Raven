# Astro Conservation — Phase 1.7 既存実装監査

状態: 静的監査初稿（実行検証未実施）
基準コミット: 21817642f64d22d18af028174849b87ff7128068

## 根拠
structure.txt、Root/Root/Raven/Physics/Astro/ の CelestialBody.h、Gravity/GravitySolver.h、Gravity/DirectGravitySolver.cpp、Gravity/BarnesHutGravitySolver.cpp、OrbitalDiagnostics.cpp、AstroWorld.h、AstroWorld.cpp、Spatial/AstroOctree.cpp、Tests/AstroWorldSelfTests.cpp:282–387,464–565、Tests/AstroGravityBenchmark.cpp を確認。PhysicsWorld.cpp:346–394,1254–1264、PhysicsSimulationWorld.cpp:481 の積分・連成経路も確認。

## 重力・保存量
Directは各pair一回、同一力を反対符号で加算。Generate/Receive独立、Dynamicかつ正InverseMassのみfeedback。孤立双方向系と固定源/probeを区別し、外部反力を記録。質量正本はRigidBody。OrbitalDiagnosticsはK=Σmv²/2、U=−Σ_{i<j}Gmimj/max(r,a)、P=Σmv、L=Σx×mv（原点基準、自転なし）。全正有限質量pairを集計しGenerate/Receiveを考慮しない。非有限位置速度、無効質量skip、同一点、診断scopeを検証。毎stepの力計算前snapshotで診断、step終了値とは別。総質量・重心・重心速度・基準原点・自転・外部仕事は追加候補。

## 力とポテンシャル
a=MinimumDistance>0 の内部では力の大きさGmimj/a²、現行Uは一定で不整合。現行力に対応する候補は r>=a で −Gmimj/r、0<r<a で −Gmimj(2/a−r/a²)。同一点・微小距離skipは別途扱う。Plummer候補 U=−Gmimj/sqrt(r²+eps²)、F=Gmimj r_vec/(r²+eps²)^(3/2)。採用未決定。Direct/BarnesHut/Near/Diagnosticsの契約を統一し、電磁気と共通radial kernelを検討。

> 2026-12-27: 診断のUを、内部で −Gmimj(2/a−r/a²) にした。力は変えていない（[第8章](ConservationImplementationStatus.md#8-75の修正2026-12-27)）。

## Barnes–Hut・Multi-rate
OctreeはGenerateGravityの有効源を集約。対象ごとに探索、対象を含むnodeは展開、s/r<thetaで近似。既定Automaticは1000以上BH、800未満Direct、theta=.5。近似は作用反作用を保証しない。ΣF、Σ(x−O)×F、Directとの差を計測。OrbitalDiagnosticsの全pair集計は毎step O(N²)で、Near計算・分類互換性検査も全pair走査、Direct referenceも有効時O(N²)。性能計測と診断頻度を分離する。
全力cache、Near毎step/Far周期更新、Far=Full−Near、適応周期、旧新Far線形補間あり。Entity/mass/flag変更・Near/Far境界横断でcache互換性を検査。Direct由来の対称cacheなら総力ゼロは維持し得るが、古い方向の力は現在の中心力ではなくトルクが生じ得る。補間もエネルギー・角運動量保存を保証しない。適応指標は更新時のFar力変化であり現在の真の誤差ではない。BH Full−Direct Nearは純粋な遠方近似とは限らない。既存reference誤差のゼロ近傍で絶対誤差を相対値へ混ぜる経路は単位を分離する候補。

## 積分・精度
AstroWorldはForce feedback、PhysicsWorldが速度更新後位置更新（semi-implicit Euler、純粋保存力・固定dtならsymplectic）。Damping、接触、外力、sleep、位置補正を含む一般経路は保存Hamiltonian系ではない。AstroVector3はdouble計算、ECS Transform/LinearVelocity/Mass由来の精度とfloat feedbackを確認する必要。天体専用double状態、原点移動、単位正規化は候補。Leapfrog KDK / Velocity Verletは2次、固定dt保存力でsymplectic、厳密なエネルギー保存ではない。Multi-rate RESPA等は別設計、既存cacheと同一視しない。

## 二体軌道診断候補
相対r=x2−x1、v=v2−v1、mu=G(m1+m2)、h=r×v、specific energy e=v²/2−mu/r、eccentricity vector ev=(v×h)/mu−r/|r|、a=−mu/(2e)、束縛楕円 T=2π sqrt(a³/mu)、面積速度 |h|/2。LRL vector v×h−mu rhat。理想逆二乗二体のみ（clamp内、摂動、多体では一般に不変でない）。円/赤道軌道の要素特異性、放物線e=0、衝突を区別。Jacobi C=2Ω−|v_rot|² は円制限三体の回転系でのみ。専用実装未確認。

## テストとCodex候補
既存二体一周期の半径・E/P/L、Multi-rate固定/適応/平滑化の軌道差とdrift、BH theta誤差、二体BH比較、選択切替テストあり。二体BHテストだけでは多数体集約誤差の長期保存性は検証できない。独立積分テストと実Scene経路を区別。
AS01 質量・COM/P、AS02 Direct総力/トルク、AS03 一方向重力/固定源、AS04 clamp内外の力とU、AS05 円/楕円軌道とKepler/LRL、AS06 dt収束と長時間最大/終端drift、AS07 BH多数体・theta・切替、AS08 Multi-rate/境界横断/平滑化、AS09 実Sceneのfloat精度・外力・damping、AS10 診断時刻・無効入力・原点、AS11 診断O(N²)性能、AS12 外部仕事/角力積収支。絶対/相対許容値とスケールを分離し、E≈0の相対誤差を避ける。実行合格未確認。
C++変更なし。次工程: Numerical Conservation。
