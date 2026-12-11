#!/usr/bin/env python3
"""幾何述語（Orient2D / Orient3D / InCircle / InSphere）の厳密な期待符号を生成します。

C++ 実装（Precision/RobustPredicate.cpp）とは独立した参照として、Python 標準の fractions.Fraction で
行列式を有理数のまま計算します。有限の float（IEEE 754 binary64）は Fraction へ誤差なく変換されるため、
得られる符号は入力された浮動小数点値に対する厳密な符号です。

使い方:
    python3 scripts/generate-predicate-reference.py Root/Tests/MathGeometricPredicatesTests.cpp

指定したテストファイルの "// BEGIN GENERATED PREDICATE REFERENCE" と
"// END GENERATED PREDICATE REFERENCE" の間を生成結果で置き換えます。乱数の種は固定しているため、
同じ Python で実行すれば同じ表が得られます。
"""
import math
import random
import sys
from fractions import Fraction

BEGIN_MARKER = "// BEGIN GENERATED PREDICATE REFERENCE"
END_MARKER = "// END GENERATED PREDICATE REFERENCE"
SEED = 20261212
CASES_PER_CATEGORY = 24


def sign(value):
    return (value > 0) - (value < 0)


def det(matrix):
    """Fraction の正方行列の行列式を分数のままガウス消去で求めます。"""
    m = [row[:] for row in matrix]
    n = len(m)
    result = Fraction(1)
    for col in range(n):
        pivot = None
        for row in range(col, n):
            if m[row][col] != 0:
                pivot = row
                break
        if pivot is None:
            return Fraction(0)
        if pivot != col:
            m[col], m[pivot] = m[pivot], m[col]
            result = -result
        result *= m[col][col]
        for row in range(col + 1, n):
            factor = m[row][col] / m[col][col]
            for k in range(col, n):
                m[row][k] -= factor * m[col][k]
    return result


def fractions_of(points):
    return [[Fraction(value) for value in point] for point in points]


def orient2d(points):
    a, b, c = fractions_of(points)
    return sign(det([[b[0] - a[0], c[0] - a[0]], [b[1] - a[1], c[1] - a[1]]]))


def orient3d(points):
    a, b, c, d = fractions_of(points)
    # 列ベクトル b - a, c - a, d - a の行列式です。
    return sign(det([[b[i] - a[i], c[i] - a[i], d[i] - a[i]] for i in range(3)]))


def lifted_det(points):
    """最後の点を原点に移し、各行を (差, 差の二乗和) とした行列式の符号です。"""
    fs = fractions_of(points)
    origin = fs[-1]
    rows = []
    for point in fs[:-1]:
        diff = [point[i] - origin[i] for i in range(len(origin))]
        rows.append(diff + [sum(x * x for x in diff)])
    return sign(det(rows))


# 持ち上げ行列式の符号と、Raven の規約（正の向きの単体の外接円・外接球の内側で正）との対応を、
# 明らかな例（単位単体と、その内部の点）で決めます。
INCIRCLE_CONVENTION = lifted_det([(0.0, 0.0), (1.0, 0.0), (0.0, 1.0), (0.25, 0.25)])
INSPHERE_CONVENTION = lifted_det([(0.0, 0.0, 0.0), (1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0), (0.2, 0.2, 0.2)])
assert orient2d([(0.0, 0.0), (1.0, 0.0), (0.0, 1.0)]) == 1
assert orient3d([(0.0, 0.0, 0.0), (1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0)]) == 1
assert INCIRCLE_CONVENTION != 0 and INSPHERE_CONVENTION != 0


def incircle(points):
    return INCIRCLE_CONVENTION * lifted_det(points)


def insphere(points):
    return INSPHERE_CONVENTION * lifted_det(points)


def random_point(rng, dim, scale=1.0):
    return tuple(rng.uniform(-scale, scale) for _ in range(dim))


def ulp_perturb(rng, value, max_ulps=3):
    for _ in range(rng.randint(0, max_ulps)):
        value = math.nextafter(value, math.inf if rng.random() < 0.5 else -math.inf)
    return value


def near_line(rng):
    a = random_point(rng, 2)
    b = random_point(rng, 2)
    t = rng.uniform(-2.0, 3.0)
    c = tuple(ulp_perturb(rng, a[i] + t * (b[i] - a[i])) for i in range(2))
    return [a, b, c]


def near_plane(rng):
    a, b, c = (random_point(rng, 3) for _ in range(3))
    s = rng.uniform(-1.0, 2.0)
    t = rng.uniform(-1.0, 2.0)
    d = tuple(ulp_perturb(rng, a[i] + s * (b[i] - a[i]) + t * (c[i] - a[i])) for i in range(3))
    return [a, b, c, d]


def on_circle(rng, center, radius):
    angle = rng.uniform(0.0, 2.0 * math.pi)
    return (center[0] + radius * math.cos(angle), center[1] + radius * math.sin(angle))


def near_circle(rng):
    center = random_point(rng, 2)
    radius = rng.uniform(0.5, 2.0)
    points = [on_circle(rng, center, radius) for _ in range(4)]
    points[3] = tuple(ulp_perturb(rng, v) for v in points[3])
    return points


def on_sphere(rng, center, radius):
    while True:
        v = random_point(rng, 3)
        n = math.sqrt(sum(x * x for x in v))
        if n > 0.1:
            return tuple(center[i] + radius * v[i] / n for i in range(3))


def near_sphere(rng):
    center = random_point(rng, 3)
    radius = rng.uniform(0.5, 2.0)
    points = [on_sphere(rng, center, radius) for _ in range(5)]
    points[4] = tuple(ulp_perturb(rng, v) for v in points[4])
    return points


def scaled(points, exponent):
    # 2 の冪倍は（オーバーフロー・アンダーフローしない限り）誤差なしです。アンダーフローで丸められても、
    # 期待値は丸められた後の値から計算するため問題ありません。
    return [tuple(math.ldexp(v, exponent) for v in point) for point in points]


def subnormal_points(rng, count, dim):
    smallest = math.ldexp(1.0, -1074)
    return [tuple(smallest * rng.randint(-8, 8) for _ in range(dim)) for _ in range(count)]


def mixed_magnitude(rng, count, dim):
    # 巨大な座標と微小な座標を同じ入力に混ぜ、指数範囲の両端を同時に使います。
    points = []
    for _ in range(count):
        point = []
        for _ in range(dim):
            exponent = rng.choice([-1074, -1000, -600, -1, 0, 400, 900, 1000])
            point.append(math.ldexp(rng.choice([-1.0, 1.0]) * rng.uniform(0.5, 1.0), exponent))
        points.append(tuple(point))
    return points


def exact_line(rng):
    # 小さな整数の格子点で、厳密に同一直線上にある 3 点です。
    a = (rng.randint(-9, 9), rng.randint(-9, 9))
    v = (rng.randint(-5, 5), rng.randint(-5, 5))
    k = rng.randint(-3, 3)
    m = rng.randint(-3, 3)
    return [tuple(float(a[i] + t * v[i]) for i in range(2)) for t in (0, k, m)]


def exact_plane(rng):
    a = [rng.randint(-9, 9) for _ in range(3)]
    u = [rng.randint(-4, 4) for _ in range(3)]
    v = [rng.randint(-4, 4) for _ in range(3)]
    coefficients = [(0, 0), (1, 0), (0, 1), (rng.randint(-3, 3), rng.randint(-3, 3))]
    return [tuple(float(a[i] + s * u[i] + t * v[i]) for i in range(3)) for s, t in coefficients]


# 半径 5 の円・半径 3 の球の上の整数点です（ピタゴラス数）。
CIRCLE_POINTS = [(5, 0), (-5, 0), (0, 5), (0, -5), (3, 4), (-3, 4), (3, -4), (-3, -4), (4, 3), (-4, 3), (4, -3), (-4, -3)]
SPHERE_POINTS = [(3, 0, 0), (-3, 0, 0), (0, 3, 0), (0, -3, 0), (0, 0, 3), (0, 0, -3), (2, 2, 1), (-2, 2, 1), (2, -2, 1), (2, 2, -1), (1, 2, 2), (-1, -2, 2), (2, 1, -2), (-2, -1, -2)]


def exact_circle(rng):
    center = (rng.randint(-9, 9), rng.randint(-9, 9))
    return [tuple(float(center[i] + p[i]) for i in range(2)) for p in rng.sample(CIRCLE_POINTS, 4)]


def exact_sphere(rng):
    center = (rng.randint(-9, 9), rng.randint(-9, 9), rng.randint(-9, 9))
    while True:
        points = rng.sample(SPHERE_POINTS, 5)
        if orient3d([tuple(float(v) for v in p) for p in points[:4]]) != 0:
            break
    return [tuple(float(center[i] + p[i]) for i in range(3)) for p in points]


def translated_near_degenerate(rng, generator, offset):
    return [tuple(v + offset for v in point) for point in generator(rng)]


def build_cases(rng, generator, exact_generator, dim, count, evaluate):
    cases = []
    categories = [
        ("exact degenerate", lambda: exact_generator(rng)),
        # 小さな整数 × 2^-1070 は非正規化数として誤差なく表せるため、厳密な退化が保たれます。
        ("exact degenerate scaled by 2^-1070", lambda: scaled(exact_generator(rng), -1070)),
        ("exact degenerate scaled by 2^-700", lambda: scaled(exact_generator(rng), -700)),
        ("exact degenerate scaled by 2^1000", lambda: scaled(exact_generator(rng), 1000)),
        ("random", lambda: [random_point(rng, dim) for _ in range(count)]),
        ("near-degenerate", lambda: generator(rng)),
        ("near-degenerate translated by 2^20", lambda: translated_near_degenerate(rng, generator, 1048576.0)),
        ("near-degenerate scaled by 2^-1000", lambda: scaled(generator(rng), -1000)),
        ("near-degenerate scaled by 2^-500", lambda: scaled(generator(rng), -500)),
        ("near-degenerate scaled by 2^180", lambda: scaled(generator(rng), 180)),
        ("near-degenerate scaled by 2^900", lambda: scaled(generator(rng), 900)),
        ("subnormal", lambda: subnormal_points(rng, count, dim)),
        ("mixed magnitude", lambda: mixed_magnitude(rng, count, dim)),
    ]
    for name, make in categories:
        for _ in range(CASES_PER_CATEGORY):
            points = make()
            if any(math.isfinite(v) is False for p in points for v in p):
                continue
            cases.append((name, points, evaluate(points)))
    return cases


def format_double(value):
    if value == 0:
        return "-0.0" if math.copysign(1.0, value) < 0 else "0.0"
    return value.hex()


def emit(name, dim, count, cases):
    lines = [f"constexpr ReferenceCase<{dim}, {count}> {name}[] = {{"]
    for _, points, expected in cases:
        pts = ", ".join("{" + ", ".join(format_double(v) for v in p) + "}" for p in points)
        lines.append(f"    {{{{{{{pts}}}}}, {expected}}},")
    lines.append("};")
    return lines


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    path = sys.argv[1]
    rng = random.Random(SEED)
    sections = [
        ("Orient2DReference", 2, 3, build_cases(rng, near_line, exact_line, 2, 3, orient2d)),
        ("Orient3DReference", 3, 4, build_cases(rng, near_plane, exact_plane, 3, 4, orient3d)),
        ("InCircleReference", 2, 4, build_cases(rng, near_circle, exact_circle, 2, 4, incircle)),
        ("InSphereReference", 3, 5, build_cases(rng, near_sphere, exact_sphere, 3, 5, insphere)),
    ]
    generated = [BEGIN_MARKER, f"// scripts/generate-predicate-reference.py（seed {SEED}）が Python fractions で計算した厳密な期待符号です。手で編集しないでください。"]
    for name, dim, count, cases in sections:
        zeros = sum(1 for case in cases if case[2] == 0)
        generated.append(f"// {name}: {len(cases)} 件（うち期待符号 0 は {zeros} 件）")
        generated.extend(emit(name, dim, count, cases))
    generated.append(END_MARKER)

    with open(path, encoding="utf-8") as f:
        text = f.read()
    begin = text.index(BEGIN_MARKER)
    end = text.index(END_MARKER) + len(END_MARKER)
    text = text[:begin] + "\n".join(generated) + text[end:]
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
