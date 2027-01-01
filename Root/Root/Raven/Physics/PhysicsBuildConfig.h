#pragma once

// 既存 MSBuild / 手動ビルドの挙動は変更しない。
// CMake の standalone target は全翻訳単位へ同一の設定を伝播する。
// 異なる設定の archive を同じ実行ファイルへ重複リンクしないこと。
#ifndef RAVEN_PHYSICS_ENABLE_JOBS
#define RAVEN_PHYSICS_ENABLE_JOBS 1
#endif
#ifndef RAVEN_PHYSICS_USE_RAVEN_HEAP
#define RAVEN_PHYSICS_USE_RAVEN_HEAP 1
#endif
#ifndef RAVEN_PHYSICS_ENABLE_MEASUREMENTS
#define RAVEN_PHYSICS_ENABLE_MEASUREMENTS 1
#endif
