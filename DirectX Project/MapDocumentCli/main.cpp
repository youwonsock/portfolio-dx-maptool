#include "DXCore/MapDocument.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string>

namespace
{
constexpr float Pi = 3.14159265358979323846f;

float HeightAt(float x, float z)
{
    const float rolling = std::sin(x * 0.075f) * 2.1f + std::cos(z * 0.063f) * 1.7f;
    const float centralHill = 8.5f * std::exp(-(x * x + z * z) / 1150.0f);
    const float northRidge = 5.0f * std::exp(-((x + 28.0f) * (x + 28.0f) +
        (z - 22.0f) * (z - 22.0f)) / 330.0f);
    return 1.5f + rolling + centralHill + northRidge;
}

float ShowcaseHeightAt(float x, float z)
{
    const float rolling = std::sin(x * 0.10f) * 1.4f + std::cos(z * 0.085f) * 1.1f;
    const float centerMound = 10.0f * std::exp(-(x * x + z * z) / 720.0f);
    const float diagonalRidge = 5.5f * std::exp(-std::pow(x + z * 0.42f - 13.0f, 2.0f) / 150.0f) *
        std::exp(-std::pow(z - 10.0f, 2.0f) / 1800.0f);
    const float westBasin = -2.8f * std::exp(-((x + 34.0f) * (x + 34.0f) +
        (z + 12.0f) * (z + 12.0f)) / 260.0f);
    return 2.0f + rolling + centerMound + diagonalRidge + westBasin;
}

std::uint8_t ByteWeight(float value)
{
    return static_cast<std::uint8_t>(std::clamp(std::lround(value * 255.0f), 0l, 255l));
}

dx::MapObjectRecord Object(std::string assetId, float x, float z,
                           float yaw = 0.0f, float scale = 1.0f)
{
    dx::MapObjectRecord record;
    record.assetId = std::move(assetId);
    record.transform.position = {x, HeightAt(x, z), z};
    record.transform.rotationRadians = {0.0f, yaw, 0.0f};
    record.transform.scale = {scale, scale, scale};
    return record;
}

dx::MapObjectRecord FlatObject(std::string assetId, float x, float z,
                               float yaw = 0.0f, float scale = 1.0f)
{
    auto record = Object(std::move(assetId), x, z, yaw, scale);
    record.transform.position.y = 0.0f;
    return record;
}

dx::MapObjectRecord ShowcaseObject(std::string assetId, float x, float z,
                                   float yaw = 0.0f, float scale = 1.0f)
{
    dx::MapObjectRecord record;
    record.assetId = std::move(assetId);
    record.transform.position = {x, ShowcaseHeightAt(x, z), z};
    record.transform.rotationRadians = {0.0f, yaw, 0.0f};
    record.transform.scale = {scale, scale, scale};
    return record;
}

dx::MapDocument CreateFantasyDemo()
{
    dx::MapDocument document;
    document.settings = {129, 129, 5, 1.0f, 12.0f};
    document.baseTextureAssetId = "TEX_Terrain_Grass";
    document.splatTextureAssetIds = {
        "TEX_Splat_Red", "TEX_Splat_Green", "TEX_Splat_Blue", "TEX_Splat_White"};

    const std::size_t pixelCount = static_cast<std::size_t>(document.settings.width) *
        document.settings.height;
    document.worldHeights.resize(pixelCount);
    document.splatRgba.resize(pixelCount * 4u);
    const float halfWidth = static_cast<float>(document.settings.width - 1u) * 0.5f;
    const float halfHeight = static_cast<float>(document.settings.height - 1u) * 0.5f;
    for (std::uint32_t row = 0; row < document.settings.height; ++row)
    {
        for (std::uint32_t column = 0; column < document.settings.width; ++column)
        {
            const float x = (static_cast<float>(column) - halfWidth) * document.settings.cellDistance;
            const float z = -(static_cast<float>(row) - halfHeight) * document.settings.cellDistance;
            const float height = HeightAt(x, z);
            const std::size_t index = static_cast<std::size_t>(row) * document.settings.width + column;
            document.worldHeights[index] = height;

            const float nextX = HeightAt(x + document.settings.cellDistance, z);
            const float nextZ = HeightAt(x, z + document.settings.cellDistance);
            const float slope = std::clamp(std::hypot(nextX - height, nextZ - height) * 0.75f, 0.0f, 1.0f);
            const float rock = std::clamp((height - 7.0f) / 8.0f + slope * 0.55f, 0.0f, 0.72f);
            const float moss = std::clamp(0.22f + (1.0f - slope) * 0.28f, 0.0f, 0.55f);
            const float soil = std::clamp(0.08f + slope * 0.22f, 0.0f, 0.35f);
            const float snow = std::clamp((height - 12.0f) / 5.0f, 0.0f, 0.38f);
            document.splatRgba[index * 4u + 0u] = ByteWeight(soil);
            document.splatRgba[index * 4u + 1u] = ByteWeight(moss);
            document.splatRgba[index * 4u + 2u] = ByteWeight(rock);
            document.splatRgba[index * 4u + 3u] = ByteWeight(snow);
        }
    }

    document.objects.push_back(Object("SM_WatchTower_01", 0.0f, 0.0f, Pi * 0.25f, 1.35f));
    for (int index = 0; index < 28; ++index)
    {
        const float angle = Pi * 2.0f * static_cast<float>(index) / 28.0f;
        const float radius = 31.0f + static_cast<float>((index * 7) % 11);
        document.objects.push_back(Object("SM_Pine_01", std::cos(angle) * radius,
            std::sin(angle) * radius, -angle, 0.78f + static_cast<float>(index % 5) * 0.07f));
    }
    for (int index = 0; index < 14; ++index)
    {
        const float x = -42.0f + static_cast<float>((index * 17) % 79);
        const float z = -36.0f + static_cast<float>((index * 29) % 71);
        document.objects.push_back(Object("SM_Rock_01", x, z, index * 0.41f,
            0.65f + static_cast<float>(index % 4) * 0.16f));
    }
    for (int index = 0; index < 8; ++index)
    {
        const float angle = Pi * 2.0f * static_cast<float>(index) / 8.0f;
        document.objects.push_back(Object("SK_StoneGolem_01", std::cos(angle) * 15.0f,
            std::sin(angle) * 15.0f, Pi - angle, 1.05f));
    }
    return document;
}

dx::MapDocument CreateTestAssetsDocument()
{
    dx::MapDocument document;
    document.settings = {65, 65, 5, 1.0f, 1.0f};
    document.baseTextureAssetId = "TEX_TEST_UVGrid_512";
    document.splatTextureAssetIds = {
        "TEX_TEST_NonSquare_256x128", "TEX_Splat_Green", "TEX_Splat_Blue", "TEX_Splat_White"};

    const std::size_t pixelCount = static_cast<std::size_t>(document.settings.width) *
        document.settings.height;
    document.worldHeights.assign(pixelCount, 0.0f);
    document.splatRgba.assign(pixelCount * 4u, 0u);
    for (std::uint32_t row = 0; row < document.settings.height; ++row)
    {
        for (std::uint32_t column = 0; column < document.settings.width; ++column)
        {
            const auto index = static_cast<std::size_t>(row) * document.settings.width + column;
            const float x = static_cast<float>(column) / static_cast<float>(document.settings.width - 1u);
            const float y = static_cast<float>(row) / static_cast<float>(document.settings.height - 1u);
            document.splatRgba[index * 4u] = ByteWeight(x * 0.45f);
            document.splatRgba[index * 4u + 1u] = ByteWeight(y * 0.25f);
        }
    }

    document.objects.push_back(FlatObject("TEST_StaticMaterials_01", -8.0f, 0.0f, 0.25f, 2.0f));
    document.objects.push_back(FlatObject("TEST_StaticMaterials_01", 8.0f, 4.0f, -0.55f, 1.4f));
    document.objects.push_back(FlatObject("TEST_AnimRig4_01", -3.0f, 7.0f, 0.0f, 2.0f));
    document.objects.push_back(FlatObject("TEST_AnimRig4_01", 4.0f, 8.0f, Pi, 1.65f));
    return document;
}

dx::MapDocument CreatePortfolioShowcase()
{
    dx::MapDocument document;
    document.settings = {129, 129, 4, 1.0f, 1.0f};
    document.baseTextureAssetId = "TEX_TEST_UVGrid_512";
    document.splatTextureAssetIds = {
        "TEX_TEST_NonSquare_256x128", "TEX_Splat_Green", "TEX_Splat_Blue", "TEX_Splat_White"};

    const std::size_t pixelCount = static_cast<std::size_t>(document.settings.width) *
        document.settings.height;
    document.worldHeights.resize(pixelCount);
    document.splatRgba.resize(pixelCount * 4u);
    const float halfWidth = static_cast<float>(document.settings.width - 1u) * 0.5f;
    const float halfHeight = static_cast<float>(document.settings.height - 1u) * 0.5f;
    for (std::uint32_t row = 0; row < document.settings.height; ++row)
    {
        for (std::uint32_t column = 0; column < document.settings.width; ++column)
        {
            const float x = static_cast<float>(column) - halfWidth;
            const float z = -(static_cast<float>(row) - halfHeight);
            const float height = ShowcaseHeightAt(x, z);
            const std::size_t index = static_cast<std::size_t>(row) * document.settings.width + column;
            document.worldHeights[index] = height;

            const float redBrush = 0.82f * std::exp(-((x + 29.0f) * (x + 29.0f) +
                (z + 10.0f) * (z + 10.0f)) / 240.0f);
            const float greenBrush = 0.72f * std::exp(-((x - 27.0f) * (x - 27.0f) +
                (z + 8.0f) * (z + 8.0f)) / 300.0f);
            const float bluePath = 0.58f * std::exp(-std::pow(x - z * 0.30f, 2.0f) / 95.0f);
            const float whitePeak = std::clamp((height - 9.0f) / 7.0f, 0.0f, 0.62f);
            document.splatRgba[index * 4u + 0u] = ByteWeight(redBrush);
            document.splatRgba[index * 4u + 1u] = ByteWeight(greenBrush);
            document.splatRgba[index * 4u + 2u] = ByteWeight(bluePath);
            document.splatRgba[index * 4u + 3u] = ByteWeight(whitePeak);
        }
    }

    for (int index = 0; index < 5; ++index)
    {
        const float x = -28.0f + static_cast<float>(index) * 14.0f;
        document.objects.push_back(ShowcaseObject("TEST_StaticMaterials_01", x, -13.0f,
            -0.45f + static_cast<float>(index) * 0.22f, 2.6f));
    }

    for (int row = 0; row < 4; ++row)
    {
        for (int column = 0; column < 6; ++column)
        {
            const float x = -27.5f + static_cast<float>(column) * 11.0f;
            const float z = 3.0f + static_cast<float>(row) * 11.0f;
            const float yaw = (column % 2 == 0 ? 0.10f : -0.10f) + row * 0.08f;
            document.objects.push_back(ShowcaseObject("TEST_AnimRig4_01", x, z, yaw,
                2.65f + static_cast<float>((row + column) % 3) * 0.18f));
        }
    }

    for (int index = 0; index < 10; ++index)
    {
        const float angle = Pi * 2.0f * static_cast<float>(index) / 10.0f;
        document.objects.push_back(ShowcaseObject("TEST_StaticMaterials_01",
            std::cos(angle) * 50.0f, 12.0f + std::sin(angle) * 44.0f,
            Pi - angle, 1.7f));
    }
    return document;
}

dx::MapDocument CreateCinematicShowcase()
{
    dx::MapDocument document;
    // 16x16 leaves are dense enough to make culling/LOD transitions obvious
    // while keeping the live diagnostic OBB overlay responsive.
    document.settings = {129, 129, 4, 1.0f, 1.0f};
    document.baseTextureAssetId = "TEX_HQ_GrassRock";
    document.splatTextureAssetIds = {
        "TEX_HQ_ForestSoil", "TEX_HQ_GrassRock", "TEX_HQ_CliffRock", "TEX_HQ_Snow"};

    const std::size_t pixelCount = static_cast<std::size_t>(document.settings.width) *
        document.settings.height;
    document.worldHeights.resize(pixelCount);
    document.splatRgba.resize(pixelCount * 4u);
    const float halfWidth = static_cast<float>(document.settings.width - 1u) * 0.5f;
    const float halfHeight = static_cast<float>(document.settings.height - 1u) * 0.5f;
    for (std::uint32_t row = 0; row < document.settings.height; ++row)
    {
        for (std::uint32_t column = 0; column < document.settings.width; ++column)
        {
            const float x = static_cast<float>(column) - halfWidth;
            const float z = -(static_cast<float>(row) - halfHeight);
            const float height = ShowcaseHeightAt(x, z);
            const std::size_t index = static_cast<std::size_t>(row) * document.settings.width + column;
            document.worldHeights[index] = height;

            const float soil = 0.76f * std::exp(-((x + 24.0f) * (x + 24.0f) +
                (z + 16.0f) * (z + 16.0f)) / 360.0f);
            const float moss = 0.54f * std::exp(-std::pow(x - z * 0.22f, 2.0f) / 145.0f);
            const float cliff = std::clamp((height - 7.0f) / 8.0f, 0.0f, 0.72f);
            const float snow = std::clamp((height - 11.0f) / 5.0f, 0.0f, 0.62f);
            document.splatRgba[index * 4u + 0u] = ByteWeight(soil);
            document.splatRgba[index * 4u + 1u] = ByteWeight(moss);
            document.splatRgba[index * 4u + 2u] = ByteWeight(cliff);
            document.splatRgba[index * 4u + 3u] = ByteWeight(snow);
        }
    }

    document.objects.push_back(ShowcaseObject("SM_WatchTower_01", 0.0f, 7.0f, Pi * 0.12f, 0.82f));
    document.objects.push_back(ShowcaseObject("SM_WatchTower_01", -43.0f, 37.0f, Pi * 0.66f, 0.58f));
    for (int index = 0; index < 40; ++index)
    {
        const float angle = Pi * 2.0f * static_cast<float>(index) / 40.0f;
        const float radius = 41.0f + static_cast<float>((index * 13) % 15);
        document.objects.push_back(ShowcaseObject("SM_Pine_01", std::cos(angle) * radius,
            std::sin(angle) * radius + 6.0f, -angle,
            0.58f + static_cast<float>(index % 6) * 0.055f));
    }
    for (int index = 0; index < 20; ++index)
    {
        const float x = -48.0f + static_cast<float>((index * 23) % 93);
        const float z = -38.0f + static_cast<float>((index * 31) % 79);
        document.objects.push_back(ShowcaseObject("SM_Rock_01", x, z, index * 0.37f,
            0.55f + static_cast<float>(index % 5) * 0.12f));
    }
    for (int row = 0; row < 4; ++row)
    {
        for (int column = 0; column < 8; ++column)
        {
            const float x = -24.5f + static_cast<float>(column) * 7.0f;
            const float z = -22.0f + static_cast<float>(row) * 7.0f;
            const float yaw = Pi + (column % 2 == 0 ? -0.08f : 0.08f);
            document.objects.push_back(ShowcaseObject("SK_StoneGolem_01", x, z, yaw,
                0.82f + static_cast<float>((row + column) % 3) * 0.035f));
        }
    }
    return document;
}

int SaveDocument(const dx::MapDocument& document, const std::filesystem::path& output)
{
    const auto validation = dx::Validate(document.settings);
    if (!validation)
    {
        std::cerr << "invalid demo settings: " << validation.message << '\n';
        return 2;
    }
    const auto save = document.Save(output);
    if (!save)
    {
        std::cerr << "save failed: " << save.status.message << '\n';
        return 3;
    }
    const auto reload = dx::MapDocument::Load(output);
    if (!reload || !(reload.document == document))
    {
        std::cerr << "post-save verification failed: " << reload.status.message << '\n';
        return 4;
    }
    std::cout << "{\"ok\":true,\"format\":\"DXMP v2\",\"width\":"
              << document.settings.width << ",\"height\":" << document.settings.height
              << ",\"objects\":" << document.objects.size() << "}\n";
    return 0;
}
} // namespace

int wmain(int argc, wchar_t** argv)
{
    if (argc == 4 && std::wstring_view(argv[2]) == L"--output")
    {
        if (std::wstring_view(argv[1]) == L"create-demo")
            return SaveDocument(CreateFantasyDemo(), argv[3]);
        if (std::wstring_view(argv[1]) == L"create-test-assets")
            return SaveDocument(CreateTestAssetsDocument(), argv[3]);
		if (std::wstring_view(argv[1]) == L"create-portfolio-showcase")
			return SaveDocument(CreatePortfolioShowcase(), argv[3]);
		if (std::wstring_view(argv[1]) == L"create-cinematic-showcase")
			return SaveDocument(CreateCinematicShowcase(), argv[3]);
    }
    std::wcerr << L"Usage: MapDocumentCli <create-demo|create-test-assets|create-portfolio-showcase|create-cinematic-showcase> "
		L"--output <map.dxmap>\n";
    return 1;
}
