#pragma once
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>
#include <variant>

// Computational Geometry ロードマップ CG01: 幾何アルゴリズム共通の失敗契約です。
//
// 規約:
// - 失敗し得る構築・検証関数は GeometryResult<T>（値か GeometryError のどちらか一方）を返します。失敗時は値を一切返さず、
//   入力や既存のオブジェクトを変更しません（原子性）。部分的に作られた構造を返して後続処理を誤らせないためです。
// - GeometryError は失敗の種類（GeometryStatus）と、原因になった要素の位置（入力配列上の添字、なければ NoElement）を持ちます。
//   位置は再現・診断用で、どの配列の添字かは各関数のコメントで定めます。
// - 入力を一部取り除いて処理を続けた場合（重複点の統合など）は失敗ではなく、各結果型の Completeness で Partial を返し、
//   取り除いた件数を記録します。呼び出し側が「完全に成功した」と誤認しないよう、完全成功と部分成功を型で区別します。
namespace Raven::geometry
{
enum class GeometryStatus : std::uint8_t
{
    // 入力が空で、処理に少なくとも 1 要素必要な場合です。
    EmptyInput,
    // NaN / ±∞ の座標です。
    NonFiniteInput,
    // 添字が要素数以上、または無効値です。
    IndexOutOfRange,
    // 面の頂点数が不足している、面内で同じ頂点が繰り返されている、など要素そのものが退化しています。
    DegenerateElement,
    // 同じ要素（同じ向きの辺など）が重複しています。
    DuplicateElement,
    // 3 枚以上の面が共有する辺です（Half-Edge で表現できません）。
    NonManifoldEdge,
    // 頂点の周りの面が複数の扇に分かれています（蝶ネクタイ型など。Half-Edge で表現できません）。
    NonManifoldVertex,
    // 隣接する 2 面が共有辺を同じ向きに使っています（面の向きが不一致）。
    InconsistentOrientation,
    // 接続情報（twin / next / face など）が互いに矛盾しています。
    BrokenConnectivity,
    // 削除済み・範囲外・世代不一致の Handle や参照です。
    InvalidHandle,
    // 要素数が Index の上限を超えます。
    CapacityExceeded,
    // 引数の組み合わせが不正です（面の開始位置の配列が単調でない、など）。
    InvalidArgument,
};

struct GeometryError
{
    static constexpr std::uint64_t NoElement = std::numeric_limits<std::uint64_t>::max();

    GeometryStatus m_Status = GeometryStatus::InvalidArgument;
    std::uint64_t m_Element = NoElement;
};

// 失敗を表す値です（std::unexpected 相当）。GeometryResult<T> へ暗黙に変換され、関数から return できます。
struct GeometryFailure
{
    GeometryError m_Error;
};

// 値（TValue）か失敗（GeometryError）のどちらか一方を持つ結果型です。
// std::expected（C++23）と同じ使い方を想定していますが、標準ライブラリ実装の対応状況（clang 18 + libstdc++ 13 では
// <expected> が使えない）に依存しないよう独自に定義しています。値のない状態で operator* を使うのは未定義動作です。
template<class TValue>
class [[nodiscard]] GeometryResult
{
public:
    GeometryResult(const TValue& value);
    GeometryResult(TValue&& value);
    GeometryResult(GeometryFailure failure);

    [[nodiscard]] bool HasValue() const noexcept;
    explicit operator bool() const noexcept;

    [[nodiscard]] TValue& operator*() & noexcept;
    [[nodiscard]] const TValue& operator*() const& noexcept;
    [[nodiscard]] TValue&& operator*() && noexcept;
    [[nodiscard]] TValue* operator->() noexcept;
    [[nodiscard]] const TValue* operator->() const noexcept;

    // 失敗時だけ呼べます。
    [[nodiscard]] const GeometryError& GetError() const noexcept;

private:
    std::variant<TValue, GeometryError> m_Storage;
};

// 値を持たない処理（検証など）の結果です。既定構築（return {};）が成功です。
template<>
class [[nodiscard]] GeometryResult<void>
{
public:
    GeometryResult() noexcept = default;
    GeometryResult(GeometryFailure failure) noexcept;

    [[nodiscard]] bool HasValue() const noexcept;
    explicit operator bool() const noexcept;
    [[nodiscard]] const GeometryError& GetError() const noexcept;

private:
    std::optional<GeometryError> m_Error;
};

// 処理が入力をすべて使ったか、一部を取り除いて続行したかを表します。
enum class Completeness : std::uint8_t
{
    Complete,
    Partial,
};

// 失敗を作る補助関数です。return MakeGeometryError(GeometryStatus::NonFiniteInput, i); のように使います。
[[nodiscard]] GeometryFailure MakeGeometryError(GeometryStatus status, std::uint64_t element = GeometryError::NoElement);
// 下位の処理の失敗をそのまま伝えるときに使います。
[[nodiscard]] GeometryFailure MakeGeometryError(const GeometryError& error);

// ログ・テスト出力用の名前です（例: "NonManifoldEdge"）。
[[nodiscard]] std::string_view GetGeometryStatusName(GeometryStatus status);
}

#include "Raven/Geometry/Core/GeometryResult.inl"
