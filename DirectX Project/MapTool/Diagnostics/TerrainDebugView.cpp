#include "pch.h"
#include "../Terrain.h"

#include "../SpaceDivideTree.h"
#include "../SectionNode.h"
#include "../HeightMap.h"
#include "../Splatting.h"
#include "../MapRenderer.h"
#include "../ObjectManager.h"
#include "../DebugDrawer.h"
#include "../StaticLOD.h"
#include "Engine/CameraManager.h"
#include "Engine/InstancingManager.h"
#include "Engine/Material.h"
#include "Engine/Model.h"
#include "Engine/ModelRenderer.h"
#include "Engine/Texture.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <random>
#include <utility>

namespace
{
constexpr const char* CheckerboardAssetId = "TEX_Checkerboard";
constexpr const char* DefaultTerrainAssetId = "TEX_Terrain_Default";

void ReportMapStatus(const std::string& message)
{
	const std::wstring output = L"DX_MapTool: " + Utils::StringToWString(message) + L"\n";
	OutputDebugStringW(output.c_str());
}

std::vector<float> BuildEvidenceHeightField(UINT width, PortfolioEvidenceView view)
{
	const size_t count = static_cast<size_t>(width) * width;
	std::vector<float> heights(count, 0.0f);
	const float halfExtent = (static_cast<float>(width) - 1.0f) * 0.5f;

	for (UINT row = 0; row < width; ++row)
	{
		for (UINT col = 0; col < width; ++col)
		{
			const float x = static_cast<float>(col) - halfExtent;
			const float z = -(static_cast<float>(row) - halfExtent);
			float height = 0.0f;

			switch (view)
			{
			case PortfolioEvidenceView::QuadTree:
			case PortfolioEvidenceView::FrustumCulling:
			{
				const float hillA = 32.0f * std::exp(
					-(((x + 150.0f) * (x + 150.0f) + (z - 110.0f) * (z - 110.0f)) / 18000.0f));
				const float hillB = 22.0f * std::exp(
					-(((x - 190.0f) * (x - 190.0f) + (z + 130.0f) * (z + 130.0f)) / 12000.0f));
				height = hillA + hillB + 3.0f * std::sin(x / 45.0f) * std::cos(z / 55.0f);
				break;
			}
			case PortfolioEvidenceView::HeightMap:
			{
				const float dx = x + 96.0f;
				const float distance = std::sqrt(dx * dx + z * z);
				const float falloff = (std::max)(0.0f, 1.0f - distance / 96.0f);
				height = 18.0f * falloff * falloff;
				break;
			}
			case PortfolioEvidenceView::Lod:
				height = 10.0f * std::sin(x / 80.0f) * std::cos(z / 96.0f) +
					14.0f * std::exp(-(x * x + z * z) / 90000.0f);
				break;
			default:
				break;
			}

			heights[static_cast<size_t>(row) * width + col] = height;
		}
	}
	return heights;
}

std::vector<std::uint8_t> BuildEvidenceSplatRgba(UINT width)
{
	const size_t count = static_cast<size_t>(width) * width;
	std::vector<std::uint8_t> rgba(count * 4u, 0u);
	const UINT half = (width - 1u) / 2u;
	for (UINT row = 0; row < width; ++row)
	{
		for (UINT col = 0; col < width; ++col)
		{
			const UINT channel = (row < half ? 0u : 2u) + (col < half ? 0u : 1u);
			rgba[(static_cast<size_t>(row) * width + col) * 4u + channel] = 255u;
		}
	}
	return rgba;
}

dx::MapObjectRecord MakeEvidenceKnight(float x, float z, float yawDegrees,
	float scale, std::string animationClip)
{
	dx::MapObjectRecord record;
	record.assetId = "Knight";
	record.animationClip = std::move(animationClip);
	record.transform.position = {x, 0.0f, z};
	record.transform.rotationRadians = {0.0f, XMConvertToRadians(yawDegrees), 0.0f};
	record.transform.scale = {scale, scale, scale};
	return record;
}

void AddEvidenceKnightGrid(std::vector<dx::MapObjectRecord>& objects, int side,
	float spacing, float scale, const std::vector<std::string>& animationClips,
	bool randomizeAnimations = false, bool varyYaw = true)
{
	const float half = static_cast<float>(side - 1) * 0.5f;
	std::vector<std::string> clipSchedule;
	if (randomizeAnimations && !animationClips.empty())
	{
		const std::size_t objectCount = static_cast<std::size_t>(side) * side;
		clipSchedule.reserve(objectCount);
		for (std::size_t index = 0; index < objectCount; ++index)
			clipSchedule.push_back(animationClips[index % animationClips.size()]);
		// Keep Reapply deterministic while still distributing the clips in a
		// different-looking order across the instanced grid.
		std::mt19937 generator(0x4B4E4947u);
		std::shuffle(clipSchedule.begin(), clipSchedule.end(), generator);
	}
	for (int row = 0; row < side; ++row)
	{
		for (int col = 0; col < side; ++col)
		{
			const size_t index = static_cast<size_t>(row) * side + col;
			std::string clip;
			if (!clipSchedule.empty())
				clip = clipSchedule[index];
			else if (!animationClips.empty())
				clip = animationClips[index % animationClips.size()];
			const float yaw = varyYaw && animationClips.size() > 1
				? static_cast<float>((index % 4u) * 90u) : 0.0f;
			objects.push_back(MakeEvidenceKnight(
				(static_cast<float>(col) - half) * spacing,
				(static_cast<float>(row) - half) * spacing, yaw, scale, clip));
		}
	}
}
}

Terrain::EvidenceCameraPreset Terrain::GetEvidenceCameraPreset(PortfolioEvidenceView view) const
{
	EvidenceCameraPreset camera;
	switch (view)
	{
	case PortfolioEvidenceView::QuadTree:
		camera.position = Vector3(0.0f, 560.0f, -864.0f);
		camera.rotation = Vector3(34.0f, 0.0f, 0.0f);
		camera.farRange = 1800.0f;
		break;
	case PortfolioEvidenceView::FrustumCulling:
		camera.position = Vector3(-304.0f, 240.0f, -608.0f);
		camera.rotation = Vector3(18.0f, 22.0f, 0.0f);
		camera.farRange = 1500.0f;
		break;
	case PortfolioEvidenceView::HeightMap:
		camera.position = Vector3(-8.0f, 90.0f, -120.0f);
		camera.rotation = Vector3(34.0f, 8.0f, 0.0f);
		camera.farRange = 1600.0f;
		break;
	case PortfolioEvidenceView::TextureSplatting:
		camera.position = Vector3(-32.0f, 208.0f, -240.0f);
		camera.rotation = Vector3(34.0f, 8.0f, 0.0f);
		camera.farRange = 900.0f;
		break;
	case PortfolioEvidenceView::Lod:
		camera.position = Vector3(0.0f, 160.0f, -896.0f);
		camera.rotation = Vector3(10.0f, 0.0f, 0.0f);
		camera.farRange = 1500.0f;
		break;
	case PortfolioEvidenceView::GpuInstancing:
		camera.position = Vector3(0.0f, 150.0f, -280.0f);
		camera.rotation = Vector3(28.0f, 0.0f, 0.0f);
		camera.farRange = 1600.0f;
		break;
	case PortfolioEvidenceView::NormalMapping:
		camera.position = Vector3(-2.0f, 22.0f, -42.0f);
		camera.rotation = Vector3(14.0f, 0.0f, 0.0f);
		camera.farRange = 1600.0f;
		break;
	case PortfolioEvidenceView::EnvironmentMapping:
		camera.position = Vector3(28.0f, 17.0f, -44.0f);
		camera.rotation = Vector3(7.0f, 0.0f, 0.0f);
		camera.farRange = 1600.0f;
		break;
	case PortfolioEvidenceView::DepthMapShadow:
		camera.position = Vector3(-70.0f, 80.0f, -150.0f);
		camera.rotation = Vector3(24.0f, 18.0f, 0.0f);
		camera.farRange = 1600.0f;
		break;
	default:
		camera.position = Vector3(0.0f, 48.0f, -85.0f);
		camera.rotation = Vector3(24.0f, 0.0f, 0.0f);
		camera.farRange = 1000.0f;
		break;
	}
	return camera;
}

void Terrain::SetEvidenceCamera(const EvidenceCameraPreset& camera)
{
	auto mainCamera = CameraManager::GetInstance().GetMainCamera();
	if (!mainCamera || !mainCamera->GetTransform())
		return;
	mainCamera->GetTransform()->SetWorldPosition(camera.position);
	mainCamera->GetTransform()->SetWorldRotation(camera.rotation);
	mainCamera->SetFarRange(camera.farRange);
}

bool Terrain::BuildEvidencePreset(PortfolioEvidenceView view, EvidencePreset& preset) const
{
	if (view == PortfolioEvidenceView::SaveLoad || view == PortfolioEvidenceView::Count)
		return false;

	preset = EvidencePreset{};
	preset.view = view;
	const bool splattingView = view == PortfolioEvidenceView::TextureSplatting;
	const UINT dimension = splattingView ? 513u : 1025u;
	preset.document.settings.width = dimension;
	preset.document.settings.height = dimension;
	preset.document.settings.treeDepth = view == PortfolioEvidenceView::QuadTree ||
		view == PortfolioEvidenceView::FrustumCulling ? 5u : 4u;
	preset.document.settings.cellDistance = 1.0f;
	preset.document.settings.importHeightScale = 1.0f;
	preset.document.baseTextureAssetId = DefaultTerrainAssetId;
	preset.document.splatTextureAssetIds = {
		CheckerboardAssetId, CheckerboardAssetId, CheckerboardAssetId, CheckerboardAssetId};
	preset.document.worldHeights = BuildEvidenceHeightField(dimension, view);
	preset.document.splatRgba = splattingView
		? BuildEvidenceSplatRgba(dimension)
		: std::vector<std::uint8_t>(static_cast<size_t>(dimension) * dimension * 4u, 0u);
	preset.editorMode = Mode_ObjPicking;
	preset.brushSize = 10.0f;
	preset.shaderPass = view == PortfolioEvidenceView::Lod ? 1u : 0u;

	if (splattingView)
	{
		preset.document.splatTextureAssetIds = {
			"TEX_Terrain_Grass", "TEX_Terrain_Dirt", "TEX_Terrain_Rock", "TEX_Terrain_Sand"};
		preset.editorMode = Mode_Splatting;
	}
	else if (view == PortfolioEvidenceView::HeightMap)
	{
		preset.editorMode = Mode_Height;
	}
	else if (view == PortfolioEvidenceView::GpuInstancing)
	{
		AddEvidenceKnightGrid(preset.document.objects, 32, 8.0f, 0.035f,
			{"idle", "run", "slash", "Knight"}, true, false);
	}
	else if (view == PortfolioEvidenceView::NormalMapping)
	{
		preset.document.objects.push_back(MakeEvidenceKnight(-18.0f, 0.0f, -35.0f, 0.09f, "idle"));
		preset.document.objects.push_back(MakeEvidenceKnight(0.0f, 0.0f, 0.0f, 0.09f, "idle"));
		preset.document.objects.push_back(MakeEvidenceKnight(18.0f, 0.0f, 35.0f, 0.09f, "idle"));
	}
	else if (view == PortfolioEvidenceView::DepthMapShadow)
	{
		AddEvidenceKnightGrid(preset.document.objects, 16, 9.0f, 0.05f, {"idle"});
	}

	preset.camera = GetEvidenceCameraPreset(view);
	return true;
}

void Terrain::CaptureEvidenceSession()
{
	if (evidenceSessionActive || !ready)
		return;

	evidenceSnapshot = EvidenceSessionSnapshot{};
	CaptureSessionSnapshot(evidenceSnapshot);
	evidenceSessionActive = true;
}

void Terrain::CaptureSessionSnapshot(EvidenceSessionSnapshot& snapshot) const
{
	snapshot = EvidenceSessionSnapshot{};
	snapshot.document = BuildDocument();
	snapshot.mapPath = currentMapPath;
	snapshot.allowLegacyModelAssets = allowLegacyModelAssets;
	snapshot.editorMode = mode;
	snapshot.brushSize = brushSize;
	if (const auto camera = CameraManager::GetInstance().GetMainCamera();
		camera && camera->GetTransform())
	{
		snapshot.cameraPosition = camera->GetTransform()->GetWorldPosition();
		snapshot.cameraRotation = camera->GetTransform()->GetWorldRotation();
		snapshot.cameraFarRange = camera->GetFarRange();
		snapshot.cameraValid = true;
	}
	if (mapRenderer)
	{
		snapshot.normalMappingEnabled = mapRenderer->IsNormalMappingEnabled();
		snapshot.environmentMappingEnabled = mapRenderer->IsEnvironmentMappingEnabled();
		snapshot.environmentProbeVisible = mapRenderer->IsEnvironmentProbeVisible();
		snapshot.environmentProbeScale = mapRenderer->GetEnvironmentProbeScale();
		snapshot.shadowEnabled = mapRenderer->IsShadowEnabled();
	}
	if (spaceDivideTree)
		snapshot.shaderPass = spaceDivideTree->GetMainShaderPass();
}

bool Terrain::RestoreSessionSnapshot(const EvidenceSessionSnapshot& snapshot,
	const std::string& successMessage)
{
	if (!ApplyMapDocument(snapshot.document, snapshot.mapPath, false, successMessage, false,
		snapshot.allowLegacyModelAssets))
		return false;
	mode = snapshot.editorMode;
	brushSize = snapshot.brushSize;
	if (snapshot.cameraValid)
		SetEvidenceCamera({snapshot.cameraPosition, snapshot.cameraRotation,
			snapshot.cameraFarRange});
	if (mapRenderer)
	{
		mapRenderer->SetNormalMappingEnabled(snapshot.normalMappingEnabled);
		mapRenderer->SetEnvironmentMappingEnabled(snapshot.environmentMappingEnabled);
		mapRenderer->SetEnvironmentProbeVisible(snapshot.environmentProbeVisible);
		mapRenderer->SetEnvironmentProbeScale(snapshot.environmentProbeScale);
		mapRenderer->SetShadowEnabled(snapshot.shadowEnabled);
	}
	if (spaceDivideTree)
		spaceDivideTree->SetMainShaderPass(snapshot.shaderPass);
	return true;
}

bool Terrain::RestoreEvidenceSession()
{
	if (!evidenceSessionActive)
		return true;

	const std::string restoreMessage = "Restored editor map";
	bool restored = false;
	try
	{
		restored = RestoreSessionSnapshot(evidenceSnapshot, restoreMessage);
	}
	catch (const std::exception& error)
	{
		statusMessage = "Original editor map restoration failed: " + std::string(error.what());
		ReportMapStatus(statusMessage);
	}
	if (!restored)
	{
		if (statusMessage.empty())
		{
			statusMessage = "Original editor map could not be restored";
			ReportMapStatus(statusMessage);
		}
		return false;
	}

	mode = evidenceSnapshot.editorMode;
	brushSize = evidenceSnapshot.brushSize;
	if (evidenceSnapshot.cameraValid)
	{
		SetEvidenceCamera({evidenceSnapshot.cameraPosition,
			evidenceSnapshot.cameraRotation, evidenceSnapshot.cameraFarRange});
	}
	if (mapRenderer)
	{
		mapRenderer->SetNormalMappingEnabled(evidenceSnapshot.normalMappingEnabled);
		mapRenderer->SetEnvironmentMappingEnabled(evidenceSnapshot.environmentMappingEnabled);
		mapRenderer->SetEnvironmentProbeVisible(evidenceSnapshot.environmentProbeVisible);
		mapRenderer->SetEnvironmentProbeScale(evidenceSnapshot.environmentProbeScale);
		mapRenderer->SetShadowEnabled(evidenceSnapshot.shadowEnabled);
	}
	if (spaceDivideTree)
		spaceDivideTree->SetMainShaderPass(evidenceSnapshot.shaderPass);
	evidencePickFound = false;
	preparedEvidenceView = PortfolioEvidenceView::Count;
	evidenceFrame = 0;
	evidenceSessionActive = false;
	evidenceSnapshot = EvidenceSessionSnapshot{};
	return true;
}

bool Terrain::EndEvidenceSession(bool selectSaveLoad)
{
	if (evidenceSessionActive && !RestoreEvidenceSession())
	{
		ready = false;
		evidenceSessionActive = false;
		evidenceSnapshot = EvidenceSessionSnapshot{};
		return false;
	}
	if (selectSaveLoad)
		evidenceView = PortfolioEvidenceView::SaveLoad;
	preparedEvidenceView = PortfolioEvidenceView::Count;
	evidenceFrame = 0;
	return true;
}

bool Terrain::ApplyEvidencePreset(PortfolioEvidenceView view)
{
	if (view == PortfolioEvidenceView::SaveLoad)
	{
		return EndEvidenceSession(true);
	}

	if (!ready)
	{
		statusMessage = "Terrain is not ready for a Debug View preset";
		ReportMapStatus(statusMessage);
		evidenceView = PortfolioEvidenceView::SaveLoad;
		ClearEvidenceDebug();
		return false;
	}
	const bool hadPresetSession = evidenceSessionActive;
	const PortfolioEvidenceView previousView = evidenceView;
	if (!hadPresetSession)
	{
		try
		{
			CaptureEvidenceSession();
		}
		catch (const std::exception& error)
		{
			evidenceSnapshot = EvidenceSessionSnapshot{};
			ClearEvidenceDebug();
			statusMessage = "Debug session snapshot failed: " + std::string(error.what());
			ReportMapStatus(statusMessage);
			evidenceView = PortfolioEvidenceView::SaveLoad;
			return false;
		}
		if (!evidenceSessionActive)
		{
			ClearEvidenceDebug();
			statusMessage = "Debug session snapshot could not be captured";
			ReportMapStatus(statusMessage);
			evidenceView = PortfolioEvidenceView::SaveLoad;
			return false;
		}
	}
	std::optional<EvidenceSessionSnapshot> previousPresetSnapshot;
	if (hadPresetSession)
	{
		try
		{
			previousPresetSnapshot.emplace();
			CaptureSessionSnapshot(*previousPresetSnapshot);
		}
		catch (const std::exception& error)
		{
			statusMessage = "Current debug preset snapshot failed: " + std::string(error.what());
			ReportMapStatus(statusMessage);
			return false;
		}
	}
	const auto applyStart = std::chrono::steady_clock::now();
	EvidencePreset preset;
	bool presetBuilt = false;
	try
	{
		presetBuilt = BuildEvidencePreset(view, preset);
	}
	catch (const std::exception& error)
	{
		statusMessage = "Debug preset generation failed: " + std::string(error.what());
		ReportMapStatus(statusMessage);
	}
	if (!presetBuilt)
	{
		// Preset generation happens before the map is torn down, so a failed
		// allocation leaves the active map untouched.
		if (hadPresetSession)
		{
			evidenceView = previousView;
			return false;
		}
		evidenceView = PortfolioEvidenceView::SaveLoad;
		evidenceSessionActive = false;
		evidenceSnapshot = EvidenceSessionSnapshot{};
		ClearEvidenceDebug();
		return false;
	}

	bool applied = false;
	try
	{
		// The surrounding evidence-session code already owns the original and
		// previous-preset snapshots.  Avoid taking a second full MapDocument copy
		// here while the 1025x1025 preset is being rebuilt.
		applied = ApplyMapDocument(preset.document, {}, true,
			"Debug preset: " + PortfolioEvidenceTitle(view), false);
	}
	catch (const std::exception& error)
	{
		statusMessage = "Debug preset failed: " + std::string(error.what());
		ReportMapStatus(statusMessage);
	}
	if (!applied)
	{
		const std::string failureMessage = statusMessage;
		// Validation failures happen before ApplyMapDocument tears down the
		// current map.  Keep that map in place and only rebuild it after a
		// failure that actually started a replacement generation.
		bool restored = ready;
		if (!restored && hadPresetSession && previousPresetSnapshot)
		{
			try
			{
				restored = RestoreSessionSnapshot(*previousPresetSnapshot,
					"Restored previous debug preset");
			}
			catch (const std::exception& error)
			{
				ReportMapStatus("Previous debug preset restoration failed: " + std::string(error.what()));
			}
		}
		if (!restored && evidenceSessionActive)
		{
			// If rebuilding the previous preset was not possible, restore the
			// original editor snapshot before ending the session.
			restored = RestoreEvidenceSession();
		}
		if (restored && hadPresetSession)
		{
			evidenceView = previousView;
			evidenceSessionActive = true;
			statusMessage = "Debug preset failed; previous preset restored: " + failureMessage;
			ReportMapStatus(statusMessage);
			preparedEvidenceView = PortfolioEvidenceView::Count;
			return false;
		}
		if (restored)
			statusMessage = "Debug preset failed; original editor map restored: " + failureMessage;
		else
			statusMessage = "Debug preset failed and original editor map could not be restored: " + failureMessage;
		ReportMapStatus(statusMessage);
		evidenceView = PortfolioEvidenceView::SaveLoad;
		evidenceSessionActive = false;
		evidenceSnapshot = EvidenceSessionSnapshot{};
		ClearEvidenceDebug();
		return false;
	}

	mode = preset.editorMode;
	brushSize = preset.brushSize;
	SetEvidenceCamera(preset.camera);
	if (mapRenderer)
	{
		mapRenderer->SetNormalMappingEnabled(true);
		mapRenderer->SetEnvironmentMappingEnabled(true);
		mapRenderer->SetEnvironmentProbeVisible(view == PortfolioEvidenceView::EnvironmentMapping);
		mapRenderer->SetEnvironmentProbeScale(view == PortfolioEvidenceView::EnvironmentMapping ? 12.0f : 4.0f);
		mapRenderer->SetShadowEnabled(true);
	}
	if (spaceDivideTree)
	{
		spaceDivideTree->SetMainShaderPass(preset.shaderPass);
		if (spaceDivideTree->evidenceDebugDraw)
			spaceDivideTree->evidenceDebugDraw->Clear();
	}
	evidenceView = view;
	evidencePickFound = false;
	preparedEvidenceView = PortfolioEvidenceView::Count;
	evidenceFrame = 0;
	evidenceApplyMilliseconds = static_cast<float>(
		std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - applyStart).count());
	statusMessage += " [" + std::to_string(rowNum) + "x" + std::to_string(colNum) +
		", depth " + std::to_string(devideTreeDepth) + "]";
	return true;
}

void Terrain::SetEvidenceView(PortfolioEvidenceView view)
{
	if (view == PortfolioEvidenceView::SaveLoad)
	{
		if (!EndEvidenceSession(true))
			return;
		if (spaceDivideTree && spaceDivideTree->evidenceDebugDraw)
			spaceDivideTree->evidenceDebugDraw->Clear();
		UpdateEvidenceDebug(true);
		return;
	}
	if (!ApplyEvidencePreset(view))
		return;
	UpdateEvidenceDebug(true);
}

void Terrain::ClearEvidenceDebug()
{
	if (spaceDivideTree && spaceDivideTree->evidenceDebugDraw)
		spaceDivideTree->evidenceDebugDraw->Clear();
	if (spaceDivideTree)
		spaceDivideTree->SetMainShaderPass(0u);
	preparedEvidenceView = PortfolioEvidenceView::Count;
}

void Terrain::UpdateEvidenceDebug(bool force)
{
	if (!showEvidenceInspector || !spaceDivideTree || !spaceDivideTree->evidenceDebugDraw)
		return;

	++evidenceFrame;
	const bool dynamicView = evidenceView == PortfolioEvidenceView::FrustumCulling ||
		evidenceView == PortfolioEvidenceView::Lod;
	if (!force && preparedEvidenceView == evidenceView &&
		(!dynamicView || evidenceFrame % 8u != 0u))
		return;

	auto& debug = spaceDivideTree->evidenceDebugDraw;
	debug->Clear();
	if (evidenceView == PortfolioEvidenceView::QuadTree)
	{
		for (const auto& [index, node] : spaceDivideTree->leafNodeMap)
			if (node) debug->DrawBox(node->boundingBox, Color(0.10f, 0.85f, 1.00f, 1.0f));
	}
	else if (evidenceView == PortfolioEvidenceView::FrustumCulling)
	{
		for (const auto& [index, node] : spaceDivideTree->leafNodeMap)
		{
			if (!node) continue;
			const bool visible = std::find(spaceDivideTree->drawNodeIndexList.begin(),
				spaceDivideTree->drawNodeIndexList.end(), index) != spaceDivideTree->drawNodeIndexList.end();
			debug->DrawBox(node->boundingBox, visible
				? Color(0.12f, 1.00f, 0.35f, 1.0f) : Color(1.00f, 0.16f, 0.12f, 1.0f));
		}
	}
	else if (evidenceView == PortfolioEvidenceView::Lod)
	{
		std::vector<std::shared_ptr<SectionNode>> visibleNodes;
		for (const int index : spaceDivideTree->drawNodeIndexList)
		{
			const auto found = spaceDivideTree->leafNodeMap.find(index);
			if (found != spaceDivideTree->leafNodeMap.end() && found->second)
				visibleNodes.push_back(found->second);
		}
		spaceDivideTree->staticLOD->Prepare(visibleNodes);
		const std::array<Color, 4> colors{
			Color(0.10f, 0.90f, 1.00f, 1.0f), Color(0.20f, 1.00f, 0.30f, 1.0f),
			Color(1.00f, 0.80f, 0.10f, 1.0f), Color(1.00f, 0.22f, 0.12f, 1.0f)};
		for (const auto& node : visibleNodes)
			debug->DrawBox(node->boundingBox, colors[(std::min)(node->lodLevel, 3u)]);
	}
	else if ((evidenceView == PortfolioEvidenceView::HeightMap ||
		evidenceView == PortfolioEvidenceView::TextureSplatting) && evidencePickFound)
	{
		const auto found = spaceDivideTree->leafNodeMap.find(static_cast<int>(evidencePickNode));
		if (found != spaceDivideTree->leafNodeMap.end() && found->second)
			debug->DrawBox(found->second->boundingBox, Color(0.10f, 0.95f, 1.00f, 1.0f));
		Cube brushBounds;
		Vector3 brushMinimum = evidencePickPoint - Vector3(brushSize, 0.35f, brushSize);
		Vector3 brushMaximum = evidencePickPoint + Vector3(brushSize, 0.35f, brushSize);
		brushBounds.SetCube(brushMinimum, brushMaximum);
		debug->DrawBox(brushBounds, Color(1.00f, 0.84f, 0.08f, 1.0f));
	}
	preparedEvidenceView = evidenceView;
}

void Terrain::DrawNodeMiniMap(PortfolioEvidenceView view)
{
	if (!spaceDivideTree || spaceDivideTree->leafNodeMap.empty()) return;
	constexpr float mapSize = 176.0f;
	const ImVec2 origin = ImGui::GetCursorScreenPos();
	ImDrawList* drawList = ImGui::GetWindowDrawList();
	drawList->AddRectFilled(origin, ImVec2(origin.x + mapSize, origin.y + mapSize),
		IM_COL32(12, 18, 24, 235), 3.0f);
	const float patchCount = std::pow(2.0f, static_cast<float>((std::max)(devideTreeDepth, 0)));
	const float cell = mapSize / patchCount;
	for (const auto& [index, node] : spaceDivideTree->leafNodeMap)
	{
		if (!node) continue;
		ImU32 color = IM_COL32(20, 190, 235, 220);
		if (view == PortfolioEvidenceView::FrustumCulling)
		{
			const bool visible = std::find(spaceDivideTree->drawNodeIndexList.begin(),
				spaceDivideTree->drawNodeIndexList.end(), index) != spaceDivideTree->drawNodeIndexList.end();
			color = visible ? IM_COL32(32, 235, 92, 230) : IM_COL32(235, 48, 36, 205);
		}
		else if (view == PortfolioEvidenceView::Lod)
		{
			constexpr std::array<ImU32, 4> colors{
				IM_COL32(22, 205, 245, 230), IM_COL32(42, 235, 82, 230),
				IM_COL32(245, 195, 30, 230), IM_COL32(245, 55, 32, 230)};
			color = colors[(std::min)(node->lodLevel, 3u)];
		}
		const float x0 = origin.x + node->element.x * cell;
		const float y0 = origin.y + node->element.y * cell;
		drawList->AddRectFilled(ImVec2(x0 + 1.0f, y0 + 1.0f),
			ImVec2(x0 + cell - 1.0f, y0 + cell - 1.0f), color);
	}
	drawList->AddRect(origin, ImVec2(origin.x + mapSize, origin.y + mapSize),
		IM_COL32(220, 230, 240, 255), 3.0f, 0, 1.5f);
	ImGui::Dummy(ImVec2(mapSize, mapSize));
}

void Terrain::ApplyEvidenceCameraPreset()
{
	// Save / Load always represents the restored editor state.  Its camera is
	// restored from the session snapshot rather than replaced by a diagnostic
	// camera preset.
	if (evidenceView == PortfolioEvidenceView::SaveLoad)
		return;
	SetEvidenceCamera(GetEvidenceCameraPreset(evidenceView));
	preparedEvidenceView = PortfolioEvidenceView::Count;
}

void Terrain::DrawEvidenceInspector()
{
	constexpr const char* labels[] = {
		"QuadTree", "Frustum Culling", "HeightMap", "Texture Splatting", "LOD",
		"GPU Instancing", "Normal Mapping", "Environment Mapping",
		"Depth-map Shadow", "Save / Load"};
	if (!evidenceSessionActive && evidenceView != PortfolioEvidenceView::SaveLoad)
		ApplyEvidencePreset(evidenceView);
	ImGui::SetNextWindowPos(ImVec2(16.0f, 40.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(505.0f, 410.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowBgAlpha(0.94f);
	if (!ImGui::Begin("Debug View", &showEvidenceInspector))
	{
		ImGui::End();
		if (!showEvidenceInspector)
			EndEvidenceSession(false);
		else
			ClearEvidenceDebug();
		return;
	}
	ImGui::TextUnformatted("LIVE / manually operated editor session");
	ImGui::TextUnformatted("FBX runtime assets; declared textures are validated");
	ImGui::Text("State: %s", evidenceSessionActive ? "Debug preset" : "Editor map");
	ImGui::Separator();
	int selected = static_cast<int>(evidenceView);
	ImGui::SetNextItemWidth(245.0f);
	if (ImGui::Combo("Feature", &selected, labels, IM_ARRAYSIZE(labels)))
		SetEvidenceView(static_cast<PortfolioEvidenceView>(selected));
	ImGui::SameLine();
	const bool canSetEvidenceCamera = evidenceView != PortfolioEvidenceView::SaveLoad;
	if (!canSetEvidenceCamera) ImGui::BeginDisabled();
	if (ImGui::Button("Camera preset")) ApplyEvidenceCameraPreset();
	if (!canSetEvidenceCamera) ImGui::EndDisabled();
	if (ImGui::Button("Reapply setup")) ApplyEvidencePreset(evidenceView);
	ImGui::SameLine();
	const bool canRestoreEvidence = evidenceSessionActive;
	if (!canRestoreEvidence) ImGui::BeginDisabled();
	if (ImGui::Button("Restore editor map")) EndEvidenceSession(true);
	if (!canRestoreEvidence) ImGui::EndDisabled();
	ImGui::Separator();
	ImGui::TextColored(ImVec4(0.20f, 0.92f, 1.00f, 1.0f), "%s",
		PortfolioEvidenceTitle(evidenceView).c_str());
	if (evidenceSessionActive)
	{
		ImGui::Text("Preset map: %ux%u / depth %d / apply %.1f ms",
			colNum, rowNum, devideTreeDepth, evidenceApplyMilliseconds);
		ImGui::Text("Vertices: %u / leaves: %zu / objects: %zu",
			vertexCount, spaceDivideTree ? spaceDivideTree->leafNodeMap.size() : 0u,
			spaceDivideTree ? spaceDivideTree->ExportObjects().size() : 0u);
	}
	DrawEvidenceDetails(evidenceView);
	ImGui::Separator();
	ImGui::Text("Frame %u / source: %s", evidenceFrame,
		currentMapPath.empty() ? "unsaved map" : currentMapPath.filename().string().c_str());
	ImGui::End();
	if (!showEvidenceInspector)
		EndEvidenceSession(false);
}

void Terrain::DrawEvidenceDetails(PortfolioEvidenceView view)
{
	const auto totalNodes = spaceDivideTree ? spaceDivideTree->leafNodeMap.size() : 0u;
	const auto visibleNodes = spaceDivideTree ? spaceDivideTree->drawNodeIndexList.size() : 0u;
	if (view == PortfolioEvidenceView::QuadTree)
	{
		DrawNodeMiniMap(view); ImGui::SameLine(); ImGui::BeginGroup();
		ImGui::Text("Map: %ux%u vertices", colNum, rowNum);
		ImGui::Text("Tree depth: %d", devideTreeDepth);
		ImGui::Text("Leaf OBB nodes: %zu", totalNodes);
		ImGui::Text("Patch cells: %u x %u", (colNum - 1u) >> devideTreeDepth,
			(rowNum - 1u) >> devideTreeDepth);
		ImGui::TextColored(ImVec4(0.10f, 0.85f, 1.0f, 1.0f), "CYAN: live leaf bounds");
		ImGui::EndGroup();
	}
	else if (view == PortfolioEvidenceView::FrustumCulling)
	{
		DrawNodeMiniMap(view); ImGui::SameLine(); ImGui::BeginGroup();
		ImGui::Text("Visible: %zu", visibleNodes);
		ImGui::Text("Culled: %zu", totalNodes >= visibleNodes ? totalNodes - visibleNodes : 0u);
		ImGui::Text("Test: OBB vs 6 planes");
		ImGui::TextColored(ImVec4(0.15f, 1.0f, 0.35f, 1.0f), "GREEN: submitted");
		ImGui::TextColored(ImVec4(1.0f, 0.20f, 0.12f, 1.0f), "RED: rejected");
		ImGui::TextUnformatted("Move/rotate camera to update");
		ImGui::EndGroup();
	}
	else if (view == PortfolioEvidenceView::HeightMap)
	{
		if (!vertices.empty())
		{
			const auto range = std::minmax_element(vertices.begin(), vertices.end(),
				[](const PNCTVertex& left, const PNCTVertex& right)
				{ return left.position.y < right.position.y; });
			ImGui::Text("World height: %.3f .. %.3f m", range.first->position.y, range.second->position.y);
		}
		ImGui::Text("Brush: %.1f m / mode: Height", brushSize);
		if (evidencePickFound)
			ImGui::Text("Nearest hit: node %u / %.2f m / (%.1f, %.1f, %.1f)",
				evidencePickNode, evidencePickDistance, evidencePickPoint.x,
				evidencePickPoint.y, evidencePickPoint.z);
		ImGui::TextUnformatted("Left-drag terrain: pick -> sculpt -> GPU vertex update");
	}
	else if (view == PortfolioEvidenceView::TextureSplatting)
	{
		if (auto* alpha = splatting->GetAlphaSrv())
		{
			ImGui::Image(alpha, ImVec2(160.0f, 160.0f)); ImGui::SameLine();
		}
		ImGui::BeginGroup();
		ImGui::Text("RGBA8 control bytes: %zu", splatting->GetRgba().size());
		const auto& ids = splatting->GetTextureAssetIds();
		for (std::size_t index = 0; index < ids.size(); ++index)
			ImGui::Text("%c: %s", "RGBA"[index], ids[index].c_str());
		ImGui::TextUnformatted("Left-drag terrain to paint the selected layer");
		ImGui::EndGroup();
	}
	else if (view == PortfolioEvidenceView::Lod)
	{
		std::array<std::uint32_t, 8> counts{};
		std::uint32_t stitched = 0;
		for (const int index : spaceDivideTree->drawNodeIndexList)
		{
			const auto found = spaceDivideTree->leafNodeMap.find(index);
			if (found == spaceDivideTree->leafNodeMap.end() || !found->second) continue;
			if (found->second->lodLevel < counts.size()) ++counts[found->second->lodLevel];
			if (found->second->lodType != 0u) ++stitched;
		}
		DrawNodeMiniMap(view); ImGui::SameLine(); ImGui::BeginGroup();
		for (std::uint32_t level = 0; level <= spaceDivideTree->staticLOD->patchLodCount && level < counts.size(); ++level)
			ImGui::Text("LOD%u: %u patches", level, counts[level]);
		ImGui::Text("Stitched boundaries: %u", stitched);
		ImGui::TextUnformatted("Wireframe = active index density");
		ImGui::EndGroup();
	}
	else if (view == PortfolioEvidenceView::GpuInstancing)
	{
		const auto& stats = InstancingManager::GetInstance().GetLastMainStats();
		ImGui::Text("Frustum-visible objects: %u", stats.visibleObjects);
		ImGui::Text("Instance groups: %u", stats.instanceGroups);
		ImGui::Text("Indexed draw batches: %u", stats.drawBatches);
		ImGui::Text("Static instances: %u", stats.staticInstances);
		ImGui::Text("Animated instances: %u", stats.animatedInstances);

		std::shared_ptr<Model> animatedModel;
		std::uint32_t instances = 0;
		std::map<std::wstring, std::uint32_t> clipCounts;
		for (const auto& object : spaceDivideTree->objectManager->objectList)
		{
			if (!object || !object->GetModelRenderer()) continue;
			auto renderer = object->GetModelRenderer();
			auto model = renderer->GetModel();
			if (model && model->HasAnimation())
			{
				if (!animatedModel) animatedModel = model;
				if (model == animatedModel)
				{
					++instances;
					++clipCounts[renderer->GetCurrentAnimationName()];
				}
			}
		}
		if (animatedModel)
		{
			ImGui::Text("%s: %u bones / %u animated instances",
				Utils::WStringToString(animatedModel->GetName()).c_str(),
				animatedModel->GetBoneCount(), instances);
			for (const auto& clip : animatedModel->GetAnimations())
				if (clip)
				{
					const auto found = clipCounts.find(clip->name);
					const std::uint32_t count = found == clipCounts.end() ? 0u : found->second;
					ImGui::Text("%s: %u instances / %u frames @ %.0f fps",
						Utils::WStringToString(clip->name).c_str(), count,
						clip->frameCount, clip->frameRate);
				}
		}
		else
			ImGui::TextUnformatted("No animated model is currently loaded");
		ImGui::TextUnformatted("Per-instance clip/frame data in one instancing group");
		ImGui::TextUnformatted("R32G32B32A32 transform texture / max 4 weights");
	}
	else if (view == PortfolioEvidenceView::NormalMapping)
	{
		bool enabled = mapRenderer->IsNormalMappingEnabled();
		if (ImGui::Checkbox("Enable tangent-space normal map", &enabled))
			mapRenderer->SetNormalMappingEnabled(enabled);
		std::shared_ptr<Material> previewMaterial;
		std::string previewModel;
		bool normalMapBound = false;
		for (const auto& object : spaceDivideTree->objectManager->objectList)
		{
			if (!object || !object->GetModelRenderer()) continue;
			auto model = object->GetModelRenderer()->GetModel();
			if (!model) continue;
			for (const auto& material : model->GetMaterials())
			{
				if (!material) continue;
				if (!previewMaterial) { previewMaterial = material; previewModel = Utils::WStringToString(model->GetName()); }
				if (material->GetNormalMap())
				{
					previewMaterial = material;
					previewModel = Utils::WStringToString(model->GetName());
					normalMapBound = true;
					break;
				}
			}
			if (normalMapBound) break;
		}
		if (previewMaterial)
		{
			ImGui::Text("Material source: %s", previewModel.c_str());
			const std::array<std::pair<const char*, std::shared_ptr<Texture>>, 3> maps{
				std::pair{"Diffuse", previewMaterial->GetDiffuseMap()},
				std::pair{"Normal", previewMaterial->GetNormalMap()},
				std::pair{"Specular", previewMaterial->GetSpecularMap()}};
			for (std::size_t index = 0; index < maps.size(); ++index)
			{
				ImGui::BeginGroup(); ImGui::TextUnformatted(maps[index].first);
				if (maps[index].second)
					ImGui::Image(maps[index].second->GetShaderResourceView().Get(), ImVec2(92, 92));
				else ImGui::TextUnformatted("not bound");
				ImGui::EndGroup(); if (index + 1u < maps.size()) ImGui::SameLine();
			}
		}
		else
			ImGui::TextUnformatted("No material is currently loaded");
		if (!normalMapBound)
			ImGui::TextUnformatted("No normal texture declared; optional normal mapping is disabled");
		ImGui::TextUnformatted("Imported tangents -> TBN -> normal reconstruction when a map is bound");
	}
	else if (view == PortfolioEvidenceView::EnvironmentMapping)
	{
		bool enabled = mapRenderer->IsEnvironmentMappingEnabled();
		if (ImGui::Checkbox("Render reflective/refractive probe", &enabled))
			mapRenderer->SetEnvironmentMappingEnabled(enabled);
		ImGui::TextUnformatted("ENV_FantasySky_01: retained cubemap");
		ImGui::TextUnformatted("Reflection + refraction + Fresnel blend");
		ImGui::TextUnformatted("Rotate/move camera: probe samples the live view direction");
	}
	else if (view == PortfolioEvidenceView::DepthMapShadow)
	{
		bool enabled = mapRenderer->IsShadowEnabled();
		if (ImGui::Checkbox("Apply depth-map shadow", &enabled))
			mapRenderer->SetShadowEnabled(enabled);
		if (auto* shadow = mapRenderer->GetShadowMapSrv())
		{
			ImGui::Image(shadow, ImVec2(165, 165)); ImGui::SameLine();
		}
		const auto& stats = InstancingManager::GetInstance().GetLastShadowStats();
		ImGui::BeginGroup();
		ImGui::Text("Depth target: %ux%u", mapRenderer->GetShadowResolution(), mapRenderer->GetShadowResolution());
		ImGui::Text("Light-frustum casters: %u", stats.visibleObjects);
		ImGui::Text("Shadow draw batches: %u", stats.drawBatches);
		ImGui::TextUnformatted("Shadow -> Main -> UI");
		ImGui::TextUnformatted("Terrain AABB + texel snapping");
		ImGui::EndGroup();
	}
	else if (view == PortfolioEvidenceView::SaveLoad)
	{
		ImGui::Text("Header: DXMP / little-endian / version %u", dx::MapDocument::CurrentVersion);
		ImGui::Text("Map: %ux%u / depth %d / cell %.2f m", colNum, rowNum, devideTreeDepth, cellDistance);
		ImGui::Text("Sections: %zu heights / %zu splat bytes / %zu objects",
			heightMap->GetWorldHeights().size(), splatting->GetRgba().size(),
			spaceDivideTree->ExportObjects().size());
		if (ImGui::Button("Save as...")) { save = true; load = false; create = false; }
		ImGui::SameLine();
		if (ImGui::Button("Load...")) { load = true; save = false; create = false; }
		ImGui::TextWrapped("%s", statusMessage.c_str());
	}
}
