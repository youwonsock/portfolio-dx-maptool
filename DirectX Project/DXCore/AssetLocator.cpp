#include "AssetLocator.h"

#include <cstdlib>
#include <fstream>
#include <sstream>

namespace dx
{
namespace
{
std::vector<std::string> Split(const std::string& value, char delimiter)
{
    std::vector<std::string> result;
    std::stringstream stream(value);
    for (std::string item; std::getline(stream, item, delimiter);)
        if (!item.empty()) result.push_back(std::move(item));
    return result;
}

std::filesystem::path Utf8Path(const std::string& value)
{
    const auto* begin = reinterpret_cast<const char8_t*>(value.data());
    return std::filesystem::path(std::u8string(begin, begin + value.size()));
}
}

AssetLocator& AssetLocator::Instance()
{
    static AssetLocator instance;
    return instance;
}

AssetLocator::AssetLocator()
{
    RegisterBuiltins();
}

void AssetLocator::RegisterBuiltins()
{
    Register({"ENV_FantasySky_01", "Textures/Environment/ENV_FantasySky_01.dds", {"grassenvmap1024"}});
    Register({"TEX_Checkerboard", "Textures/Fallback/TEX_Checkerboard.dds", {"checkerboard"}});
    Register({"TEX_Terrain_Grass", "Textures/Terrain/grass.jpg", {"grass"}});
    Register({"TEX_Splat_Red", "Textures/Terrain/Red.png", {}});
    Register({"TEX_Splat_Green", "Textures/Terrain/Green.png", {}});
    Register({"TEX_Splat_Blue", "Textures/Terrain/Blue.png", {}});
    Register({"TEX_Splat_White", "Textures/Terrain/White.png", {}});
    Register({"TEX_TEST_UVGrid_512", "Textures/Test/TEX_TEST_UVGrid_512.dds", {"test-uv-grid"}});
    Register({"TEX_TEST_NonSquare_256x128", "Textures/Test/TEX_TEST_NonSquare_256x128.dds", {"test-nonsquare"}});
    Register({"TEX_TEST_NormalRG_256x128", "Textures/Test/TEX_TEST_NormalRG_256x128.dds", {"test-normal"}});
    Register({"TEX_TEST_SpecularRamp_256x128", "Textures/Test/TEX_TEST_SpecularRamp_256x128.dds", {"test-specular"}});
    Register({"SM_WatchTower_01", "Models/SM_WatchTower_01/SM_WatchTower_01.asset.xml", {}});
    Register({"SM_Pine_01", "Models/SM_Pine_01/SM_Pine_01.asset.xml", {}});
    Register({"SM_Rock_01", "Models/SM_Rock_01/SM_Rock_01.asset.xml", {}});
    Register({"SK_StoneGolem_01", "Models/SK_StoneGolem_01/SK_StoneGolem_01.asset.xml", {}});
    Register({"TEST_StaticMaterials_01", "Models/TEST_StaticMaterials_01/TEST_StaticMaterials_01.asset.xml", {"TestStatic"}});
    Register({"TEST_AnimRig4_01", "Models/TEST_AnimRig4_01/TEST_AnimRig4_01.asset.xml", {"TestRig4"}});
    Register({"LEGACY_Tower", "Assets/Descriptors/LEGACY_Tower.asset.xml", {"Tower", "tower"}});
    Register({"LEGACY_Cerberus", "Assets/Descriptors/LEGACY_Cerberus.asset.xml", {"Cerberus", "cerberus"}});
    Register({"LEGACY_Ship", "Assets/Descriptors/LEGACY_Ship.asset.xml", {"Ship", "ship"}});
}

bool AssetLocator::Initialize(const std::filesystem::path& executablePath,
                              const std::optional<std::filesystem::path>& commandLineRoot)
{
    if (commandLineRoot)
        return SetAssetRoot(*commandLineRoot);

    wchar_t* environmentRoot = nullptr;
    std::size_t environmentLength = 0;
    if (_wdupenv_s(&environmentRoot, &environmentLength, L"DX_ASSET_ROOT") == 0 &&
        environmentRoot && *environmentRoot)
    {
        const bool configured = SetAssetRoot(environmentRoot);
        std::free(environmentRoot);
        if (configured) return true;
    }
    else
    {
        std::free(environmentRoot);
    }

    auto candidate = executablePath.parent_path();
    for (int level = 0; level < 8 && !candidate.empty(); ++level)
    {
        if (SetAssetRoot(candidate / L"Res"))
            return true;
        candidate = candidate.parent_path();
    }

    std::error_code error;
    candidate = std::filesystem::current_path(error);
    if (!error && SetAssetRoot(candidate / L"Res"))
        return true;

    SetError("asset root was not found; pass --asset-root <path>");
    return false;
}

bool AssetLocator::SetAssetRoot(const std::filesystem::path& root)
{
    std::error_code error;
    const auto absolute = std::filesystem::weakly_canonical(root, error);
    if (error || !std::filesystem::is_directory(absolute, error))
    {
        SetError("asset root does not exist: " + root.string());
        return false;
    }

    {
        std::scoped_lock lock(mutex_);
        root_ = absolute;
        lastError_.clear();
    }
    const auto registry = absolute / L"assets.registry";
    if (std::filesystem::exists(registry, error))
        LoadRegistry(registry);
    return true;
}

bool AssetLocator::LoadRegistry(const std::filesystem::path& registryPath)
{
    std::ifstream input(registryPath);
    if (!input)
    {
        SetError("unable to open asset registry: " + registryPath.string());
        return false;
    }

    std::string line;
    std::size_t lineNumber = 0;
    while (std::getline(input, line))
    {
        ++lineNumber;
        if (line.empty() || line.front() == '#')
            continue;
        const auto fields = Split(line, '|');
        if (fields.size() < 2)
        {
            SetError("invalid asset registry line " + std::to_string(lineNumber));
            return false;
        }
        Register({fields[0], Utf8Path(fields[1]), fields.size() > 2 ? Split(fields[2], ',') : std::vector<std::string>{}});
    }
    return true;
}

void AssetLocator::Register(AssetRecord record)
{
    std::scoped_lock lock(mutex_);
    const auto id = record.assetId;
    for (const auto& alias : record.aliases)
        aliases_[alias] = id;
    aliases_[id] = id;
    records_[id] = std::move(record);
}

std::optional<std::filesystem::path> AssetLocator::Resolve(const std::string& assetId) const
{
    std::scoped_lock lock(mutex_);
    const std::filesystem::path raw = Utf8Path(assetId);
    std::error_code error;
    if (raw.is_absolute() && std::filesystem::exists(raw, error))
        return std::filesystem::weakly_canonical(raw, error);
    if (!root_.empty() && std::filesystem::exists(root_ / raw, error))
        return std::filesystem::weakly_canonical(root_ / raw, error);

    const auto alias = aliases_.find(assetId);
    const auto canonical = alias == aliases_.end() ? assetId : alias->second;
    const auto record = records_.find(canonical);
    if (record != records_.end() && !root_.empty())
    {
        const auto path = root_ / record->second.relativePath;
        if (std::filesystem::exists(path, error))
            return std::filesystem::weakly_canonical(path, error);
    }

    lastError_ = "missing asset '" + assetId + "' under '" + root_.string() + "'";
    return std::nullopt;
}

std::string AssetLocator::CanonicalId(const std::string& assetIdOrAlias) const
{
    std::scoped_lock lock(mutex_);
    const auto found = aliases_.find(assetIdOrAlias);
    return found == aliases_.end() ? assetIdOrAlias : found->second;
}

std::filesystem::path AssetLocator::Root() const
{
    std::scoped_lock lock(mutex_);
    return root_;
}

std::string AssetLocator::LastError() const
{
    std::scoped_lock lock(mutex_);
    return lastError_;
}

void AssetLocator::SetError(std::string message) const
{
    std::scoped_lock lock(mutex_);
    lastError_ = std::move(message);
}
} // namespace dx
