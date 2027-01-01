# Raven CS0 — CSV06 include 依存解析

固定コミット `f9361aeb6a76e501712525007796482f2214e4e6`。Git tree の `Root/Root/Raven` 内 C/C++ ソースを対象とする。プロジェクトと登録は `Root/Root` の `.vcxproj` と直接 import する `.Items.props` を照合した。

## 再現

```powershell
python scripts/audit-cs0-includes.py --commit f9361aeb6a76e501712525007796482f2214e4e6 `
    --report artifacts/csv06/include-report.md --json artifacts/csv06/include-graph.json
```

JSON にファイル単位の全 include、行、条件、解決先、プロジェクト登録、循環を保存する。下の集計は重複 include 指示を数え、モジュール・プロジェクト間の表は重複を除いたファイル対を数える。

## 集計

- 対象 1457 ファイル、include 指示 6772 件、うち条件付き 96 件。
- 登録なし 0 ファイル、対象 tree に対応ファイルが見つからない登録 0 件（パス単位）、命名上の追跡済み生成物 2 ファイル。
- 同じパスの stem を持つヘッダーと `.inl` の2ノード循環 0 件。その他のファイル循環 1 件、ProjectReference 循環 0 件。

| 解決分類 | 件数 |
|---|---:|
| Raven 内部 | 3398 |
| 標準・外部候補（未解決） | 3328 |
| 追跡済みスコープ外 | 46 |

## 禁止依存の確認

| 規則 | 直接 | 到達経路の例 |
|---|---:|---|
| Math → Physics | 0 | 検出なし |
| Foundation → Runtime 専有ソース | 0 | 検出なし |
| Foundation → Runtime の ProjectReference | 0 | 検出なし |

## ProjectReference

| プロジェクト | 参照先 |
|---|---|
| Raven.Audio | Raven.Foundation |
| Raven.Data | Raven.Foundation |
| Raven.Diagnostics | Raven.Foundation, Raven.Network |
| Raven.Editor | Raven.Data, Raven.Diagnostics, Raven.Foundation, Raven.Runtime |
| Raven.Foundation | — |
| Raven.Graphics | Raven.Diagnostics, Raven.Foundation |
| Raven.Network | Raven.Data |
| Raven.Runtime | Raven.Audio, Raven.Data, Raven.Diagnostics, Raven.Foundation, Raven.Graphics |
| Root | Raven.Audio, Raven.Data, Raven.Diagnostics, Raven.Editor, Raven.Foundation, Raven.Graphics, Raven.Network, Raven.Runtime |

## 登録プロジェクト間の include

| 参照元 | 参照先 | ファイル対 |
|---|---|---:|
| Raven.Audio | Raven.Foundation | 1 |
| Raven.Data | Raven.Foundation | 7 |
| Raven.Diagnostics | Raven.Foundation | 1 |
| Raven.Diagnostics | Raven.Network | 1 |
| Raven.Editor | Raven.Data | 2 |
| Raven.Editor | Raven.Diagnostics | 5 |
| Raven.Editor | Raven.Foundation | 18 |
| Raven.Editor | Raven.Graphics | 25 |
| Raven.Editor | Raven.Runtime | 102 |
| Raven.Editor | Root | 1 |
| Raven.Graphics | Raven.Diagnostics | 8 |
| Raven.Graphics | Raven.Foundation | 41 |
| Raven.Network | Raven.Data | 4 |
| Raven.Runtime | Raven.Audio | 1 |
| Raven.Runtime | Raven.Diagnostics | 11 |
| Raven.Runtime | Raven.Foundation | 187 |
| Raven.Runtime | Raven.Graphics | 234 |
| Raven.Runtime | Root | 1 |
| Root | Raven.Audio | 1 |
| Root | Raven.Data | 38 |
| Root | Raven.Diagnostics | 19 |
| Root | Raven.Editor | 20 |
| Root | Raven.Foundation | 58 |
| Root | Raven.Graphics | 21 |
| Root | Raven.Network | 6 |
| Root | Raven.Runtime | 215 |

ProjectReference に到達経路のない include の例。

| 参照元 | 参照先 | ファイル対 | 例 |
|---|---|---:|---|
| Raven.Editor | Root | 1 | `Editor/Panels/StatisticsSnapshot.h` → `Core/Memory/AllocationMeasurement.h` |
| Raven.Runtime | Root | 1 | `UI/Core/UIContext.h` → `Core/Memory/AllocationMeasurement.h` |

## モジュール間の include

括弧内はファイル対数。

| 参照元 | 参照先 |
|---|---|
| Animation | Character (3), Core (11), Gltf (2), Math (11), Physics (2), Renderer (12), Scene (5) |
| Assets | Core (4), Renderer (7) |
| Audio | Core (1) |
| Character | Animation (7), Core (10), Gltf (8), Math (4), Physics (7), Renderer (9), Scene (24), UI (7) |
| Core | Assets (2), Audio (1), Diagnostics (3), Physics (4), Platform (3), Renderer (22), Scene (8), UI (16) |
| Data | Core (13) |
| Debug | Geometry (4), Physics (3), UI (1) |
| Diagnostics | Core (1), Editor (2), Network (2), Renderer (1) |
| Editor | Animation (4), Character (2), Core (22), Data (5), Diagnostics (5), Math (9), Physics (3), Renderer (19), Scene (45), UI (53) |
| Geometry | Math (49) |
| Gltf | Animation (20), Assets (3), Core (12), Math (15), Physics (3), Renderer (23), Scene (10) |
| Network | Data (7) |
| Physics | Animation (4), Core (49), Debug (2), Diagnostics (9), Math (42), Platform (4), Renderer (51), Scene (84), UI (7) |
| Platform | Assets (3), Core (19), Diagnostics (3), Math (1), Renderer (89), Scene (9), UI (4) |
| Renderer | Assets (2), Core (27), Diagnostics (5), Math (17), Physics (8), Platform (14), Scene (3) |
| Scene | Animation (10), Assets (2), Audio (1), Character (1), Core (22), Diagnostics (1), Gltf (2), Math (10), Physics (16), Renderer (38), UI (5) |
| UI | Animation (6), Assets (7), Core (15), Math (19), Renderer (20) |

## ヘッダー／同名 inl 以外のファイル循環

- `Core/Containers/HandlePool.h`, `Core/Containers/WeakHandle.h`

## 静的解析の境界

- 条件付き include は全分岐を保守的に加算した。構成・プリプロセッサの展開や、同時に成立する条件の判定は行わない。
- 引用形式では参照元直下を先に、両形式で追跡済みの `Root/Root/include` と `Root/Root` を照合した。標準ライブラリ、SDK、パッケージ、プロパティ展開、追加探索順は MSBuild 実行時に決まる。
- 追跡済み生成物は通常ソースとして扱う。未追跡生成物や強制 include、推移的な MSBuild import、マクロ展開後の include はこのグラフの外側。未解決は実装欠落やビルドエラーを意味しない。
- 同名ヘッダー／inl の相互 include は慣用的な構成も含む。他のファイル循環やプロジェクト境界越えは、ファイル所有と条件を照合するための静的候補。ビルド順序やリンク依存の証明は ProjectReference と個別に扱う。
