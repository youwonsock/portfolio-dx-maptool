#pragma once

#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace dx
{
struct AssetRecord
{
    std::string assetId;
    std::filesystem::path relativePath;
    std::vector<std::string> aliases;
};

class AssetLocator
{
public:
    static AssetLocator& Instance();

    bool Init(const std::filesystem::path& executablePath,
              const std::optional<std::filesystem::path>& commandLineRoot = std::nullopt);
    void Release();
    bool SetAssetRoot(const std::filesystem::path& root);
    bool LoadRegistry(const std::filesystem::path& registryPath);
    bool Register(AssetRecord record);

    [[nodiscard]] std::optional<std::filesystem::path> Resolve(const std::string& assetId) const;
    [[nodiscard]] std::string CanonicalId(const std::string& assetIdOrAlias) const;
    [[nodiscard]] std::filesystem::path Root() const;
    [[nodiscard]] std::string LastError() const;

private:
    AssetLocator();
    bool ParseRegistry(const std::filesystem::path& registryPath,
                       std::unordered_map<std::string, AssetRecord>& records,
                       std::unordered_map<std::string, std::string>& aliases,
                       std::string& errorMessage) const;
    void SetError(std::string message) const;

    mutable std::mutex mutex_;
    std::filesystem::path root_;
    std::unordered_map<std::string, AssetRecord> records_;
    std::unordered_map<std::string, std::string> aliases_;
    mutable std::string lastError_;
};
} // namespace dx
