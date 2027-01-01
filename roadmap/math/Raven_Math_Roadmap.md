# Raven 汎用数学ライブラリ — 実装ロードマップ

作成日: 2026-12-09  
対象: [kou42/Raven](https://github.com/kou42/Raven)  
状態: 設計提案（未実装項目を含む）

## 1. 目的

物理演算、レンダリング、幾何学、SVG、アニメーション、信号処理を支える汎用数学基盤を整備する。基本スカラー演算から微分・積分、求根、多変数解析、自動微分、ODE、最適化、高速化へ段階的に進む。全機能を独自実装すること自体を目的としない。

## 2. 現状と責務

master のディレクトリ構成、Math.h、MathUtility.h、Physics/Numerical/Core/README.md を確認した。全関数・ビルド設定・既存 Solver の詳細は未調査。

- Math.h: Pi、Epsilon、ToRadians、ToDegrees、NearlyEqual。
- MathUtility.h: Translate、Scale、Rotate、QuaternionToMatrix。
- MathVector、MathMatrix、MathQuatanion、TransformMath は既存 API を尊重する。
- Physics/Numerical には Grid、Field、Stencil、Interpolation、Linear、AMR、Transport、CPU/GPU Execution が存在する。
- 既存の [数値物理ロードマップ](../physics/Raven_NumericalPhysicsCore_Roadmap.md) と整合させる。

依存方向: Physics / Graphics / Animation / Geometry / SVG / Audio → Raven/Math → 標準ライブラリ・CPU Intrinsics。Math から上位ドメインへの逆依存は禁止する。

| Math | Physics/Numerical |
|---|---|
| 任意の callable の微分・積分 | 格子微分、セル積分、保存則 |
| 汎用 Gradient / Laplacian | 格子配置、Stencil、境界条件 |
| 汎用線形代数・ODE | Poisson、Multigrid、物理状態更新 |
| 汎用補間 | Grid Sampling、AMR Transfer |

## 3. 設計原則

- 名前空間は既存の `Raven::math`。既存 API の互換性を維持する。
- C++23 を基準とする（Raven.Common.props の stdcpp23 を確認済み）。
- AGENTS.md に従い、通常関数は原則 .h + .cpp、テンプレートは .h + .inl。新規ソース登録時は structure.txt と必要なプロジェクト設定・filters を更新する。
- float / double を基本とし、整数演算は適切な型制約を設ける。可能な範囲で constexpr、noexcept、[[nodiscard]] を使用する。
- Epsilon（用途別許容誤差）と MachineEpsilon を区別する。NaN、Infinity、符号付きゼロ、定義域、オーバーフローを API 契約に含める。
- 三角関数等の通常版はまず 標準数学関数（<cmath> の std::sin 等）を利用する。標準は全実装で正しい丸めを保証しないが、独自近似が常に高精度・高速とは限らない。Fast 系と決定論系は別 API とし、測定で採用を判断する。
- Callable は原則関数テンプレートで受け取り、Hot Loop の不要な間接呼び出し・動的確保を避ける。
- 反復アルゴリズムは許容誤差、最大反復数、評価回数、失敗理由を明示する。推定誤差は厳密な保証と区別する。
- 各 Phase の開始前に目的・対象・テスト・完了条件・リスクを提示して承認を得る。既存実装の移管は必要性と依存関係を確認してから行う。

## 4. Phase 00 — 現状調査・基準確立

[Phase 00 Baseline](Raven_Math_Phase0_Baseline.md) に静的調査結果・設計基準・測定手順を記録。全呼び出し元の網羅調査、実行ベースライン、新規テスト実行基盤は未完。

- [ ] 00-A: Math 全関数・型・呼び出し元・依存関係を棚卸しする。
- [ ] 00-B: Physics/Numerical、Geometry 等との重複と責務を調査する。
- [x] 00-C: C++ 標準、命名、型制約、単位、エラー処理、ファイル配置を決定する。
- [ ] 00-D: テスト基盤と精度・性能ベースラインを整備する。

完了条件: 既存 API 一覧、共通化候補、依存図、再現可能なテスト手順が揃い、Phase 01 の範囲を確定できること。

## 5. 実装フェーズ（8 Stage / 38 Phase）

### Stage 1 — 数学基盤

#### Phase 01 — 数学定数

- [x] 配置: `MathConstants.h`
- [x] 実装: PiV, TwoPiV, HalfPiV, QuarterPiV, InvPiV, InvTwoPiV, EV, Ln2V, Ln10V, Sqrt2V, Sqrt3V, InvSqrt2V, GoldenRatioV, DegToRadV, RadToDegV, MachineEpsilonV, InfinityV, NaNV。
- [ ] 完了条件: 型別定数と既存 Pi/Epsilon の互換性を検証する。
- 独立テスト `Root/Tests/MathConstantsTests.cpp` と `scripts/test-windows-math.ps1` を追加。MSVC Debug/Release の実行結果は未確認。Phase 00 の実測・網羅調査も未完のまま維持する。

#### Phase 02 — 基本演算

- [x] 配置: `MathScalar.h` / `MathScalar.inl`
- [x] 実装: Abs, Sign, CopySign, Min, Max, MinMax, Clamp, Saturate, Square, Cube, Sqrt, InvSqrt, Cbrt, Pow, Reciprocal, Hypot, Fma。
- [ ] 完了条件: 整数の最小値、定義域、オーバーフローを検証する。
- 符号付き整数 Abs は unsigned を返す。Square/Cube は整数 overflow を避けるため浮動小数点限定。Clamp は順序付き境界を前提とする。Min/Max は比較順序に従う（NaN を無視する fmin/fmax とは異なる）。MathScalarTests を追加、MSVC 実行は未確認。

#### Phase 03 — 丸め・剰余

- [x] 配置: `MathRounding.h` / `MathRounding.inl`
- [x] 実装: Floor, Ceil, Round, Trunc, Frac, Fmod, PositiveMod, Wrap, Repeat, PingPong, Snap, Quantize。
- [ ] 完了条件: 負値、境界、ゼロ周期の契約を検証する。

#### Phase 04 — 浮動小数点・誤差対策

- [x] 配置: `MathNumeric.h` / `MathNumeric.inl`
- [x] 実装: NearlyEqual, NearlyZero, AbsoluteError, RelativeError, Ulp, UlpDistance, IsFinite, IsNaN, IsInf, IsNormal, SafeDivide, SafeReciprocal, SafeSqrt, NextAfter, KahanSum, NeumaierSum。
- [ ] 完了条件: 絶対・相対許容誤差、特殊値、補償和を検証する。

#### Phase 05 — 整数・ビット演算

- [x] 配置: `MathBit.h` / `MathBit.inl`
- [x] 実装: IsPowerOfTwo, NextPowerOfTwo, PrevPowerOfTwo, AlignUp, AlignDown, IsAligned, CeilDiv, FloorDiv, GCD, LCM, PopCount, CountLeadingZeros, CountTrailingZeros, ReverseBits, MortonEncode2D/3D, MortonDecode。
- [ ] 完了条件: 符号、ゼロ、最大値、シフト幅、アラインメントの前提を検証する。

Stage 1: Phase 01 は master に反映済み、Phase 02–05 は Stage 単位 PR に集約。MathStage1Tests を追加。実行検証は未完。周期・step は正の有限値、無効時 NaN。Safe 系は fallback、ULP 距離は IEEE float/double の有限値のみ optional。整数 overflow・不正 alignment・除算は optional、Morton 3D は各軸21bit。

### Stage 2 — 初等関数・補間

#### Phase 06 — 三角関数

- [x] 配置: `MathTrigonometry.h` / `MathTrigonometry.inl`
- [x] 実装: Sin, Cos, Tan, Asin, Acos, Atan, Atan2, SinCos, SafeAsin, SafeAcos, SinPi, CosPi, Sinc。
- [ ] 完了条件: ラジアン、象限、特異点、整数・半整数付近、巨大引数を検証する。

#### Phase 07 — 指数・対数・双曲線関数

- [x] 配置: `MathExponential.h` / `MathExponential.inl`
- [x] 実装: Exp, Exp2, Expm1, Log, Log2, Log10, Log1p, LogBase, Sinh, Cosh, Tanh, Asinh, Acosh, Atanh。
- [ ] 完了条件: ゼロ近傍、定義域、オーバーフローを検証する。

#### Phase 08 — 角度操作

- [x] 配置: `MathAngle.h` / `MathAngle.inl`
- [x] 実装: ToRadians, ToDegrees, NormalizeAngleSigned, NormalizeAnglePositive, DeltaAngle, LerpAngle, LerpAngleClamped, MoveTowardsAngle, UnwrapAngle。
- [ ] 完了条件: 周期境界、最短回転、同距離時の規約を検証する。

#### Phase 09 — 補間・減衰

- [x] 配置: `MathInterpolation.h` / `MathInterpolation.inl`
- [x] 実装: Lerp, LerpClamped, InverseLerp, Remap, RemapClamped, Bilerp, Trilerp, SmoothStep, SmootherStep, MoveTowards, SmoothDamp, ExpDecay, Damp, HalfLifeDecay。
- [ ] 完了条件: 端点、退化区間、時間刻み依存性を検証する。

#### Phase 10 — イージング

- [x] 配置: `MathEasing.h` / `MathEasing.inl`
- [x] 実装: Sine, Quad, Cubic, Quart, Quint, Expo, Circ, Back, Elastic, Bounce の In/Out/InOut。
- [ ] 完了条件: 30種類の端点、連続性、オーバーシュートの仕様を検証する。

Stage 2: 全公開関数に日本語の説明コメントを追加。既存 float 角度変換を維持。角度はラジアン、半周の同距離は -π。SmoothDamp は一定目標の臨界減衰解析解（速度制限なし）。イージングは入力を [0,1] に制限、Back/Elastic は出力の範囲外を許容。Expo/Elastic は慣用式の端点補正により端点近傍に小さな不連続がある。Physics の既存補間は演算順序を維持して未変更。MathStage2Tests を追加、実行検証未完。

### Stage 3 — 幾何学・曲線

#### Phase 11 — 幾何学的述語

- [ ] 配置候補: `MathPredicate.h`
- [ ] 実装候補: Orient2D, Orient3D, InCircle, InSphere, IsCollinear, IsCoplanar, IsConvex。
- [ ] 完了条件: 退化・ほぼ退化した入力で符号の整合性を検証する。必要に応じて適応精度を導入する。

#### Phase 12 — 基本幾何学

- [ ] 配置候補: `MathGeometry.h`
- [ ] 実装候補: Distance, DistanceSquared, AngleBetween, SignedAngleBetween, TriangleArea, PolygonArea, SignedArea, TetrahedronVolume, SignedVolume, Centroid, Circumcenter, Incenter, Orthocenter, Barycentric, CartesianToPolar, PolarToCartesian, Project, Reject, Reflect, Refract。
- [ ] 完了条件: 向き、単位、ゼロ長、退化形状を検証する。

#### Phase 13 — 最近接点・交差判定

- [ ] 配置候補: `MathClosestPoint.h / MathIntersection.h`
- [ ] 実装候補: ClosestPointOnLine/Segment/Plane/Triangle, PointInTriangle, PointInPolygon, LineIntersection, SegmentIntersection, RayPlaneIntersection。
- [ ] 完了条件: 平行、共線、境界、退化形状を検証する。Collider 固有処理は Physics に残す。

#### Phase 14 — 曲線・スプライン

- [ ] 配置候補: `MathCurve.h`
- [ ] 実装候補: Linear/Quadratic/Cubic Bézier, Hermite, Uniform/Centripetal/Chordal Catmull-Rom, B-Spline, NURBS, Tangent, Normal, Curvature, Split, Subdivide, Flatten。
- [ ] 完了条件: 端点、接線、連続性を検証する。弧長積分と逆算は Phase 18–19 後に追加する。

### Stage 4 — 数値解析・微分積分

#### Phase 15 — 数値微分

- [x] 配置: `Calculus/Differentiation.h` / `Differentiation.inl`
- [x] 実装: DifferentiateForward, DifferentiateBackward, DifferentiateCentral, DifferentiateFivePoint, DifferentiateSecond, DifferentiateSecondFivePoint, DifferentiateNth。
- [ ] 完了条件: 滑らかな解析関数で前進・後退 O(h)、中心 O(h²)、5点 O(h⁴) を確認する。高階差分は公式ごとに次数を明記する。

#### Phase 16 — 数値微分の高精度化

- [x] 配置: `Calculus/DifferentiationAdaptive.h` / `DifferentiationAdaptive.inl`
- [x] 実装: DerivativeStep, RichardsonExtrapolation, DifferentiateAdaptive, DifferentiateComplexStep, DerivativeResult。
- [ ] 完了条件: 刻み幅と丸め誤差の釣り合い、評価上限、収束状態を検証する。Complex Step は対応する解析関数に限定する。

#### Phase 17 — 基本数値積分

- [x] 配置: `Calculus/Integration.h` / `Integration.inl`
- [x] 実装: IntegrateRectangle, IntegrateMidpoint, IntegrateTrapezoidal, IntegrateSimpson, IntegrateSimpson38, IntegrateBoole。
- [ ] 完了条件: 滑らかな有限区間で複合公式の収束次数 1/2/2/4/4/6 を確認し、分割数制約を明記する。

#### Phase 18 — 高精度・適応数値積分

- [x] 配置: `Calculus/Quadrature.h` / `Quadrature.inl`
- [x] 実装: GaussLegendre 2/3/5/8/16, IntegrateRomberg, IntegrateAdaptiveSimpson（局所適応）, IntegrateGaussKronrod（G7K15 単一区間）, IntegrateAdaptiveGaussKronrod（大域適応）, IntegrateImproper, IntegrateImproperInfinite, IntegrateDouble, IntegrateTriple。
- [ ] 完了条件: 誤差推定、評価上限、特異点、逆向き区間、非収束を検証する。

#### Phase 19 — 方程式・求根

- [x] 配置: `Numerical/RootFinding.h` / `RootFinding.inl`
- [x] 実装: SolveLinear, SolveQuadratic, SolveCubic, SolveQuartic, Bisection, RegulaFalsi, NewtonRaphson, SecantMethod, BrentMethod, HalleyMethod, SafeguardedNewton。
- [ ] 完了条件: 残差、重根、区間条件、非収束を検証する。安定な二次方程式解法を優先する。

#### Phase 20 — 線形代数・連立方程式

- [x] 配置: `Numerical/LinearAlgebra/DenseMatrix` / `DenseQR` / `DenseEigen` / `DenseSVD` / `DenseIterativeSolver`（各 .h / .inl）
- [x] 実装: Trace, Determinant, Rank, Norm（Frobenius/1/∞/ベクトル2ノルム）, Gaussian Elimination, LU, Inverse, ConditionNumber1/2, QR（Householder）, Cholesky, LDLT, Power Iteration, Jacobi Eigenvalue, SVD（片側 Jacobi）, Least Squares, Pseudo Inverse, Jacobi, Gauss-Seidel, CG, PCG（Jacobi 前処理）。
- [ ] 完了条件: 残差、条件数、特異行列、正定値条件を検証する。既存 Physics/Numerical/Linear の再利用を優先する。

### Stage 5 — 多変数解析・自動微分

#### Phase 21 — 偏微分・勾配

- [x] 配置: `Calculus/Gradient.h` / `Gradient.inl`
- [x] 実装: PartialDerivative, MixedPartialDerivative, Gradient2D/3D, GradientND, DirectionalDerivative。
- [ ] 完了条件: 解析勾配との比較、次元と刻み幅を検証する。

#### Phase 22 — Jacobian・Hessian

- [x] 配置: `Calculus/Jacobian.h / Hessian.h`（各 .inl）
- [x] 実装: Jacobian（M×N、行が出力・列が入力）, Hessian（上三角評価で厳密対称）, 混合偏微分（MixedPartialDerivative）。
- [ ] 完了条件: 行列の形状・成分順、滑らかな関数の Hessian 対称性を検証する。

#### Phase 23 — ベクトル解析

- [x] 配置: `Calculus/VectorCalculus.h` / `VectorCalculus.inl`
- [x] 実装: Gradient（Phase 21 の GradientND 等を利用）, Divergence, Curl, Laplacian, VectorLaplacian, LineIntegral, SurfaceIntegral, VolumeIntegral。
- [ ] 完了条件: 解析場で符号・向き・積分測度を検証する。格子境界条件は Physics 側に残す。

#### Phase 24 — 前進モード自動微分

- [x] 配置: `AutomaticDifferentiation/Dual` / `HyperDual` / `AutoDifferentiation`（各 .h / .inl）
- [x] 実装: Dual Number, 四則演算, Sin/Cos/Tan/Exp/Log/Pow/Sqrt/Abs, AutoDifferentiate, AutoSecondDerivative, AutoGradient, AutoJacobian, Nested Dual, Hyper-Dual（AutoHessian）。
- [ ] 完了条件: 連鎖律と解析微分を比較し、非微分点の契約を定義する。

#### Phase 25 — 逆伝播モード自動微分

- [x] 配置: `AutomaticDifferentiation/Reverse/Tape` / `ReverseOperators` / `ReverseGradient`（各 .h / .inl）
- [x] 実装: Variable, Node（ReverseNode）, Tape, Backward（勾配蓄積）, ReverseGradient, Memory Arena（Clear で容量保持、Reserve）。
- [ ] 完了条件: 計算グラフの寿命、再利用、勾配蓄積、メモリ使用量を検証する。

### Stage 6 — 微分方程式・数値最適化

#### Phase 26 — ODE Solver

- [x] 配置: `Numerical/ODE/ExplicitODE` / `SymplecticIntegrator` / `AdaptiveODE` / `ImplicitODE`（各 .h / .inl）、共通の終了理由 `Numerical/IterativeStatus.h`
- [x] 実装: Explicit Euler, Semi-Implicit Euler, Midpoint, Heun, RK4（IntegrateExplicit）, Verlet（Störmer）, Velocity Verlet, Leapfrog（半ステップ速度）, RK45（Fehlberg、4次解で前進）, Dormand-Prince（5次解・FSAL）と適応刻み, Implicit Euler, Implicit Midpoint（解析/数値 Jacobian の Newton 法）。
- [ ] 完了条件: 解析解、収束次数、安定性、エネルギー挙動、適応刻みを検証する。陰解法は Phase 28 の非線形解法を必要に応じて先行利用する。

#### Phase 27 — 数値最適化

- [x] 配置: `Numerical/Optimization/OptimizationResult.h`、`LineSearch` / `ScalarMinimization` / `GradientOptimizer` / `LeastSquaresOptimizer` / `NelderMead`（各 .h / .inl）
- [x] 実装: Gradient Descent, Newton（不定値 Hessian は τI シフト）, BFGS, L-BFGS（固定長リングバッファ）, Gauss-Newton（QR）, Levenberg-Marquardt（Nielsen 更新）, Nelder-Mead, Golden Section, Brent Minimization, Line Search（強 Wolfe）, Armijo, Projected Gradient（箱型制約）。
- [ ] 完了条件: 目的関数、停止条件、勾配、非収束を検証する。

#### Phase 28 — 非線形方程式・拘束条件

- [x] 配置: `Numerical/Nonlinear/NewtonSystem` / `Constraint` / `NonlinearLeastSquares`（各 .h / .inl）
- [x] 実装: Newton System Solver（解析 Jacobian、減衰付き）, Jacobian-based Solver（数値 Jacobian）, Nonlinear Least Squares（数値 Jacobian + LM）, Constraint Projection（最小ノルム補正）, Lagrange Multiplier（Newton-Lagrange）, KKT System（等式拘束、LU で求解）。
- [ ] 完了条件: 残差、拘束違反、特異 Jacobian を検証する。PBD/XPBD/Joint 固有処理は Physics に残す。

### Stage 7 — 応用数学

#### Phase 29 — 乱数・確率分布

- [x] 配置: `Random/RandomEngine` / `RandomDistribution` / `WeightedRandom` / `Shuffle`（各 .h / .inl）
- [x] 実装: SplitMix64, PCG32（XSH-RR、Advance）, Xoshiro256**（Jump）, Random01, RandomRange, RandomRangeInt（棄却法で偏りなし）, Uniform, Normal（Box-Muller）, Exponential, Bernoulli, Binomial（第2待ち時間法）, Poisson（乗算法 / PTRS）, WeightedRandom（線形 CDF）, Alias Method（Vose）, Shuffle（Fisher–Yates）。
- [ ] 完了条件: Seed と状態、分布特性、再現性を検証する。

#### Phase 30 — サンプリング

- [x] 配置: `Sampling/GeometricSampling` / `LowDiscrepancy` / `PoissonDisk` / `StratifiedSampling` / `MonteCarlo`（各 .h / .inl）
- [x] 実装: SampleUniformDisk（同心写像）/ Sphere / Hemisphere / CosineHemisphere / Triangle と各 PDF, RadicalInverse, Halton, Hammersley, Sobol（Joe-Kuo 方向数、16次元）, Poisson Disk（2D Bridson）, Stratified, Jittered, Importance Sampling, Monte Carlo Integration（標準誤差付き）。
- [ ] 完了条件: 分布、PDF、最小距離、再現性を検証する。

#### Phase 31 — ノイズ

- [x] 配置: `Noise/NoiseHash` / `GradientNoise` / `CellularNoise` / `FractalNoise` / `TileableNoise` / `NoiseGradient` / `CurlNoise`（各 .h / .inl）
- [x] 実装: Perlin（2D/3D、解析勾配付き）, Simplex（2D/3D）, Worley（F1/F2）, ValueNoise, FBM, Turbulence, RidgedNoise, DomainWarp, TileablePerlinNoise / TileableFbm, NoiseGradient（中心差分）, CurlNoise（解析勾配版と汎用版）。
- [ ] 完了条件: 連続性、周期性、Seed、勾配を検証する。

#### Phase 32 — 統計・信号処理

- [x] 配置: `Statistics/DescriptiveStatistics` / `RunningStatistics` / `Regression`、`Signal/Convolution` / `Fourier` / `Filter`（各 .h / .inl）
- [x] 実装: Sum（Neumaier 補償加算）, Mean, WeightedMean, Median, Mode, Variance / StandardDeviation（VarianceKind で母集団・標本を区別）, RMS, Covariance, Correlation, Percentile, Quantile（Type 7）, Welford（RunningStatistics、Merge）, Moving Average, EMA, Linear Regression, Polynomial Regression（Givens QR）, Convolution, CrossCorrelation, DFT, FFT, IFFT（基数2）, LowPass, HighPass（1次 IIR）, Gaussian Filter。
- [ ] 完了条件: 空入力、母集団・標本の区別、数値安定性、FFT 往復を検証する。

#### Phase 33 — グラフィックス向け数学

- [x] 配置: `MathGraphics.h` / `MathGraphics.inl`
- [x] 実装: LinearToSRGB, SRGBToLinear, ApplyExposure, Tone Mapping（Reinhard / Reinhard Extended / ACES 近似）, FresnelDielectric, FresnelSchlick, DistributionGGX, DistributionBeckmann, LinearizeDepth / ViewDepthToDeviceDepth（DepthConvention で [0,1]・Reversed-Z・[-1,1] を明示）, PackUNorm / PackSNorm, FloatToHalf / HalfToFloat, Spherical Coordinates, Spherical Harmonics（一般の実 SH と L2 閉形式）, Legendre Polynomial, Associated Legendre。
- [ ] 完了条件: 色空間、深度規約、丸め、分布の正規化を検証する。GPU リソースや描画 API に依存させない。

### Stage 8 — 高精度化・高速化

#### Phase 34 — 多項式・関数近似

- [x] 配置: `Approximation/Polynomial` / `Chebyshev` / `RationalApproximation` / `Minimax`（各 .h / .inl）
- [x] 実装: EvaluatePolynomial / EvaluateHorner（値と導関数の同時評価付き）, EvaluateEstrin, MakeTaylorCoefficients / EvaluateTaylor, FitChebyshev（第1種 Chebyshev 点の補間）/ EvaluateChebyshev（Clenshaw）/ ChebyshevToMonomial, RationalFunction / PadeApproximant, RemezPolynomial（交換法、絶対誤差・相対誤差、MinimaxResult に最大誤差と等振動誤差）。
- [ ] 完了条件: 近似区間と最大誤差を検証する。Horner 等は必要なら先行導入する。

#### Phase 35 — 高速数学関数

- [x] 配置: `Approximation/FastMath.h` / `FastMath.inl`（名前空間 `Raven::math::fast` で通常 API と分離）
- [x] 実装: FastSin, FastCos, FastSinCos, FastTan, FastAtan2, FastExp, FastLog（Remez 係数、Cody–Waite 還元）, FastInvSqrt, FastReciprocal（ビット演算の初期値 + Newton 反復）。入力範囲と誤差上限をヘッダーに記載。
- [ ] 完了条件: 通常 API と分離し、入力範囲・最大誤差・性能を測定する。

#### Phase 36 — SIMD数学ライブラリ

- [x] 配置: `SIMD/SimdConfig.h`, `CpuFeatures`（.h / .cpp）, `Float4` / `Float8`（.h / .inl）, `SimdMath`（.h / .inl）+ `SimdKernels.inl`, `SimdLayout`（.h / .inl / .cpp）, `SimdDispatch`（.h / .cpp）
- [x] 実装: SSE2, SSE4.1（丸め命令）, AVX2 + FMA（関数単位の target 属性）, Float4 / Float8, Int4 / Int8, Mask4 / Mask8, 四則演算・比較・Select・丸め・変換, Sin / Cos / SinCos / Exp / Log, Dot / Cross / Length / Normalize, MultiplyMatrix4 / TransformPoint / TransformDirection, AoS / SoA / AoSoA 変換, Scalar Fallback（std::array による移植版、RAVEN_SIMD_FORCE_SCALAR で x86 上でも検証可能）, CPU Dispatch（cpuid / XGETBV、配列関数で端数処理）。NEON は承認範囲外（ARM は移植版を使用）。
- [ ] 完了条件: CPU 機能判定、端数処理、参照実装との差、実測性能を検証する。

#### Phase 37 — 高精度・決定論的数学

- [x] 配置: `Precision/DoubleWord` / `Compensated`（.h / .inl）, `ArgumentReduction` / `RobustPredicate`（.h / .cpp）、`Deterministic/FixedPoint` / `DeterministicTrigonometry`（.h / .inl）
- [x] 実装: Cody–Waite, Payne–Hanek（2/π の 1408 ビット表、整数演算）, Double-Double（DoubleWord<T>、TwoSum / TwoProduct、Joldes–Muller–Popescu の四則演算、Sqrt / Exp / Log / Sin / Cos）, Compensated Arithmetic（CompensatedDot / CompensatedHorner）, Robust Predicate（Orient2DSign / Orient3DSign / InCircleSign、静的フィルタ + 展開算術）, Fixed Point（Q16.16 / Q32.32、128 ビット中間値）, Deterministic Trigonometry（整数多項式の Sin / Cos、CORDIC の Atan2）。
- [ ] Correctly Rounded Math は承認範囲外（外部ライブラリを追加しないため未実装。Double-Double を高精度の参照値として使用）。
- [ ] 完了条件: 精度と決定論を別契約とし、丸めモード、FMA、コンパイラ、CPU 差を検証する。正しい丸めは既存ライブラリも検討する。

#### Phase 38 — 総合精度検証・ベンチマーク

- [x] 配置: `Precision/ErrorMetrics`（.h / .inl）、テストとベンチマークは既存の構成に合わせて `Root/Tests/MathStage8Tests.cpp` / `MathStage8Benchmarks.cpp`
- [x] 実装: Absolute / Relative Error（既存の MathNumeric を使用）, UlpError, RmsError, MeasureError / MeasureErrorOnGrid（ErrorSummary）, ConvergenceOrder / EstimateConvergenceOrder, Latency / Throughput の計測, Determinism（固定小数点の結果ハッシュ）, Memory Usage（型のサイズと動的確保の有無の表示）。
- [ ] 完了条件: 再現可能な条件で標準実装・高精度参照・高速版を比較する。単体テストは各 Phase から実施する。

## 6. 微分積分 API の設計例

以下は仕様検討用であり、実装済み API ではない。

```cpp
auto f = [](double x)
{
    return x * x * x;
};

double derivative = math::Differentiate(f, 2.0); // 約 12
auto integral = math::IntegrateAdaptiveSimpson(f, 0.0, 2.0); // 積分値 4
```

中心差分: (f(x+h) - f(x-h)) / (2h)。刻み幅を小さくしすぎると丸め誤差が増える。高精度化では Richardson 外挿、適応刻み、適用可能な関数に対する Complex Step を検討する。

適応積分の結果型案:

```cpp
template<typename T>
struct IntegrationResult
{
    T m_Value;
    T m_EstimatedError;
    std::size_t m_Evaluations;
    std::size_t m_Iterations;
    bool m_IsConverged;
};
```

実際の結果型には必要に応じて失敗理由を追加する。微分・求根・ODE でも共通の終了状態設計を検討する。

曲線評価 → 接線・速度（微分）→ 弧長（積分）→ パラメータ逆算（求根）→ 一定速度移動、という応用を検証する。

自動微分は callable 内の演算が Dual 等に対応することが前提。数値微分はブラックボックス関数にも利用できる。記号微分・記号積分は式木・パーサー・簡約が必要なため別ロードマップとする。

## 7. 配置案

既存ファイルは維持し、Phase 00 で名称・分割を確定する。下記は新規機能の論理配置であり、実ファイルの追加を意味しない。

```text
Raven/Math/
  Math.h
  MathConstants.h
  MathScalar.h
  MathRounding.h
  MathNumeric.h
  MathBit.h
  MathTrigonometry.h
  MathExponential.h
  MathAngle.h
  MathInterpolation.h
  MathEasing.h
  MathPredicate.h
  MathGeometry.h
  MathClosestPoint.h
  MathIntersection.h
  MathCurve.h
  MathGraphics.h
  Calculus/
  AutomaticDifferentiation/
    Reverse/
  Numerical/
    LinearAlgebra/
    ODE/
    Optimization/
    Nonlinear/
  Random/
  Sampling/
  Noise/
  Statistics/
  Signal/
  Approximation/
  SIMD/
  Precision/
  Deterministic/
```

Math.h は既存互換性を優先し、必要に応じて軽量な共通入口とする。全モジュールの無条件 include は避ける。テスト・ベンチマークの実際の配置は既存ビルド構成に合わせる。

## 8. マイルストーン

| 目標 | Phase | 到達点 |
|---|---|---|
| v0.1 | 01–05 | 数学基盤 |
| v0.2 | 06–10 | 初等関数・補間 |
| v0.3 | 11–14 | 幾何学・曲線 |
| v0.4 | 15–20 | 微分・積分・求根・線形代数 |
| v0.5 | 21–25 | 多変数解析・自動微分 |
| v0.6 | 26–28 | ODE・最適化 |
| v0.7 | 29–33 | 応用数学 |
| v1.0 | 34–38 | 高精度化・高速化・総合検証 |

バージョンは数学ライブラリの計画上の目安で、Raven 本体のリリース番号ではない。Phase 00 の結果によって順序や範囲を調整する。Phase 20 の線形代数、逆モード AD、陰解法、SIMD、正しい丸め等の大規模項目は必要に応じて独立した承認単位へ分割する。

## 9. 共通完了条件

- [ ] 既存実装の調査と重複排除。
- [ ] API、定義域、単位、型制約、特殊値、エラー処理の明文化。
- [ ] 解析解・高精度参照値・境界値・退化ケースによる単体テスト。
- [ ] 数値誤差・収束性・必要に応じた性能測定。
- [ ] 既存機能への影響確認と関連ビルド・テスト。
- [ ] 未検証事項、残課題、ドキュメント、ロードマップの更新。

精度の参照には必要に応じて MPFR 等をテスト用に検討する。標準関数との一致だけを正しさの根拠にしない。Release ベンチマークではコンパイラ、CPU、入力分布、最適化条件を記録する。

## 10. 次の作業

**現在の最優先:** 下記「拡張ロードマップ」の Phase 0（基礎数学型の汎用化）。既存 Phase 00–38 の番号・実装記録は維持し、拡張 Phase 0–6 は別系列として扱う。

Phase 00 の承認済み静的調査をレビューし、未検証事項を解消または明示的に受容する。その後 Stage 1 を進め、Stage 4 の微分積分・数値解析と Stage 5 の自動微分を主要な到達目標とする。本書の追加時点ではコード変更・ビルド・テストは実施していない。

### Stage 3 実装状況
Phase 11–14 の初期 API を追加。厳密述語、極端な座標、3D オーバーロード拡充、適応 flatten、実行検証は残課題。幾何 API は MathVector.h の循環依存を避けるため個別ヘッダーを include する。曲線長は Stage 4 以降。

### Stage 4 実装状況
Phase 15–20 の候補 API を実装し、テンプレートは .h + .inl 構成に統一。MathStage4Tests（微分・積分・求根）と MathStage4LinearAlgebraTests（線形代数）を追加し、Linux の g++ 13 / clang++（C++23、-Wall -Wextra -Wpedantic、ASan/UBSan）でビルド・実行が成功。MSVC Debug/Release は未実行のため完了条件は未チェック。
- 線形代数は固定サイズ密行列（std::array、動的確保なし）。Math → Physics の逆依存を避けるため、Physics/Numerical/Linear の反復解法は再利用せず、停止条件と結果型（IterativeSolveOptions / IterativeSolveResult）を Math 側で共通化した。大規模・疎行列は引き続き Physics/Numerical/Linear の責務。
- 二重・三重積分は中点則のテンソル積のみ。IntegrateAdaptiveGaussKronrod の部分区間は最大256。重根は丸め誤差の影響で単根より精度が落ちる（テストでは二重根を 1e-7、三重根を 1e-5 の許容誤差で確認）。
- Determinant は特異行列で nullopt ではなく 0 を返す契約に変更。

### Stage 5 実装状況
Phase 21–25 の候補 API を .h + .inl で実装。MathStage5Tests を追加し、Linux の g++ 13 / clang++（C++23、-Wall -Wextra -Wpedantic -Wshadow、g++ は ASan/UBSan 付き）でビルド・実行が成功。MSVC Debug/Release は未実行のため完了条件は未チェック。
- 多変数の入出力は DenseVector / DenseMatrixRect（std::array）を使う。Vec2/Vec3 は float 専用のため使わない。格子上の微分演算子・境界条件は Physics/Numerical/Operators の責務として Math からは参照しない。
- 自動微分の callable は汎用ラムダ等で Dual / HyperDual / Variable を受け取り、Raven::math の Sin/Cos/Tan/Exp/Log/Pow/Sqrt/Abs を使う前提。比較は値のみで行い、分岐した側の式の微分になる。
- 非微分点の契約: Abs(0) の微分は0、Sqrt(0) の微分は +∞、Log は x <= 0 で浮動小数点 Log と同じ NaN / -∞。
- 逆モードの Variable は Tape への非所有ハンドル。Tape はコピー・ムーブ不可で、Clear() で世代が進み古いハンドルは無効になる（Tape 破棄後のアクセスは検出できない）。Backward は作業領域で伝播してから加算するため、複数回呼ぶと勾配が正しく蓄積される。
- SurfaceIntegral / VolumeIntegral は入れ子の適応 Gauss-Kronrod。m_Error は外側の推定値のみで、内側は収束フラグに集約する。

### Stage 7 実装状況
Phase 29–33 の候補 API を .h + .inl で実装。MathStage7Tests を追加し、Linux の g++ 13（-Wall -Wextra -Wpedantic -Wshadow、ASan/UBSan 付きを含む）/ clang++ 18（C++23）でビルド・実行が成功。MSVC Debug/Release は未実行のため完了条件は未チェック。
- 乱数・分布は標準ライブラリの分布クラスを使わず、アルゴリズムと乱数の消費数を固定してプラットフォーム間で同じ列を返す。PCG32 は参照実装の出力と一致することをテストで確認。xoshiro256** の Jump は GF(2) 行列の 2^128 乗との一致を確認したが、xoshiro256** の出力列そのものは公式の参照実装（prng.di.unimi.it）に接続できず照合していない。
- Sobol は Joe-Kuo の方向数（new-joe-kuo-6.21201 の先頭16次元、scipy 同梱の値から転記）で、scipy.stats.qmc.Sobol（scramble=False）と 16 次元 × 1024 点で一致。
- ノイズは置換表ではなく整数ハッシュで格子乱数を決めるため、参照実装の Perlin / Simplex とは値が一致しない。3D Simplex は不連続を避けるため寄与半径 r² < 0.5 を使用。Simplex の正規化係数は数値探索による最大値の逆数で、厳密な [-1, 1] は保証しない。Worley 3D の F2 は 5×5×5 セル探索のため厳密性を保証しない。
- 補償加算は -ffast-math / /fp:fast では効果がない（Raven の vcxproj は /fp:precise）。FFT は基数2のみで、任意長は O(N²) の DFT を使う。
- 球面座標・球面調和関数は +Z を天頂とする数学の慣習で、Condon-Shortley 位相を含まない。ゲームの Y-up 座標系との対応付けは呼び出し側の責務。

### Stage 8 実装状況
Phase 34–38 の候補 API を実装（テンプレートは .h + .inl、非テンプレートの CPU 判定・ディスパッチ・SoA 変換・引数還元・厳密述語は .h + .cpp）。MathStage8Tests と計測用の MathStage8Benchmarks を追加し、Linux の g++ 13 / clang++ 18（C++23、-Wall -Wextra -Wpedantic -Wshadow、-O0 / -O2、g++ は ASan/UBSan 付きを含む、RAVEN_SIMD_FORCE_SCALAR の移植版、-ffp-contract=fast と -mfma / -march=native）でビルド・実行が成功。MSVC Debug/Release は未実行のため完了条件は未チェック。
- 精度と決定論は別契約。fast:: と SIMD の関数は float 精度（誤差上限をヘッダーに記載、テストで double の標準関数と比較）で、決定論は保証しない（AVX2 は融合積和のため他の段階と丸め誤差の範囲で異なる）。決定論は FixedPoint と DeterministicTrigonometry が担い、整数演算だけで計算する。結果のハッシュが上記の全構成と全丸めモード（FE_TONEAREST / UPWARD / DOWNWARD / TOWARDZERO）で一致することを確認。CPU 間の差は x86-64（AVX2 対応）1 機種でのみ確認。
- SIMD の AVX2 / SSE4.1 版は SimdKernels.inl を命令セットごとの名前空間で複数回 include して生成する（gcc / clang の target 属性がテンプレートの実体化に引き継がれないため）。MSVC では属性を使わず、組み込み関数を /arch なしで使う。
- Payne–Hanek は double の既知の最悪ケース（6381956970095103·2^797）を含む入力で mpmath（3500 ビット）の還元結果と一致。Double-Double の初等関数は mpmath と相対 1e-28〜1e-30 で一致。
- 厳密述語は Shewchuk の静的フィルタ + 展開算術（適応的な中間段階は省略）。入力が有限で積がオーバーフロー・アンダーフローしない範囲が前提。
- ベンチマーク（g++ 13 -O2、AVX2 対応 CPU、1 機種）では SIMD 配列版は AVX2 で std::sin / exp / log の約 3〜8 倍のスループット。一方、スカラーの fast:: 関数の遅延は glibc の標準関数より大きく、スカラーでの速度向上は確認できていない。

## 11. 拡張ロードマップ（Generic Math Foundation 以降）

既存 Stage 1–8 の記録を保持した上で、次の開発計画を追加する。既存実装と重複する候補は再実装せず、着手前に確認する。疎行列の責務変更は既存 Physics 側との調整を前提とする。

### 拡張計画 1. 目的と現状

既存の数学基盤を再利用し、回転・剛体運動、大規模数値計算、離散微分幾何、信号処理へ段階的に拡張する。数学関数の追加自体を目的とせず、Physics、Geometry、Animation、Rendering への応用を重視する。

- 対象: [kou42/Raven](https://github.com/kou42/Raven)
- 対象ディレクトリ: `Root/Root/Raven/Math`
- 調査時点: master / [`677f8da`](https://github.com/kou42/Raven/commit/677f8da0914dec536f4a47ca82c2c1ccc3c5d90c)（2026-12-11 JST）
- 本文のチェックボックスは追加・検証タスクを示し、未実装であることを断定するものではない。

#### 既存資産

| 分野 | 再利用する機能 |
|---|---|
| 基礎数学 | Vec、Mat、Quat、補間、曲線、幾何述語 |
| 線形代数 | DenseMatrix、QR、SVD、固有値分解、擬似逆行列、CG/PCG |
| 自動微分 | Dual、HyperDual、Reverse Mode、Tape |
| 数値解析 | 数値積分、ODE、非線形最小二乗、最適化 |
| 精度 | Compensated、DoubleWord、RobustPredicate |
| 信号処理 | DFT/IDFT、基数2 FFT/IFFT、Convolution、Filter |
| 描画数学 | BRDF、色空間、球面調和関数（SH） |
| サンプリング | Halton、Sobol、Hammersley、Poisson Disk、Monte Carlo |
| その他 | SIMD、固定小数点、Noise、Statistics |

独自 Complex 型の追加は原則不要。既存の `std::complex<T>` を利用する。Physics 側の SDF、Multigrid、格子演算との重複も避ける。

### 拡張計画 2. 実装順序

| Phase | 主題 | 優先度 | 主な依存 |
|---|---|---|---|
| 0 | 基礎数学型の汎用化（最優先） | S | 既存 API・ABI・テスト |
| 1 | 既存数学の活用・拡張 | S | Phase 0、SVD、Eigen、Quat |
| 2 | リー群・双対四元数 | S | Phase 1 の回転演算 |
| 3 | 大規模数値計算 | A | Dense Solver、AD |
| 4 | 離散微分幾何 | S | Phase 3 の疎行列・Solver |
| 5 | 信号処理・描画数学 | A | 既存 FFT、SH、Sampling |
| 6 | 高度な数学体系 | B | 個別の利用要件 |

まず Phase 0 に着手し、Vector → Matrix → Quaternion の順で移行する。Phase 0 の完了後、Phase 1 以降へ進む。Phase 5 は Phase 2〜4 と独立して並行着手可能。優先度は価値の目安であり、実装順は依存関係を優先する。

### 拡張計画 3. Phase 0 — Generic Math Foundation（最優先）

**目的:** `MathVector`、`MathMatrix`、`MathQuatanion` の `.h / .cpp` 構成をテンプレート主体の `.h / .inl` に移行し、型・次元・精度を汎用化する。既存のゲームエンジン向け API と挙動を維持し、後続の数学体系の共通基盤とする。

#### 0.1 現状調査・回帰テストの確立

移行前の検証基準は master の `f9bed558`。Windows x64 では `scripts/test-windows-math.ps1` を Debug と Release で実行する。`MathFoundationTests` は既存 float 型のサイズ、アライメント、成分位置と、添字・行列積・回転・ゼロ正規化の互換性を検証する。

MSVC Debug はテスト用 CRT を `/MTd` で指定する。移行前の MSVC Release で観測した Stage 8 の3件は、SIMD の負のゼロの保持と MSVC の FixedPoint 除算のインライン展開回避で解消した。

Vector と Matrix の基本算術は float、double、long double、整数、Dual、HyperDual、FixedPoint を扱う。整数演算は結果が表現範囲内であることを前提とする。長さ・正規化・投影、行列の逆行列、Quaternion の回転演算は浮動小数点型に限る。浮動小数点の Dense 型とは明示変換し、既存 Solver の入口を維持する。

旧 float エイリアスは成分順、サイズ、アライメントを維持する。型名が変わるため、以前ビルドした静的ライブラリやオブジェクトは再ビルドする。行列は行優先で列ベクトルを掛け、Quaternion の成分順は x/y/z/w、Euler 合成順は qz·qy·qx とする。

`Root/Tests/MathFoundationBenchmarks.cpp` は移行前後で同じ入力を使う。MSVC Developer PowerShell で `cl /O2 /DNDEBUG /std:c++latest /EHsc /I Root/Root Root/Tests/MathFoundationBenchmarks.cpp` を実行する。比較元 `f9bed558` では同じベンチマークソースを使用し、旧 `MathQuatanion.cpp` をリンクする。i9-10900K、MSVC 19.51.36260 x64 の7回中央値では Vec3 が1.527→1.526 ms、Mat4 が11.920→5.685 ms、Quat が6.214→4.864 ms で、チェックサムは一致した。実行ファイルは156,160→155,136バイト。ビルド時間はコンパイラ環境初期化を含む単体ビルドで比較する。

- [ ] 最新 HEAD と対象の `.h / .cpp`、利用箇所、ビルド設定を確認する。
- [ ] Vec2/3/4、Mat3/4、Quat のコンストラクタ、演算、既定値、失敗時の挙動を記録する。
- [ ] sizeof、alignof、メンバー配置、GPU 転送、シリアライズ、SIMD、外部 API との互換性を確認する。
- [ ] 行列の格納順、乗算規約、座標系、Quaternion の成分順を固定し、移行前の回帰テストと性能基準を用意する。

#### 0.2 Scalar Concept / Traits

- [ ] 既存 MathScalar.h の Scalar 制約を確認し、重複する Concept を新設しない。
- [ ] 必要に応じて MathConcepts.h / MathTraits.h を追加し、演算単位で制約する。
- [ ] float / double を必須とし、long double、整数の基本演算を検証する。
- [ ] Dual / HyperDual / FixedPoint との連携は演算ごとに検証する。整数の正規化や複素内積などは別契約とし、未対応演算を明示する。
- [ ] 数学関数の呼び出し、許容誤差、結果型、暗黙変換の方針を整理する。

#### 0.3 Vector 汎用化（最初の実装対象）

- [x] `Vector<T, N>`（N > 0）を `MathVector.h / MathVector.inl` に実装する。
- [x] `Vec2/3/4 = Vector<float, 2/3/4>` の互換エイリアスを維持し、DVec2/3/4 等を追加する。
- [x] 2/3/4 次元の x/y/z/w アクセスを維持する。部分特殊化または Storage 型を比較し、非標準 union や別メンバー間のポインタ演算に依存しない。
- [x] 添字、初期化、加減算、スカラー演算、Dot、LengthSq、Length、Normalize、Distance、Lerp を汎用化する。
- [x] Cross（3D）、Perpendicular（2D）、Project、Reject 等を適切な次元・要素型に制約する。
- [x] 既存利用箇所と回帰テストを通した後、MathVector.cpp とビルド登録を整理する。

#### 0.4 Matrix 汎用化

- [x] `Matrix<T, Rows, Cols = Rows>` を `MathMatrix.h / MathMatrix.inl` に実装する（各次元 > 0）。
- [x] Mat3/4 の互換 API を維持し、Mat2、DMat 系、長方形行列を追加する。
- [x] 行列積の次元整合、Vector との積、Transpose、Row/Column、OuterProduct、HadamardProduct を実装する。
- [x] 正方行列に Identity、Trace、Determinant、Inverse を制約し、特異行列の契約を明示する。
- [x] Perspective / Orthographic / LookAt 等は既存互換 API を維持しつつ、汎用演算との責務分離を検討する。
- [x] 小規模行列の専用最適化は計測後に判断し、MathMatrix.cpp とビルド登録を整理する。

#### 0.5 Quaternion 汎用化

- [x] `Quaternion<T>` を `MathQuaternion.h / MathQuaternion.inl` に実装し、Quat / DQuat を提供する。
- [x] 既存 x/y/z/w、Identity、Hamilton 積、正規化、逆元、Rotate、Euler/軸角変換、ToMat3/4、Lerp/Slerp の規約を維持する。
- [x] 回転型としての制約と一般四元数演算を区別し、ゼロノルム・微小角・符号反転を検証する。
- [x] 旧 `MathQuatanion.h` は互換 include として残し、MathQuatanion.cpp とビルド登録を整理する。
- [x] Exp/Log、Squad、Swing-Twist 等の新規演算は Phase 1 で扱い、移行と機能追加を分離する。

#### 0.6 Dense 型・周辺 API との連携

- [x] DenseVector / DenseMatrix / DenseMatrixRect と共通型の相互変換を実装する。
- [x] SVD、Eigen、QR、Solver、AD 等の既存 API とテストを維持する。全面統合は別途影響調査の上で判断する。
- [x] TransformMath、MathUtility、Geometry、Physics、Animation、Rendering の依存を確認し、必要な箇所のみ段階移行する。
- [x] 非テンプレート関数を無条件にヘッダー化しない。移行する場合は inline / constexpr と include 依存を確認する。

#### 0.7 完了判定・最適化

MSVC x64 の Debug／Release で Raven 全体ビルドと数学テストが成功した。最新の Debug 実行ファイルで Scene、Transform、Physics、データ文書編集の回帰を確認し、Release の GPU 統合テストも成功した。旧 float 型のレイアウト検証はテストに残す。コンパイラ環境初期化を含む単体ベンチマークのビルド時間は、3回の中央値で4.64→3.52秒だった。

- [ ] float / double、任意次元、長方形行列、整数基本演算、対応を宣言した AD 型のテストを実施する。
- [ ] constexpr、無効次元・無効演算のコンパイル時拒否、ゼロ・特異・非有限入力の契約を検証する。
- [ ] 複数翻訳単位でのリンク、ODR、全体ビルド、既存回帰テストを確認する。
- [ ] GPU 転送、シリアライズ、SIMD、サイズ・アライメントの互換性を確認する。破壊的変更は別途承認・移行計画を必要とする。
- [ ] 既存 float 型の性能を比較し、実行時間・コードサイズ・ビルド時間の許容範囲を決める。

**完了条件:** Vector → Matrix → Quaternion の各段階で既存 API・回帰テストが成立し、対象の `.cpp` が不要になったことを確認してから削除する。未対応の要素型や ABI 差異は明記する。Dense 型の全面統合は必須条件にしない。

**配置候補:** `MathVector.h/.inl`、`MathMatrix.h/.inl`、`MathQuaternion.h/.inl`、互換用 `MathQuatanion.h`。Concept / Traits は既存の MathScalar 等を優先し、必要な場合のみ新設する。

**次の着手:** 0.1 の調査と回帰テストを確立し、0.2 の最小限の制約設計を経て 0.3 Vector を実装する。Matrix / Quaternion は Vector の移行が安定してから進める。

### 拡張計画 4. Phase 1 — 既存数学の活用・拡張

- [x] **1.1 Polar Decomposition / Closest Rotation** — SVD を利用した回転・伸縮分離。反転、特異行列、SO(3) への射影を区別する。
- [x] **1.2 Kabsch / Orthogonal Procrustes** — 対応点群の位置合わせ。Kabsch は回転と並進を、直交 Procrustes は反転を含み得る直交変換と並進を返す。
- [x] **1.3 Covariance / PCA** — 固有値分解を利用した主軸推定、平面フィッティング、PCA ベース OBB。
- [x] **1.4 Quaternion Exp / Log / Squad / Swing-Twist** — 回転補間と関節制限の基礎。

**配置:** `Numerical/LinearAlgebra/PolarDecomposition.h`、`Statistics/PointAlignment.h`、`Statistics/PCA.h`、`Rotation/QuaternionOperations.h`。対象は float／double の3次元演算。位置合わせは順序が対応する点を等重みで扱う。

極分解と点群位置合わせは既存 `DenseSVD` を共有する。相対閾値で判定した零空間の基底は座標軸から補完し、非一意な解を判断できるよう数値ランクを返す。極分解の直交因子は反転を含められ、`ClosestRotation` と `Kabsch` は最小特異値方向で反転を補正する。

PCA は母共分散を使う。相対閾値以下の分散をゼロとみなして数値ランクを判定し、分散の降順に右手系の軸を返す。平面の法線が一意に定まらない場合は失敗とする。PCA ベースの OBB は選んだ主軸への射影範囲を包む。

Quaternion の Exp／Log は回転用の半角ベクトルを使う。Swing-Twist は `q = swing·twist` とし、非一意な半回転では単位 twist と非一意フラグを返す。既存 Ragdoll の退化閾値とフォールバックは物理側の契約として維持する。

`Root/Tests/MathExpansionPhase1Tests.cpp` で再構成、直交性、反転、点群位置合わせ、退化・非有限入力、遠方の共分散、微小角・180度・補間端点を確認した。MSVC x64 Debug／Release で数学テスト一式と Raven 全体ビルドが成功した。Phase 1 の単独テストは `/W4 /WX` でも両構成で成功した。

**完了条件:** 再構成誤差、直交性、行列式、既知の剛体変換の復元、退化点群、微小角・180度付近の回転をテストする。既存 SVD はゼロ特異値に対応する U の列を補完しないため、特異ケースの直交基底補完を明示する。

**応用:** Shape Matching、FEM、IK、Animation、点群解析。

### 拡張計画 5. Phase 2 — リー群・リー代数と双対四元数

- [x] **2.1 SO(2) / SO(3)** — Exp、Log、Hat、Vee。
- [x] **2.2 SE(2) / SE(3)** — 剛体変換、合成、逆元、Exp、Log。
- [x] **2.3 Lie Jacobian / Adjoint** — Left/Right Jacobian と逆 Jacobian、Adjoint。
- [x] **2.4 Dual Quaternion** — 回転・平行移動、正規化、合成、点変換。
- [x] **2.5 Dual Quaternion Blend / ScLERP** — 符号整合、剛体補間、スキニング用ブレンド。

**配置:** `Lie/Rotation.h`、`Lie/RigidTransform.h`、`Lie/LieJacobian.h`、`Rotation/DualQuaternion.h`。

リー群 API は `Raven::math::lie` に置く。SE 接ベクトルは並進が先、角速度成分が後。変換の積は右辺を先に作用させ、点には列ベクトルとして `R·p+t` を適用する。SO(3) の Exp／Log は全角ベクトルを使い、Phase 1 の半角 Quaternion API に変換する。Log は主値を選び、半回転の軸符号は QuaternionLog の規約に従う。

微小角では級数を使う。SE Jacobian はリー代数の随伴の級数を小さい角度で評価し、群の Adjoint でスケールを戻す。非ゼロの一周回転に対応する数値的な特異点では逆 Jacobian が失敗する。SO(2) の左右 Jacobian と逆、Adjoint は恒等写像。

双対四元数は回転・並進を表し、正規化時に実部の長さと両部の直交条件を整える。ブレンドは有限・非負の重みを対象とし、正の重みを持つ最初の回転へ両部の符号を揃える。ScLERP は SE(3) の主値 Log を使う。スキニングの呼び出し側への組み込みや非一様スケールは今後の別作業とする。

`Root/Tests/MathExpansionPhase2Tests.cpp` で float／double の往復、合成・逆元、左右の有限差分、Adjoint の共役作用、単位条件、符号整合、補間端点を確認した。MSVC x64 Debug／Release で Raven の全体ビルドと数学テストが成功した。Phase 2 の単独テストは C++23 と `/W4 /WX` でも成功した。

**完了条件:** Exp/Log の往復、群の合成と逆元、有限差分による Jacobian 検証、行列変換との一致、微小角・π近傍の安定性。双対四元数は単位条件を検証し、非一様スケールを対象外とする。既存 Dual 型への無理な統合は行わない。

**応用:** Ragdoll、IK、カメラ、剛体運動、Dual Quaternion Skinning。

### 拡張計画 6. Phase 3 — 大規模数値計算

- [x] **3.1 Sparse Matrix** — COO 組み立て、CSR 変換、重複要素の集約、SpMV。
- [x] **3.2 Matrix-Free Solver** — 線形演算子インターフェース、CG/PCG、Jacobi 前処理。
- [x] **3.3 Block Sparse Matrix** — 3×3 ブロックなど、物理自由度に適した格納。
- [x] **3.4 Hessian-Vector Product** — 自動微分を利用した行列非構築型二階微分。
- [x] **3.5 L-BFGS / Trust Region** — 既存 L-BFGS と Rosenbrock 回帰を維持。Trust Region は具体的な利用要件が出た時点で検討する。

**配置:** `Numerical/LinearAlgebra/SparseMatrix.h`、`MatrixFreeSolver.h`、`AutomaticDifferentiation/AutoDifferentiation.h`。ブロック CSR は同じ疎行列実装を共有し、COO の位置はブロック単位、演算の入出力はスカラー単位とする。

Matrix-Free CG／PCG は演算子の `GetSize` と `Apply` を使い、終了時に真の残差を測る。前処理や演算子の失敗と、反復上限・数値的な破綻を結果型で区別する。Physics の Solver は格子・境界条件・Workspace を管理する既存経路として維持する。Hessian-vector 積は HyperDual の二つの方向に座標軸と入力方向を設定し、N 回の評価で結果を求める。

MSVC x64 Debug／Release の全体ビルド・数学テストと、Phase 3 の `/W4 /WX` テストが成功した。Release の `MathExpansionPhase3Tests.exe --benchmark` では、512 行の三重対角 SPD 行列に対する 128 回の積の5回中央値が Dense 32.103 ms、CSR 0.344 ms。行列格納容量は Dense 2,097,152 B、CSR 29,688 B。COO 組み立てと入出力ベクトルはこの計測に含めない。

**完了条件:** Dense 版との比較、SPD 系の残差と収束、非収束・不正入力の扱い、メモリ使用量と実行時間の計測。Physics 側の既存 Solver と責務を整理してから共通化する。

**応用:** FEM、Implicit Cloth、Projective Dynamics、大規模最適化。

### 拡張計画 7. Phase 4 — 離散微分幾何学

- [x] **4.1 Cotangent Laplacian / Mass Matrix** — 三角形メッシュの離散演算子。
- [x] **4.2 Gaussian / Mean Curvature** — 角度欠損、面積、離散 Laplacian に基づく曲率。
- [x] **4.3 Principal Curvature** — 主曲率・主方向の推定。
- [x] **4.4 Geodesic Distance** — 辺長による Dijkstra 法と Heat Method。
- [ ] **4.5 Parallel Transport / Discrete Exterior Calculus** — 利用要件に応じて追加。

**配置:** `Math/DifferentialGeometry/TriangleMesh.h`。頂点座標と三角形インデックスを受け取って所有し、辺の接続と頂点の面扇を検証する。Renderer や Physics の型に依存せず、Phase 3 の CSR と Jacobi 前処理付き PCG を再利用する。

剛性行列は `K = -MΔ` の符号規約で、集中質量は三角形面積の 1/3 を各頂点に割り当てる。曲率は内部頂点で評価し、境界では積分境界曲率 `π-Σθ` を返す。主曲率は法線変化を接平面上の対称作用素に当てはめ、主曲率が等しい点では主方向を未定義とする。

Heat Method は連結成分ごとに平均辺長から拡散時間を決める。熱勾配から向きを求め、Poisson 系では成分ごとに一つの始点の値を固定し、対応する行と列を対称に除去して定数零空間を除く。始点のない成分は距離 `+∞`、非収束時は `nullopt`。距離はメッシュ解像度と拡散時間に依存する近似値。

`Root/Tests/MathExpansionPhase4Tests.cpp` で float／double の定数場、対称性、平面・球面の曲率、円筒の主方向、境界・退化入力、直線距離と球面の四分円弧、複数始点と非連結成分を検証した。

**完了条件:** 平面・球面での曲率、定数場の Laplacian、行列の対称性、境界・退化三角形の扱い、測地線の解析解との比較。Heat Method では連結成分と Poisson 系の零空間を処理する。

**応用:** メッシュ平滑化、形状解析、曲面上の距離、Cloth、曲面流体。

### 拡張計画 8. Phase 5 — 信号処理・レンダリング数学

- [x] **5.1 FFT2D / FFT3D** — 軸別の計画、stride、呼び出し側の作業領域を使う。
- [x] **5.2 Real FFT / FFT Plan** — 実数の片側スペクトルと逆変換、回転因子・並べ替えを再利用する計画。
- [x] **5.3 Bluestein FFT / STFT / Window** — 任意長 FFT と矩形・Hann・Hamming 窓付き STFT。
- [x] **5.4 SH Projection / Rotation / Convolution** — 既存実 SH の符号・軸・添字規約を維持して2次まで扱う。
- [x] **5.5 Owen Scrambling / MIS / Blue Noise** — Sobol の接頭辞依存の置換、二戦略の MIS、既存 Poisson Disk の再現性を確認。
- [x] **5.6 SIMD / GPU FFT** — float の SSE2 バタフライと、OpenGL Compute のバッチ FFT。

**配置:** `Signal/FourierND.h`、`Signal/FftPlan.h`、`Sampling/Scrambling.h`、`MathGraphics.h`、`Renderer/Compute/GPUFourierTransform.h` と OpenGL Compute Shader。

FFT は順変換に負の位相を使い、逆変換だけを長さで割る。多次元変換は行優先で軸ごとの stride を要素数で受け取り、余白を維持する。実数 FFT は複素計画で計算して共役対称な半分だけを公開する。STFT はパディングなしの完全フレームを出力し、窓の振幅補正は呼び出し側で行う。

SH の射影はサンプルの立体角で積分し、回転は (f(Rᵀ·d)) の規約で実行する。畳み込みは軸対称カーネルの各次数の係数を使う。ブルーノイズ点群は既存の `PoissonDiskSample2D` を使う。

OpenGL は一つのワークグループで一つの1次元変換を行い、float の複素数をバッチ処理する。長さは1〜256の2の累乗。GPU バッファは既存 Encoder の Storage Barrier で後続処理に引き渡す。多次元・任意長の GPU 実行および他の GPU バックエンドは今後の作業とする。

MSVC x64 Debug／Release の全体ビルド、数学テスト一式、Phase 5 の `/W4 /WX` 単独テストが成功した。`Root/Root` を作業ディレクトリとして、Release の `../x64/Release/RavenUIGPUTests.exe --opengl-compute` で GPU を検証できる。

GeForce RTX 3080 の OpenGL 4.3 で16バッチ×256複素要素を比較した。CPU 順変換は5回中央値でスカラー 34.0 µs、SSE2 24.4 µs。GPU 順変換のタイムスタンプは 11.264 µs、バッファ生成・転送・読み戻し待ちを含むホスト側の計測は 4136.9 µs（各1回）。CPU スカラー版との最大絶対誤差は GPU が 1.63e-5、SSE2 が 0。GPU の逆変換で入力への復元も確認した。

**完了条件:** DFT との比較、FFT/IFFT 往復、Parseval の等式、実数入力の共役対称性、非正方形・非立方体の多次元変換、SH の直交性・回転整合、CPU/GPU 誤差と性能の計測。

**応用:** FFT Ocean、Convolution Bloom、Spectral Fluid、Convolution Reverb、Light Probe、Path Tracing。周期境界を仮定するスペクトル解法は適用条件を明記する。

### 拡張計画 9. Phase 6 — 高度な数学体系（選択実装）

- [ ] **6.1 Interval / Affine Arithmetic** — 外向き丸めと保守的な誤差境界。CCD・曲線交差へ応用。
- [ ] **6.2 Tensor Algebra** — 二階・四階テンソル、縮約、座標変換。材料構成則は Physics 側。
- [ ] **6.3 Control Theory** — PID、State Space、Kalman Filter。車両・キャラクター制御。
- [ ] **6.4 Wavelet / DCT** — Haar、Daubechies、離散コサイン変換。圧縮・多重解像度解析。
- [ ] **6.5 Geometric Algebra** — Clifford Algebra、Rotor、Motor、PGA。既存回転表現を置換する前提にはしない。
- [ ] **6.6 Special Functions / Polynomial Algebra** — Bessel、Gamma、Beta、Bernstein、Sturm 列など、用途に応じて追加。

**今回実装した選択範囲**

- [x] **6.1 区間演算** — `Precision/Interval.h`。有限端点の閉区間を扱い、加減乗除の境界を `nextafter` で外側へ広げる。丸めモードを変更せず、ゼロを含む除数や有限端点で包めない結果は失敗とする。IEC 559 準拠の演算を前提とし、fast-math や非正規化数のゼロ化を使う構成は包含保証の対象外。
- [x] **6.4 Haar／DCT** — `Signal/OrthonormalTransforms.h`。Haar は2の累乗長を DC、粗い詳細、細かい詳細の順に変換する。任意の正の長さの DCT-II と逆 DCT-III は直交正規化し、2N の鏡映拡張を既存 FFT 計画で処理する。作業領域は入力と別領域で呼び出し側が確保する。
- [x] **6.6 Bernstein 多項式** — `Approximation/Bernstein.h`。de Casteljau 評価、左右の再パラメータ化、区間演算と制御点の凸包による値域境界を追加した。値域は保守的な包含であり、同じパラメータを何度も使うため真の値域より広くなる場合がある。

`Root/Tests/MathExpansionPhase6Tests.cpp` では float／double の丸め境界、Haar／DCT の往復とエネルギー、係数の間引き、既存 Bézier 評価との一致、Bernstein 分割と値域の包含を確認した。MSVC x64 Debug／Release の全体ビルド・数学テストと、Phase 6 の `/W4 /WX /fp:strict` 単独テストが成功した。

**完了条件:** 各数学体系の恒等式、解析解、境界条件、異常値、既存機能との整合を検証する。実際の利用先を決めてから API を確定する。

### 拡張計画 10. 設計・テスト共通方針

- Math は純粋な数学演算を担当し、Scene、PhysicsWorld、GPU リソースへの依存を持たない。
- Geometry はメッシュ接続と組み立て、Physics は材料・拘束・境界条件、Compute/RHI は GPU 実行を担当する。
- 既存の `Raven::math`、型・命名規約、`.h` / `.inl` 構成を優先する。新規ディレクトリ名は候補であり確定ではない。
- float/double、座標系、行列・Quaternion の規約、正規化、許容誤差、失敗時の契約を明記する。
- 既知解、数学的恒等式、退化入力、ランダム入力、参照実装比較をテストする。
- 最適化は正しさを確認してから行い、SIMD/GPU 化の前後で計測する。
- 各タスクは既存コード・テストの重複確認 → API 設計 → 実装 → テスト → 利用例 → 必要な性能計測の順に進める。

### 拡張計画 11. 調査根拠と制約

主要参照ファイル（調査時 HEAD 固定）:

- [Signal/Fourier.h](https://github.com/kou42/Raven/blob/677f8da0914dec536f4a47ca82c2c1ccc3c5d90c/Root/Root/Raven/Math/Signal/Fourier.h)
- [Signal/Fourier.inl](https://github.com/kou42/Raven/blob/677f8da0914dec536f4a47ca82c2c1ccc3c5d90c/Root/Root/Raven/Math/Signal/Fourier.inl)
- [Numerical/LinearAlgebra/DenseSVD.h](https://github.com/kou42/Raven/blob/677f8da0914dec536f4a47ca82c2c1ccc3c5d90c/Root/Root/Raven/Math/Numerical/LinearAlgebra/DenseSVD.h)
- [Numerical/LinearAlgebra/DenseEigen.h](https://github.com/kou42/Raven/blob/677f8da0914dec536f4a47ca82c2c1ccc3c5d90c/Root/Root/Raven/Math/Numerical/LinearAlgebra/DenseEigen.h)
- [Numerical/LinearAlgebra/DenseIterativeSolver.h](https://github.com/kou42/Raven/blob/677f8da0914dec536f4a47ca82c2c1ccc3c5d90c/Root/Root/Raven/Math/Numerical/LinearAlgebra/DenseIterativeSolver.h)
- [MathQuatanion.h](https://github.com/kou42/Raven/blob/677f8da0914dec536f4a47ca82c2c1ccc3c5d90c/Root/Root/Raven/Math/MathQuatanion.h)
- [MathGraphics.h](https://github.com/kou42/Raven/blob/677f8da0914dec536f4a47ca82c2c1ccc3c5d90c/Root/Root/Raven/Math/MathGraphics.h)
- [Calculus/VectorCalculus.h](https://github.com/kou42/Raven/blob/677f8da0914dec536f4a47ca82c2c1ccc3c5d90c/Root/Root/Raven/Math/Calculus/VectorCalculus.h)
- [Sampling/LowDiscrepancy.h](https://github.com/kou42/Raven/blob/677f8da0914dec536f4a47ca82c2c1ccc3c5d90c/Root/Root/Raven/Math/Sampling/LowDiscrepancy.h)
- [AutomaticDifferentiation/HyperDual.h](https://github.com/kou42/Raven/blob/677f8da0914dec536f4a47ca82c2c1ccc3c5d90c/Root/Root/Raven/Math/AutomaticDifferentiation/HyperDual.h)

調査はファイル構成・主要 API・一部実装の静的確認に基づく。全実装、呼び出し箇所、テスト網羅性、ビルド、性能・精度の実測は未確認。実装着手時には最新 HEAD と既存ロードマップを再確認すること。優先順位、配置候補、完了条件は提案であり、元の調査時点ではリポジトリへの変更は行っていない。
