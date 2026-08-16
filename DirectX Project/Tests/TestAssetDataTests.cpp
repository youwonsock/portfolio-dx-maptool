#include <catch2/catch_test_macros.hpp>

#include <DirectXTex.h>

#include <array>
#include <filesystem>

namespace
{
std::filesystem::path RepositoryRoot()
{
    return std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
}

struct TextureExpectation
{
    const wchar_t* filename;
    std::size_t width;
    std::size_t height;
    DXGI_FORMAT format;
};
}

TEST_CASE("runtime test textures have expected dimensions and block compression")
{
    const auto textureRoot = RepositoryRoot() / "Res/Textures/Test";
    const std::array expectations{
        TextureExpectation{L"TEX_TEST_UVGrid_512.dds", 512, 512, DXGI_FORMAT_BC7_UNORM_SRGB},
        TextureExpectation{L"TEX_TEST_NonSquare_256x128.dds", 256, 128, DXGI_FORMAT_BC7_UNORM_SRGB},
        TextureExpectation{L"TEX_TEST_NormalRG_256x128.dds", 256, 128, DXGI_FORMAT_BC5_UNORM},
        TextureExpectation{L"TEX_TEST_SpecularRamp_256x128.dds", 256, 128, DXGI_FORMAT_BC4_UNORM},
    };

    for (const auto& expectation : expectations)
    {
        DirectX::TexMetadata metadata;
        const auto path = textureRoot / expectation.filename;
        INFO(path.string());
        REQUIRE(SUCCEEDED(DirectX::GetMetadataFromDDSFile(path.c_str(), DirectX::DDS_FLAGS_NONE, metadata)));
        REQUIRE(metadata.width == expectation.width);
        REQUIRE(metadata.height == expectation.height);
        REQUIRE(metadata.format == expectation.format);
        REQUIRE(metadata.mipLevels > 1);
        REQUIRE(metadata.dimension == DirectX::TEX_DIMENSION_TEXTURE2D);
    }
}
