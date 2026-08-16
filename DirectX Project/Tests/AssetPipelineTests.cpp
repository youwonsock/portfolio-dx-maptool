#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "AssetPipeline/AssetPipeline.h"

#include <algorithm>
#include <chrono>
#include <filesystem>

namespace
{
std::filesystem::path RepositoryRoot()
{
    return std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
}

std::filesystem::path UniqueOutput()
{
    const auto stamp = std::chrono::high_resolution_clock::now().time_since_epoch().count();
    const auto path = std::filesystem::temp_directory_path() / ("DXAssetPipelineTests-" + std::to_string(stamp));
    std::filesystem::create_directories(path);
    return path;
}
}

TEST_CASE("Blender static fixtures preserve meters, UVs, normals, tangents, and winding")
{
    const auto root = RepositoryRoot();
    const auto fixtures = root / "Assets/Blender/Fixtures";
    const auto output = UniqueOutput();

    dx::assets::AssetPipeline pipeline;
    const auto result = pipeline.Import({"TEST_AxisStatic", fixtures / "TEST_AxisStatic.fbx", {}, output, {}});
    INFO(result.message);
    for (const auto& diagnostic : result.diagnostics) INFO(diagnostic);
    REQUIRE(result);

    const std::array<float, 3> dimensions{
        result.summary.boundsMax[0] - result.summary.boundsMin[0],
        result.summary.boundsMax[1] - result.summary.boundsMin[1],
        result.summary.boundsMax[2] - result.summary.boundsMin[2]};
    REQUIRE(dimensions[0] == Catch::Approx(1.0f).margin(1e-4f));
    REQUIRE(dimensions[1] == Catch::Approx(3.0f).margin(1e-4f));
    REQUIRE(dimensions[2] == Catch::Approx(2.0f).margin(1e-4f));
    REQUIRE(result.summary.boundsMin[0] == Catch::Approx(0.0f).margin(1e-4f));
    REQUIRE(result.summary.boundsMin[1] == Catch::Approx(0.0f).margin(1e-4f));
    REQUIRE(result.summary.boundsMin[2] == Catch::Approx(0.0f).margin(1e-4f));
    REQUIRE(result.summary.boundsMax[0] == Catch::Approx(1.0f).margin(1e-4f));
    REQUIRE(result.summary.boundsMax[1] == Catch::Approx(3.0f).margin(1e-4f));
    REQUIRE(result.summary.boundsMax[2] == Catch::Approx(2.0f).margin(1e-4f));
    REQUIRE(result.summary.uvMin[0] >= -1e-5f);
    REQUIRE(result.summary.uvMax[0] <= 1.0f + 1e-5f);
    REQUIRE(result.summary.minimumNormalLength == Catch::Approx(1.0f).margin(1e-4f));
    REQUIRE(result.summary.minimumTangentLength > 0.99f);
    REQUIRE(result.summary.minimumWindingDot > 0.0f);

    const auto target = output / "Models/TEST_AxisStatic";
    REQUIRE(std::filesystem::exists(target / "TEST_AxisStatic.mesh"));
    REQUIRE(std::filesystem::exists(target / "TEST_AxisStatic.asset.xml"));
    std::error_code error;
    std::filesystem::remove_all(output, error);
}

TEST_CASE("Blender material fixture carries directional texture references")
{
    const auto root = RepositoryRoot();
    const auto fixtures = root / "Assets/Blender/Fixtures";
    const auto output = UniqueOutput();
    dx::assets::AssetPipeline pipeline;
    const auto result = pipeline.Import({"TEST_Material", fixtures / "TEST_Material.fbx", {}, output, {}});
    INFO(result.message);
    REQUIRE(result);
    const auto target = output / "Models/TEST_Material";
    REQUIRE(std::filesystem::exists(target / "0_TEST_Material_Albedo.png"));
    REQUIRE(std::filesystem::exists(target / "0_TEST_Material_Normal.png"));
    REQUIRE(std::filesystem::exists(target / "0_TEST_Material_Specular.png"));
    std::error_code error;
    std::filesystem::remove_all(output, error);
}

TEST_CASE("Blender skeleton fixture preserves hierarchy, four-weight limit, and baked clips")
{
    const auto root = RepositoryRoot();
    const auto fixtures = root / "Assets/Blender/Fixtures";
    const auto output = UniqueOutput();
    dx::assets::AssetPipeline pipeline;
    dx::assets::AssetImportRequest request;
    request.assetId = "TEST_Skeleton";
    request.meshFile = fixtures / "TEST_Skeleton_Mesh.fbx";
    request.clips = {{"Idle", fixtures / "TEST_Skeleton_Idle.fbx"},
                     {"Walk", fixtures / "TEST_Skeleton_Walk.fbx"}};
    request.outputRoot = output;
    const auto result = pipeline.Import(request);
    INFO(result.message);
    for (const auto& diagnostic : result.diagnostics) INFO(diagnostic);
    REQUIRE(result);
    REQUIRE(result.summary.maximumInfluences == 2);
    const std::array<float, 3> runtimeDimensions{
        result.summary.boundsMax[0] - result.summary.boundsMin[0],
        result.summary.boundsMax[1] - result.summary.boundsMin[1],
        result.summary.boundsMax[2] - result.summary.boundsMin[2]};
    REQUIRE(runtimeDimensions[0] == Catch::Approx(0.5f).margin(1e-4f));
    REQUIRE(runtimeDimensions[1] == Catch::Approx(2.0f).margin(1e-4f));
    REQUIRE(runtimeDimensions[2] == Catch::Approx(0.5f).margin(1e-4f));

    const auto rootBone = std::find(result.summary.boneNames.begin(), result.summary.boneNames.end(), "Root");
    const auto tipBone = std::find(result.summary.boneNames.begin(), result.summary.boneNames.end(), "Tip");
    REQUIRE(rootBone != result.summary.boneNames.end());
    REQUIRE(tipBone != result.summary.boneNames.end());
    const auto rootIndex = static_cast<std::size_t>(rootBone - result.summary.boneNames.begin());
    const auto tipIndex = static_cast<std::size_t>(tipBone - result.summary.boneNames.begin());
    REQUIRE(result.summary.boneParents[tipIndex] == static_cast<std::int32_t>(rootIndex));

    REQUIRE(result.summary.clips.size() == 2);
    REQUIRE(result.summary.clips[0].name == "Idle");
    REQUIRE(result.summary.clips[0].frameRate == Catch::Approx(30.0f));
    REQUIRE(result.summary.clips[0].frameCount == 60);
    REQUIRE(result.summary.clips[1].name == "Walk");
    REQUIRE(result.summary.clips[1].frameCount == 30);
    std::error_code error;
    std::filesystem::remove_all(output, error);
}

TEST_CASE("skinned mesh without supplied clips never takes static hierarchy optimization")
{
    const auto root = RepositoryRoot();
    const auto fixtures = root / "Assets/Blender/Fixtures";
    const auto output = UniqueOutput();

    dx::assets::AssetPipeline pipeline;
    const auto result = pipeline.Import(
        {"TEST_SkeletonNoClips", fixtures / "TEST_Skeleton_Mesh.fbx", {}, output, {}});
    INFO(result.message);
    REQUIRE(result);

    const auto rootBone = std::find(result.summary.boneNames.begin(), result.summary.boneNames.end(), "Root");
    const auto tipBone = std::find(result.summary.boneNames.begin(), result.summary.boneNames.end(), "Tip");
    REQUIRE(rootBone != result.summary.boneNames.end());
    REQUIRE(tipBone != result.summary.boneNames.end());
    const auto rootIndex = static_cast<std::size_t>(rootBone - result.summary.boneNames.begin());
    const auto tipIndex = static_cast<std::size_t>(tipBone - result.summary.boneNames.begin());
    REQUIRE(result.summary.boneParents[tipIndex] == static_cast<std::int32_t>(rootIndex));
    REQUIRE(result.summary.clips.empty());

    std::error_code error;
    std::filesystem::remove_all(output, error);
}

TEST_CASE("additional Blender static test asset preserves node transforms and two materials")
{
    const auto root = RepositoryRoot();
    const auto source = root / "Assets/Blender/TestData";
    const auto output = UniqueOutput();

    dx::assets::AssetPipeline pipeline;
    const auto result = pipeline.Import(
        {"TEST_StaticMaterials_01", source / "TEST_StaticMaterials_01.fbx", {}, output, {}});
    INFO(result.message);
    for (const auto& diagnostic : result.diagnostics) INFO(diagnostic);
    REQUIRE(result);
    REQUIRE(result.summary.meshCount == 4);
    REQUIRE(result.summary.triangleCount == 112);
    REQUIRE(result.summary.maximumInfluences == 0);
    REQUIRE(result.summary.minimumNormalLength == Catch::Approx(1.0f).margin(1e-4f));
    REQUIRE(result.summary.minimumTangentLength > 0.99f);
    REQUIRE(result.summary.minimumWindingDot > 0.0f);

    const auto target = output / "Models/TEST_StaticMaterials_01";
    REQUIRE(std::filesystem::exists(target / "TEST_StaticMaterials_01.mesh"));
    REQUIRE(std::filesystem::exists(target / "TEST_StaticMaterials_01.materials.xml"));
    REQUIRE(std::filesystem::exists(target / "0_TEX_TEST_NonSquare_256x128.png"));
    REQUIRE(std::filesystem::exists(target / "1_TEX_TEST_UVGrid_512.png"));
    REQUIRE(std::filesystem::exists(target / "0_TEX_TEST_NormalRG_256x128.png"));
    REQUIRE(std::filesystem::exists(target / "1_TEX_TEST_NormalRG_256x128.png"));

    std::error_code error;
    std::filesystem::remove_all(output, error);
}

TEST_CASE("additional four-bone Blender rig preserves four weights and three clips")
{
    const auto root = RepositoryRoot();
    const auto source = root / "Assets/Blender/TestData";
    const auto output = UniqueOutput();
    dx::assets::AssetImportRequest request;
    request.assetId = "TEST_AnimRig4_01";
    request.meshFile = source / "TEST_AnimRig4_01_Mesh.fbx";
    request.clips = {
        {"Idle", source / "TEST_AnimRig4_01_Idle.fbx"},
        {"Bend", source / "TEST_AnimRig4_01_Bend.fbx"},
        {"RootMotion", source / "TEST_AnimRig4_01_RootMotion.fbx"},
    };
    request.outputRoot = output;

    dx::assets::AssetPipeline pipeline;
    const auto result = pipeline.Import(request);
    INFO(result.message);
    for (const auto& diagnostic : result.diagnostics) INFO(diagnostic);
    REQUIRE(result);
    REQUIRE(result.summary.meshCount == 1);
    REQUIRE(result.summary.triangleCount == 36);
    REQUIRE(result.summary.maximumInfluences == 4);

    const std::array expectedNames{"Root", "MidA", "MidB", "Tip"};
    std::int32_t previousIndex = -1;
    for (const char* name : expectedNames)
    {
        const auto found = std::find(result.summary.boneNames.begin(), result.summary.boneNames.end(), name);
        REQUIRE(found != result.summary.boneNames.end());
        const auto index = static_cast<std::size_t>(found - result.summary.boneNames.begin());
        if (previousIndex >= 0)
            REQUIRE(result.summary.boneParents[index] == previousIndex);
        previousIndex = static_cast<std::int32_t>(index);
    }

    REQUIRE(result.summary.clips.size() == 3);
    REQUIRE(result.summary.clips[0].name == "Idle");
    REQUIRE(result.summary.clips[0].frameCount == 60);
    REQUIRE(result.summary.clips[1].name == "Bend");
    REQUIRE(result.summary.clips[1].frameCount == 45);
    REQUIRE(result.summary.clips[2].name == "RootMotion");
    REQUIRE(result.summary.clips[2].frameCount == 30);
    for (const auto& clip : result.summary.clips)
        REQUIRE(clip.frameRate == Catch::Approx(30.0f));

    const auto target = output / "Models/TEST_AnimRig4_01";
    REQUIRE(std::filesystem::exists(target / "TEST_AnimRig4_01.mesh"));
    REQUIRE(std::filesystem::exists(target / "TEST_AnimRig4_01_Idle.anim"));
    REQUIRE(std::filesystem::exists(target / "TEST_AnimRig4_01_Bend.anim"));
    REQUIRE(std::filesystem::exists(target / "TEST_AnimRig4_01_RootMotion.anim"));

    std::error_code error;
    std::filesystem::remove_all(output, error);
}
