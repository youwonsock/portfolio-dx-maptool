#pragma once

#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>

namespace dx
{
template <class Range, class DistanceSelector>
std::optional<std::size_t> SelectNearestForwardHit(const Range& candidates,
                                                   DistanceSelector distanceSelector)
{
    std::optional<std::size_t> nearest;
    float nearestDistance = (std::numeric_limits<float>::max)();
    std::size_t index = 0;
    for (const auto& candidate : candidates)
    {
        const float distance = static_cast<float>(distanceSelector(candidate));
        if (std::isfinite(distance) && distance >= 0.0f && distance < nearestDistance)
        {
            nearestDistance = distance;
            nearest = index;
        }
        ++index;
    }
    return nearest;
}
} // namespace dx
