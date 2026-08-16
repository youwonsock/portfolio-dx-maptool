#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>

namespace dx
{
constexpr std::optional<std::size_t> TextureByteCount(std::uint32_t width,
                                                       std::uint32_t height,
                                                       std::uint32_t bytesPerPixel = 4) noexcept
{
    if (width == 0 || height == 0 || bytesPerPixel == 0)
        return std::nullopt;
    constexpr auto maximum = (std::numeric_limits<std::size_t>::max)();
    if (width > maximum / bytesPerPixel)
        return std::nullopt;
    const std::size_t rowBytes = static_cast<std::size_t>(width) * bytesPerPixel;
    if (height > maximum / rowBytes)
        return std::nullopt;
    return rowBytes * height;
}
} // namespace dx
