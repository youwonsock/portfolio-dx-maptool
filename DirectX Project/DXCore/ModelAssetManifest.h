#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace dx
{
struct ModelAssetClip
{
    std::string name;
    std::filesystem::path path;
};

struct ModelAssetManifest
{
    std::string assetId;
    std::filesystem::path descriptorPath;
    std::filesystem::path meshPath;
    std::filesystem::path materialPath;
    std::vector<ModelAssetClip> animations;
    std::vector<std::string> legacyAliases;
};

std::optional<ModelAssetManifest> LoadModelAssetManifest(
    const std::filesystem::path& descriptorPath, std::string* errorMessage = nullptr);

bool SaveModelAssetManifest(const std::filesystem::path& descriptorPath,
    const ModelAssetManifest& manifest, std::string& errorMessage);
} // namespace dx
