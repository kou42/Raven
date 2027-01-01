# Raven Math Phase 00 — Baseline

調査基準: master `faf5ce291cf8487d1a89af0d8cffa4da2b50b3b5`  
対象: [Math Roadmap](Raven_Math_Roadmap.md) Phase 00-A〜D  
状態: 静的調査・設計基準策定。実行ベースライン未採取。

## 00-A. 既存 API と依存

Root/Root/Raven/Math の全6ヘッダーを確認。Git tree で全6 cpp の存在・サイズを確認した。Math.cpp、MathMatrix.cpp、MathUtility.cpp は0 byte、MathVector.cpp は空 namespace、MathQuatanion.cpp と TransformMath.cpp は実装あり。

| ファイル | 公開 API |
|---|---|
| Math.h | float Pi, Epsilon; ToRadians, ToDegrees, NearlyEqual |
| MathVector.h | Vec2/3/4: default/component/scalar constructor, Vec3(Vec2,z), Vec4(Vec3,w), index, unary +/-、vector +/-、scalar */、compound assignment、==/!=、LengthSq、Length、Normalized、Dot、scalar-left multiplication。Vec2/3: Normalize、Cross、Lerp |
| MathMatrix.h | Mat3: constructor、Identity、index、+/-、scalar/vector/matrix multiplication、Transposed、Determinant、Inversed。Mat4: constructor、Identity、index、vector/matrix multiplication、Transposed、Translation、Scaling、RotationX/Y/Z、Perspective、Orthographic、LookAt |
| MathQuatanion.h | Quat: constructor、Identity、FromAxisAngle、FromEulerXYZ、ToEulerXYZ、quaternion/scalar multiplication、addition、LengthSq、Length、Normalized、Normalize、Conjugate、Inversed、Rotate、ToMat3/4、Dot、Lerp、Slerp |
| MathUtility.h | Translate、Scale、QuaternionToMatrix、Rotate |
| TransformMath.h | IsFiniteAffine、TryInverseAffine、TryDecomposeTRS |

依存: Math.h → cmath; MathVector → Math; MathMatrix → Math/MathVector; MathQuatanion → Math/MathMatrix; MathUtility → 上記4ヘッダー; TransformMath → MathMatrix。確認した Math ヘッダーに Physics/Graphics への逆依存なし。

全既存型は float 固定。TransformMath.cpp は中間演算に double を利用。既存型のレイアウト、公開フィールド、演算子、名前（MathQuatanion の綴りを含む）を無関係に変更しない。

### 既存契約・リスク

- Epsilon=1e-6f は用途別許容誤差で machine epsilon ではない。NearlyEqual は絶対誤差のみ。既存2/3引数の挙動を変更せず相対誤差 API を追加する。
- Vec の LengthSq は極端な入力で overflow/underflow の可能性。Normalized は長さが eps 以下ならゼロ。Quat は Identity を返す。
- Vec の index は (&x)[i] に依存し、別メンバー間のポインタ演算は標準上安全な配列アクセスではない。別マイルストーンで検討。
- Mat3::Inversed と Quat::Inversed は assert に依存。Release で不正入力を防げない。Try 系を別途検討。
- QuaternionToMatrix は入力を正規化しない一方 Quat::ToMat3/4 は正規化する。無条件の統合は避ける。
- Quat::FromAxisAngle はゼロ軸の扱いを明文化する余地あり。Slerp は単位 quaternion 前提を明記する候補。
- Mat4 は row-major 格納、列ベクトル積。Scene TRS は T*Rx*Ry*Rz*S、Quat::FromEulerXYZ は Rz*Ry*Rx。統一名で意味を変更しない。
- TransformMath は有限アフィン、相対特異性判定、失敗時出力維持、shear/ゼロ scale 拒否（TRS 分解）、反射を負 X scale へ正規化。既存契約を維持する。

## 00-B. 重複・責務

| 確認したファイル | 確認事項・方針 |
|---|---|
| Physics/Numerical/Interpolation/Interpolation.h/.cpp | double InterpolateLinear は std::lerp、Bilinear/Trilinear はその合成。Phase 09 で共通化候補、配列順・外挿を維持 |
| Physics/Numerical/Operators/GridDifferential.h | Gradient、Divergence、CurlEdgesToFace、CurlFacesToEdge、Laplacian。MAC/Yee、境界、配置を扱うため Physics に維持 |
| Physics/Numerical/Linear/LinearSolver.h, LinearSolveTypes.h | LinearOperator、Solve/SolveStatic、LinearNorm、Jacobi/CG/JacobiPreconditionedCG、再利用 Workspace、Status。Phase 20 で重複実装を避ける |
| Physics/Numerical/Execution/CPU/CpuDotProduct.h | Serial/Simd/Jobs、借用 JobSystem、Workspace。純粋な reduction のみ共通化候補、Jobs 依存は Math に持ち込まない |
| Physics/Collision/CollisionDetection.h | 最近接点・符号付き距離を用いる manifold API。Entity/Collider/Contact の責務は維持 |
| Physics/Collision/StaticMeshTriangleBVHQuery.h | world/local 変換と BVH query。純粋幾何のみ抽出候補 |
| UI/Svg/SvgPathImporter.h | Q/T/C/S/A を含む adaptive tessellation の記載。Phase 14 で実装・誤差契約を確認してから抽出 |
| Physics/Conservation/MassProperties/PrimitiveMassProperties.h | 質量・密度・慣性の解析式。物理単位と domain 型は維持 |
| Renderer/Mesh/MeshGeometry.h | CPU 頂点・index・bounds cache、所有権と更新規約。Math へ移さない |

上記は代表的なヘッダーと一部実装の調査であり、全呼び出し元・全ドメイン実装の検索完了を意味しない。移管前に対象関数の利用箇所とテストを追加調査する。

### Phase 対応表

既存 = 対応する機能あり（Phase 完了を意味しない）、候補 = 部分機能・共通化候補、未確認 = 調査範囲で汎用 API を確認できず。

| Phase | 状態 | 根拠・次の確認 |
|---|---|---|
| 01 | 既存 | Pi/Epsilon |
| 02 | 候補 | std::sqrt 等の直接利用 |
| 03 | 未確認 | 丸め・剰余 API |
| 04 | 既存 | NearlyEqual、TransformMath の有限性判定 |
| 05 | 未確認 | 整数・bit API |
| 06 | 候補 | Quat/Mat の std::sin/cos/atan2/asin/acos/tan |
| 07 | 未確認 | 指数・対数 API |
| 08 | 既存 | ToRadians/ToDegrees |
| 09 | 既存 | Vec/Quat Lerp、Numerical Interpolation |
| 10 | 未確認 | Easing |
| 11 | 未確認 | Robust predicate |
| 12 | 候補 | Vec Dot/Cross/Length、衝突距離 |
| 13 | 候補 | CollisionDetection、BVH query |
| 14 | 候補 | SvgPathImporter |
| 15 | 候補 | GridDifferential（別責務） |
| 16 | 未確認 | 適応微分 |
| 17 | 未確認 | 汎用求積 |
| 18 | 未確認 | 適応求積 |
| 19 | 未確認 | 汎用求根 |
| 20 | 既存 | Mat3 determinant/inverse、LinearSolver/Norm |
| 21 | 候補 | Grid Gradient（別責務） |
| 22 | 未確認 | 汎用 Jacobian/Hessian |
| 23 | 既存 | GridDifferential（別責務） |
| 24 | 未確認 | Dual |
| 25 | 未確認 | Reverse AD |
| 26 | 未確認 | 汎用 ODE（物理積分は別途調査） |
| 27 | 未確認 | 汎用最適化 |
| 28 | 候補 | 物理拘束の利用先、詳細未調査 |
| 29 | 未確認 | 乱数 |
| 30 | 未確認 | 汎用 sampling |
| 31 | 未確認 | Noise |
| 32 | 未確認 | 統計・信号処理 |
| 33 | 候補 | Mat4 projection、Renderer 側は追加調査 |
| 34 | 未確認 | 多項式近似 |
| 35 | 未確認 | FastMath |
| 36 | 候補 | CpuDotProduct の Simd |
| 37 | 候補 | TransformMath の double 中間演算（決定論ではない） |
| 38 | 候補 | TransformMathTests、既存 CI |

## 00-C. 設計基準

- Raven.Common.props: LanguageStandard=stdcpp23、ConformanceMode=true、NOMINMAX、UTF-8。Raven.Library.props: v143、Release NDEBUG/WholeProgramOptimization/IntrinsicFunctions。実際のコンパイラバージョン・FP mode は実行環境で記録する。
- Raven.Foundation.vcxproj が Raven.Foundation.Items.props を import。Math の6 cpp/6 h は Foundation に登録済み。新規ファイルは Items.props、filters、structure.txt を同期する。今回文書のみなので変更不要。
- Raven::math、PascalCase、AGENTS.md の命名規約を採用。通常 .h/.cpp、テンプレート .h/.inl。既存 inline を一括移動しない。
- 新規スカラーは float/double、整数は別制約。long double は実装の精度差を考慮し、必要な API で明示対応する。既存 Vec/Mat/Quat は維持。
- C++23 の concepts、std::numbers、標準数学関数を活用。constexpr は実際に定数評価できる演算に限定。標準数学関数全般が C++23 で constexpr とは仮定しない。
- 既存 Pi/Epsilon の型・値を保持。型別定数は衝突しない名前（例 PiV<T>）を Phase 01 で確定する。Epsilon と MachineEpsilon を分離。
- 角度は radian、度変換は明示。行列・回転順・座標系は各 API に記載。
- 標準数学 API は標準関数の定義域・特殊値契約を尊重。Safe/Try は別契約とし、NaN や大きな定義域逸脱を無条件に隠さない。
- NearlyEqual の新 API は絶対/相対許容誤差を区別、非有限値と負の tolerance の契約を明記。既存版は維持。
- 反復法は名前付き Result、Status（Converged、InvalidInput、IterationLimit、EvaluationLimit、NonFinite、Breakdown 等から必要なもの）、評価回数・残差/推定誤差を返す。既存 LinearStatus を無理に置換しない。
- callable はテンプレートで受け、複数評価時に繰り返し move しない。不要な確保・間接呼び出しを避け、必要な Workspace は所有権・同時利用制約を明記。
- Fast/Precise/Deterministic は通常 API と別契約。性能・誤差を測定するまで採用しない。Math は標準ライブラリと CPU intrinsic を基本依存とし、Physics/Graphics/Scene/JobSystem に逆依存しない。

## 00-D. テスト・測定基準

既存 Root/Tests/TransformMathTests.cpp は独立 main を持ち、TRS 再構成、逆行列、反射、gimbal lock 付近、shear、特異・非有限・極小 scale、失敗時出力維持を assert で検証する。NDEBUG では assert 内の呼び出しも消えるため、新規テストは Release でも評価される明示的な失敗判定と非ゼロ終了コードを使用する。

既存 .github/workflows/windows-build.yml は Debug/Release x64 の build-windows.ps1、Scene/UI 等の回帰テストを実行。Math 専用実行ステップは確認できなかった。Phase 01 で独立 CPU テストの追加・登録方法を承認対象にする。既存 TransformMathTests の変更は今回行わない。

### 再現手順（未実行）

Visual Studio Developer PowerShell、リポジトリルートから:

```powershell
New-Item -ItemType Directory -Force artifacts/math | Out-Null
cl /nologo /std:c++latest /EHsc /utf-8 /DNOMINMAX /I Root/Root /Fe:artifacts/math/TransformMathTests.exe Root/Tests/TransformMathTests.cpp Root/Root/Raven/Math/TransformMath.cpp Root/Root/Raven/Math/MathQuatanion.cpp
if ($LASTEXITCODE -ne 0) { throw "Math baseline compile failed" }
& ./artifacts/math/TransformMathTests.exe
if ($LASTEXITCODE -ne 0) { throw "Math baseline test failed" }
```

上記は assert 有効の単独テスト候補。実行環境で /std オプションの対応状況を確認する。Foundation 全体の確認には既存 scripts/build-windows.ps1 -Configuration Debug -Platform x64 と Release を使用する。

| 評価 | 基準 |
|---|---|
| 基本関数 | 解析値・端点・符号付きゼロ・NaN/Inf・最大/最小正規/非正規値、定義域外 |
| 精度 | abs error、rel error（参照ゼロは別扱い）、ULP（有限値、±0 規約）、RMS、最大誤差と入力 |
| 微分 | x^3 の x=2 で12、sin の導関数 cos、刻み幅半減時の収束次数（丸め誤差支配前） |
| 積分 | x^3 の [0,2] で4、sin の [0,pi] で2、逆区間、ゼロ幅、非収束・評価上限 |
| 求根・線形 | 残差、重根、特異/悪条件、SPD 前提、停止状態 |
| AD | 解析勾配との比較、連鎖律、非微分点の仕様 |
| ODE | 解析解、刻み幅半減、安定性、保存量（手法に応じて） |
| 性能 | Release、固定 seed、入力分布、warmup、複数回、中央値、latency/throughput、最適化による消去防止 |
| 再現性 | commit、CPU、OS、compiler/version、flags、FP mode、FMA、入力 seed、参照ライブラリ/version |

高精度参照は必要に応じて MPFR 等をテスト専用に使用。標準関数との一致のみを精度保証にしない。閾値は Phase ごとに入力範囲と用途に応じて決定し、一律の ULP 保証を設けない。

## 結果・残課題

- 00-A: Math 公開 API と直接依存を静的に棚卸し。全呼び出し元の網羅調査は未完。
- 00-B: 代表的な重複候補と責務を整理。移管時に実装・利用箇所を追加調査する。
- 00-C: C++23、Foundation、互換性、数値契約の基準を策定。
- 00-D: 既存テスト・CI と再現手順・測定基準を整理。GitHub コネクタはローカル MSBuild/実行環境を提供しないため、コンパイル・テスト・性能実測は未実施。新規テスト実行基盤も未実装。

Phase 00 は静的成果物をレビュー可能な状態とするが、実行ベースラインと網羅的な呼び出し元調査を完了扱いにしない。Phase 01 開始前に実行環境での基準採取または未検証の明示的な受容が必要。Phase 01 の候補は MathConstants のみとし、既存 Pi/Epsilon の互換性テストを優先する。
