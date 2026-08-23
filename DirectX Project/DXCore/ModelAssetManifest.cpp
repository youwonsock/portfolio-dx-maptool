#include "ModelAssetManifest.h"

#include "../Engine/tinyxml2.h"

#include <algorithm>
#include <cctype>
#include <system_error>
#include <utility>

namespace dx
{
namespace
{
void SetError(std::string* errorMessage, std::string message)
{
    if (errorMessage)
        *errorMessage = std::move(message);
}

bool IsSafeIdentifier(const std::string& value)
{
    if (value.empty() || value.size() > 128u)
        return false;
    return std::all_of(value.begin(), value.end(), [](unsigned char character) {
        return std::isalnum(character) || character == '_' || character == '-' || character == '.';
    });
}

std::string LowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });
    return value;
}

bool IsInside(const std::filesystem::path& path, const std::filesystem::path& root)
{
    const auto normalizedPath = path.lexically_normal();
    const auto normalizedRoot = root.lexically_normal();
    auto pathIt = normalizedPath.begin();
    auto rootIt = normalizedRoot.begin();
    for (; rootIt != normalizedRoot.end(); ++rootIt, ++pathIt)
    {
        if (pathIt == normalizedPath.end() || *pathIt != *rootIt)
            return false;
    }
    return true;
}

std::optional<std::filesystem::path> ResolveRelativePath(
    const std::filesystem::path& parent, const char* value, std::string* errorMessage)
{
    if (!value || *value == '\0')
    {
        SetError(errorMessage, "model manifest contains an empty path");
        return std::nullopt;
    }

    const auto* begin = reinterpret_cast<const char8_t*>(value);
    const auto* end = begin + std::char_traits<char>::length(value);
    const std::filesystem::path raw = std::filesystem::path(std::u8string(begin, end));
    if (raw.is_absolute())
    {
        SetError(errorMessage, "model manifest paths must be relative");
        return std::nullopt;
    }

    const auto resolved = (parent / raw).lexically_normal();
    if (!IsInside(resolved, parent))
    {
        SetError(errorMessage, "model manifest path escapes its model directory");
        return std::nullopt;
    }
    return resolved;
}

std::optional<std::string> RelativePath(const std::filesystem::path& descriptorPath,
    const std::filesystem::path& value, std::string& errorMessage)
{
    const auto parent = descriptorPath.parent_path().lexically_normal();
    const auto normalized = value.is_absolute()
        ? value.lexically_normal()
        : (parent / value).lexically_normal();
    if (!IsInside(normalized, parent))
    {
        errorMessage = "model manifest output path escapes its model directory";
        return std::nullopt;
    }
    return normalized.lexically_relative(parent).generic_string();
}
}

std::optional<ModelAssetManifest> LoadModelAssetManifest(
    const std::filesystem::path& descriptorPath, std::string* errorMessage)
{
    tinyxml2::XMLDocument document;
    if (document.LoadFile(descriptorPath.string().c_str()) != tinyxml2::XML_SUCCESS)
    {
        SetError(errorMessage, "model manifest could not be read: " + descriptorPath.string());
        return std::nullopt;
    }

    auto* root = document.FirstChildElement("ModelAsset");
    const auto* id = root ? root->Attribute("id") : nullptr;
    if (!root || !id || !IsSafeIdentifier(id))
    {
        SetError(errorMessage, "model manifest has no valid ModelAsset id");
        return std::nullopt;
    }

    ModelAssetManifest manifest;
    manifest.assetId = id;
    manifest.descriptorPath = std::filesystem::absolute(descriptorPath);
    const auto parent = manifest.descriptorPath.parent_path();

    auto* mesh = root->FirstChildElement("Mesh");
    const auto meshPath = ResolveRelativePath(parent, mesh ? mesh->Attribute("path") : nullptr, errorMessage);
    if (!meshPath)
        return std::nullopt;
    manifest.meshPath = *meshPath;

    if (auto* materials = root->FirstChildElement("Materials"))
    {
        const auto materialPath = ResolveRelativePath(parent, materials->Attribute("path"), errorMessage);
        if (!materialPath)
            return std::nullopt;
        manifest.materialPath = *materialPath;
    }

    if (auto* animations = root->FirstChildElement("Animations"))
    {
        for (auto* clip = animations->FirstChildElement("Clip"); clip;
             clip = clip->NextSiblingElement("Clip"))
        {
            const auto* name = clip->Attribute("name");
            const auto clipPath = ResolveRelativePath(parent, clip->Attribute("path"), errorMessage);
            if (!name || !IsSafeIdentifier(name) || !clipPath)
            {
                if (!name || !IsSafeIdentifier(name))
                    SetError(errorMessage, "model manifest contains an animation without a name");
                return std::nullopt;
            }
            if (std::any_of(manifest.animations.begin(), manifest.animations.end(),
                [&name](const ModelAssetClip& existing) {
                    return LowerAscii(existing.name) == LowerAscii(name);
                }))
            {
                SetError(errorMessage, "model manifest contains duplicate animation names");
                return std::nullopt;
            }
            manifest.animations.push_back({name, *clipPath});
        }
    }

    if (auto* aliases = root->FirstChildElement("LegacyAliases"))
    {
        for (auto* alias = aliases->FirstChildElement("Alias"); alias;
             alias = alias->NextSiblingElement("Alias"))
        {
            if (const auto* name = alias->Attribute("name"); name && *name != '\0')
                manifest.legacyAliases.emplace_back(name);
        }
    }
    return manifest;
}

bool SaveModelAssetManifest(const std::filesystem::path& descriptorPath,
    const ModelAssetManifest& manifest, std::string& errorMessage)
{
    if (!IsSafeIdentifier(manifest.assetId) || manifest.meshPath.empty())
    {
        errorMessage = "model manifest requires an asset ID and mesh path";
        return false;
    }

    const auto outputPath = std::filesystem::absolute(descriptorPath);
    const auto meshPath = RelativePath(outputPath, manifest.meshPath, errorMessage);
    if (!meshPath)
        return false;

    std::optional<std::string> materialPath;
    if (!manifest.materialPath.empty())
    {
        materialPath = RelativePath(outputPath, manifest.materialPath, errorMessage);
        if (!materialPath)
            return false;
    }

    std::vector<std::string> animationPaths;
    animationPaths.reserve(manifest.animations.size());
    for (const auto& animation : manifest.animations)
    {
        if (!IsSafeIdentifier(animation.name))
        {
            errorMessage = "model manifest contains an invalid animation name";
            return false;
        }
        const auto path = RelativePath(outputPath, animation.path, errorMessage);
        if (!path)
            return false;
        animationPaths.push_back(*path);
    }
    for (std::size_t index = 0; index < manifest.animations.size(); ++index)
        for (std::size_t other = index + 1; other < manifest.animations.size(); ++other)
            if (LowerAscii(manifest.animations[index].name) ==
                LowerAscii(manifest.animations[other].name))
            {
                errorMessage = "model manifest contains duplicate animation names";
                return false;
            }

    tinyxml2::XMLDocument document;
    auto* declaration = document.NewDeclaration("xml version=\"1.0\" encoding=\"utf-8\"");
    document.InsertFirstChild(declaration);

    auto* root = document.NewElement("ModelAsset");
    root->SetAttribute("id", manifest.assetId.c_str());
    root->SetAttribute("version", "1");
    document.InsertEndChild(root);

    auto* mesh = document.NewElement("Mesh");
    mesh->SetAttribute("path", meshPath->c_str());
    root->InsertEndChild(mesh);

    if (materialPath)
    {
        auto* materials = document.NewElement("Materials");
        materials->SetAttribute("path", materialPath->c_str());
        root->InsertEndChild(materials);
    }

    auto* animations = document.NewElement("Animations");
    for (std::size_t index = 0; index < manifest.animations.size(); ++index)
    {
        const auto& animation = manifest.animations[index];
        auto* clip = document.NewElement("Clip");
        clip->SetAttribute("name", animation.name.c_str());
        clip->SetAttribute("path", animationPaths[index].c_str());
        animations->InsertEndChild(clip);
    }
    root->InsertEndChild(animations);

    auto* aliases = document.NewElement("LegacyAliases");
    for (const auto& alias : manifest.legacyAliases)
    {
        auto* element = document.NewElement("Alias");
        element->SetAttribute("name", alias.c_str());
        aliases->InsertEndChild(element);
    }
    root->InsertEndChild(aliases);

    if (document.SaveFile(outputPath.string().c_str()) != tinyxml2::XML_SUCCESS)
    {
        errorMessage = "model manifest could not be written: " + outputPath.string();
        return false;
    }
    return true;
}
} // namespace dx
