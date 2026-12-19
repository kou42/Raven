#pragma once
#include <cstdint>
#include <limits>
#include <string_view>
#include <variant>

// Computational Science ロードマップ Phase 5（Continuum）の失敗契約です（Raven_Continuum_CM00_Baseline.md §4）。
//
// 規約:
// - 失敗し得る関数は ContinuumResult<T>（値か ContinuumError のどちらか一方）を返します。失敗時は値を返さず、入力を変更しません。
//   部分的に作った材料・行列を返して後続の組立や求解を誤らせないためです。
// - ContinuumError は失敗の種類（ContinuumStatus）と、原因になった要素の位置（入力配列上の添字、なければ NoElement）を持ちます。
//   どの配列の添字かは各関数のコメントで定めます。
// - Geometry の GeometryResult と同じ形にしていますが、Physics/Continuum は Geometry に依存しない方針（Baseline §1）のため、
//   Physics 側に独立して定義しています。
namespace Raven::ph::continuum
{
enum class ContinuumStatus : std::uint8_t
{
    // 入力が空で、少なくとも 1 要素必要な場合です。
    EmptyInput,
    // NaN / ±∞ の座標・荷重・拘束値です。
    NonFiniteInput,
    // 節点番号などの添字が要素数以上です。
    IndexOutOfRange,
    // 材料定数が受理条件（E > 0、−1 < ν < 0.5、有限）を満たさない、または換算した Lamé 定数が有限でない場合です。
    InvalidMaterial,
    // 体積が 0 または丸め誤差の範囲に近い要素です。
    DegenerateElement,
    // 静止形状の符号付き体積が負の要素です。
    InvertedElement,
    // 拘束（Dirichlet 条件）を 1 つも持たない連結成分があり、剛体モードで系が特異になる場合です。
    Unconstrained,
    // 線形系を解く準備ができなかった場合です（Jacobi 前処理に使う対角が正でない、など）。
    // 反復が収束しなかっただけの場合は失敗にせず、結果の求解状態（MatrixFreeResult）で返します（Baseline §6）。
    SolveFailed,
    // 配列の長さの不一致、同じ自由度への重複した拘束など、引数の組み合わせが不正です（CM03 で追加）。
    InvalidArgument,
};

struct ContinuumError
{
    static constexpr std::uint64_t NoElement = std::numeric_limits<std::uint64_t>::max();

    ContinuumStatus m_Status = ContinuumStatus::InvalidMaterial;
    std::uint64_t m_Element = NoElement;
};

// 失敗を表す値です。ContinuumResult<T> へ暗黙に変換され、関数から return できます。
struct ContinuumFailure
{
    ContinuumError m_Error;
};

// 値（TValue）か失敗（ContinuumError）のどちらか一方を持つ結果型です。値のない状態で operator* を使うのは未定義動作です。
template<class TValue>
class [[nodiscard]] ContinuumResult
{
public:
    ContinuumResult(const TValue& value);
    ContinuumResult(TValue&& value);
    ContinuumResult(ContinuumFailure failure);

    [[nodiscard]] bool HasValue() const noexcept;
    explicit operator bool() const noexcept;

    [[nodiscard]] TValue& operator*() & noexcept;
    [[nodiscard]] const TValue& operator*() const& noexcept;
    [[nodiscard]] TValue&& operator*() && noexcept;
    [[nodiscard]] TValue* operator->() noexcept;
    [[nodiscard]] const TValue* operator->() const noexcept;

    // 失敗時だけ呼べます。
    [[nodiscard]] const ContinuumError& GetError() const noexcept;

private:
    std::variant<TValue, ContinuumError> m_Storage;
};

// 失敗を作る補助関数です。return MakeContinuumError(ContinuumStatus::InvalidMaterial); のように使います。
[[nodiscard]] ContinuumFailure MakeContinuumError(ContinuumStatus status, std::uint64_t element = ContinuumError::NoElement);

// ログ・テスト出力用の名前です（例: "InvalidMaterial"）。
[[nodiscard]] std::string_view GetContinuumStatusName(ContinuumStatus status);
}

#include "Raven/Physics/Continuum/ContinuumTypes.inl"
