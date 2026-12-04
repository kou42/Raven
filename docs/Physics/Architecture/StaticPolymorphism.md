# Static Polymorphism

状態: 目標設計。C++20 Concepts + Policy-Based Designを中心とする。

## 規約
| ID | 規約 |
|---|---|
| SP-01 | セル・粒子単位Hot Loopでvirtual、関数ポインタ、std::functionを原則避ける |
| SP-02 | Conceptsで必要最小限の型契約を表現する |
| SP-03 | float/doubleは必要な組み合わせのみ対応 |
| SP-04 | 格子と演算を分離 |
| SP-05 | 演算とExecutionを分離 |
| SP-06 | CRTPは共通実装が必要な場合のみ |
| SP-07 | 実行時値を過剰にテンプレート化しない |
| SP-08 | Checked APIとKernelを分離 |
| SP-09 | CPU参照実装を維持 |
| SP-10 | Dense/Sparse/AMR固有Fast Pathを許容 |
| SP-11 | CPU/GPUは数値契約を共有 |
| SP-12 | 既存動的APIは移行まで維持 |
| SP-13 | Domainへの逆依存禁止 |
| SP-14 | Releaseで性能を計測 |
| SP-15 | 精度・保存則を優先 |

## 採用順序
関数テンプレート → Concepts → Policy → if constexpr → 特殊化 → 必要時CRTP。固定型で十分なら通常関数を使う。既存LinearOperatorのvirtual Applyはベクトル全体の粗粒度処理であり、機械的に廃止しない。

## コンパイル時と実行時
Scalar、Grid Access、Stencil、Preconditioner、CPU Executionの型は静的候補。解像度、spacing、dt、active tile数、AMR階層数、境界値、反復上限、許容誤差は実行時値。Solver/Backend選択は外側で行い、具体的な対応済み組み合わせへdispatchする。

## 概念例（新規API案、未コンパイル）
```cpp
template<class TGrid>
concept ReadableGrid = requires(const TGrid& grid, GridIndex index)
{
    typename TGrid::ValueType;
    { grid.Sample(index) } -> std::convertible_to<typename TGrid::ValueType>;
};

template<ReadableGrid TGrid, class TStencil, class TExecution>
bool ApplyStencil(const TGrid& input, TStencil stencil, TExecution& execution);
```
これは説明用の最小契約。実装時は出力View、配置、境界、非alias、halo幅を別契約にし、既存FieldViewの実際のAPIに合わせる。Conceptsは数学的正しさや高速化を保証しない。

## 移行方針
1. 既存GridDifferentialの公開APIを維持し、検証と内部演算を分ける。
2. 内部セルのStencilを関数テンプレート化し、境界処理は別経路へ。
3. Dense連続strideとSparse tile-localの具体経路を比較。
4. 補間・TransportをScheme Policy化し、保存型流束と非保存型移流を区別。
5. LinearOperatorの静的契約とJacobi/CG/PCGのテンプレート実装を追加し、旧Solveを互換入口として保持。
6. PreconditionerはSetup/ApplyとSPD要件を定義。Multigridはsmoother/transferの独立性を検証。
7. CPU Serialを基準にSIMD/Jobsを導入。GPUは別実装。

## 組み合わせ爆発
2精度×3格子×4 stencil×3境界×3実行方式は216通り。実際の利用組み合わせのみ生成し、明示的インスタンス化やCapability制約を検討する。コンパイル時間、バイナリサイズ、命令キャッシュ、ベクトル化診断を記録する。テンプレート本体は原則同名.inlへ分離する。
