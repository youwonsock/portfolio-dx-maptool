#include <catch2/catch_approx.hpp>
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include "DXCore/BinaryIO.h"
#include "DXCore/FixedStep.h"
#include "DXCore/MapDocument.h"
#include "DXCore/PickSelection.h"
#include "DXCore/Presentation.h"
#include "DXCore/TextureUpload.h"

#include <chrono>
#include <filesystem>
#include <limits>

namespace
{
class TemporaryDirectory
{
public:
    TemporaryDirectory()
    {
        const auto stamp = std::chrono::high_resolution_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() / ("DXMapToolTests-" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }

    ~TemporaryDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }

    std::filesystem::path path;
};

dx::MapDocument MakeDocument()
{
    dx::MapDocument document;
    document.settings = {5, 5, 2, 1.25f, 3.0f};
    document.baseTextureAssetId = "TEX_TerrainBase_01";
    document.splatTextureAssetIds = {"TEX_Grass", "TEX_Rock", "TEX_Dirt", "TEX_Snow"};
    document.worldHeights.resize(25);
    for (std::size_t i = 0; i < document.worldHeights.size(); ++i)
        document.worldHeights[i] = static_cast<float>(i) * 0.125f;
    document.splatRgba.resize(100);
    for (std::size_t i = 0; i < document.splatRgba.size(); ++i)
        document.splatRgba[i] = static_cast<std::uint8_t>(i);
    document.objects.push_back({"SM_WatchTower_01", {{1, 2, 3}, {0.1f, 0.2f, 0.3f}, {2, 2, 2}}});
    return document;
}
}

int main(int argc, char* argv[])
{
    return Catch::Session().run(argc, argv);
}

TEST_CASE("map settings require square 2^n plus one dimensions")
{
    REQUIRE(dx::Validate({129, 129, 7, 1.0f, 1.0f}));
    REQUIRE_FALSE(dx::Validate({129, 65, 2, 1.0f, 1.0f}));
    REQUIRE_FALSE(dx::Validate({128, 128, 2, 1.0f, 1.0f}));
    REQUIRE_FALSE(dx::Validate({129, 129, 8, 1.0f, 1.0f}));
    REQUIRE_FALSE(dx::Validate({129, 129, 2, 0.0f, 1.0f}));
    REQUIRE_FALSE(dx::Validate({129, 129, 2, 1.0f, -1.0f}));
}

TEST_CASE("binary reader rejects truncated and excessive strings")
{
    TemporaryDirectory temporary;
    const auto path = temporary.path / "invalid.bin";
    {
        dx::BinaryWriter writer(path);
        const std::uint32_t declaredLength = 4096;
        REQUIRE(writer.Write(declaredLength));
        REQUIRE(writer.Flush());
    }

    dx::BinaryReader reader(path);
    std::string value;
    REQUIRE_FALSE(reader.ReadString(value, 32));
    REQUIRE(reader.Result().error == dx::BinaryError::InvalidLength);
}

TEST_CASE("DXMP v2 round trip preserves authoritative map data")
{
    TemporaryDirectory temporary;
    const auto path = temporary.path / "roundtrip.dxmap";
    const auto source = MakeDocument();

    const auto save = source.Save(path);
    REQUIRE(save);
    REQUIRE(std::filesystem::exists(path));
    REQUIRE_FALSE(std::filesystem::exists(path.wstring() + L".tmp"));

    const auto load = dx::MapDocument::Load(path);
    REQUIRE(load);
    REQUIRE_FALSE(load.document.migratedFromV1);
    REQUIRE(load.document == source);
    REQUIRE(load.document.worldHeights.back() == Catch::Approx(3.0f).margin(1e-5f));
    REQUIRE(load.document.objects.front().transform == source.objects.front().transform);
    REQUIRE(load.document.splatRgba == source.splatRgba);
}

TEST_CASE("legacy v1 descriptor and scene migrate safely")
{
    TemporaryDirectory temporary;
    const auto mapPath = temporary.path / "legacy.mapData";
    const auto scenePath = temporary.path / "legacy.sceneData";
    const auto splatPath = temporary.path / "legacy.splattingData";

    {
        dx::BinaryWriter writer(scenePath);
        REQUIRE(writer.Write(std::uint32_t{1}));
        REQUIRE(writer.WriteString("Tower"));
        REQUIRE(writer.Write(std::uint32_t{1}));
        REQUIRE(writer.WriteString("Tower0"));
        REQUIRE(writer.Write(dx::Float3{1, 2, 3}));
        REQUIRE(writer.Write(dx::Float3{0, 90, 0}));
        REQUIRE(writer.Write(dx::Float3{1, 1, 1}));
        REQUIRE(writer.Flush());
    }
    {
        dx::BinaryWriter writer(splatPath);
        REQUIRE(writer.WriteString("TEX_1"));
        REQUIRE(writer.WriteString("TEX_2"));
        REQUIRE(writer.WriteString("TEX_3"));
        REQUIRE(writer.WriteString("TEX_4"));
        REQUIRE(writer.WriteString("alpha.png"));
        REQUIRE(writer.Flush());
    }
    {
        dx::BinaryWriter writer(mapPath);
        REQUIRE(writer.WriteString("TEX_Base"));
        REQUIRE(writer.WriteString(splatPath.string()));
        REQUIRE(writer.WriteString("flat.png"));
        REQUIRE(writer.WriteString(scenePath.string()));
        REQUIRE(writer.Write(2.0f));
        REQUIRE(writer.Write(std::uint32_t{5}));
        REQUIRE(writer.Write(std::uint32_t{5}));
        REQUIRE(writer.Write(std::int32_t{2}));
        REQUIRE(writer.Write(1.0f));
        REQUIRE(writer.Flush());
    }

    const auto load = dx::MapDocument::Load(mapPath);
    REQUIRE(load);
    REQUIRE(load.document.migratedFromV1);
    REQUIRE(load.document.worldHeights == std::vector<float>(25, 0.0f));
    REQUIRE(load.document.splatTextureAssetIds[3] == "TEX_4");
    REQUIRE(load.document.objects.size() == 1);
    REQUIRE(load.document.objects[0].assetId == "LEGACY_Tower");
    REQUIRE(load.document.objects[0].transform.rotationRadians.y == Catch::Approx(1.5707963f));

    const auto v2Path = temporary.path / "migrated.dxmap";
    REQUIRE(load.document.Save(v2Path));
    REQUIRE_FALSE(dx::MapDocument::Load(v2Path).document.migratedFromV1);
}

TEST_CASE("truncated DXMP is rejected without allocating from corrupt lengths")
{
    TemporaryDirectory temporary;
    const auto path = temporary.path / "truncated.dxmap";
    {
        dx::BinaryWriter writer(path);
        REQUIRE(writer.Write(std::uint32_t{0x504D5844}));
        REQUIRE(writer.Write(std::uint16_t{2}));
        REQUIRE(writer.Flush());
    }
    const auto load = dx::MapDocument::Load(path);
    REQUIRE_FALSE(load);
    REQUIRE(load.status.error == dx::BinaryError::UnexpectedEof);
}

TEST_CASE("DXMP rejects non-finite authoritative heights and invalid transforms")
{
    TemporaryDirectory temporary;
    auto document = MakeDocument();
    document.worldHeights[3] = (std::numeric_limits<float>::quiet_NaN)();
    auto save = document.Save(temporary.path / "nan-height.dxmap");
    REQUIRE_FALSE(save);
    REQUIRE(save.status.error == dx::BinaryError::InvalidFormat);

    document = MakeDocument();
    document.objects.front().transform.scale.x = 0.0f;
    save = document.Save(temporary.path / "zero-scale.dxmap");
    REQUIRE_FALSE(save);
    REQUIRE(save.status.error == dx::BinaryError::InvalidFormat);
}

TEST_CASE("fixed scheduler uses 60 Hz and caps catch-up at five steps")
{
    dx::FixedStepScheduler scheduler;
    std::uint32_t callbacks = 0;
    const auto first = scheduler.Advance(1.0 / 30.0, [&](double step) {
        REQUIRE(step == Catch::Approx(1.0 / 60.0));
        ++callbacks;
    });
    REQUIRE(first.steps == 2);
    REQUIRE_FALSE(first.droppedTime);

    const auto stalled = scheduler.Advance(0.25, [&](double) { ++callbacks; });
    REQUIRE(stalled.steps == 5);
    REQUIRE(stalled.droppedTime);
    REQUIRE(callbacks == 7);
}

TEST_CASE("picking selection reports no hit and chooses the nearest forward hit")
{
    const std::vector<float> noHits;
    REQUIRE_FALSE(dx::SelectNearestForwardHit(noHits, [](float distance) { return distance; }));

    const std::vector<float> distances{8.0f, -1.0f, 2.5f, 4.0f,
        (std::numeric_limits<float>::quiet_NaN)()};
    const auto nearest = dx::SelectNearestForwardHit(distances, [](float distance) { return distance; });
    REQUIRE(nearest);
    REQUIRE(*nearest == 2);
}

TEST_CASE("non-square texture uploads and VSync intervals are calculated independently")
{
    REQUIRE(dx::TextureByteCount(3, 5) == 60);
    REQUIRE(dx::TextureByteCount(7, 2) == 56);
    REQUIRE_FALSE(dx::TextureByteCount(0, 5));
    REQUIRE(dx::PresentSyncInterval(true) == 1);
    REQUIRE(dx::PresentSyncInterval(false) == 0);
}
