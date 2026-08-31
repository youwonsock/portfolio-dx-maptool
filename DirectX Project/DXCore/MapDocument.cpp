#include "MapDocument.h"

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <span>
#include <system_error>
#include <unordered_map>

namespace dx
{
namespace
{
constexpr std::uint32_t MakeFourCC(char a, char b, char c, char d)
{
    return static_cast<std::uint32_t>(static_cast<unsigned char>(a)) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(b)) << 8u) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(c)) << 16u) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(d)) << 24u);
}

constexpr std::uint32_t Magic = MakeFourCC('D', 'X', 'M', 'P');
constexpr std::uint16_t EndianMarker = 0xFEFFu;
constexpr std::uint32_t SettingsSection = MakeFourCC('S', 'E', 'T', 'T');
constexpr std::uint32_t TexturesSection = MakeFourCC('T', 'X', 'T', 'R');
constexpr std::uint32_t HeightsSection = MakeFourCC('H', 'G', 'H', 'T');
constexpr std::uint32_t SplatSection = MakeFourCC('S', 'P', 'L', 'T');
constexpr std::uint32_t ObjectsSection = MakeFourCC('O', 'B', 'J', 'S');
constexpr std::uint32_t ObjectAnimationsSection = MakeFourCC('O', 'A', 'N', 'M');
constexpr std::uint64_t MaxSectionSize = 768ull * 1024ull * 1024ull;
constexpr std::uint64_t MaxObjects = 1'000'000ull;
constexpr float DegreesToRadians = 0.017453292519943295769f;

std::filesystem::path Utf8Path(const std::string& value)
{
    const auto* begin = reinterpret_cast<const char8_t*>(value.data());
    return std::filesystem::path(std::u8string(begin, begin + value.size()));
}

BinaryStatus Failure(BinaryError error, std::string message, std::uint64_t offset = 0)
{
    return {error, std::move(message), offset};
}

class BufferWriter
{
public:
    template <typename T>
    void Write(const T& value)
    {
        static_assert(std::is_trivially_copyable_v<T>);
        const auto* bytes = reinterpret_cast<const std::uint8_t*>(&value);
        data.insert(data.end(), bytes, bytes + sizeof(T));
    }

    void WriteString(const std::string& value)
    {
        const auto length = static_cast<std::uint32_t>(value.size());
        Write(length);
        data.insert(data.end(), value.begin(), value.end());
    }

    template <typename T>
    void WriteVector(const std::vector<T>& values)
    {
        const auto count = static_cast<std::uint64_t>(values.size());
        Write(count);
        if (!values.empty())
        {
            const auto* bytes = reinterpret_cast<const std::uint8_t*>(values.data());
            data.insert(data.end(), bytes, bytes + values.size() * sizeof(T));
        }
    }

    std::vector<std::uint8_t> data;
};

class BufferReader
{
public:
    explicit BufferReader(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}

    template <typename T>
    bool Read(T& value)
    {
        static_assert(std::is_trivially_copyable_v<T>);
        if (sizeof(T) > Remaining())
            return Fail("section is truncated");
        std::memcpy(&value, bytes_.data() + offset_, sizeof(T));
        offset_ += sizeof(T);
        return true;
    }

    bool ReadString(std::string& value)
    {
        std::uint32_t length = 0;
        if (!Read(length))
            return false;
        if (length > BinaryReader::DefaultMaxStringLength || length > Remaining())
            return Fail("section contains an invalid string length");
        value.assign(reinterpret_cast<const char*>(bytes_.data() + offset_), length);
        offset_ += length;
        return true;
    }

    template <typename T>
    bool ReadVector(std::vector<T>& values, std::uint64_t expectedCount)
    {
        std::uint64_t count = 0;
        if (!Read(count))
            return false;
        if (count != expectedCount || count > Remaining() / sizeof(T))
            return Fail("section array length does not match map dimensions");
        values.resize(static_cast<std::size_t>(count));
        if (!values.empty())
        {
            std::memcpy(values.data(), bytes_.data() + offset_, values.size() * sizeof(T));
            offset_ += values.size() * sizeof(T);
        }
        return true;
    }

    [[nodiscard]] std::size_t Remaining() const { return bytes_.size() - offset_; }
    [[nodiscard]] const std::string& Error() const { return error_; }

private:
    bool Fail(std::string message)
    {
        if (error_.empty())
            error_ = std::move(message);
        return false;
    }

    std::span<const std::uint8_t> bytes_;
    std::size_t offset_ = 0;
    std::string error_;
};

std::filesystem::path ResolveLegacySidecar(const std::filesystem::path& mapPath,
                                           const std::string& storedPath)
{
    const std::filesystem::path raw = Utf8Path(storedPath);
    std::error_code error;
    if (raw.is_absolute() && std::filesystem::exists(raw, error))
        return raw;
    error.clear();
    if (std::filesystem::exists(raw, error))
        return raw;

    error.clear();
    const auto relativeToMap = mapPath.parent_path() / raw;
    if (std::filesystem::exists(relativeToMap, error))
        return relativeToMap;

    // Older v1 files often persisted paths relative to the executable, for
    // example "../../Res/MapData/foo.splat".  Resolve that legacy spelling
    // against the Res directory containing the map while keeping the path
    // inside that directory.  This is format normalization, not a content
    // substitution: a missing candidate still fails at the caller.
    std::filesystem::path resRoot;
    for (auto parent = mapPath.parent_path(); !parent.empty(); parent = parent.parent_path())
    {
        if (parent.filename() == L"Res")
        {
            resRoot = parent;
            break;
        }
        const auto next = parent.parent_path();
        if (next == parent)
            break;
    }
    if (!resRoot.empty())
    {
        auto component = raw.begin();
        for (; component != raw.end() && *component != L"Res"; ++component)
        {
        }
        if (component != raw.end())
        {
            ++component;
            std::filesystem::path suffix;
            for (; component != raw.end(); ++component)
                suffix /= *component;
            const auto normalized = (resRoot / suffix).lexically_normal();
            const auto normalizedRoot = resRoot.lexically_normal();
            auto normalizedIt = normalized.begin();
            auto rootIt = normalizedRoot.begin();
            const auto rootEnd = normalizedRoot.end();
            for (; rootIt != rootEnd && normalizedIt != normalized.end(); ++rootIt, ++normalizedIt)
            {
                if (*rootIt != *normalizedIt)
                    break;
            }
            if (rootIt == rootEnd && std::filesystem::exists(normalized, error))
                return normalized;
        }
    }

    return relativeToMap;
}

std::string LegacyAssetId(const std::string& modelName)
{
    return modelName;
}

bool IsFinite(const Float3& value)
{
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

bool HasValidPayload(const MapDocument& document)
{
    const auto validString = [](const std::string& value)
    {
        return value.size() <= BinaryReader::DefaultMaxStringLength;
    };
    if (!validString(document.baseTextureAssetId) ||
        !std::all_of(document.splatTextureAssetIds.begin(), document.splatTextureAssetIds.end(), validString) ||
        !std::all_of(document.worldHeights.begin(), document.worldHeights.end(),
            [](float value) { return std::isfinite(value); }))
        return false;
    return std::all_of(document.objects.begin(), document.objects.end(), [&](const MapObjectRecord& object)
    {
        return !object.assetId.empty() && validString(object.assetId) &&
            object.animationClip.size() <= 128u &&
            IsFinite(object.transform.position) && IsFinite(object.transform.rotationRadians) &&
            IsFinite(object.transform.scale) && object.transform.scale.x > 0.0f &&
            object.transform.scale.y > 0.0f && object.transform.scale.z > 0.0f;
    });
}

bool ReadLegacySplatDescriptor(const std::filesystem::path& mapPath, MapDocument& document)
{
	if (document.legacySources.splatDescriptorPath.empty())
		return false;
	const auto path = ResolveLegacySidecar(mapPath, document.legacySources.splatDescriptorPath);
	BinaryReader reader(path, 8ull * 1024ull * 1024ull);
	if (!reader.IsOpen())
		return false;
	for (auto& id : document.splatTextureAssetIds)
	{
		if (!reader.ReadString(id, 32u * 1024u) || id.empty())
			return false;
	}
	std::string alphaPath;
	if (!reader.ReadString(alphaPath, 32u * 1024u) || alphaPath.empty())
		return false;
	const auto resolvedAlphaPath = ResolveLegacySidecar(path, alphaPath);
	std::error_code error;
	if (!std::filesystem::is_regular_file(resolvedAlphaPath, error))
		return false;
	return true;
}

bool ReadLegacyScene(const std::filesystem::path& mapPath, MapDocument& document)
{
	if (document.legacySources.scenePath.empty())
		return false;
	const auto path = ResolveLegacySidecar(mapPath, document.legacySources.scenePath);
	BinaryReader reader(path, 256ull * 1024ull * 1024ull);
	if (!reader.IsOpen())
		return false;

	std::uint32_t totalCount = 0;
	if (!reader.Read(totalCount) || totalCount > MaxObjects)
		return false;

    document.objects.clear();
    document.objects.reserve(totalCount);
    while (document.objects.size() < totalCount)
    {
        std::string modelName;
        std::uint32_t groupCount = 0;
        if (!reader.ReadString(modelName, 32u * 1024u) || !reader.Read(groupCount))
        {
            document.objects.clear();
            return false;
        }
        if (groupCount == 0 || groupCount > totalCount - document.objects.size())
        {
            document.objects.clear();
            return false;
        }

        for (std::uint32_t i = 0; i < groupCount; ++i)
        {
            std::string objectName;
            MapObjectRecord object;
            Float3 legacyDegrees;
            if (!reader.ReadString(objectName, 32u * 1024u) ||
                !reader.Read(object.transform.position) ||
                !reader.Read(legacyDegrees) ||
                !reader.Read(object.transform.scale))
            {
                document.objects.clear();
                return false;
            }
            object.assetId = LegacyAssetId(modelName);
            object.transform.rotationRadians = {
                legacyDegrees.x * DegreesToRadians,
                legacyDegrees.y * DegreesToRadians,
                legacyDegrees.z * DegreesToRadians};
            document.objects.push_back(std::move(object));
        }
    }
	return true;
}

MapLoadResult LoadV1(const std::filesystem::path& path)
{
    BinaryReader reader(path, 64ull * 1024ull * 1024ull);
    if (!reader.IsOpen())
        return {reader.Result(), {}};

    MapDocument document;
    std::string baseTexture;
    if (!reader.ReadString(baseTexture, 32u * 1024u) ||
        !reader.ReadString(document.legacySources.splatDescriptorPath, 32u * 1024u) ||
        !reader.ReadString(document.legacySources.heightMapPath, 32u * 1024u) ||
        !reader.ReadString(document.legacySources.scenePath, 32u * 1024u))
        return {reader.Result(), {}};

    std::uint32_t rows = 0;
    std::uint32_t columns = 0;
    std::int32_t depth = 0;
    if (!reader.Read(document.settings.importHeightScale) ||
        !reader.Read(rows) || !reader.Read(columns) || !reader.Read(depth) ||
        !reader.Read(document.settings.cellDistance))
        return {reader.Result(), {}};
    if (depth < 0)
        return {Failure(BinaryError::InvalidFormat, "legacy map has a negative tree depth", reader.Offset()), {}};

    document.settings.width = columns;
    document.settings.height = rows;
    document.settings.treeDepth = static_cast<std::uint32_t>(depth);
    document.baseTextureAssetId = std::move(baseTexture);
    document.migratedFromV1 = true;

    const auto validation = Validate(document.settings);
    if (!validation)
        return {Failure(BinaryError::InvalidFormat, validation.message, reader.Offset()), {}};

    const auto texelCount = static_cast<std::uint64_t>(rows) * columns;
    document.worldHeights.assign(static_cast<std::size_t>(texelCount), 0.0f);
    document.splatRgba.assign(static_cast<std::size_t>(texelCount * 4u), 0u);
    // A v1 map always needs its splat descriptor, while an empty scene path
    // legitimately represents a map with no placed objects.  A declared
    // scene sidecar remains strict: if it is present in the header it must be
    // readable and valid rather than being replaced with an empty scene.
    if (!ReadLegacySplatDescriptor(path, document) ||
        (!document.legacySources.scenePath.empty() && !ReadLegacyScene(path, document)))
        return {Failure(BinaryError::InvalidFormat, "legacy map sidecar could not be read", reader.Offset()), {}};
    if (!HasValidPayload(document))
        return {Failure(BinaryError::InvalidFormat, "legacy map contains invalid payload data", reader.Offset()), {}};
    return {{}, std::move(document)};
}

MapLoadResult LoadV2(BinaryReader& reader)
{
    std::uint16_t version = 0;
    std::uint16_t endian = 0;
    std::uint32_t sectionCount = 0;
    if (!reader.Read(version) || !reader.Read(endian) || !reader.Read(sectionCount))
        return {reader.Result(), {}};
    if ((version != 2u && version != MapDocument::CurrentVersion) ||
        endian != EndianMarker || sectionCount > 64u)
        return {Failure(BinaryError::InvalidFormat, "unsupported DXMP header", reader.Offset()), {}};

    std::unordered_map<std::uint32_t, std::vector<std::uint8_t>> sections;
    for (std::uint32_t sectionIndex = 0; sectionIndex < sectionCount; ++sectionIndex)
    {
        std::uint32_t id = 0;
        std::uint64_t size = 0;
        if (!reader.Read(id) || !reader.Read(size))
            return {reader.Result(), {}};
        if (size > MaxSectionSize || size > reader.Remaining())
            return {Failure(BinaryError::InvalidLength, "DXMP section has an invalid size", reader.Offset()), {}};

        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
        if (!reader.ReadBytes(bytes.data(), size))
            return {reader.Result(), {}};
        if (!sections.emplace(id, std::move(bytes)).second)
            return {Failure(BinaryError::InvalidFormat, "DXMP contains a duplicate section", reader.Offset()), {}};
    }

    MapDocument document;
    auto required = [&](std::uint32_t id) -> const std::vector<std::uint8_t>*
    {
        const auto found = sections.find(id);
        return found == sections.end() ? nullptr : &found->second;
    };
    const auto* settingsBytes = required(SettingsSection);
    const auto* textureBytes = required(TexturesSection);
    const auto* heightBytes = required(HeightsSection);
    const auto* splatBytes = required(SplatSection);
    const auto* objectBytes = required(ObjectsSection);
    const auto* animationBytes = required(ObjectAnimationsSection);
    if (!(settingsBytes && textureBytes && heightBytes && splatBytes && objectBytes) ||
        (version >= 3u && !animationBytes))
        return {Failure(BinaryError::InvalidFormat, "DXMP is missing a required section", reader.Offset()), {}};

    BufferReader settings(*settingsBytes);
    const bool hasSettings = settings.Read(document.settings.width) &&
        settings.Read(document.settings.height) && settings.Read(document.settings.treeDepth) &&
        settings.Read(document.settings.cellDistance) && settings.Read(document.settings.importHeightScale);
    if (!hasSettings || !settings.Error().empty())
        return {Failure(BinaryError::InvalidFormat, settings.Error().empty() ? "invalid settings section" : settings.Error(), reader.Offset()), {}};

    const auto validation = Validate(document.settings);
    if (!validation)
        return {Failure(BinaryError::InvalidFormat, validation.message, reader.Offset()), {}};

    BufferReader textures(*textureBytes);
    bool hasTextures = textures.ReadString(document.baseTextureAssetId);
    for (auto& texture : document.splatTextureAssetIds)
        hasTextures = hasTextures && textures.ReadString(texture);

    const auto texelCount = static_cast<std::uint64_t>(document.settings.width) * document.settings.height;
    BufferReader heights(*heightBytes);
    const bool hasHeights = heights.ReadVector(document.worldHeights, texelCount);
    BufferReader splat(*splatBytes);
    const bool hasSplat = splat.ReadVector(document.splatRgba, texelCount * 4u);

    BufferReader objects(*objectBytes);
    std::uint32_t count = 0;
    bool hasObjects = objects.Read(count) && count <= MaxObjects;
    if (hasObjects)
    {
        document.objects.resize(count);
        for (auto& object : document.objects)
        {
            hasObjects = objects.ReadString(object.assetId) &&
                objects.Read(object.transform.position) &&
                objects.Read(object.transform.rotationRadians) &&
                objects.Read(object.transform.scale);
            if (!hasObjects) break;
        }
    }

    if (version >= 3u)
    {
        BufferReader animations(*animationBytes);
        std::uint32_t animationCount = 0;
        bool hasAnimations = animations.Read(animationCount) && animationCount == count;
        if (hasAnimations)
        {
            for (auto& object : document.objects)
                hasAnimations = animations.ReadString(object.animationClip) &&
                    object.animationClip.size() <= 128u && hasAnimations;
        }
        if (!hasAnimations || !animations.Error().empty())
            return {Failure(BinaryError::InvalidFormat,
                            animations.Error().empty() ? "invalid object animation section" : animations.Error(),
                            reader.Offset()), {}};
    }

    const std::string sectionError = !textures.Error().empty() ? textures.Error() :
        !heights.Error().empty() ? heights.Error() : !splat.Error().empty() ? splat.Error() : objects.Error();
    if (!sectionError.empty())
        return {Failure(BinaryError::InvalidFormat, sectionError, reader.Offset()), {}};

    if (!(hasSettings && hasTextures && hasHeights && hasSplat && hasObjects))
        return {Failure(BinaryError::InvalidFormat, "DXMP is missing a required section", reader.Offset()), {}};
    if (!HasValidPayload(document))
        return {Failure(BinaryError::InvalidFormat, "DXMP contains non-finite or invalid payload data", reader.Offset()), {}};
    return {{}, std::move(document)};
}

bool WriteSection(BinaryWriter& writer, std::uint32_t id, const BufferWriter& section)
{
    const auto size = static_cast<std::uint64_t>(section.data.size());
    return writer.Write(id) && writer.Write(size) &&
           writer.WriteBytes(section.data.data(), size);
}

BinaryWriteResult WriteV3(const std::filesystem::path& path, const MapDocument& document)
{
    BinaryWriter writer(path);
    if (!writer.IsOpen())
        return writer.Result();

    BufferWriter settings;
    settings.Write(document.settings.width);
    settings.Write(document.settings.height);
    settings.Write(document.settings.treeDepth);
    settings.Write(document.settings.cellDistance);
    settings.Write(document.settings.importHeightScale);

    BufferWriter textures;
    textures.WriteString(document.baseTextureAssetId);
    for (const auto& texture : document.splatTextureAssetIds)
        textures.WriteString(texture);

    BufferWriter heights;
    heights.WriteVector(document.worldHeights);

    BufferWriter splat;
    splat.WriteVector(document.splatRgba);

    BufferWriter objects;
    objects.Write(static_cast<std::uint32_t>(document.objects.size()));
    for (const auto& object : document.objects)
    {
        objects.WriteString(object.assetId);
        objects.Write(object.transform.position);
        objects.Write(object.transform.rotationRadians);
        objects.Write(object.transform.scale);
    }

    BufferWriter animations;
    animations.Write(static_cast<std::uint32_t>(document.objects.size()));
    for (const auto& object : document.objects)
        animations.WriteString(object.animationClip);

    constexpr std::uint32_t sectionCount = 6;
    if (!writer.Write(Magic) || !writer.Write(MapDocument::CurrentVersion) ||
        !writer.Write(EndianMarker) || !writer.Write(sectionCount) ||
        !WriteSection(writer, SettingsSection, settings) ||
        !WriteSection(writer, TexturesSection, textures) ||
        !WriteSection(writer, HeightsSection, heights) ||
        !WriteSection(writer, SplatSection, splat) ||
        !WriteSection(writer, ObjectsSection, objects) ||
        !WriteSection(writer, ObjectAnimationsSection, animations) || !writer.Flush())
        return writer.Result();
    return {};
}
} // namespace

MapValidationResult Validate(const MapSettings& settings)
{
    if (settings.width != settings.height)
        return {false, "map width and height must match"};
    if (settings.width < 3 || settings.width > 8193)
        return {false, "map dimension must be between 3 and 8193"};
    const auto cellCount = settings.width - 1u;
    if (!std::has_single_bit(cellCount))
        return {false, "map dimension must be (2^n)+1"};
    const auto maximumDepth = std::bit_width(cellCount) - 1u;
    if (settings.treeDepth > maximumDepth)
        return {false, "tree depth is outside the valid 0..n range"};
    if (!std::isfinite(settings.cellDistance) || settings.cellDistance <= 0.0f)
        return {false, "cell distance must be finite and positive"};
    if (!std::isfinite(settings.importHeightScale) || settings.importHeightScale <= 0.0f)
        return {false, "height scale must be finite and positive"};
    return {};
}

bool MapDocument::operator==(const MapDocument& other) const
{
    return settings == other.settings &&
           baseTextureAssetId == other.baseTextureAssetId &&
           splatTextureAssetIds == other.splatTextureAssetIds &&
           worldHeights == other.worldHeights &&
           splatRgba == other.splatRgba && objects == other.objects;
}

MapLoadResult MapDocument::Load(const std::filesystem::path& path)
{
    BinaryReader reader(path);
    if (!reader.IsOpen())
        return {reader.Result(), {}};

    std::uint32_t magic = 0;
    if (!reader.Read(magic))
        return {reader.Result(), {}};
    if (magic != Magic)
        return LoadV1(path);
    return LoadV2(reader);
}

MapSaveResult MapDocument::Save(const std::filesystem::path& path) const
{
    const auto validation = Validate(settings);
    if (!validation)
        return {Failure(BinaryError::InvalidFormat, validation.message)};

    const auto texelCount = static_cast<std::uint64_t>(settings.width) * settings.height;
    if (worldHeights.size() != texelCount || splatRgba.size() != texelCount * 4u ||
        objects.size() > MaxObjects)
        return {Failure(BinaryError::InvalidLength, "map array size does not match map dimensions")};
    if (!HasValidPayload(*this))
        return {Failure(BinaryError::InvalidFormat, "map contains non-finite or invalid payload data")};

    auto temporary = path;
    temporary += L".tmp";
    std::error_code error;
    std::filesystem::remove(temporary, error);
    error.clear();

    auto writeResult = WriteV3(temporary, *this);
    if (!writeResult)
    {
        std::filesystem::remove(temporary, error);
        return {writeResult};
    }

    const auto verification = Load(temporary);
    if (!verification || verification.document.migratedFromV1 || !(verification.document == *this))
    {
        std::filesystem::remove(temporary, error);
        return {Failure(BinaryError::VerificationFailed, "temporary DXMP verification failed")};
    }

    const auto destination = path.wstring();
    const auto source = temporary.wstring();
    BOOL replaced = FALSE;
    if (std::filesystem::exists(path, error) && !error)
    {
        replaced = ::ReplaceFileW(destination.c_str(), source.c_str(), nullptr,
                                  REPLACEFILE_WRITE_THROUGH, nullptr, nullptr);
        if (!replaced)
            replaced = ::MoveFileExW(source.c_str(), destination.c_str(),
                                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    }
    else
    {
        replaced = ::MoveFileExW(source.c_str(), destination.c_str(), MOVEFILE_WRITE_THROUGH);
    }

    if (!replaced)
    {
        const auto win32Error = ::GetLastError();
        std::filesystem::remove(temporary, error);
        return {Failure(BinaryError::ReplaceFailed,
                        "atomic file replacement failed with Win32 error " + std::to_string(win32Error))};
    }
    return {};
}
} // namespace dx
