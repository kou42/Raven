#pragma once

namespace Raven::ph::conservation
{
// SI単位の3成分値。座標系と角運動量の原点はContextが定義する。
struct ConservationVector3
{
    double m_X = 0.0;
    double m_Y = 0.0;
    double m_Z = 0.0;

    bool operator==(const ConservationVector3&) const = default;
};
}
