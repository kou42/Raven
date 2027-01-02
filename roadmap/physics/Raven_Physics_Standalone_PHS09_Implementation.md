---
schema_version: 1
id: raven-physics-standalone-phs09-implementation
title: "Raven Physics Standalone — PHS09 インストール・公開API・外部からの利用"
category: physics
document_type: implementation-record
parent_id: raven-physics-standalone
verification: partial
reviewed_at: "2027-01-02"
scope: "独立した物理ライブラリのインストール、find_package、公開APIと互換方針の文書化、外部からの利用のCI。"
status_evidence: "Linux GCC 13.3のCPU 4構成とOpenGL・Vulkan（llvmpipe）、Windows MSVCのDebug・Release（Jobs、Serial、DirectX 12のWARP）で、インストールした分だけを使う利用例の実行、ヘッダーの過不足と絶対パスの監査に成功。GPU実機とRaven本体の全体回帰は未確認。ライセンスが未定のため、外部への配布は停止。"
tags: [physics, standalone, cpu, gpu, packaging, cmake, ci]
---

# PHS09 — インストール・公開API・外部からの利用

- 親計画: [Raven_Physics_Standalone_Roadmap.md](Raven_Physics_Standalone_Roadmap.md)
- 基準: [#696](https://github.com/kou42/Raven/pull/696) マージ後の `0894a197`。
- 承認: 2027-01-02 14:29 JST、ユーザーからPHS09の対応開始の依頼を受領。
- 利用手順: [物理ライブラリの利用ガイド](../../docs/Physics/PhysicsStandaloneGuide.md)、[GPU利用ガイド](../../docs/Physics/PhysicsGPUGuide.md)
- 対象外: 計算式と既定値の変更、共有ライブラリ、ライセンスの決定、配布物の公開、PHS10。

## 1. 実装

- **インストール:** `cmake/RavenPhysicsInstall.cmake` を加えた。`cmake --install` で、ライブラリ、ヘッダー、シェーダー、CMakeの設定ファイルを配置する。利用側は `find_package(RavenPhysics 0.1 CONFIG REQUIRED)` で使う。
- **構成要素:** `CPU`、`GPU`、`GPUOpenGL`、`GPUVulkan`、`GPUDX12` を別々に読み込む。CPUだけを使う場合は、GLFWとVulkan SDKを探さない。
- **構成:** Debugのライブラリは名前の末尾に `d` を付け、Releaseと同じ場所に置ける。Releaseだけをインストールした場合も、Visual Studioの既定の構成のまま使える。Windowsでは、この状態でDebugの利用側をビルドすると、リンクが `LNK2038` で止まる。
- **ヘッダー:** 公開ヘッダー138件と、そのコンパイルに必要な補助ヘッダー70件などを、一覧に明示して配置する。フォルダごとの配置はしない。
- **GPU:** GLSLと、コンパイル済みのシェーダーも配置する。場所は、CMakeの変数で利用側へ渡す。
- **既存の利用方法:** `add_subdirectory` は変わらない。この場合、インストールの規則は作らない。
- **版:** 0.1.0。2番目の数字が異なる版は、`find_package` が拒否する。

Raven本体のMSBuildの構成は変えていない。

### 見つけて直した不具合

`JobSystem::ParallelFor` はヘッダーのテンプレートで、`JobGroup` の実装を使う。`JobGroup.cpp` がライブラリに入っていなかったため、外部のプログラムから呼ぶとリンクに失敗した。ライブラリへ加え、利用例で確認するようにした。`Raven::PhysicsCPU` は、Jobs/Heap有効で132 cpp、両方無効で123 cppになった。

### 採用しなかったもの

- **`Raven::PhysicsCore`:** 計画の候補にあったが、PHS01〜PHS08で独立したターゲットとして作っていない。`Raven::PhysicsCPU` だけを公開する。

## 2. 公開APIと文書

[利用ガイド](../../docs/Physics/PhysicsStandaloneGuide.md) に、分野ごとの入口、公開の範囲、所有と寿命、Thread、失敗の示し方、対応していないもの、版と互換、確認した環境をまとめた。保証するのはソースの互換だけで、バイナリの互換は保証しない。

## 3. ライセンスの確認

**外部への配布は停止している。** 計画の「権利不明なら外部配布を停止」に従う。

- リポジトリにライセンスのファイルがない。
- `glad.h` と `glad.c` には、著作権とライセンスの記載がない。OpenGLの構成だけに入る。
- `khrplatform.h` には、Khronosの許諾文がある。
- 上記以外に、`Raven::PhysicsCPU` のソースとヘッダーのフォルダ（Math、Core、Graph、Physics）に、著作権またはライセンスの記載は見つからなかった。

配布を始めるには、権利者がRavenのライセンスを決める必要がある。

## 4. 検証

`scripts/test-physics-standalone.py` に、次の確認を加えた。既存のCIの全構成で実行される。

1. インストールしたフォルダを、空白を含む別の場所へ移す。
2. ヘッダーの過不足と、CMakeのファイルへの絶対パスの混入を調べる。
3. 公開ヘッダーをすべてコンパイルする。Linuxでは、リポジトリのファイルを使っていないことと、余分な補助ヘッダーがないことも調べる。
4. checkoutの外の利用例を、インストールした分だけでビルドして実行する。
5. Windowsでは、ReleaseのライブラリとDebugの利用側の組み合わせが、リンクで止まることを確認する。
6. 含まれない構成要素と合わない版の要求が、理由を示して止まることを確認する。

| 環境 | 構成 | 結果 |
| --- | --- | --- |
| Ubuntu 24.04、GCC 13.3 | CPU: Serial/標準のDebug・Release（同じ場所へインストール）、Jobs/HeapのDebug、Jobs/標準とSerial/HeapのRelease | 成功 |
| 同上 | GPU: OpenGL、VulkanのRelease（llvmpipe。GPU実機ではない） | 成功 |
| 同上、Clang 18.1の利用側 | GCCで作ったReleaseのライブラリ | 成功 |
| 同上、ASan/UBSan | 利用例のDebug | 指摘なし |
| Windows Server 2022、Visual Studio 2022、x64（[実行結果](https://github.com/kou42/Raven/actions/runs/53255718779)） | CPU: Jobs/HeapとSerial/標準のDebug・Release（同じ場所へインストール） | 成功 |
| 同上 | GPU: DirectX 12のDebug・Release（WARP。GPU実機ではない） | 成功 |
| 同上 | RelWithDebInfoの利用側がReleaseを使うこと | 想定どおり |

利用ガイドのLinuxの手順と例を、書いてあるとおりに実行し、成功した。

## 5. 未確認

- Visual Studio 2022以外のWindowsのコンパイラ、ARM、macOS。
- Clangだけでのライブラリのビルドとテスト。
- OpenGLとVulkanの構成をWindowsへインストールして実行すること。Vulkanは、CIがビルドまで確認する。
- GPU実機での実行（PGB07）。
- Raven本体の全体の実行回帰。MSBuildのビルドはCIで確認する。
