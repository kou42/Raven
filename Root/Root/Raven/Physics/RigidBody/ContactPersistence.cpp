#include "Raven/Physics/RigidBody/ContactPersistence.h"

#include <limits>

namespace Raven::ph
{
namespace
{
constexpr float WorldDistanceSq = 0.05f * 0.05f;
constexpr float LocalAnchorDistanceSq = 0.075f * 0.075f;
constexpr float NormalThreshold = 0.9f;

// 剛体に明示的なQuaternion姿勢がある場合はその向きを使用し、
// 未初期化ならEuler角から接触計算用の姿勢を求めます。
math::Quat GetContactOrientation(
    const RigidBodyView& body)
{
    return (body.pState != nullptr && body.pState->OrientationInitialized)
        ? body.pState->Orientation.Normalized()
        : PhysicsOrientationFromEuler(*body.pRotation);
}

// ワールド空間の接触点を剛体ローカル空間へ変換します。
// Persistent Contactで回転後も同じ接触を対応付けるために使用します。
// 回転や微小な移動後でも永続接触を正しく対応付けできるようにします。
math::Vec3 ContactLocalAnchor(
    const RigidBodyView& body,
    const math::Vec3& worldPoint)
{
    return GetContactOrientation(body)
        .Conjugate()
        .Rotate(worldPoint - *body.pPosition);
}

// 2つの接触特徴量が同じ幾何特徴の組み合わせを指しているかを確認します。
// これにより、回転しても Warm Start 用の接触点を安定して再利用できます。
// -----------------------------------------------------------------------
// Feature IDが同じ幾何特徴を表すか確認します。
// Entity順序が前フレームと逆転している場合はA/Bを入れ替えて比較します。
bool FeatureMatches(
    const ContactFeatureID& current,
    const ContactFeatureID& previous,
    bool sameOrder)
{
    if (!current.IsValid() || !previous.IsValid())
    {
        return false;
    }

    if (sameOrder)
    {
        return current == previous;
    }

    return current.TypeA == previous.TypeB
        && current.IndexA == previous.IndexB
        && current.TypeB == previous.TypeA
        && current.IndexB == previous.IndexA;
}

} // namespace

bool HasSimilarContactNormal(const ContactConstraintData& current, const ContactConstraintData& previous, bool isSameOrder)
{
    const math::Vec3 previousNormal = isSameOrder ? previous.Normal : -previous.Normal;
    return math::Vec3::Dot(current.Normal.Normalized(), previousNormal.Normalized()) >= NormalThreshold;
}

std::uint32_t TransferContactImpulses(
    ContactConstraintData& current,
    const ContactConstraintData& previous,
    bool sameOrder,
    const RigidBodyView& a,
    const RigidBodyView& b)
{
    const bool hasPoses = a.pPosition != nullptr && a.pRotation != nullptr
        && b.pPosition != nullptr && b.pRotation != nullptr;
    std::uint32_t transferredCount = 0;
    bool used[ContactConstraintData::MaxContactPointCount]{};

    for (std::size_t i = 0; i < current.PointCount; ++i)
    {
        std::size_t best = ContactConstraintData::MaxContactPointCount;
        float bestScore = std::numeric_limits<float>::max();

        const math::Vec3 currentLocalA = hasPoses
            ? ContactLocalAnchor(a, current.Points[i].Position)
            : math::Vec3{};
        const math::Vec3 currentLocalB = hasPoses
            ? ContactLocalAnchor(b, current.Points[i].Position)
            : math::Vec3{};

        for (std::size_t j = 0; j < previous.PointCount; ++j)
        {
            if (used[j])
            {
                continue;
            }

            const ContactPoint& old = previous.Points[j];
            float score = std::numeric_limits<float>::max();

            // まずは接触特徴 ID が一致するものを優先し、回転しても Warm Start が維持されるようにします。
            // --------------------------------------------------------------------------------------------
            // 1. Feature ID一致を最優先します。
            if (FeatureMatches(current.Points[i].Feature, old.Feature, sameOrder))
            {
                score = 0.0f;
            }

            // 接触特徴 ID が一致しない場合は、ローカルアンカーの近さで候補を探します。
            // ---------------------------------------------------------------------------------------------
            // 2. Feature IDで決まらなければLocal Anchorの近さを使います。
            if (score == std::numeric_limits<float>::max()
                && old.PositionAnchorsInitialized
                && hasPoses)
            {
                const math::Vec3 oldA = sameOrder ? old.LocalAnchorA : old.LocalAnchorB;
                const math::Vec3 oldB = sameOrder ? old.LocalAnchorB : old.LocalAnchorA;
                const float distanceA = (currentLocalA - oldA).LengthSq();
                const float distanceB = (currentLocalB - oldB).LengthSq();

                if (distanceA <= LocalAnchorDistanceSq
                    && distanceB <= LocalAnchorDistanceSq)
                {
                    score = 1.0f + distanceA + distanceB;
                }
            }

            // それでも見つからない場合は、ワールド空間上の接触点の距離で最後の判定を行います。
            // -----------------------------------------------------------------------------------------------
            // 3. 最後のfallbackとしてWorld接触点距離を使います。
            if (score == std::numeric_limits<float>::max())
            {
                const float distance =
                    (current.Points[i].Position - old.Position).LengthSq();
                if (distance <= WorldDistanceSq)
                {
                    score = 2.0f + distance;
                }
            }

            // scoreが小さいほど同一接触の確度が高いという単純序列で選択します。

            if (score < bestScore)
            {
                bestScore = score;
                best = j;
            }
        }

        if (best == ContactConstraintData::MaxContactPointCount)
        {
            continue;
        }

        used[best] = true;
        // ほぼ同じ接触であれば、前フレームのインパルスを初期値として引き継ぎます。
        // -------------------------------------------------------------------------
        // 同じ接触と判断できた場合、前フレームImpulseを引き継いでWarm Startします。
        const ContactPoint& source = previous.Points[best];
        ContactPoint& destination = current.Points[i];
        destination.AccumulatedNormalImpulse = source.AccumulatedNormalImpulse;
        // A/B交換ではBへ加えるWorld摩擦Impulseを一度だけ反転します。
        // 接線とスカラーを両方反転すると元の方向へ戻ってしまいます。
        destination.AccumulatedTangentImpulse = source.AccumulatedTangentImpulse;
        destination.CachedTangent = sameOrder
            ? source.CachedTangent
            : -source.CachedTangent;

        ++transferredCount;
    }
    return transferredCount;
}

} // namespace Raven::ph
