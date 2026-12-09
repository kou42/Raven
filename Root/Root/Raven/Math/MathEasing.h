#pragma once

#include "Raven/Math/MathConstants.h"
#include "Raven/Math/MathScalar.h"
#include <algorithm>
#include <cmath>

namespace Raven::math
{

// 全関数は t を [0,1] に制限し、端点を厳密に返します。
// Back/Elastic は出力が [0,1] を超えることがあります。NaN は伝播します。
// 正弦曲線で開始側をイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseInSine(T t) noexcept;

// 正弦曲線で終了側をイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseOutSine(T t) noexcept;

// 正弦曲線で開始側と終了側を対称にイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseInOutSine(T t) noexcept;

// 2次曲線で開始側をイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseInQuad(T t) noexcept;

// 2次曲線で終了側をイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseOutQuad(T t) noexcept;

// 2次曲線で開始側と終了側を対称にイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseInOutQuad(T t) noexcept;

// 3次曲線で開始側をイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseInCubic(T t) noexcept;

// 3次曲線で終了側をイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseOutCubic(T t) noexcept;

// 3次曲線で開始側と終了側を対称にイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseInOutCubic(T t) noexcept;

// 4次曲線で開始側をイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseInQuart(T t) noexcept;

// 4次曲線で終了側をイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseOutQuart(T t) noexcept;

// 4次曲線で開始側と終了側を対称にイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseInOutQuart(T t) noexcept;

// 5次曲線で開始側をイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseInQuint(T t) noexcept;

// 5次曲線で終了側をイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseOutQuint(T t) noexcept;

// 5次曲線で開始側と終了側を対称にイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseInOutQuint(T t) noexcept;

// 指数曲線で開始側をイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseInExpo(T t) noexcept;

// 指数曲線で終了側をイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseOutExpo(T t) noexcept;

// 指数曲線で開始側と終了側を対称にイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseInOutExpo(T t) noexcept;

// 円弧曲線で開始側をイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseInCirc(T t) noexcept;

// 円弧曲線で終了側をイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseOutCirc(T t) noexcept;

// 円弧曲線で開始側と終了側を対称にイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseInOutCirc(T t) noexcept;

// 逆方向への予備動作を含む曲線で開始側をイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseInBack(T t) noexcept;

// 逆方向への予備動作を含む曲線で終了側をイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseOutBack(T t) noexcept;

// 逆方向への予備動作を含む曲線で開始側と終了側を対称にイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseInOutBack(T t) noexcept;

// 振動を伴う弾性曲線で開始側をイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseInElastic(T t) noexcept;

// 振動を伴う弾性曲線で終了側をイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseOutElastic(T t) noexcept;

// 振動を伴う弾性曲線で開始側と終了側を対称にイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseInOutElastic(T t) noexcept;

// 反発を伴う曲線で開始側をイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseInBounce(T t) noexcept;

// 反発を伴う曲線で終了側をイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseOutBounce(T t) noexcept;

// 反発を伴う曲線で開始側と終了側を対称にイージングします。
template <std::floating_point T>
[[nodiscard]] inline T EaseInOutBounce(T t) noexcept;

} // namespace Raven::math

#include "Raven/Math/MathEasing.inl"
