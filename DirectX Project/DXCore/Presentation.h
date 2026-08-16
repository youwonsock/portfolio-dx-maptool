#pragma once

#include <cstdint>

namespace dx
{
constexpr std::uint32_t PresentSyncInterval(bool vSync) noexcept
{
    return vSync ? 1u : 0u;
}
} // namespace dx
