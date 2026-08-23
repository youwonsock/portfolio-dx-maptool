#pragma once

#include "BinaryIO.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace dx
{
struct Float3
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    bool operator==(const Float3&) const = default;
};

struct ObjectTransform
{
    Float3 position;
    Float3 rotationRadians;
    Float3 scale{1.0f, 1.0f, 1.0f};

    bool operator==(const ObjectTransform&) const = default;
};

struct MapObjectRecord
{
    std::string assetId;
    std::string animationClip;
    ObjectTransform transform;

    bool operator==(const MapObjectRecord&) const = default;
};

struct MapSettings
{
    std::uint32_t width = 129;
    std::uint32_t height = 129;
    std::uint32_t treeDepth = 2;
    float cellDistance = 1.0f;
    float importHeightScale = 1.0f;

    bool operator==(const MapSettings&) const = default;
};

struct MapValidationResult
{
    bool valid = true;
    std::string message;

    explicit operator bool() const noexcept { return valid; }
};

MapValidationResult Validate(const MapSettings& settings);

struct LegacyMapSources
{
    std::string splatDescriptorPath;
    std::string heightMapPath;
    std::string scenePath;
};

struct MapDocument
{
    static constexpr std::uint16_t CurrentVersion = 3;

    MapSettings settings;
    std::string baseTextureAssetId;
    std::array<std::string, 4> splatTextureAssetIds;
    std::vector<float> worldHeights;
    std::vector<std::uint8_t> splatRgba;
    std::vector<MapObjectRecord> objects;

    bool migratedFromV1 = false;
    LegacyMapSources legacySources;

    bool operator==(const MapDocument& other) const;

    static struct MapLoadResult Load(const std::filesystem::path& path);
    struct MapSaveResult Save(const std::filesystem::path& path) const;
};

struct MapLoadResult
{
    BinaryReadResult status;
    MapDocument document;

    [[nodiscard]] bool Ok() const noexcept { return status.Ok(); }
    explicit operator bool() const noexcept { return Ok(); }
};

struct MapSaveResult
{
    BinaryWriteResult status;

    [[nodiscard]] bool Ok() const noexcept { return status.Ok(); }
    explicit operator bool() const noexcept { return Ok(); }
};
} // namespace dx
