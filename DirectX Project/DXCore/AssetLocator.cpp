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
    // Keep empty fields.  An empty field is malformed registry data and must
    // be rejected by the parser instead of silently changing the record.
    std::vector<std::string> result;
    std::stringstream stream(value);
    std::string item;
    while (std::getline(stream, item, delimiter))
        result.push_back(std::move(item));
    if (!value.empty() && value.back() == delimiter)
        result.emplace_back();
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

AssetLocator::AssetLocator() = default;

bool AssetLocator::Init(const std::filesystem::path& executablePath,
                        const std::optional<std::filesystem::path>& commandLineRoot)
{
    // A new initialization attempt must not inherit a previously selected
    // root.  In particular, an explicitly supplied but invalid root must
    // fail rather than accidentally continuing with stale registry data.
    Release();
    if (commandLineRoot)
        return SetAssetRoot(*commandLineRoot);

    wchar_t* environmentRoot = nullptr;
    std::size_t environmentLength = 0;
    if (_wdupenv_s(&environmentRoot, &environmentLength, L"DX_ASSET_ROOT") == 0 &&
        environmentRoot)
    {
        const bool configured = SetAssetRoot(environmentRoot);
        std::free(environmentRoot);
        return configured;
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

void AssetLocator::Release()
{
    std::scoped_lock lock(mutex_);
    root_.clear();
    records_.clear();
    aliases_.clear();
    lastError_.clear();
}

bool AssetLocator::SetAssetRoot(const std::filesystem::path& root)
{
    if (root.empty())
    {
        SetError("asset root path is empty");
        return false;
    }
    std::error_code error;
    const auto absolute = std::filesystem::weakly_canonical(root, error);
    if (error || !std::filesystem::is_directory(absolute, error))
    {
        SetError("asset root does not exist: " + root.string());
        return false;
    }

    const auto registry = absolute / L"assets.registry";
    std::unordered_map<std::string, AssetRecord> records;
    std::unordered_map<std::string, std::string> aliases;
    std::string registryError;
    if (!std::filesystem::is_regular_file(registry, error) ||
        !ParseRegistry(registry, records, aliases, registryError))
    {
        SetError(registryError.empty()
            ? "asset registry was not found: " + registry.string() : std::move(registryError));
        return false;
    }
    {
        std::scoped_lock lock(mutex_);
        root_ = absolute;
        records_ = std::move(records);
        aliases_ = std::move(aliases);
        lastError_.clear();
    }
    return true;
}

bool AssetLocator::LoadRegistry(const std::filesystem::path& registryPath)
{
    std::unordered_map<std::string, AssetRecord> records;
    std::unordered_map<std::string, std::string> aliases;
    std::string errorMessage;
    if (!ParseRegistry(registryPath, records, aliases, errorMessage))
    {
        SetError(std::move(errorMessage));
        return false;
    }

    std::scoped_lock lock(mutex_);
    records_ = std::move(records);
    aliases_ = std::move(aliases);
    lastError_.clear();
    return true;
}

bool AssetLocator::ParseRegistry(const std::filesystem::path& registryPath,
    std::unordered_map<std::string, AssetRecord>& records,
    std::unordered_map<std::string, std::string>& aliases,
    std::string& errorMessage) const
{
    std::ifstream input(registryPath);
    if (!input)
    {
        errorMessage = "unable to open asset registry: " + registryPath.string();
        return false;
    }

    std::string line;
    std::size_t lineNumber = 0;
    while (std::getline(input, line))
    {
        ++lineNumber;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty() || line.front() == '#')
            continue;
        const auto fields = Split(line, '|');
        if (fields.size() < 2 || fields.size() > 3)
        {
            errorMessage = "invalid asset registry line " + std::to_string(lineNumber);
            return false;
        }
        if (fields[0].empty() || fields[1].empty() ||
            (fields.size() == 3 && fields[2].empty()) || records.contains(fields[0]))
        {
            errorMessage = "duplicate or empty asset registry entry " + std::to_string(lineNumber);
            return false;
        }

        AssetRecord record{fields[0], Utf8Path(fields[1]),
            fields.size() > 2 ? Split(fields[2], ',') : std::vector<std::string>{}};
        if (aliases.contains(record.assetId))
        {
            errorMessage = "duplicate asset alias " + record.assetId;
            return false;
        }
        aliases[record.assetId] = record.assetId;
        for (const auto& alias : record.aliases)
        {
            if (alias.empty() || aliases.contains(alias))
            {
                errorMessage = "duplicate or empty asset alias on line " + std::to_string(lineNumber);
                return false;
            }
            aliases[alias] = record.assetId;
        }
        records.emplace(record.assetId, std::move(record));
    }
    return true;
}

bool AssetLocator::Register(AssetRecord record)
{
    if (record.assetId.empty() || record.relativePath.empty())
        return false;
    std::scoped_lock lock(mutex_);
    const auto id = record.assetId;
    if (records_.contains(id) || aliases_.contains(id))
        return false;
    for (const auto& alias : record.aliases)
        if (alias.empty() || aliases_.contains(alias) || records_.contains(alias))
            return false;
    for (const auto& alias : record.aliases)
        aliases_[alias] = id;
    aliases_[id] = id;
    records_[id] = std::move(record);
    return true;
}

std::optional<std::filesystem::path> AssetLocator::Resolve(const std::string& assetId) const
{
    std::scoped_lock lock(mutex_);
    const std::filesystem::path raw = Utf8Path(assetId);
    std::error_code error;
    if (raw.is_absolute() && std::filesystem::is_regular_file(raw, error))
        return std::filesystem::weakly_canonical(raw, error);
    error.clear();
    if (!root_.empty() && std::filesystem::is_regular_file(root_ / raw, error))
        return std::filesystem::weakly_canonical(root_ / raw, error);

    const auto alias = aliases_.find(assetId);
    const auto canonical = alias == aliases_.end() ? assetId : alias->second;
    const auto record = records_.find(canonical);
    if (record != records_.end() && !root_.empty())
    {
        const auto path = root_ / record->second.relativePath;
        if (std::filesystem::is_regular_file(path, error))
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
