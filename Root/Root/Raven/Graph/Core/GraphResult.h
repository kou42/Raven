#pragma once
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>
#include <variant>

// Graph Theory ロードマップ GT01: Graph の構築・アルゴリズムに共通の失敗契約です（GT00 Baseline §3）。
//
// 規約:
// - 失敗し得る構築・検証・探索は GraphResult<T>（値か GraphError のどちらか一方）を返します。
//   失敗時は値を返さないため、失敗結果を成功データとして使うことはできません。
// - GraphError は失敗の種類（GraphStatus）と、原因になった要素の位置（なければ NoElement）を持ちます。
//   位置が頂点添字・arc 位置・入力辺の位置のどれかは、各関数のコメントで定めます。
// - 標準コンテナの割当失敗（std::bad_alloc / std::length_error）は GraphStatus に変換せず、そのまま伝播します。
// - この型は Graph 層だけの契約で、他分野（Geometry など）の Result 型を置き換えません。
namespace Raven::graph
{
enum class GraphStatus : std::uint8_t
{
    // 成功です。GraphError には入りません（ログ・テスト出力で状態を表すために定義します）。
    Success,
    // 頂点添字が [0, V) の範囲外、または開始頂点が無効です。
    InvalidVertex,
    // アルゴリズムが要求する向き（有向のみ・無向のみ）と view の向きが一致しません。
    InvalidDirection,
    // 隣接情報が矛盾しています（offset 配列が単調でない、無向隣接の多重度が非対称、自己ループ arc が奇数など）。
    InvalidConnectivity,
    // 異なる頂点に同じ VertexId が割り当てられています。
    DuplicateVertexId,
    // 要素数が添字型や arc 数の上限を超えます。
    CapacityExceeded,
    // 有向 graph に閉路があります（トポロジカル順序が存在しません）。
    CycleDetected,
};

struct GraphError
{
    static constexpr std::uint64_t NoElement = std::numeric_limits<std::uint64_t>::max();

    GraphStatus m_Status = GraphStatus::InvalidConnectivity;
    std::uint64_t m_Element = NoElement;
};

// 失敗を表す値です（std::unexpected 相当）。GraphResult<T> へ暗黙に変換され、関数から return できます。
struct GraphFailure
{
    GraphError m_Error;
};

// 値（TValue）か失敗（GraphError）のどちらか一方を持つ結果型です。
// std::expected（C++23）と同じ使い方を想定していますが、標準ライブラリ実装の対応状況（clang 18 + libstdc++ 13 では
// <expected> が使えない）に依存しないよう、Geometry の GeometryResult と同じ方針で独自に定義しています。
// 値のない状態で operator* / operator-> を使うのは未定義動作です。
template<class TValue>
class [[nodiscard]] GraphResult
{
public:
    GraphResult(const TValue& value);
    GraphResult(TValue&& value);
    GraphResult(GraphFailure failure);

    [[nodiscard]] bool HasValue() const noexcept;
    explicit operator bool() const noexcept;

    [[nodiscard]] TValue& operator*() & noexcept;
    [[nodiscard]] const TValue& operator*() const& noexcept;
    [[nodiscard]] TValue&& operator*() && noexcept;
    [[nodiscard]] TValue* operator->() noexcept;
    [[nodiscard]] const TValue* operator->() const noexcept;

    // 成功時は GraphStatus::Success、失敗時は失敗の種類を返します。
    [[nodiscard]] GraphStatus GetStatus() const noexcept;
    // 失敗時だけ呼べます。
    [[nodiscard]] const GraphError& GetError() const noexcept;

private:
    std::variant<TValue, GraphError> m_Storage;
};

// 値を持たない処理（検証など）の結果です。既定構築（return {};）が成功です。
template<>
class [[nodiscard]] GraphResult<void>
{
public:
    GraphResult() noexcept = default;
    GraphResult(GraphFailure failure) noexcept;

    [[nodiscard]] bool HasValue() const noexcept;
    explicit operator bool() const noexcept;
    [[nodiscard]] GraphStatus GetStatus() const noexcept;
    [[nodiscard]] const GraphError& GetError() const noexcept;

private:
    std::optional<GraphError> m_Error;
};

// 失敗を作る補助関数です。return MakeGraphError(GraphStatus::InvalidVertex, index); のように使います。
[[nodiscard]] GraphFailure MakeGraphError(GraphStatus status, std::uint64_t element = GraphError::NoElement) noexcept;
// 下位の処理の失敗をそのまま伝えるときに使います。
[[nodiscard]] GraphFailure MakeGraphError(const GraphError& error) noexcept;

// ログ・テスト出力用の名前です（例: "CycleDetected"）。
[[nodiscard]] std::string_view GetGraphStatusName(GraphStatus status) noexcept;
}

#include "Raven/Graph/Core/GraphResult.inl"
