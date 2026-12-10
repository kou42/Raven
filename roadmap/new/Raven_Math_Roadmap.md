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
- 既存の [数値物理ロードマップ](Raven_NumericalPhysicsCore_Roadmap.md) と整合させる。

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
