// 衝突候補のCPU公開ヘッダーだけをincludeする。Scene Entityを使うBroadPhase.hは使わない。
#include "Raven/Physics/Collision/DynamicAABBTreeValidation.h"
#include "Raven/Physics/Collision/ProxyBroadPhase.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <random>
#include <set>
#include <utility>
#include <vector>

namespace Physics = Raven::ph;
using MathVec3 = Raven::math::Vec3;
using AABB = Physics::AABB;
using ProxyBroadPhase = Physics::ProxyBroadPhase;
using ProxyId = Physics::ProxyId;
using ProxyMotion = Physics::ProxyMotion;
using ProxyPair = Physics::ProxyPair;

namespace
{
constexpr float NaN = std::numeric_limits<float>::quiet_NaN();

// NDEBUG でもチェックを無効にしない。
void Check(bool isValid, const char* pLabel)
{
    if (isValid == false)
    {
        std::fprintf(stderr, "FAIL: %s\n", pLabel);
        std::exit(EXIT_FAILURE);
    }
}

AABB MakeBounds(const MathVec3& center, float halfExtent = 0.5f)
{
    const MathVec3 extents{ halfExtent, halfExtent, halfExtent };
    return { center - extents, center + extents };
}

Physics::ProxyDescription Describe(const AABB& bounds, std::uint64_t userValue = 0)
{
    Physics::ProxyDescription description{};
    description.Bounds = bounds;
    description.UserValue = userValue;
    return description;
}

bool IsTreeValid(const ProxyBroadPhase& broadPhase)
{
    const auto result = Physics::ValidateDynamicAABBTree(broadPhase.GetTree());
    return result.IsValid() && result.LeafCount == broadPhase.GetProxyCount();
}

std::vector<ProxyPair> Collect(const ProxyBroadPhase& broadPhase, bool includeStaticPairs = false)
{
    std::vector<ProxyPair> pairs;
    broadPhase.ComputePairs(pairs, includeStaticPairs);
    return pairs;
}

void TestLifetime()
{
    ProxyBroadPhase broadPhase;
    Check(Collect(broadPhase).empty(), "empty");
    Check(broadPhase.IsAlive({}) == false && broadPhase.DestroyProxy({}) == false, "invalid id");

    const ProxyId a = broadPhase.CreateProxy(Describe(MakeBounds({}), 10));
    const ProxyId b = broadPhase.CreateProxy(Describe(MakeBounds({ 0.5f, 0.0f, 0.0f }), 20));
    Check(a.IsValid() && b.IsValid() && broadPhase.GetProxyCount() == 2, "create");
    Check(broadPhase.GetUserValue(b) == 20 && broadPhase.GetProxyId(b.Index) == b, "user value");
    Check(Collect(broadPhase).size() == 1, "pair");
    Check(broadPhase.AddIgnorePair(b, a) && broadPhase.IsPairIgnored(a, b), "ignore");
    Check(Collect(broadPhase).empty(), "ignored pair");

    // 同じIndexが再利用されても、古いIDと古い除外設定は新しい登録へ影響しない。
    Check(broadPhase.DestroyProxy(b) && broadPhase.DestroyProxy(b) == false, "destroy once");
    Check(Collect(broadPhase).empty(), "destroyed proxy has no pair");
    const ProxyId c = broadPhase.CreateProxy(Describe(MakeBounds({ 0.5f, 0.0f, 0.0f }), 30));
    Check(c.Index == b.Index && c.Generation != b.Generation, "reused index has a new generation");
    Check(broadPhase.IsAlive(b) == false && broadPhase.UpdateProxy(b, MakeBounds({ 9.0f, 0.0f, 0.0f })) == false, "stale update");
    Check(broadPhase.SetProxyMotion(b, ProxyMotion::Static) == false && broadPhase.AddIgnorePair(a, b) == false, "stale settings");
    Check(broadPhase.IsPairIgnored(a, c) == false && Collect(broadPhase).size() == 1, "the ignore setting is not inherited");

    Check(broadPhase.UpdateProxy(c, MakeBounds({ 50.0f, 0.0f, 0.0f }), { 49.5f, 0.0f, 0.0f }), "move");
    Check(Collect(broadPhase).empty() && broadPhase.IsAlive(c) && IsTreeValid(broadPhase), "moved away");

    Check(broadPhase.CreateProxy(Describe({ { NaN, 0.0f, 0.0f }, {} })).IsValid() == false, "NaN bounds");
    Check(broadPhase.CreateProxy(Describe({ { 1.0f, 0.0f, 0.0f }, {} })).IsValid() == false, "inverted bounds");
    Check(broadPhase.UpdateProxy(a, { { NaN, 0.0f, 0.0f }, {} }) == false, "NaN update");
    Check(broadPhase.UpdateProxy(a, MakeBounds({}), { NaN, 0.0f, 0.0f }) == false, "NaN displacement");
    Check(broadPhase.CreateProxy(Describe({ {}, {} })).IsValid(), "a point is valid");
    Check(broadPhase.GetProxyCount() == 3 && IsTreeValid(broadPhase), "rejected input leaves the state unchanged");

    broadPhase.Clear();
    Check(broadPhase.GetProxyCount() == 0 && broadPhase.IsAlive(a) == false && IsTreeValid(broadPhase), "clear");
    const ProxyId d = broadPhase.CreateProxy(Describe(MakeBounds({})));
    Check(broadPhase.IsAlive(d) && broadPhase.IsAlive(a) == false && broadPhase.IsAlive(c) == false, "ids stay stale after clear");
}

void TestFilters()
{
    ProxyBroadPhase broadPhase;
    auto description = Describe(MakeBounds({}), 1);
    description.Motion = ProxyMotion::Static;
    const ProxyId floor = broadPhase.CreateProxy(description);
    description.UserValue = 2;
    const ProxyId wall = broadPhase.CreateProxy(description);
    Check(Collect(broadPhase).empty() && Collect(broadPhase, true).size() == 1, "static pairs are optional");

    const ProxyId body = broadPhase.CreateProxy(Describe(MakeBounds({}), 3));
    Check(Collect(broadPhase).size() == 2, "a dynamic proxy pairs with both");
    Check(broadPhase.SetProxyFilter(body, { 2u, 1u }), "filter");
    Check(Collect(broadPhase).size() == 2, "both masks accept");
    Check(broadPhase.SetProxyFilter(floor, { 1u, 1u }), "one-sided filter");
    const auto pairs = Collect(broadPhase);
    Check(pairs.size() == 1 && pairs[0].IsTrigger == false, "one side rejects");
    Check((pairs[0].A == wall && pairs[0].B == body) || (pairs[0].A == body && pairs[0].B == wall), "the other pair remains");
    Check(pairs[0].A.Value() < pairs[0].B.Value(), "pair order");

    Check(broadPhase.SetProxyTrigger(wall, true) && Collect(broadPhase)[0].IsTrigger, "trigger pair");
    Check(broadPhase.SetProxyMotion(body, ProxyMotion::Static) && Collect(broadPhase).empty(), "motion change");

    const auto query = [&](const Physics::ProxyQueryFilter& filter)
    {
        std::set<std::uint64_t> found;
        broadPhase.QueryAABB(MakeBounds({}), filter, [&](ProxyId, std::uint64_t value) { found.insert(value); return true; });
        std::set<std::uint64_t> rayFound;
        broadPhase.RayCast({ -9.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, 20.0f, filter,
            [&](ProxyId, std::uint64_t value, float, const MathVec3&, float currentMax)
            {
                rayFound.insert(value);
                return currentMax;
            });
        Check(found == rayFound, "ray and bounds queries use the same filter");
        return found;
    };
    broadPhase.SetProxyMotion(body, ProxyMotion::Dynamic);
    Check(query({}) == std::set<std::uint64_t>{ 1, 2, 3 }, "default query");
    Check(query({ .IncludeStatic = false }) == std::set<std::uint64_t>{ 3 }, "dynamic query");
    Check(query({ .IncludeDynamic = false }) == std::set<std::uint64_t>{ 1, 2 }, "static query");
    Check(query({ .IncludeTriggers = false }) == std::set<std::uint64_t>{ 1, 3 }, "no trigger query");
    Check(query({ .LayerMask = 2u }) == std::set<std::uint64_t>{ 3 }, "layer query");

    // 除外設定は候補の組だけに作用し、Queryの結果は変えない。
    broadPhase.AddIgnorePair(wall, body);
    Check(Collect(broadPhase).empty() && query({}).size() == 3, "ignored pairs stay in queries");
    Check(broadPhase.RemoveIgnorePair(body, wall) && broadPhase.RemoveIgnorePair(body, wall) == false, "remove ignore");

    int visitCount = 0;
    broadPhase.QueryAABB(MakeBounds({}), {}, [&](ProxyId, std::uint64_t) { ++visitCount; return false; });
    Check(visitCount == 1, "a query can stop early");
}

void TestAgainstFullScan()
{
    // 追加・移動・削除を繰り返し、Fat AABBの総当たりと候補集合が一致することを確認する。
    struct Item
    {
        ProxyId Id{};
        MathVec3 Center{};
        ProxyMotion Motion = ProxyMotion::Dynamic;
        Physics::ProxyFilter Filter{};
    };
    ProxyBroadPhase broadPhase;
    std::vector<Item> items;
    std::set<std::pair<std::uint64_t, std::uint64_t>> ignored;
    std::vector<ProxyId> stale;
    std::mt19937 random(7);
    std::uniform_real_distribution<float> position(-6.0f, 6.0f);
    std::uniform_real_distribution<float> movement(-0.6f, 0.6f);
    std::size_t pairSum = 0;
    for (int step = 0; step < 300; ++step)
    {
        for (int count = 0; count < 4 && items.size() < 120; ++count)
        {
            Item item{};
            item.Center = { position(random), position(random), position(random) };
            item.Motion = random() % 4 == 0 ? ProxyMotion::Static : ProxyMotion::Dynamic;
            item.Filter = { 1u << (random() % 3), random() % 5 == 0 ? 3u : 7u };
            auto description = Describe(MakeBounds(item.Center, 0.7f), static_cast<std::uint64_t>(step));
            description.Motion = item.Motion;
            description.Filter = item.Filter;
            item.Id = broadPhase.CreateProxy(description);
            items.push_back(item);
        }
        for (Item& item : items)
        {
            const MathVec3 offset{ movement(random), movement(random), movement(random) };
            item.Center = item.Center + offset;
            Check(broadPhase.UpdateProxy(item.Id, MakeBounds(item.Center, 0.7f), offset), "update");
        }
        if (step % 3 == 0)
        {
            const std::size_t index = random() % items.size();
            const std::uint64_t removed = items[index].Id.Value();
            stale.push_back(items[index].Id);
            Check(broadPhase.DestroyProxy(items[index].Id), "remove");
            items.erase(items.begin() + static_cast<std::ptrdiff_t>(index));
            std::erase_if(ignored, [removed](const auto& key) { return key.first == removed || key.second == removed; });
        }
        if (items.size() > 2)
        {
            const ProxyId a = items[random() % items.size()].Id;
            const ProxyId b = items[random() % items.size()].Id;
            if (broadPhase.AddIgnorePair(a, b) == true)
            {
                ignored.insert(std::minmax(a.Value(), b.Value()));
            }
        }

        std::set<std::pair<std::uint64_t, std::uint64_t>> expected;
        for (std::size_t first = 0; first < items.size(); ++first)
        {
            Check(broadPhase.GetFatAABB(items[first].Id).Contains(MakeBounds(items[first].Center, 0.7f)), "fat bounds contain the shape");
            for (std::size_t second = first + 1; second < items.size(); ++second)
            {
                const Item& a = items[first];
                const Item& b = items[second];
                const std::pair<std::uint64_t, std::uint64_t> key = std::minmax(a.Id.Value(), b.Id.Value());
                if (broadPhase.GetFatAABB(a.Id).Overlaps(broadPhase.GetFatAABB(b.Id)) == true
                    && (a.Motion == ProxyMotion::Dynamic || b.Motion == ProxyMotion::Dynamic)
                    && a.Filter.Accepts(b.Filter) == true
                    && ignored.contains(key) == false)
                {
                    expected.insert(key);
                }
            }
        }
        const auto pairs = Collect(broadPhase);
        std::set<std::pair<std::uint64_t, std::uint64_t>> actual;
        for (const ProxyPair& pair : pairs)
        {
            actual.insert({ pair.A.Value(), pair.B.Value() });
        }
        Check(actual.size() == pairs.size(), "no duplicate pair");
        Check(actual == expected, "the pairs match the full scan");
        Check(IsTreeValid(broadPhase), "tree");
        pairSum += pairs.size();
    }
    Check(pairSum > 1000, "the samples include pairs");
    Check(std::none_of(stale.begin(), stale.end(), [&](ProxyId id) { return broadPhase.IsAlive(id); }), "stale ids");

    // 複製と交換の後も、同じ順序で同じ組を返し、互いの更新は影響しない。
    const auto isSame = [](const std::vector<ProxyPair>& left, const std::vector<ProxyPair>& right)
    {
        return std::equal(left.begin(), left.end(), right.begin(), right.end(),
            [](const ProxyPair& a, const ProxyPair& b) { return a.A == b.A && a.B == b.B; });
    };
    const auto before = Collect(broadPhase);
    ProxyBroadPhase copied = broadPhase;
    Check(isSame(Collect(copied), before), "copy keeps the pair order");
    copied.Clear();
    Check(isSame(Collect(broadPhase), before), "the copy is independent");
    copied.Swap(broadPhase);
    Check(isSame(Collect(copied), before) && Collect(broadPhase).empty(), "swap");
    Check(copied.GetAllocatedBytes() > 0, "allocated bytes");
}
} // namespace

int main()
{
    TestLifetime();
    TestFilters();
    TestAgainstFullScan();
    std::puts("PHS04B proxy broad phase PASS");
    return EXIT_SUCCESS;
}
