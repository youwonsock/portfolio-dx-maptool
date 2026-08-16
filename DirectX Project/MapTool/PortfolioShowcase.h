#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

enum class PortfolioShowcaseMode : std::uint8_t
{
	None = 0,
	QuadTreeFrustum,
	PickingHeightSplatting,
	Lod,
	AnimationInstancing,
	NormalEnvironment,
	DepthShadow,
	SaveLoad
};

// The interactive inspector intentionally keeps every README claim separate.
// Unlike PortfolioShowcaseMode, this is normal editor UI: a user selects a view,
// moves the camera or edits the terrain, and observes the live runtime state.
enum class PortfolioEvidenceView : std::uint8_t
{
	QuadTree = 0,
	FrustumCulling,
	HeightMap,
	TextureSplatting,
	Lod,
	Animation,
	GpuInstancing,
	NormalMapping,
	EnvironmentMapping,
	DepthMapShadow,
	SaveLoad,
	Count
};

inline const char* PortfolioEvidenceTitle(PortfolioEvidenceView view)
{
	switch (view)
	{
	case PortfolioEvidenceView::QuadTree: return "QuadTree spatial partition";
	case PortfolioEvidenceView::FrustumCulling: return "Frustum culling";
	case PortfolioEvidenceView::HeightMap: return "Mouse picking + HeightMap editing";
	case PortfolioEvidenceView::TextureSplatting: return "Texture splatting";
	case PortfolioEvidenceView::Lod: return "Distance LOD + edge stitching";
	case PortfolioEvidenceView::Animation: return "GPU skinning animation";
	case PortfolioEvidenceView::GpuInstancing: return "GPU instancing";
	case PortfolioEvidenceView::NormalMapping: return "Tangent-space normal mapping";
	case PortfolioEvidenceView::EnvironmentMapping: return "Environment mapping";
	case PortfolioEvidenceView::DepthMapShadow: return "Depth-map shadow";
	case PortfolioEvidenceView::SaveLoad: return "DXMP v2 save / load";
	default: return "DX_MapTool";
	}
}

inline std::optional<PortfolioShowcaseMode> ParsePortfolioShowcaseMode(std::wstring_view value)
{
	if (value == L"quadtree-frustum") return PortfolioShowcaseMode::QuadTreeFrustum;
	if (value == L"picking-heightmap-splatting") return PortfolioShowcaseMode::PickingHeightSplatting;
	if (value == L"lod") return PortfolioShowcaseMode::Lod;
	if (value == L"animation-instancing") return PortfolioShowcaseMode::AnimationInstancing;
	if (value == L"normal-environment") return PortfolioShowcaseMode::NormalEnvironment;
	if (value == L"depth-shadow") return PortfolioShowcaseMode::DepthShadow;
	if (value == L"save-load") return PortfolioShowcaseMode::SaveLoad;
	return std::nullopt;
}

inline const char* PortfolioShowcaseTitle(PortfolioShowcaseMode mode)
{
	switch (mode)
	{
	case PortfolioShowcaseMode::QuadTreeFrustum: return "QuadTree Spatial Partition + Frustum Culling";
	case PortfolioShowcaseMode::PickingHeightSplatting: return "Picking + HeightMap + Texture Splatting";
	case PortfolioShowcaseMode::Lod: return "Distance LOD + Neighbor Edge Stitching";
	case PortfolioShowcaseMode::AnimationInstancing: return "GPU Skinning Animation + Instancing";
	case PortfolioShowcaseMode::NormalEnvironment: return "Normal Mapping + Environment Mapping";
	case PortfolioShowcaseMode::DepthShadow: return "Depth-map Shadow";
	case PortfolioShowcaseMode::SaveLoad: return "DXMP v2 Save + Load";
	default: return "DX_MapTool";
	}
}
