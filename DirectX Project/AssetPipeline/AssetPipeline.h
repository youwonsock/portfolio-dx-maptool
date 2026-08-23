#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace dx::assets
{
// Converts an arbitrary source name into the stable asset/clip identifier
// format used by the runtime manifest.
std::string MakeSafeIdentifier(std::string value, std::string fallback = "Asset");

struct AnimationClipRequest
{
    std::string name;
    std::filesystem::path sourceFile;
    std::uint32_t sourceAnimationIndex = 0;
};

struct AssetImportRequest
{
    std::string assetId;
    std::filesystem::path meshFile;
    std::vector<AnimationClipRequest> clips;
    std::filesystem::path outputRoot;
    std::vector<std::string> legacyAliases;
    bool importEmbeddedAnimations = true;
};

enum class AssetImportError
{
    None,
    InvalidRequest,
    SourceNotFound,
    AssimpFailure,
    ValidationFailure,
    UnsupportedContent,
    IncompatibleSkeleton,
    DuplicateClip,
    WriteFailure,
    CommitFailure,
};

struct FbxAnimationInfo
{
    std::uint32_t sourceIndex = 0;
    std::string sourceName;
    std::string suggestedClipName;
};

struct FbxInspectionResult
{
    AssetImportError error = AssetImportError::None;
    std::string message;
    std::uint32_t meshCount = 0;
    std::vector<FbxAnimationInfo> animations;

    [[nodiscard]] bool Ok() const noexcept { return error == AssetImportError::None; }
    explicit operator bool() const noexcept { return Ok(); }
};

struct AnimationAppendRequest
{
    std::string assetId;
    std::filesystem::path sourceFile;
    std::filesystem::path outputRoot;
    std::string clipName;
    std::uint32_t sourceAnimationIndex = 0;
    bool replaceExisting = false;
};

struct ImportedClipSummary
{
    std::string name;
    std::uint32_t frameCount = 0;
    float frameRate = 0.0f;
    float durationSeconds = 0.0f;
};

struct AssetImportSummary
{
    std::uint32_t meshCount = 0;
    std::uint32_t vertexCount = 0;
    std::uint32_t triangleCount = 0;
    std::uint32_t boneCount = 0;
    std::uint32_t maximumInfluences = 0;
    std::array<float, 3> boundsMin{};
    std::array<float, 3> boundsMax{};
    std::array<float, 2> uvMin{};
    std::array<float, 2> uvMax{};
    float minimumNormalLength = 0.0f;
    float minimumTangentLength = 0.0f;
    float minimumWindingDot = 0.0f;
    std::vector<std::string> boneNames;
    std::vector<std::int32_t> boneParents;
    std::vector<ImportedClipSummary> clips;
};

struct AssetImportResult
{
    AssetImportError error = AssetImportError::None;
    std::string message;
    std::vector<std::string> diagnostics;
    std::vector<std::filesystem::path> outputs;
    AssetImportSummary summary;

    [[nodiscard]] bool Ok() const noexcept { return error == AssetImportError::None; }
    explicit operator bool() const noexcept { return Ok(); }
};

class AssetPipeline
{
public:
    FbxInspectionResult InspectFbx(const std::filesystem::path& sourceFile) const;
    AssetImportResult Import(const AssetImportRequest& request) const;
    AssetImportResult AppendAnimation(const AnimationAppendRequest& request) const;
};
} // namespace dx::assets
