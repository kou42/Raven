// Computational Science ロードマップ Phase 4（DEC）Advanced Candidates DA05 のテストです
// （roadmap/new/computational_science/Raven_DEC_DA00_Baseline.md §4 DA05）。
// 1-form の離散 Hodge 分解 ω = d0 α + δ2 β + h について、和の復元、⋆1 内積での相互直交、d1 h = 0・d0ᵀ⋆1 h = 0、
// harmonic 成分の次元（閉曲面で b1）、exact・coexact な入力の分解、平坦トーラスで一定の 1-form が harmonic になること、
// 正規化、⋆0 に依存しないこと、失敗入力を確かめます。判定は Check で数えるため Release でも有効です。
// ビルド: Geometry/DEC の .cpp と Geometry/Core・Geometry/Topology（HalfEdgeMesh）の .cpp をリンクします。
#include "DecTestSupport.h"
#include "Raven/Geometry/DEC/DecHodgeDecomposition.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <random>

// テストでは using namespace を使わず、名前空間エイリアスで修飾します（AGENTS.md 3 章）。
namespace Geo = Raven::geometry;

namespace DecTest
{
namespace
{
// 閾値（DA05 開始時に固定）。PCG は既定の許容値（m_Tolerance = ε·1024）で解きます。
// - 和の復元: max|d0α + δ2β + h − ω| / max|ω| ≤ 1e−12（h を ω − d0α − δ2β で作るため丸め誤差だけ）。
// - 求解に依存する量（直交、d1 h・d0ᵀ⋆1 h、exact・coexact 入力での残りの成分、平坦トーラス）: 相対 1e−9。
// - harmonic の次元: 乱数 8 本の h の ⋆1 Gram 行列を ⟨ω, ω⟩⋆1 の最大で割り、完全ピボット消去でピボット ≤ 1e−12 を 0 とみなした階数。
// - 正規化: |Σ α|、|Σ β| が Σ|α|、Σ|β| の 1e−12 倍以下。
constexpr double RoundingTolerance = 1e-12;
constexpr double SolveTolerance = 1e-9;
constexpr double RankTolerance = 1e-12;
constexpr int SampleCount = 8;

std::vector<double> RandomVector(std::size_t size, std::mt19937& random)
{
    std::uniform_real_distribution<double> distribution(-1.0, 1.0);
    std::vector<double> values(size);
    for (double& value : values)
    {
        value = distribution(random);
    }
    return values;
}

double StarDot(const std::vector<double>& first, const std::vector<double>& second, const std::vector<double>& star)
{
    double sum = 0.0;
    for (std::size_t index = 0; index < first.size(); ++index)
    {
        sum += first[index] * star[index] * second[index];
    }
    return sum;
}

double MaxAbs(const std::vector<double>& values)
{
    double largest = 0.0;
    for (const double value : values)
    {
        largest = std::max(largest, std::abs(value));
    }
    return largest;
}

// 対称な Gram 行列（密）の数値的な階数（完全ピボットのガウス消去）。
std::size_t NumericalRank(std::vector<double> matrix, std::size_t size, double tolerance)
{
    std::size_t rank = 0;
    std::vector<bool> isUsedRow(size, false);
    std::vector<bool> isUsedColumn(size, false);
    for (std::size_t step = 0; step < size; ++step)
    {
        double pivot = 0.0;
        std::size_t pivotRow = 0;
        std::size_t pivotColumn = 0;
        for (std::size_t row = 0; row < size; ++row)
        {
            for (std::size_t column = 0; column < size; ++column)
            {
                if (isUsedRow[row] == false && isUsedColumn[column] == false && std::abs(matrix[row * size + column]) > pivot)
                {
                    pivot = std::abs(matrix[row * size + column]);
                    pivotRow = row;
                    pivotColumn = column;
                }
            }
        }
        if (pivot <= tolerance)
        {
            break;
        }
        ++rank;
        isUsedRow[pivotRow] = true;
        isUsedColumn[pivotColumn] = true;
        for (std::size_t row = 0; row < size; ++row)
        {
            if (isUsedRow[row] == true)
            {
                continue;
            }
            const double factor = matrix[row * size + pivotColumn] / matrix[pivotRow * size + pivotColumn];
            for (std::size_t column = 0; column < size; ++column)
            {
                matrix[row * size + column] -= factor * matrix[pivotRow * size + column];
            }
        }
    }
    return rank;
}

bool FailsWith(Geo::GeometryStatus status, std::uint64_t element, const Geo::GeometryError& error)
{
    return error.m_Status == status && error.m_Element == element;
}

bool HasBoundary(const Geo::DecComplex2D& complex)
{
    for (std::uint32_t edge = 0; edge < complex.GetEdgeCount(); ++edge)
    {
        if (complex.GetEdge(Geo::EdgeIndex{edge}).m_IsBoundary == true)
        {
            return true;
        }
    }
    return false;
}

bool IsConverged(const Geo::DecHodgeDecompositionResult& result)
{
    return result.m_ExactSolve.m_Status == Raven::math::MatrixFreeStatus::Converged &&
           result.m_CoexactSolve.m_Status == Raven::math::MatrixFreeStatus::Converged;
}

// 平坦トーラス: 格子 a = (1, 0)、b = (1/2, √3/2) の n×n 周期格子を正三角形 2n² 枚に分けた複体と、その対角 ⋆ です。
// 3 次元に等長に埋め込めないため座標からは ⋆ を作らず、正三角形の値を直接入れます
// （⋆1 = (cot 60° + cot 60°) / 2 = 1/√3、⋆2 = 1 / 面積、⋆0 = 2·面積（6 枚 × 面積 / 3））。
// m_EdgeVectors は辺（origin → target）の周期を考慮した平面ベクトルで、一定の 1-form ω_e = u·(辺ベクトル) を作るのに使います。
struct FlatTorus
{
    SurfaceMesh m_Mesh;
    std::uint32_t m_Size = 0;
};

FlatTorus MakeFlatTorus(std::uint32_t n)
{
    FlatTorus torus;
    torus.m_Size = n;
    torus.m_Mesh.m_Positions.assign(static_cast<std::size_t>(n) * n, MathDVec3{0.0, 0.0, 0.0});
    auto index = [n](std::uint32_t i, std::uint32_t j) { return (i % n) * n + (j % n); };
    for (std::uint32_t i = 0; i < n; ++i)
    {
        for (std::uint32_t j = 0; j < n; ++j)
        {
            torus.m_Mesh.m_Triangles.push_back({index(i, j), index(i + 1, j), index(i, j + 1)});
            torus.m_Mesh.m_Triangles.push_back({index(i + 1, j), index(i + 1, j + 1), index(i, j + 1)});
        }
    }
    return torus;
}

Geo::DecHodgeStar2D MakeFlatTorusStar(const Geo::DecComplex2D& complex)
{
    const double area = std::sqrt(3.0) / 4.0;
    Geo::DecHodgeStar2D star;
    star.m_Star0.assign(complex.GetVertexCount(), 2.0 * area);
    star.m_Star1.assign(complex.GetEdgeCount(), 1.0 / std::sqrt(3.0));
    star.m_Star2.assign(complex.GetFaceCount(), 1.0 / area);
    return star;
}

std::vector<double> MakeConstantOneForm(const Geo::DecComplex2D& complex, std::uint32_t n, double ux, double uy)
{
    // 周期で折り返した格子座標の差を {−1, 0, 1} にします（隣接頂点の差は格子ベクトル 1 本以内）。
    auto wrap = [n](std::uint32_t to, std::uint32_t from)
    {
        const int difference = static_cast<int>(to) - static_cast<int>(from);
        if (difference > 1)
        {
            return difference - static_cast<int>(n);
        }
        if (difference < -1)
        {
            return difference + static_cast<int>(n);
        }
        return difference;
    };
    std::vector<double> oneForm(complex.GetEdgeCount());
    for (std::uint32_t edge = 0; edge < complex.GetEdgeCount(); ++edge)
    {
        const Geo::DecEdge& decEdge = complex.GetEdge(Geo::EdgeIndex{edge});
        const std::uint32_t origin = decEdge.m_Origin.m_Value;
        const std::uint32_t target = decEdge.m_Target.m_Value;
        const int di = wrap(target / n, origin / n);
        const int dj = wrap(target % n, origin % n);
        const double x = static_cast<double>(di) + 0.5 * static_cast<double>(dj);
        const double y = 0.5 * std::sqrt(3.0) * static_cast<double>(dj);
        oneForm[edge] = ux * x + uy * y;
    }
    return oneForm;
}

struct NamedCase
{
    const char* m_Name = "";
    std::optional<SurfaceMesh> m_Mesh;
    std::uint32_t m_FlatSize = 0;
    // 期待する harmonic の次元（閉曲面は DE01 の b1、境界のある円板は DA04 §17 の W の核の次元 0）。
    int m_ExpectedHarmonic = 0;
};

void TestDecompositions()
{
    std::mt19937 random(20261218);
    std::vector<NamedCase> cases;
    cases.push_back({"octahedron", MakeOctahedron(), 0, 0});
    cases.push_back({"torus 16x8", MakeTorus(16, 8, 3.0, 1.0), 0, 2});
    cases.push_back({"torus 48x24", MakeTorus(48, 24, 3.0, 1.0), 0, 2});
    cases.push_back({"flat torus 8", std::nullopt, 8, 2});
    cases.push_back({"equilateral patch 6", MakeEquilateralPatch(6), 0, 0});
    cases.push_back({"hemisphere 8", MakeHemisphere(8), 0, 0});
    cases.push_back({"hemisphere 32", MakeHemisphere(32), 0, 0});
    std::printf("mesh                  E      iters(ex/co) sum         orthogonal  closed      harmonic  exact-in    coexact-in\n");
    for (const NamedCase& named : cases)
    {
        const SurfaceMesh mesh = named.m_Mesh.has_value() ? *named.m_Mesh : MakeFlatTorus(named.m_FlatSize).m_Mesh;
        const DecMesh dec = BuildDec(mesh);
        if (dec.m_Complex.has_value() == false)
        {
            Check(false, named.m_Name);
            continue;
        }
        const Geo::DecComplex2D& complex = *dec.m_Complex;
        std::optional<Geo::DecHodgeStar2D> star;
        if (named.m_Mesh.has_value() == true)
        {
            auto built = Geo::BuildDiagonalHodgeStar(complex, mesh.m_Positions);
            if (built.HasValue() == true && built->m_NonPositiveStar1Count == 0)
            {
                star = *built;
            }
        }
        else
        {
            star = MakeFlatTorusStar(complex);
        }
        if (star.has_value() == false)
        {
            Check(false, "test mesh has a star with positive star1");
            continue;
        }
        const std::size_t vertexCount = complex.GetVertexCount();
        const std::size_t edgeCount = complex.GetEdgeCount();
        const std::size_t faceCount = complex.GetFaceCount();

        // 1. 乱数の 1-form 8 本を分解し、和・直交・閉性・正規化を確かめ、harmonic 成分の Gram 行列を作ります。
        double sumGap = 0.0;
        double orthogonal = 0.0;
        double closed = 0.0;
        bool isNormalized = true;
        bool isAllConverged = true;
        std::size_t exactIterations = 0;
        std::size_t coexactIterations = 0;
        std::vector<std::vector<double>> harmonics;
        double largestNorm = 0.0;
        for (int sample = 0; sample < SampleCount; ++sample)
        {
            const std::vector<double> omega = RandomVector(edgeCount, random);
            auto decomposition = Geo::ComputeDecHodgeDecomposition(complex, *star, omega);
            if (decomposition.HasValue() == false)
            {
                Check(false, "decomposition succeeds");
                break;
            }
            const Geo::DecHodgeDecompositionResult& parts = *decomposition;
            isAllConverged = isAllConverged && IsConverged(parts);
            exactIterations = std::max(exactIterations, parts.m_ExactSolve.m_Iterations);
            coexactIterations = std::max(coexactIterations, parts.m_CoexactSolve.m_Iterations);
            std::vector<double> sum(edgeCount);
            for (std::size_t edge = 0; edge < edgeCount; ++edge)
            {
                sum[edge] = parts.m_Exact[edge] + parts.m_Coexact[edge] + parts.m_Harmonic[edge] - omega[edge];
            }
            sumGap = std::max(sumGap, MaxAbs(sum) / MaxAbs(omega));
            const double norm = StarDot(omega, omega, star->m_Star1);
            largestNorm = std::max(largestNorm, norm);
            orthogonal = std::max({orthogonal, std::abs(StarDot(parts.m_Exact, parts.m_Coexact, star->m_Star1)) / norm,
                                   std::abs(StarDot(parts.m_Exact, parts.m_Harmonic, star->m_Star1)) / norm,
                                   std::abs(StarDot(parts.m_Coexact, parts.m_Harmonic, star->m_Star1)) / norm});
            // d1 h と d0ᵀ ⋆1 h を、ω の同じ量の最大成分と比べます。
            std::vector<double> d1Omega(faceCount);
            std::vector<double> d1Harmonic(faceCount);
            std::vector<double> starOmega(edgeCount);
            std::vector<double> starHarmonic(edgeCount);
            for (std::size_t edge = 0; edge < edgeCount; ++edge)
            {
                starOmega[edge] = star->m_Star1[edge] * omega[edge];
                starHarmonic[edge] = star->m_Star1[edge] * parts.m_Harmonic[edge];
            }
            std::vector<double> divergenceOmega(vertexCount);
            std::vector<double> divergenceHarmonic(vertexCount);
            const bool isApplied = complex.GetD1().Apply(omega, d1Omega) && complex.GetD1().Apply(parts.m_Harmonic, d1Harmonic) &&
                                   complex.GetD0().ApplyTranspose(starOmega, divergenceOmega) &&
                                   complex.GetD0().ApplyTranspose(starHarmonic, divergenceHarmonic);
            Check(isApplied, "closedness operators apply");
            closed = std::max({closed, MaxAbs(d1Harmonic) / MaxAbs(d1Omega), MaxAbs(divergenceHarmonic) / MaxAbs(divergenceOmega)});
            // 正規化: Σ α = 0（全メッシュが連結）。Σ β = 0 は境界辺のない（閉じた）メッシュだけ。
            double alphaSum = 0.0;
            double alphaAbs = 0.0;
            for (const double value : parts.m_ExactPotential)
            {
                alphaSum += value;
                alphaAbs += std::abs(value);
            }
            isNormalized = isNormalized && std::abs(alphaSum) <= RoundingTolerance * alphaAbs;
            if (HasBoundary(complex) == false)
            {
                double betaSum = 0.0;
                double betaAbs = 0.0;
                for (const double value : parts.m_CoexactPotential)
                {
                    betaSum += value;
                    betaAbs += std::abs(value);
                }
                isNormalized = isNormalized && std::abs(betaSum) <= RoundingTolerance * betaAbs;
            }
            harmonics.push_back(parts.m_Harmonic);
        }
        Check(isAllConverged, "both PCG solves converge");
        Check(sumGap <= RoundingTolerance, "exact + coexact + harmonic = omega");
        Check(orthogonal <= SolveTolerance, "components are star1-orthogonal");
        Check(closed <= SolveTolerance, "harmonic part is closed and coclosed");
        Check(isNormalized, "potentials are normalized to zero sum");
        std::vector<double> gram(harmonics.size() * harmonics.size());
        for (std::size_t row = 0; row < harmonics.size(); ++row)
        {
            for (std::size_t column = 0; column < harmonics.size(); ++column)
            {
                gram[row * harmonics.size() + column] = StarDot(harmonics[row], harmonics[column], star->m_Star1) / largestNorm;
            }
        }
        const std::size_t harmonicDimension = NumericalRank(gram, harmonics.size(), RankTolerance);
        Check(harmonicDimension == static_cast<std::size_t>(named.m_ExpectedHarmonic), "harmonic dimension matches the expected value");

        // 2. exact な入力 ω = d0 u では coexact・harmonic が 0、coexact な入力 ω = δ2 σ では exact・harmonic が 0。
        double exactInput = 0.0;
        double coexactInput = 0.0;
        {
            const std::vector<double> u = RandomVector(vertexCount, random);
            std::vector<double> omega(edgeCount);
            const bool isApplied = complex.GetD0().Apply(u, omega);
            auto decomposition = Geo::ComputeDecHodgeDecomposition(complex, *star, omega);
            Check(isApplied && decomposition.HasValue(), "exact input decomposes");
            if (decomposition.HasValue() == true)
            {
                const double norm = std::sqrt(StarDot(omega, omega, star->m_Star1));
                exactInput = std::max(std::sqrt(StarDot(decomposition->m_Coexact, decomposition->m_Coexact, star->m_Star1)),
                                      std::sqrt(StarDot(decomposition->m_Harmonic, decomposition->m_Harmonic, star->m_Star1))) /
                             norm;
            }
        }
        {
            const std::vector<double> sigma = RandomVector(faceCount, random);
            std::vector<double> starSigma(faceCount);
            for (std::size_t face = 0; face < faceCount; ++face)
            {
                starSigma[face] = star->m_Star2[face] * sigma[face];
            }
            std::vector<double> omega(edgeCount);
            const bool isApplied = complex.GetD1().ApplyTranspose(starSigma, omega);
            for (std::size_t edge = 0; edge < edgeCount; ++edge)
            {
                omega[edge] /= star->m_Star1[edge];
            }
            auto decomposition = Geo::ComputeDecHodgeDecomposition(complex, *star, omega);
            Check(isApplied && decomposition.HasValue(), "coexact input decomposes");
            if (decomposition.HasValue() == true)
            {
                const double norm = std::sqrt(StarDot(omega, omega, star->m_Star1));
                coexactInput = std::max(std::sqrt(StarDot(decomposition->m_Exact, decomposition->m_Exact, star->m_Star1)),
                                        std::sqrt(StarDot(decomposition->m_Harmonic, decomposition->m_Harmonic, star->m_Star1))) /
                               norm;
            }
        }
        Check(exactInput <= SolveTolerance, "exact input has no coexact or harmonic part");
        Check(coexactInput <= SolveTolerance, "coexact input has no exact or harmonic part");

        std::printf("%-21s %-6zu %4zu/%-7zu %-11.3e %-11.3e %-11.3e %-9zu %-11.3e %-11.3e\n", named.m_Name, edgeCount, exactIterations,
                    coexactIterations, sumGap, orthogonal, closed, harmonicDimension, exactInput, coexactInput);
    }
}

void TestFlatTorusConstantForm()
{
    // 平坦トーラスで一定の 1-form（u = (0.3, −0.7)）は harmonic です（d1 ω = 0 は三角形の辺ベクトルの和が 0、
    // d0ᵀ ⋆1 ω = 0 は ⋆1 が全辺で等しく、各頂点の 6 本の辺ベクトルの和が 0 であることから）。
    const FlatTorus torus = MakeFlatTorus(8);
    const DecMesh dec = BuildDec(torus.m_Mesh);
    if (dec.m_Complex.has_value() == false)
    {
        Check(false, "flat torus complex");
        return;
    }
    const Geo::DecHodgeStar2D star = MakeFlatTorusStar(*dec.m_Complex);
    const std::vector<double> omega = MakeConstantOneForm(*dec.m_Complex, torus.m_Size, 0.3, -0.7);
    auto decomposition = Geo::ComputeDecHodgeDecomposition(*dec.m_Complex, star, omega);
    if (decomposition.HasValue() == false)
    {
        Check(false, "flat torus decomposition");
        return;
    }
    std::vector<double> gap(omega.size());
    for (std::size_t edge = 0; edge < omega.size(); ++edge)
    {
        gap[edge] = decomposition->m_Harmonic[edge] - omega[edge];
    }
    const double relative = std::sqrt(StarDot(gap, gap, star.m_Star1) / StarDot(omega, omega, star.m_Star1));
    Check(IsConverged(*decomposition), "flat torus solves converge");
    Check(relative <= SolveTolerance, "constant 1-form on the flat torus is harmonic");
    std::printf("flat torus 8: constant 1-form |h - omega| / |omega| = %.3e\n", relative);
}

void TestStar0Independence()
{
    // ⋆0 は使わないため、⋆0 を負の値にしても空にしても結果はビット単位で同じです。
    const SurfaceMesh mesh = MakeHemisphere(4);
    const DecMesh dec = BuildDec(mesh);
    auto star = dec.m_Complex.has_value() ? Geo::BuildDiagonalHodgeStar(*dec.m_Complex, mesh.m_Positions)
                                          : Geo::GeometryResult<Geo::DecHodgeStar2D>(Geo::MakeGeometryError(Geo::GeometryStatus::EmptyInput));
    if (star.HasValue() == false)
    {
        Check(false, "hemisphere star");
        return;
    }
    std::mt19937 random(7);
    const std::vector<double> omega = RandomVector(dec.m_Complex->GetEdgeCount(), random);
    Geo::DecHodgeStar2D negativeStar0 = *star;
    std::fill(negativeStar0.m_Star0.begin(), negativeStar0.m_Star0.end(), -1.0);
    Geo::DecHodgeStar2D emptyStar0 = *star;
    emptyStar0.m_Star0.clear();
    auto reference = Geo::ComputeDecHodgeDecomposition(*dec.m_Complex, *star, omega);
    auto negative = Geo::ComputeDecHodgeDecomposition(*dec.m_Complex, negativeStar0, omega);
    auto empty = Geo::ComputeDecHodgeDecomposition(*dec.m_Complex, emptyStar0, omega);
    const bool isSame = reference.HasValue() && negative.HasValue() && empty.HasValue() &&
                        reference->m_Harmonic == negative->m_Harmonic && reference->m_Harmonic == empty->m_Harmonic &&
                        reference->m_Exact == negative->m_Exact && reference->m_Coexact == empty->m_Coexact;
    Check(isSame, "decomposition does not depend on star0");
}

void TestFailures()
{
    // ⋆1 ≤ 0 の辺（DE03 の正方形）は DegenerateElement（最小の辺番号）。
    const SurfaceMesh square = MakeSquare(4);
    const DecMesh squareDec = BuildDec(square);
    auto squareStar = squareDec.m_Complex.has_value() ? Geo::BuildDiagonalHodgeStar(*squareDec.m_Complex, square.m_Positions)
                                                      : Geo::GeometryResult<Geo::DecHodgeStar2D>(Geo::MakeGeometryError(Geo::GeometryStatus::EmptyInput));
    if (squareStar.HasValue() == false || squareStar->m_NonPositiveStar1Count == 0)
    {
        Check(false, "square star has non-positive star1");
        return;
    }
    const std::vector<double> squareOmega(squareDec.m_Complex->GetEdgeCount(), 1.0);
    auto squareResult = Geo::ComputeDecHodgeDecomposition(*squareDec.m_Complex, *squareStar, squareOmega);
    Check(squareResult.HasValue() == false &&
              FailsWith(Geo::GeometryStatus::DegenerateElement, squareStar->m_FirstNonPositiveStar1.m_Value, squareResult.GetError()),
          "non-positive star1 fails with DegenerateElement");

    const SurfaceMesh octahedron = MakeOctahedron();
    const DecMesh dec = BuildDec(octahedron);
    auto star = dec.m_Complex.has_value() ? Geo::BuildDiagonalHodgeStar(*dec.m_Complex, octahedron.m_Positions)
                                          : Geo::GeometryResult<Geo::DecHodgeStar2D>(Geo::MakeGeometryError(Geo::GeometryStatus::EmptyInput));
    if (star.HasValue() == false)
    {
        Check(false, "octahedron star");
        return;
    }
    const Geo::DecComplex2D& complex = *dec.m_Complex;
    const std::vector<double> omega(complex.GetEdgeCount(), 0.5);

    Geo::DecHodgeStar2D zeroStar2 = *star;
    zeroStar2.m_Star2[2] = 0.0;
    zeroStar2.m_Star2[5] = -1.0;
    auto zeroResult = Geo::ComputeDecHodgeDecomposition(complex, zeroStar2, omega);
    Check(zeroResult.HasValue() == false && FailsWith(Geo::GeometryStatus::InvalidArgument, 2, zeroResult.GetError()),
          "non-positive star2 fails with InvalidArgument at the first face");

    const std::vector<double> shortOmega(complex.GetEdgeCount() - 1, 0.5);
    auto shortResult = Geo::ComputeDecHodgeDecomposition(complex, *star, shortOmega);
    Check(shortResult.HasValue() == false &&
              FailsWith(Geo::GeometryStatus::InvalidArgument, Geo::GeometryError::NoElement, shortResult.GetError()),
          "mismatched one-form length fails with InvalidArgument");

    std::vector<double> nanOmega = omega;
    nanOmega[1] = std::numeric_limits<double>::quiet_NaN();
    auto nanResult = Geo::ComputeDecHodgeDecomposition(complex, *star, nanOmega);
    Check(nanResult.HasValue() == false && FailsWith(Geo::GeometryStatus::NonFiniteInput, Geo::GeometryError::NoElement, nanResult.GetError()),
          "non-finite one-form fails with NonFiniteInput");

    // 検査順: ⋆1 ≤ 0 と ⋆2 ≤ 0 が両方ある場合は ⋆1 が先。
    Geo::DecHodgeStar2D bothStar = zeroStar2;
    bothStar.m_Star1[4] = 0.0;
    auto bothResult = Geo::ComputeDecHodgeDecomposition(complex, bothStar, omega);
    Check(bothResult.HasValue() == false && FailsWith(Geo::GeometryStatus::DegenerateElement, 4, bothResult.GetError()),
          "star1 is checked before star2");

    // 孤立頂点は失敗にせず、その α は 0 です。
    SurfaceMesh isolated = MakeOctahedron();
    isolated.m_Positions.push_back({5, 5, 5});
    const DecMesh isolatedDec = BuildDec(isolated);
    auto isolatedStar = isolatedDec.m_Complex.has_value() ? Geo::BuildDiagonalHodgeStar(*isolatedDec.m_Complex, isolated.m_Positions)
                                                          : Geo::GeometryResult<Geo::DecHodgeStar2D>(Geo::MakeGeometryError(Geo::GeometryStatus::EmptyInput));
    bool isIsolatedValid = isolatedStar.HasValue();
    if (isIsolatedValid == true)
    {
        std::mt19937 random(3);
        const std::vector<double> isolatedOmega = RandomVector(isolatedDec.m_Complex->GetEdgeCount(), random);
        auto isolatedResult = Geo::ComputeDecHodgeDecomposition(*isolatedDec.m_Complex, *isolatedStar, isolatedOmega);
        isIsolatedValid = isolatedResult.HasValue() && IsConverged(*isolatedResult) && isolatedResult->m_ExactPotential.size() == 7 &&
                          isolatedResult->m_ExactPotential[6] == 0.0;
    }
    Check(isIsolatedValid, "isolated vertex does not fail and has zero potential");
}
}
}

int main()
{
    DecTest::TestDecompositions();
    DecTest::TestFlatTorusConstantForm();
    DecTest::TestStar0Independence();
    DecTest::TestFailures();
    if (DecTest::g_FailureCount != 0)
    {
        std::printf("DecHodgeDecompositionTests: %d failure(s)\n", DecTest::g_FailureCount);
        return 1;
    }
    std::printf("DecHodgeDecompositionTests: all passed\n");
    return 0;
}
