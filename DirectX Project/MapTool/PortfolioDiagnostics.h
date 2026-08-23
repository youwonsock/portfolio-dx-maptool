#pragma once

#include <cstdint>
#include <string>

#include "DXCore/MapDocument.h"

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

inline std::string PortfolioEvidenceTitle(PortfolioEvidenceView view)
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
	case PortfolioEvidenceView::SaveLoad:
		return "DXMP v" + std::to_string(dx::MapDocument::CurrentVersion) + " save / load";
	default: return "DX_MapTool";
	}
}
