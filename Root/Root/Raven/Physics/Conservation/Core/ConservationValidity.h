#pragma once

namespace Raven::ph::conservation
{
enum class ConservationValidity
{
    Missing,
    Valid,
    InvalidInput,
    IncompatibleContext,
    NonFinite,
    ArithmeticOverflow
};
}
