# RA00 RavenAIの実装基準

- 作成日: 2026-12-30 JST
- 基準: master [3921c227](https://github.com/kou42/Raven/commit/3921c227)（PR #668）
- 計画: [RavenAI_Implementation_Roadmap.md](RavenAI_Implementation_Roadmap.md) のRA00。共通基盤の基準は [RC00_Baseline.md](RC00_Baseline.md)
- 出典: 特に記載がない事実は、基準commitのソースを読んだ結果。パスは `Root/Root/Raven/` からの相対

## 1. 既存基盤の対応表

| 対象 | 確認した事実 | RA01・RA02での扱い |
|---|---|---|
| Experiment/Contracts | Observation、Action、ExperimentSchema、StepResultを実装済み（RC01）。値はFloat64だけ。欠測のある観測はPartialで、学習には使えない | そのまま利用し、AI用の観測型を作らない |
| Experiment/Core | 存在しない。RC02Aの環境とRunnerは未実装 | 閉ループの評価は対象外 |
| Math/Numerical/LinearAlgebra/DenseMatrix.h | 次元はコンパイル時に固定。動的確保なし | 実行時の形状は扱えないため新しい型を追加し、DenseMultiplyを参照値に使う |
| Math/AutomaticDifferentiation/Reverse | Tapeはノードを記録する方式で、同時利用は不可。Exp、Log、Abs、四則演算、比較があり、TanhとReLUの関数はない | 勾配の検算だけに使う。TanhはExpで、ReLUは比較で組み立てる |
| Math/Random | SplitMix64、Pcg32、Xoshiro256StarStar、SampleUniform、Shuffleは、環境が違っても同じ列を返す契約 | 重みの初期値、sampleの順序、合成データに使う |
| Math/Numerical/Optimization | 目的関数全体を評価する最適化。mini-batchの更新はない | SGDを追加する |
| Math/Tensor | 幾何と応力の計算が対象 | 学習用の行列とは混ぜない |
| Core/Jobs/Graph | 並列実行の基盤 | 使わない。並列化はRA09 |

`Root/Root/Raven` と `Root/Tests` を、namespace Raven::ai、MatMul、BatchMatrix、logsumexp、softplus、neural、perceptron、sigmoid、backpropで検索し、該当は0件だった。

## 2. 所属と依存

- 追加先は `AI/`、登録先はRaven.Runtime。計画書3.1節の「AIの具象学習器をFoundationに持ち込まない」に従う。
- AIが参照する既存コードは `Experiment/Contracts`、`Math/Random`、標準ライブラリだけ。Scene、Window、Renderer、Dataには依存しない。
- CPUのテストに必要な既存の翻訳単位は `Experiment/Contracts/ExperimentSchema.cpp` の1つ。

## 3. 数値の契約

| 項目 | 規則 |
|---|---|
| 行列 | 行優先の2次元。行がsample、列が特徴。1つの上限は64 MiB |
| 精度 | 行列計算はfloatとdouble。モデル、学習、推論はdouble |
| 検査 | 空、形状違い、重なり、NaN、Infを計算前に拒否し、出力先を変更しない。計算結果の桁あふれはNumericalFailureで区別し、出力先は使用できない |
| 順伝播 | Y = X·Wᵀ + b。X[B, Din]、W[Dout, Din]、b[1, Dout] |
| 逆伝播 | dW = dYᵀ·X、db = dYの列ごとの合計、dX = dY·W |
| 平均化 | 損失で1/Bを1回だけ掛ける。逆伝播とOptimizerでは平均しない |
| 損失 | 連続値は成分の二乗誤差の合計、離散行動はlogitの二値交差エントロピーの合計。それぞれに重みを付ける |
| 二値交差エントロピー | max(z, 0) - y·z + log(1 + exp(-abs(z))) と等価な形 |
| 更新 | v ← μv + g、θ ← θ - ηv。勾配全体のノルムの制限は任意 |
| 初期値 | ReLUの隠れ層はHeの一様分布、それ以外はGlorotの一様分布。バイアスは0 |
| 微分できない点 | ReLUの0での微分は0。勾配の検算では0付近を避ける |

モデルの上限は、1層の幅4096、隠れ層8。学習中の重みと推論用の重みは別の領域に置き、推論は変更しないコピーだけを読む。

## 4. 追従の課題

| 項目 | 内容 |
|---|---|
| 観測 | 目標の相対位置[m]の2成分、速度[m/s]の2成分。座標はWorldのXZ |
| 行動 | Move 2成分（長さ1以内）、Run（0または1） |
| ルール | 目標の方向へ移動し、速度に比例して弱める。距離0.25 m以内で停止、4 mを超えたら走る |
| 観測の範囲 | 位置は±8 m、速度は±5.5 m/s（CharacterControllerConfigのRunSpeedの既定値）の一様乱数 |
| 分割 | 学習2048件（seed 1001）、検証512件（2002）、評価1024件（3003）。重みはseed 42、順序は77 |
| 比較の基準 | 学習データのMoveの平均と、Runの多数派を常に返す方策 |
| 指標 | Moveの平均二乗誤差と平均絶対誤差、Runの適合率、再現率、F1 |

計画書のFeatureSetの候補は10〜32次元だが、RC00のNavigation案の観測に合わせて4次元とした。接地、壁、カメラなどの特徴は、Characterへ接続するRA04Bで追加を判断する。

成功と失敗、done、truncated、時間刻みは環境の規則なので、RC02Aで決める。RC00の案は、目標到達でterminal、時間上限でtruncated。

## 5. 合格条件

| 対象 | 条件 |
|---|---|
| 行列計算 | 手計算と一致。DenseMultiplyとの差がfloatで2e-5、doubleで1e-13以内 |
| 勾配 | 中心差分（刻み1e-5）とReverseTapeの両方に対し、相対1e-5または絶対1e-7以内 |
| 線形回帰 | 係数の誤差1e-9以内 |
| XOR | 4点すべてを正しく分類 |
| 追従 | 評価データで、平均行動よりMoveの誤差が小さく、多数派よりRunの正解数が多い。Runの両方のクラスを予測する |
| 失敗 | 不正な学習率、発散、未収束、過学習、取消、形状違い、非有限値を区別して返す |

モデルの版、停止と再開の判定はRA04A、episode単位の分割と閉ループの指標はRA03以降で扱う。

## 6. Characterへ方策を接続する位置（RA04Bの候補）

CharacterControllerDemoLayer::OnUpdateは、次の順に処理する（`Character/Debug/CharacterControllerDemoLayer.cpp` 460〜490行）。

1. ReadDefaultPlayerInputでキーボードとGamepadを読む。
2. ApplyCameraRelativeMovementで、MoveをカメラのYawを基準にWorldのXZへ変換する。
3. UpdateWithMovingPlatformsへm_ResolvedInputを渡す。

- 接続の候補は2と3の間。追従の課題のMoveはWorldのXZなので、カメラの変換を2回適用しない。
- このLayerの時間刻みは、描画フレームの時間を0〜0.05秒に制限した値。固定の判断tickではない。
- Dashは押した瞬間を検出する（CharacterDashAction.h）。Jumpは押している間、接地するたびに発動する（CharacterController.cpp 688行）。同じ要求を複数フレーム保持すると結果が異なる。
- HorizontalVelocityOverrideは通常の加減速を置き換えるため、方策の出力にしない。
- 巻き戻しの状態にm_ResolvedInputは含まれる。方策の内部状態は含まれないため、RA07で登録する。

## 7. 未確認と保留

| 項目 | 分類 |
|---|---|
| 目標への到達率、衝突 | RC02Aが必要。今回は行動の一致だけを示す |
| 本人の操作の再現 | 未評価。RA03とRA04B |
| Characterへ接続したときのAnimationとカメラへの影響 | RA04Bで実測 |
| float32のモデル、SIMD、並列化、GPU | RA09で計測してから判断 |
| 外部の学習ライブラリ | 採用していない。比較もしていない |

## 8. 検証手順

```powershell
./scripts/test-windows-raven-ai.ps1 -Configuration Debug
./scripts/test-windows-raven-ai.ps1 -Configuration Release
```

Linuxでは次を実行する。AiModelTestsとAiPolicyTestsも同じ引数でリンクする。

```bash
g++ -std=c++23 -O2 -Wall -Wextra -Wconversion -Wshadow -Werror -IRoot/Root Root/Tests/AiNumericsTests.cpp \
  $(find Root/Root/Raven/AI -name '*.cpp') Root/Root/Raven/Experiment/Contracts/ExperimentSchema.cpp -o AiNumericsTests
./AiNumericsTests
```

## 9. 検証結果（2026-12-30 JST）

RA01とRA02の実装に対する結果。数値は各テストの出力による。

| 環境 | 対象 | 結果 |
|---|---|---|
| Linux、g++ 13.3 -O2、clang++ 18.1 -O2、g++のASanとUBSan | 新しい3テスト | 4,487件、失敗0 |
| Windows、MSVC 19.51.36260、Debug / Release（commit e6fde307） | 新しい3テスト | 各4,487件、失敗0、警告0 |
| 同上 | Root全体のビルド | 両方とも終了コード0。AI由来の警告0 |
| 同上 | math（-TestsOnly）、control、jobs、scene-rewind、Character velocity | すべて終了コード0 |
| GitHub Actions（commit 3acce416） | Windows Build Debug / Release | 成功 |

commit 3acce416で追加した、隣り合うViewの検査3件は、Linuxのg++だけで実行した（失敗0）。

| 指標 | 結果 |
|---|---|
| 勾配の最大絶対誤差 | 中心差分と3.54e-11、ReverseTapeと2.22e-16（Linux） |
| 線形回帰、XOR | 117 epoch、41 epochで目標の損失に到達 |
| 追従のMove（評価データ） | 平均二乗誤差0.00357、平均絶対誤差0.0467。平均行動は0.496、0.641 |
| 追従のRun（評価データ） | 適合率0.989、再現率0.985、F1 0.987。多数派だけの予測はF1 0.885 |
| 学習時間（60 epoch、3840回更新） | Windows Release 752 ms、Debug 5732 ms |
| 推論時間（[4, 32, 32, 3]、1件） | Windows Release p50 3.2 us、p95 3.3 us。Debug p50 27.1 us、p95 27.6 us |

時間はIntel Core i9-10900Kで1回だけ測定した。合否の条件ではない。

Root全体のDebugビルドの警告20件は、AstroWorldSelfTests.cppのC4244とリンカーのLNK4098。mathのReleaseの警告5件は、MathScalar.inlとDenseIterativeSolver.inlのC4723。どのファイルもRA00〜RA02では変更していない。
