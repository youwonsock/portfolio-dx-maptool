#include "pch.h"
#include "Terrain.h"

#include "SpaceDivideTree.h"
#include "SectionNode.h"

#include "HeightMap.h"
#include "Splatting.h"
#include "MapRenderer.h"
#include "DebugDrawer.h"
#include "DXCore/AssetLocator.h"
#include "DXCore/BinaryIO.h"
#include "DXCore/ModelAssetManifest.h"
#include "DXCore/PickSelection.h"
#include "Engine/Model.h"
#include "Engine/Texture.h"

#include <cmath>
#include <limits>

namespace
{
constexpr const char* CheckerboardAssetId = "TEX_Checkerboard";
constexpr const char* DefaultTerrainAssetId = "TEX_Terrain_Default";

std::filesystem::path ResolveStoredPath(const std::string& value,
	const std::filesystem::path& mapPath = {})
{
	if (value.empty()) return {};
	if (const auto resolved = dx::AssetLocator::Instance().Resolve(value))
		return *resolved;
	std::wstring normalized = Utils::StringToWString(value);
	std::replace(normalized.begin(), normalized.end(), L'\\', L'/');
	// Preserve v1 files that stored their working-directory-relative Res prefix.
	for (const std::wstring_view prefix : {L"../../Res/", L"../Res/", L"Res/"})
	{
		if (normalized.starts_with(prefix))
		{
			normalized.erase(0, prefix.size());
			return dx::AssetLocator::Instance().Root() / normalized;
		}
	}
	std::filesystem::path candidate(normalized);
	if (candidate.is_absolute()) return candidate;
	if (!mapPath.empty() && std::filesystem::exists(mapPath.parent_path() / candidate))
		return mapPath.parent_path() / candidate;
	return dx::AssetLocator::Instance().Root() / candidate;
}

void ReportMapStatus(const std::string& message)
{
	const std::wstring output = L"DX_MapTool: " + Utils::StringToWString(message) + L"\n";
	OutputDebugStringW(output.c_str());
}

ImVec2 FileDialogMaxSize()
{
	return ImVec2(
		static_cast<float>((std::max)(1, Global::g_windowWidth - 40)),
		static_cast<float>((std::max)(1, Global::g_windowHeight - 40)));
}

ImVec2 FileDialogMinSize()
{
	const ImVec2 maxSize = FileDialogMaxSize();
	return ImVec2((std::min)(820.0f, maxSize.x), (std::min)(520.0f, maxSize.y));
}

std::filesystem::path ResolveModelAssetPath(const std::string& requestedAssetId,
	bool allowLegacy)
{
	auto& locator = dx::AssetLocator::Instance();
	const std::string assetId = locator.CanonicalId(requestedAssetId);
	if (const auto resolved = locator.Resolve(assetId))
		return *resolved;

	const std::wstring modelName = Utils::StringToWString(assetId);
	const auto folder = locator.Root() / L"Models" / modelName;
	const auto descriptor = folder / (modelName + L".asset.xml");
	if (std::filesystem::is_regular_file(descriptor))
		return descriptor;

	if (allowLegacy)
	{
		const auto legacyModel = folder / modelName;
		std::error_code error;
		if (std::filesystem::is_regular_file(legacyModel.wstring() + L".mesh", error) &&
			std::filesystem::is_regular_file(legacyModel.wstring() + L".xml", error))
			return legacyModel;
	}
	return {};
}

bool IsRegularFile(const std::filesystem::path& path)
{
	std::error_code error;
	return !path.empty() && std::filesystem::is_regular_file(path, error);
}

bool ValidateMapResources(const dx::MapDocument& document,
	const std::filesystem::path& mapPath, std::string& errorMessage,
	bool allowLegacyModels)
{
	const auto& locator = dx::AssetLocator::Instance();
	const auto checkTexture = [&](const std::string& assetId,
		std::shared_ptr<Texture>* loaded = nullptr) {
		const auto path = ResolveStoredPath(assetId, mapPath);
		if (!IsRegularFile(path))
			return false;
		if (loaded)
		{
			const auto texture = ResourceManager::GetInstance().Load<Texture>(
				Utils::StringToWString(assetId), path.wstring(), false);
			if (!texture || !texture->GetShaderResourceView())
				return false;
			*loaded = texture;
		}
		return true;
	};

	std::shared_ptr<Texture> baseTexture;
	if (document.baseTextureAssetId.empty() ||
		!checkTexture(document.baseTextureAssetId, &baseTexture))
	{
		errorMessage = "Required terrain texture could not be loaded: " + document.baseTextureAssetId;
		return false;
	}
	for (const auto& assetId : document.splatTextureAssetIds)
	{
		std::shared_ptr<Texture> splatTexture;
		if (!checkTexture(assetId, &splatTexture))
		{
			errorMessage = "Required splat texture could not be loaded: " + assetId;
			return false;
		}
	}

	// v1 stores the height and alpha payloads in sidecar files.  Validate the
	// sidecars (including their dimensions and decoded bytes) before the
	// current terrain generation is released, just like embedded DXMP data.
	if (document.migratedFromV1)
	{
		const auto heightPath = ResolveStoredPath(document.legacySources.heightMapPath, mapPath);
		if (!IsRegularFile(heightPath))
		{
			errorMessage = "Legacy height-map sidecar is unavailable";
			return false;
		}
		auto heightTexture = std::make_shared<Texture>();
		if (!heightTexture->Load(heightPath.wstring()))
		{
			errorMessage = "Legacy height-map sidecar could not be loaded";
			return false;
		}
		const auto heightInfo = heightTexture->GetInfo();
		DirectX::TexMetadata heightMetadata{};
		const DirectX::Image* heightImage = nullptr;
		if (heightInfo)
		{
			heightMetadata = heightInfo->GetMetadata();
			heightImage = heightInfo->GetImage(0, 0, 0);
		}
		if (!heightImage || !heightImage->pixels ||
			heightMetadata.width != document.settings.width ||
			heightMetadata.height != document.settings.height ||
			heightImage->rowPitch < static_cast<std::size_t>(document.settings.width) * 4u)
		{
			errorMessage = "Legacy height-map sidecar dimensions are invalid";
			return false;
		}

		const auto splatPath = ResolveStoredPath(document.legacySources.splatDescriptorPath, mapPath);
		dx::BinaryReader splatReader(splatPath, 8ull * 1024ull * 1024ull);
		if (!splatReader.IsOpen())
		{
			errorMessage = "Legacy splat descriptor is unavailable";
			return false;
		}
		std::array<std::string, 4> sidecarIds{};
		std::string alphaPathString;
		bool sidecarRead = true;
		for (auto& id : sidecarIds)
			sidecarRead = sidecarRead && splatReader.ReadString(id, 32u * 1024u);
		sidecarRead = sidecarRead && splatReader.ReadString(alphaPathString, 32u * 1024u);
		if (!sidecarRead || alphaPathString.empty() || sidecarIds != document.splatTextureAssetIds)
		{
			errorMessage = "Legacy splat descriptor is invalid";
			return false;
		}
		const std::filesystem::path alphaPath = ResolveStoredPath(alphaPathString, mapPath);
		if (!IsRegularFile(alphaPath))
		{
			errorMessage = "Legacy alpha sidecar is unavailable";
			return false;
		}
		auto alphaTexture = std::make_shared<Texture>();
		if (!alphaTexture->Load(alphaPath.wstring()))
		{
			errorMessage = "Legacy alpha sidecar could not be loaded";
			return false;
		}
		std::vector<BYTE> alphaBytes;
		alphaTexture->GetTextureRGBAData(alphaBytes);
		if (alphaBytes.size() != static_cast<std::size_t>(document.settings.width) *
			document.settings.height * 4u)
		{
			errorMessage = "Legacy alpha sidecar dimensions are invalid";
			return false;
		}
	}

	const auto shaderRoot = locator.Root() / L"Shader" / L"MapToolShader";
	const auto requireShader = [&](const char* key, const std::wstring& filename,
		std::initializer_list<const char*> requiredVariables,
		std::initializer_list<const char*> requiredBuffers) {
		const auto path = shaderRoot / filename;
		if (!IsRegularFile(path))
		{
			errorMessage = "Required shader is unavailable: " + path.string();
			return std::shared_ptr<Shader>{};
		}
		auto shader = ResourceManager::GetInstance().Load<Shader>(
			Utils::StringToWString(key), path.wstring(), false);
		if (!shader)
		{
			errorMessage = "Required shader could not be initialized: " + path.string();
			return std::shared_ptr<Shader>{};
		}
		for (const auto* variableName : requiredVariables)
			if (!variableName || !shader->GetVariable(variableName))
			{
				errorMessage = "Required shader variable is unavailable: " +
					std::string(variableName ? variableName : "<empty>");
				return std::shared_ptr<Shader>{};
			}
		for (const auto* bufferName : requiredBuffers)
			if (!bufferName || !shader->GetConstantBuffer(bufferName))
			{
				errorMessage = "Required shader constant buffer is unavailable: " +
					std::string(bufferName ? bufferName : "<empty>");
				return std::shared_ptr<Shader>{};
			}
		return shader;
	};
	if (!requireShader("MapToolShader", L"MapToolShader.fx",
		{"DiffuseMap", "MapAlphaTexture", "Texture1", "Texture2", "Texture3", "Texture4",
			"ShadowMap", "EnableDepthShadow"},
		{"GlobalBuffer", "TransformBuffer", "ShadowBuffer", "LightBuffer", "MaterialBuffer"}) ||
		!requireShader("ObjectShader", L"ObjectShader.fx",
		{"DiffuseMap", "NormalMap", "SpecularMap", "ShadowMap", "EnableNormalMapping",
			"EnableDepthShadow", "HasNormalMap", "BoneIndex", "TransformMap"},
		{"GlobalBuffer", "TransformBuffer", "ShadowBuffer", "LightBuffer", "MaterialBuffer",
			"InstancedKeyframeBuffer"}) ||
		!requireShader("SkyboxShader", L"SkyBox.fx", {"CubeMapTexture"},
		{"GlobalBuffer", "TransformBuffer"}) ||
		!requireShader("DebugDrawerShader", L"DebugShader.fx",
		{"WorldD", "ViewD", "ProjectionD"}, {}))
		return false;
	if (!ResourceManager::GetInstance().Get<Mesh>(L"Cube") ||
		!ResourceManager::GetInstance().Get<Mesh>(L"Sphere"))
	{
		errorMessage = "Required built-in mesh resources are unavailable";
		return false;
	}
	const auto cubemapPath = locator.Resolve("ENV_FantasySky_01");
	if (!cubemapPath || !IsRegularFile(*cubemapPath))
	{
		errorMessage = "Required cubemap asset is unavailable: ENV_FantasySky_01";
		return false;
	}
	Texture cubemapProbe;
	if (!cubemapProbe.LoadCubemapTexture(cubemapPath->wstring()))
	{
		errorMessage = "Required cubemap asset is invalid: ENV_FantasySky_01";
		return false;
	}

	for (const auto& object : document.objects)
	{
		const bool legacyModelsAllowed = document.migratedFromV1 || allowLegacyModels;
		const auto modelPath = ResolveModelAssetPath(object.assetId, legacyModelsAllowed);
		if (!IsRegularFile(modelPath))
		{
			errorMessage = "Debug preset model is unavailable: " + object.assetId;
			return false;
		}

		const std::string canonicalId = locator.CanonicalId(object.assetId);
		std::shared_ptr<Model> model;
		const auto filename = modelPath.filename().wstring();
		if (filename.size() >= 10 && filename.ends_with(L".asset.xml"))
		{
			auto manifest = dx::LoadModelAssetManifest(modelPath);
			if (!manifest || !IsRegularFile(manifest->meshPath) ||
				(!manifest->materialPath.empty() && !IsRegularFile(manifest->materialPath)) ||
				std::any_of(manifest->animations.begin(), manifest->animations.end(),
					[](const auto& animation) { return !IsRegularFile(animation.path); }))
			{
				errorMessage = "Declared model dependency is unavailable: " + object.assetId;
				return false;
			}
			model = ResourceManager::GetInstance().Load<Model>(
				Utils::StringToWString(canonicalId), modelPath.wstring(), false);
		}
		else if (legacyModelsAllowed)
		{
			// Legacy model bundles are legal only while importing a DXMP v1 map;
			// keep the legacy parser explicit instead of downgrading normal loads.
			model = std::make_shared<Model>();
			auto legacyBase = modelPath;
			if (legacyBase.extension() == L".mesh")
				legacyBase.replace_extension();
			if (!model->LoadLegacy(legacyBase.wstring()))
				model.reset();
		}
		if (!model)
		{
			errorMessage = "Debug preset model could not be loaded: " + object.assetId;
			return false;
		}
		if (!object.animationClip.empty() &&
			!model->GetAnimationByName(Utils::StringToWString(object.animationClip)))
		{
			errorMessage = "Debug preset animation clip is unavailable: " + object.animationClip;
			return false;
		}
	}
	return true;
}

}

Terrain::Terrain()
	: Base(ComponentType::Terrain)
{
	heightMap = std::make_shared<HeightMap>();
	splatting = std::make_shared<Splatting>();
	spaceDivideTree = std::make_shared<SpaceDivideTree>();
	mapRenderer = std::make_shared<MapRenderer>();

	window_flags |= ImGuiWindowFlags_NoResize;
	window_flags |= ImGuiWindowFlags_NoMove;
	window_flags |= ImGuiWindowFlags_NoCollapse;
	window_flags |= ImGuiWindowFlags_NoBringToFrontOnFocus;
}

Terrain::~Terrain()
{
	Release();
}

std::optional<Terrain::TerrainPickHit> Terrain::FindTerrainHit(const Ray& ray) const
{
	if (!spaceDivideTree)
		return std::nullopt;

	std::vector<TerrainPickHit> hits;
	hits.reserve(spaceDivideTree->leafNodeMap.size());
	for (const auto& [nodeIndex, node] : spaceDivideTree->leafNodeMap)
	{
		if (!node || !Collision::CubeToRay(node->boundingBox, ray))
			continue;

		const auto& leafVertices = node->vertices;
		for (std::size_t index = 0; index + 2 < leafNodeIndexList.size(); index += 3)
		{
			const UINT i0 = leafNodeIndexList[index];
			const UINT i1 = leafNodeIndexList[index + 1];
			const UINT i2 = leafNodeIndexList[index + 2];
			if (i0 >= leafVertices.size() || i1 >= leafVertices.size() || i2 >= leafVertices.size())
				continue;

			const Vector3 v0 = leafVertices[i0].position;
			const Vector3 v1 = leafVertices[i1].position;
			const Vector3 v2 = leafVertices[i2].position;
			Vector3 point;
			if (!Collision::RayToFace(ray, v0, v1, v2, &point))
				continue;

			const Vector3 offset = point - ray.origin;
			if (offset.Dot(ray.direction) < 0.0f)
				continue;

			hits.push_back(TerrainPickHit{node, point, offset.Length()});
		}
	}

	const auto nearest = dx::SelectNearestForwardHit(hits,
		[](const TerrainPickHit& hit) { return hit.distance; });
	return nearest ? std::optional<TerrainPickHit>(std::move(hits[*nearest])) : std::nullopt;
}

bool Terrain::CollectBrushSelection(const Vector3& centerPos, float findRange,
	const std::shared_ptr<SectionNode>& pickNode)
{
	if (!spaceDivideTree || !pickNode || !std::isfinite(centerPos.x) ||
		!std::isfinite(centerPos.y) || !std::isfinite(centerPos.z) ||
		!std::isfinite(findRange) || findRange <= 0.0f)
		return false;
	if (pickNode->cornerIndexList.size() < 4 || pickNode->neighborNodeList.size() < 4)
		return false;

	const std::size_t leafNodeCount = spaceDivideTree->leafNodeMap.size();
	const std::size_t vertexCountValue = vertices.size();
	const auto squareDimension = [](std::size_t count) -> std::size_t
	{
		if (count == 0)
			return 0;
		const auto dimension = static_cast<std::size_t>(std::sqrt(static_cast<double>(count)));
		return dimension * dimension == count ? dimension : 0;
	};
	const std::size_t nodeDimension = squareDimension(leafNodeCount);
	const std::size_t vertexDimension = squareDimension(vertexCountValue);
	if (nodeDimension == 0 || vertexDimension == 0)
		return false;

	const auto validCorner = [&](const std::shared_ptr<SectionNode>& node, std::size_t corner) {
		return node && node->cornerIndexList.size() >= 4 &&
			static_cast<std::size_t>(node->cornerIndexList[corner]) < vertexCountValue;
	};
	if (!validCorner(pickNode, 0) || !validCorner(pickNode, 1) ||
		!validCorner(pickNode, 2) || !validCorner(pickNode, 3))
		return false;

	std::shared_ptr<SectionNode> node = pickNode;
	while (node->neighborNodeList[1])
	{
		if (!validCorner(node, 0))
			return false;
		const Vector3& leftTop = vertices[node->cornerIndexList[0]].position;
		if (centerPos.x - findRange >= leftTop.x)
			break;
		node = node->neighborNodeList[1];
		if (node->cornerIndexList.size() < 4 || node->neighborNodeList.size() < 4)
			return false;
	}

	std::shared_ptr<SectionNode> leftTopNode = node;
	while (leftTopNode->neighborNodeList[3])
	{
		if (!validCorner(leftTopNode, 0))
			return false;
		const Vector3& leftTop = vertices[leftTopNode->cornerIndexList[0]].position;
		if (centerPos.z + findRange <= leftTop.z)
			break;
		leftTopNode = leftTopNode->neighborNodeList[3];
		if (leftTopNode->cornerIndexList.size() < 4 || leftTopNode->neighborNodeList.size() < 4)
			return false;
	}

	node = pickNode;
	while (node->neighborNodeList[2])
	{
		if (!validCorner(node, 2))
			return false;
		const Vector3& leftBottom = vertices[node->cornerIndexList[2]].position;
		if (centerPos.z - findRange >= leftBottom.z)
			break;
		node = node->neighborNodeList[2];
		if (node->cornerIndexList.size() < 4 || node->neighborNodeList.size() < 4)
			return false;
	}

	std::shared_ptr<SectionNode> leftBottomNode = node;
	node = pickNode;
	while (node->neighborNodeList[0])
	{
		if (!validCorner(node, 1))
			return false;
		const Vector3& rightTop = vertices[node->cornerIndexList[1]].position;
		if (centerPos.x + findRange <= rightTop.x)
			break;
		node = node->neighborNodeList[0];
		if (node->cornerIndexList.size() < 4 || node->neighborNodeList.size() < 4)
			return false;
	}

	std::shared_ptr<SectionNode> rightTopNode = node;
	while (rightTopNode->neighborNodeList[3])
	{
		if (!validCorner(rightTopNode, 1))
			return false;
		const Vector3& rightTop = vertices[rightTopNode->cornerIndexList[1]].position;
		if (centerPos.z + findRange <= rightTop.z)
			break;
		rightTopNode = rightTopNode->neighborNodeList[3];
		if (rightTopNode->cornerIndexList.size() < 4 || rightTopNode->neighborNodeList.size() < 4)
			return false;
	}

	if (!validCorner(leftTopNode, 0) || !validCorner(leftBottomNode, 2) ||
		!validCorner(rightTopNode, 1))
		return false;

	const std::size_t leftTopIndex = leftTopNode->nodeIndex;
	const std::size_t leftBottomIndex = leftBottomNode->nodeIndex;
	const std::size_t rightTopIndex = rightTopNode->nodeIndex;
	if (leftTopIndex >= leafNodeCount || leftBottomIndex >= leafNodeCount ||
		rightTopIndex >= leafNodeCount)
		return false;

	const std::size_t startRow = leftTopIndex / nodeDimension;
	const std::size_t endRow = leftBottomIndex / nodeDimension;
	const std::size_t startCol = leftTopIndex % nodeDimension;
	const std::size_t endCol = rightTopIndex % nodeDimension;
	if (startRow > endRow || startCol > endCol)
		return false;

	std::vector<SHORT> newNodeIndices;
	newNodeIndices.reserve((endRow - startRow + 1) * (endCol - startCol + 1));
	for (std::size_t row = startRow; row <= endRow; ++row)
		for (std::size_t col = startCol; col <= endCol; ++col)
		{
			const std::size_t index = row * nodeDimension + col;
			if (index >= leafNodeCount || index > static_cast<std::size_t>((std::numeric_limits<SHORT>::max)()))
				return false;
			newNodeIndices.push_back(static_cast<SHORT>(index));
		}

	const std::size_t topLeftVertex = leftTopNode->cornerIndexList[0];
	const std::size_t bottomLeftVertex = leftBottomNode->cornerIndexList[2];
	const std::size_t topRightVertex = rightTopNode->cornerIndexList[1];
	if (topLeftVertex >= vertexCountValue || bottomLeftVertex >= vertexCountValue ||
		topRightVertex >= vertexCountValue)
		return false;

	const std::size_t startVertexRow = topLeftVertex / vertexDimension;
	const std::size_t endVertexRow = bottomLeftVertex / vertexDimension;
	const std::size_t startVertexCol = topLeftVertex % vertexDimension;
	const std::size_t endVertexCol = topRightVertex % vertexDimension;
	if (startVertexRow > endVertexRow || startVertexCol > endVertexCol)
		return false;

	const Circle circle(Vector2(centerPos.x, centerPos.z), findRange);
	std::vector<UINT> newVertexIndices;
	for (std::size_t row = startVertexRow; row <= endVertexRow; ++row)
		for (std::size_t col = startVertexCol; col <= endVertexCol; ++col)
		{
			const std::size_t index = row * vertexDimension + col;
			if (index >= vertexCountValue)
				return false;
			if (Collision::CircleToPoint(circle, vertices[index].position))
				newVertexIndices.push_back(static_cast<UINT>(index));
		}

	updateNodeIdxList = std::move(newNodeIndices);
	updateVertexIdxList = std::move(newVertexIndices);
	return true;
}

// -------------------------------------------------------------------------------
// ------------------------------component functions -----------------------------
// -------------------------------------------------------------------------------

bool Terrain::Init()
{
	Release();
	try
	{
		ready = LoadMapData(L"");
	}
	catch (const std::exception& error)
	{
		statusMessage = "Terrain initialization failed: " + std::string(error.what());
		ReportMapStatus(statusMessage);
		Release();
	}
	return ready;
}

void Terrain::Release()
{
	ready = false;
	evidenceSessionActive = false;
	evidenceSnapshot = EvidenceSessionSnapshot{};
	allowLegacyModelAssets = false;
	ClearEvidenceDebug();
	if (spaceDivideTree)
		spaceDivideTree->Release();
	if (mapRenderer)
		mapRenderer->Release();
	if (heightMap)
		heightMap->Release();
	if (splatting)
		splatting->Release();
	if (shader)
	{
		if (auto diffuse = shader->GetSRV("DiffuseMap"))
			diffuse->SetResource(nullptr);
	}
	texture.reset();
	retiredBaseTexture.reset();
	shader.reset();
	std::vector<PNCTVertex>().swap(vertices);
	std::vector<UINT>().swap(indices);
	std::vector<UINT>().swap(leafNodeIndexList);
	std::vector<Vector3>().swap(faceNormalList);
	std::vector<int>().swap(normalVectorLookTable);
	updateVertexIdxList.clear();
	updateNodeIdxList.clear();
	rowNum = colNum = rowCellNum = colCellNum = vertexCount = faceCount = 0;
	devideTreeDepth = 0;
	currentMapPath.clear();
	baseTexturePath.clear();
	heightMapFilePath.clear();
	splattingDataPath.clear();
	sceneFilePath.clear();
}

void Terrain::Update()
{
	if (!ready)
	{
		UpdateEvidenceDebug();
		return;
	}

	const bool imguiOwnsMouse = ImGui::GetCurrentContext() != nullptr &&
		ImGui::GetIO().WantCaptureMouse;
	{
		if (InputManager::GetInstance().GetMouseState(0) > KeyState::UP && !imguiOwnsMouse)
		{
			auto mainCamera = CameraManager::GetInstance().GetMainCamera();
			if (!mainCamera)
				return;
			auto& ray = mainCamera->GetRay();
			const auto pickHit = FindTerrainHit(ray);

			if (pickHit)
			{
				const Vector3& pickPoint = pickHit->point;
				auto pickNode = pickHit->node;
				evidencePickFound = true;
				evidencePickPoint = pickPoint;
				evidencePickDistance = pickHit->distance;
				evidencePickNode = pickNode ? pickNode->nodeIndex : 0u;
				preparedEvidenceView = PortfolioEvidenceView::Count;
				switch (mode)
				{
				case(Mode_Height):
					if (!CollectBrushSelection(pickPoint, brushSize, pickNode))
					{
						statusMessage = "Terrain brush selection failed";
						break;
					}
					heightMap->UpdateVertexHeight(vertices, updateVertexIdxList, pickPoint, brushSize);
					break;
				case(Mode_Splatting):
					if (!CollectBrushSelection(pickPoint, brushSize, pickNode))
					{
						statusMessage = "Terrain brush selection failed";
						break;
					}
					if (!splatting->TillingTexture(pickPoint, brushSize, vertices,
						updateVertexIdxList))
						statusMessage = "Splat alpha texture update failed";
					break;
				case(Mode_Object):
					if(InputManager::GetInstance().GetMouseState(0) == KeyState::PUSH)
						spaceDivideTree->SpawnObject(pickPoint);
					break;
				default:
					break;
				}

				// update vertex buffer

				if(mode != Mode_Object && mode != Mode_ObjPicking &&
					!updateNodeIdxList.empty())
					spaceDivideTree->UpdateVertex(updateNodeIdxList);
			}
			switch (mode)
			{
			case(Mode_ObjPicking):
				if (InputManager::GetInstance().GetMouseState(0) == KeyState::PUSH)
					spaceDivideTree->ObjectPicking(ray);
				break;
			default:
				break;
			}
		}
	}

	spaceDivideTree->Update();
	mapRenderer->Update();
	UpdateEvidenceDebug();
}

void Terrain::PostUpdate()
{
	if (ImGui::BeginMainMenuBar())
	{
		if (ImGui::BeginMenu("File"))
		{
			if (ImGui::MenuItem("Save"))
			{
				if (EndEvidenceSession(true))
				{
					save = true;
					load = false;
					create = false;
				}
				ImGuiFileDialog::Instance()->Close();
			}
			if (ImGui::MenuItem("Load"))
			{
				if (EndEvidenceSession(true))
				{
					load = true;
					save = false;
					create = false;
				}
				ImGuiFileDialog::Instance()->Close();
			}
			if (ImGui::MenuItem("Create"))
			{
				if (EndEvidenceSession(true))
				{
					create = true;
					save = false;
					load = false;
				}
				ImGuiFileDialog::Instance()->Close();
			}
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu("View"))
		{
			ImGui::MenuItem("Debug View", nullptr, &showEvidenceInspector);
			ImGui::EndMenu();
		}
		ImGui::EndMainMenuBar();
	}

	if(ImGui::Begin("Terrain", nullptr, window_flags))
	{
		// save, load, create
		{
			if (save)
			{
				const auto mapRoot = dx::AssetLocator::Instance().Root() / L"MapData";
				const std::string saveDialogTitle = "Save DXMP v" +
					std::to_string(dx::MapDocument::CurrentVersion);
				ImGuiFileDialog::Instance()->OpenDialog("SaveMap", saveDialogTitle,
					".dxmap", mapRoot.string());

				if (ImGuiFileDialog::Instance()->Display("SaveMap", ImGuiWindowFlags_NoCollapse,
					FileDialogMinSize(), FileDialogMaxSize()))
				{
					if (ImGuiFileDialog::Instance()->IsOk())
					{
						std::string filePath = ImGuiFileDialog::Instance()->GetCurrentPath();
						std::string fileName = ImGuiFileDialog::Instance()->GetCurrentFileName();

						std::wstring fullFileName = Utils::StringToWString(filePath + "\\" + fileName);

						SaveMapData(fullFileName);
					}

					// close
					ImGuiFileDialog::Instance()->Close();

					save = false;
				}
			}
			if (load)
			{
				const auto mapRoot = dx::AssetLocator::Instance().Root() / L"MapData";
				ImGuiFileDialog::Instance()->OpenDialog("LoadMap", "Choose DXMP or legacy map", ".dxmap,.mapData", mapRoot.string());

				// display
				if (ImGuiFileDialog::Instance()->Display("LoadMap", ImGuiWindowFlags_NoCollapse,
					FileDialogMinSize(), FileDialogMaxSize()))
				{
					// action if OK
					if (ImGuiFileDialog::Instance()->IsOk())
					{
						std::string filePath = ImGuiFileDialog::Instance()->GetCurrentPath();
						std::string fileName = ImGuiFileDialog::Instance()->GetCurrentFileName();

						std::wstring fullFileName = Utils::StringToWString(filePath + "\\" + fileName);

						LoadMapData(fullFileName);
					}

					// close
					ImGuiFileDialog::Instance()->Close();

					load = false;
				}
			}
			if (create)
			{
				ImGui::OpenPopup("Create");

				if (ImGui::BeginPopup("Create"))
				{
					ImGui::InputFloat("HeightScale", &mapDataDesc.heightScale);
					ImGui::InputInt("DivideTreeDepth", &mapDataDesc.devideTreeDepth);
					ImGui::InputFloat("CellDistance", &mapDataDesc.cellDistance);
					ImGui::InputInt("Row, Col Num", (int*)&mapDataDesc.rowNum);
					mapDataDesc.colNum = mapDataDesc.rowNum;

					if (ImGui::Button("Create"))
					{
						if (EndEvidenceSession(true) && LoadMapData(L""))
							create = false;
					}
					if (ImGui::Button("Cancel"))
						create = false;

					ImGui::EndPopup();
				}
			}
		}


		ImGui::SetWindowSize("Terrain", ImVec2(350, Global::g_windowHeight));
		ImGui::SetWindowPos("Terrain", ImVec2(Global::g_windowWidth - 350, 0));
		if (!statusMessage.empty())
			ImGui::TextWrapped("%s", statusMessage.c_str());

		if (ImGui::RadioButton("Object", mode == Mode::Mode_Object))
		{
			mode = Mode::Mode_Object;
		}ImGui::SameLine();
		if (ImGui::RadioButton("Obj Picking", mode == Mode::Mode_ObjPicking))
		{
			mode = Mode::Mode_ObjPicking;
		}ImGui::SameLine();
		if (ImGui::RadioButton("Height", mode == Mode::Mode_Height))
		{
			mode = Mode::Mode_Height;
		}ImGui::SameLine();
		if (ImGui::RadioButton("Texture", mode == Mode::Mode_Splatting))
		{
			mode = Mode::Mode_Splatting;
		}

		ImGui::Dummy(ImVec2(0.0f, 10.0f));

		if (mode == Mode::Mode_Splatting)
			ShowDefaultTextureUI();

		if (mode == Mode::Mode_Splatting || mode == Mode::Mode_Height)
		{
			ImGui::Text("Set Brush");
			ImGui::SliderFloat("Brush Size", &brushSize, 10, 100);
		}

		switch (mode)
		{
		case Mode_Height:
			heightMap->ShowUI();
			break;
		case Mode_Splatting:
			splatting->ShowUI();
			break;
		case Mode_Object:
			spaceDivideTree->ShowObjectUI();
			break;
		case Mode_ObjPicking:
			spaceDivideTree->ShowObjectPickingUI();
			break;
		default:
			break;
		}

		ImGui::End();
	}

	if (showEvidenceInspector)
		DrawEvidenceInspector();
	else
	{
		EndEvidenceSession(false);
		ClearEvidenceDebug();
	}
}

void Terrain::ShowDefaultTextureUI()
{
	ImGui::Separator();
	ImGui::TextUnformatted("Default Terrain Texture");
	if (texture)
		ImGui::Image(texture->GetShaderResourceView().Get(), ImVec2(72.0f, 72.0f));
	ImGui::SameLine();
	ImGui::BeginGroup();
	ImGui::TextUnformatted("Base layer below Texture 1-4");
	ImGui::Text("Asset: %s", baseTextureAssetId.c_str());
	if (ImGui::Button("Change default texture..."))
	{
		const auto textureRoot = dx::AssetLocator::Instance().Root() / L"Textures";
		ImGuiFileDialog::Instance()->OpenDialog("TerrainDefaultTexture",
			"Select default terrain texture",
			"Image files (*.png *.gif *.jpg *.jpeg *.dds){.png,.gif,.jpg,.jpeg,.dds}",
			textureRoot.string());
	}
	ImGui::EndGroup();

	if (ImGuiFileDialog::Instance()->Display("TerrainDefaultTexture", ImGuiWindowFlags_NoCollapse,
		FileDialogMinSize(), FileDialogMaxSize()))
	{
		if (ImGuiFileDialog::Instance()->IsOk())
		{
			const std::string selectedFileName = ImGuiFileDialog::Instance()->GetFilePathName();
			if (!selectedFileName.empty())
			{
				const std::filesystem::path selected(selectedFileName);
				auto replacement = std::make_shared<Texture>();
				if (replacement->Load(selected.wstring()))
				{
					std::error_code error;
					auto relative = std::filesystem::relative(
						selected, dx::AssetLocator::Instance().Root(), error);
					auto diffuse = shader ? shader->GetSRV("DiffuseMap") : nullptr;
					if (!diffuse || FAILED(diffuse->SetResource(replacement->GetShaderResourceView().Get())))
					{
						statusMessage = "Default terrain texture could not be bound: " + selected.string();
						ReportMapStatus(statusMessage);
						ImGuiFileDialog::Instance()->Close();
						return;
					}
					retiredBaseTexture = std::move(texture);
					texture = std::move(replacement);
					baseTextureAssetId = error ? selected.generic_string() : relative.generic_string();
					baseTexturePath = selected.wstring();
					statusMessage = "Default terrain texture changed: " + baseTextureAssetId;
				}
				else
				{
					statusMessage = "Default terrain texture could not be loaded: " + selected.string();
					ReportMapStatus(statusMessage);
				}
			}
		}
		ImGuiFileDialog::Instance()->Close();
	}
}

void Terrain::Render()
{
	if (!ready)
		return;

	const Cube bounds = ComputeTerrainBounds();
	if (!mapRenderer->BeginShadow(bounds))
	{
		ReportMapStatus("Terrain shadow pass could not begin");
		return;
	}
	RenderContext shadowContext{RenderPass::Shadow, mapRenderer->GetShadowCamera()};
	spaceDivideTree->Render(shadowContext);
	SceneManager::GetInstance().GetCurrentScene()->RenderShadowMap(shadowContext);
	if (!mapRenderer->EndShadow())
	{
		ReportMapStatus("Terrain shadow pass could not finish");
		return;
	}

	spaceDivideTree->Render({RenderPass::Main, CameraManager::GetInstance().GetMainCamera().get()});

	mapRenderer->Render();
}

bool Terrain::SaveMapData(const std::wstring& requestedPath)
{
	if (requestedPath.empty())
		return false;
	std::filesystem::path path(requestedPath);
	if (path.extension().empty()) path.replace_extension(L".dxmap");

	dx::MapDocument document = BuildDocument();

	const auto result = document.Save(path);
	if (!result)
	{
		statusMessage = "Save failed: " + result.status.message;
		ReportMapStatus(statusMessage);
		return false;
	}
	currentMapPath = path;
	statusMessage = "Saved DXMP v" + std::to_string(dx::MapDocument::CurrentVersion) +
		": " + path.string();

	auto heightPreview = path;
	heightPreview.replace_extension(L".height-preview.png");
	heightMap->SaveHeightMap(heightPreview.wstring());
	auto splatPreview = path;
	splatPreview.replace_extension(L".splat-preview.png");
	splatting->SaveAlphaTexture(splatPreview.wstring());
	return true;
}

dx::MapDocument Terrain::BuildDocument() const
{
	dx::MapDocument document;
	document.settings.width = colNum;
	document.settings.height = rowNum;
	document.settings.treeDepth = static_cast<std::uint32_t>(devideTreeDepth);
	document.settings.cellDistance = cellDistance;
	document.settings.importHeightScale = heightScale;
	document.baseTextureAssetId = baseTextureAssetId;
	document.splatTextureAssetIds = splatting->GetTextureAssetIds();
	document.worldHeights = heightMap->GetWorldHeights();
	document.splatRgba = splatting->GetRgba();
	document.objects = spaceDivideTree->ExportObjects();
	return document;
}

bool Terrain::LoadMapData(const std::wstring& requestedPath)
{
	try
	{
	dx::MapDocument document;
	std::filesystem::path path(requestedPath);
	if (requestedPath.empty())
	{
		if (mapDataDesc.devideTreeDepth < 0)
		{
			statusMessage = "Invalid map settings: tree depth cannot be negative";
			ReportMapStatus(statusMessage);
			return false;
		}
		document.settings.width = static_cast<std::uint32_t>(mapDataDesc.colNum);
		document.settings.height = static_cast<std::uint32_t>(mapDataDesc.rowNum);
		document.settings.treeDepth = static_cast<std::uint32_t>(mapDataDesc.devideTreeDepth);
		document.settings.cellDistance = mapDataDesc.cellDistance;
		document.settings.importHeightScale = mapDataDesc.heightScale;
		document.baseTextureAssetId = DefaultTerrainAssetId;
		document.splatTextureAssetIds = {
			CheckerboardAssetId, CheckerboardAssetId, CheckerboardAssetId, CheckerboardAssetId};
		const auto count = static_cast<size_t>(document.settings.width) * document.settings.height;
		document.worldHeights.assign(count, 0.0f);
		document.splatRgba.assign(count * 4u, 0u);
	}
	else
	{
		const auto result = dx::MapDocument::Load(path);
		if (!result)
		{
			statusMessage = "Load failed: " + result.status.message;
			ReportMapStatus(statusMessage);
			return false;
		}
		document = result.document;
	}

	const std::string successMessage = document.migratedFromV1
		? "Loaded legacy v1 map (next save writes DXMP v" +
		std::to_string(dx::MapDocument::CurrentVersion) + ")" :
		(requestedPath.empty() ? "Created a new map" :
			"Loaded DXMP v" + std::to_string(dx::MapDocument::CurrentVersion) +
			": " + path.string());
	return ApplyMapDocument(document, path, false, successMessage);
	}
	catch (const std::exception& error)
	{
		statusMessage = "Map load failed: " + std::string(error.what());
		ReportMapStatus(statusMessage);
		return false;
	}
}

bool Terrain::ApplyMapDocument(const dx::MapDocument& document,
	const std::filesystem::path& sourcePath, bool strictObjectAssets,
	const std::string& successMessage, bool restoreOnFailure,
	bool allowLegacyModels)
{
	std::optional<EvidenceSessionSnapshot> previousSnapshot;
	if (restoreOnFailure && ready)
	{
		try
		{
			previousSnapshot.emplace();
			CaptureSessionSnapshot(*previousSnapshot);
		}
		catch (const std::exception& error)
		{
			statusMessage = "Map replacement snapshot failed: " + std::string(error.what());
			ReportMapStatus(statusMessage);
			return false;
		}
	}

	try
	{
		const bool applied = ApplyMapDocumentInternal(document, sourcePath,
			strictObjectAssets, successMessage, false, allowLegacyModels);
		if (!applied && previousSnapshot && !ready)
		{
			try
			{
				if (!RestoreSessionSnapshot(*previousSnapshot, "Restored previous map"))
					return false;
			}
			catch (const std::exception& error)
			{
				ReportMapStatus("Previous map restoration failed: " + std::string(error.what()));
				return false;
			}
		}
		return applied;
	}
	catch (const std::exception& error)
	{
		if (previousSnapshot && !ready)
		{
			try
			{
				if (RestoreSessionSnapshot(*previousSnapshot, "Restored previous map"))
					return false;
			}
			catch (const std::exception& restoreError)
			{
				ReportMapStatus("Previous map restoration failed: " + std::string(restoreError.what()));
			}
		}
		ReportMapStatus("Map replacement failed: " + std::string(error.what()));
		return false;
	}
}

bool Terrain::ApplyMapDocumentInternal(const dx::MapDocument& document,
	const std::filesystem::path& sourcePath, bool strictObjectAssets,
	const std::string& successMessage, bool restoreOnFailure,
	bool allowLegacyModels)
{
	(void)strictObjectAssets;
	const auto validation = dx::Validate(document.settings);
	if (!validation)
	{
		statusMessage = "Invalid map settings: " + validation.message;
		ReportMapStatus(statusMessage);
		return false;
	}

	const size_t expectedVertexCount = static_cast<size_t>(document.settings.width) *
		document.settings.height;
	if (!document.migratedFromV1 && document.worldHeights.size() != expectedVertexCount)
	{
		statusMessage = "Height data size does not match map settings";
		ReportMapStatus(statusMessage);
		return false;
	}
	if (!document.migratedFromV1 && document.splatRgba.size() != expectedVertexCount * 4u)
	{
		statusMessage = "Splat data size does not match map settings";
		ReportMapStatus(statusMessage);
		return false;
	}
	if (!document.migratedFromV1 && std::any_of(document.worldHeights.begin(),
		document.worldHeights.end(), [](float value) { return !std::isfinite(value); }))
	{
		statusMessage = "Height data contains a non-finite value";
		ReportMapStatus(statusMessage);
		return false;
	}
	for (const auto& object : document.objects)
	{
		const auto finite = [](const dx::Float3& value)
		{
			return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
		};
		if (object.assetId.empty() || !finite(object.transform.position) ||
			!finite(object.transform.rotationRadians) || !finite(object.transform.scale) ||
			object.transform.scale.x <= 0.0f || object.transform.scale.y <= 0.0f ||
			object.transform.scale.z <= 0.0f)
		{
			statusMessage = "Object transform data is invalid";
			ReportMapStatus(statusMessage);
			return false;
		}
	}
	std::string assetError;
	if (!ValidateMapResources(document, sourcePath, assetError, allowLegacyModels))
	{
		statusMessage = assetError;
		ReportMapStatus(statusMessage);
		return false;
	}

	const std::filesystem::path mapPath = sourcePath;
	if (document.baseTextureAssetId.empty())
	{
		statusMessage = "Map does not declare a base terrain texture";
		ReportMapStatus(statusMessage);
		return false;
	}
	const std::string effectiveBaseTextureId = document.baseTextureAssetId;
	const std::filesystem::path effectiveBaseTexturePath =
		ResolveStoredPath(effectiveBaseTextureId, mapPath);
	if (!IsRegularFile(effectiveBaseTexturePath))
	{
		statusMessage = "Required terrain texture is unavailable: " + effectiveBaseTextureId;
		ReportMapStatus(statusMessage);
		return false;
	}

	std::filesystem::path newHeightMapPath;
	std::filesystem::path newSplattingDataPath;
	std::filesystem::path newSceneFilePath;
	if (document.migratedFromV1)
	{
		newHeightMapPath = ResolveStoredPath(document.legacySources.heightMapPath, mapPath);
		newSplattingDataPath = ResolveStoredPath(document.legacySources.splatDescriptorPath, mapPath);
		newSceneFilePath = ResolveStoredPath(document.legacySources.scenePath, mapPath);
		if (!IsRegularFile(newHeightMapPath) || !IsRegularFile(newSplattingDataPath) ||
			(!document.legacySources.scenePath.empty() && !IsRegularFile(newSceneFilePath)))
		{
			statusMessage = "Legacy map sidecar data is unavailable";
			ReportMapStatus(statusMessage);
			return false;
		}
	}

	std::optional<EvidenceSessionSnapshot> previousSnapshot;
	if (restoreOnFailure && ready)
	{
		try
		{
			previousSnapshot.emplace();
			CaptureSessionSnapshot(*previousSnapshot);
		}
		catch (const std::exception& error)
		{
			statusMessage = "Map replacement snapshot failed: " + std::string(error.what());
			ReportMapStatus(statusMessage);
			return false;
		}
	}
	const auto restorePrevious = [&]() -> bool
	{
		if (!previousSnapshot)
			return false;
		try
		{
			return RestoreSessionSnapshot(*previousSnapshot, "Restored previous map");
		}
		catch (const std::exception& error)
		{
			ReportMapStatus("Previous map restoration failed: " + std::string(error.what()));
			return false;
		}
	};

	// Release the previous generation before allocating a large replacement.
	// The retired texture keeps any ImGui preview from referencing a destroyed
	// resource during the current frame.
	ready = false;
	if (shader)
	{
		if (auto diffuse = shader->GetSRV("DiffuseMap"))
			diffuse->SetResource(nullptr);
	}
	retiredBaseTexture = std::move(texture);
	if (mapRenderer)
		mapRenderer->Release();
	if (spaceDivideTree)
		spaceDivideTree->Release();
	std::vector<PNCTVertex>().swap(vertices);
	std::vector<UINT>().swap(indices);
	std::vector<UINT>().swap(leafNodeIndexList);
	std::vector<Vector3>().swap(faceNormalList);
	std::vector<int>().swap(normalVectorLookTable);

	rowNum = document.settings.height;
	colNum = document.settings.width;
	devideTreeDepth = static_cast<int>(document.settings.treeDepth);
	cellDistance = document.settings.cellDistance;
	heightScale = document.settings.importHeightScale;
	baseTextureAssetId = effectiveBaseTextureId;
	currentMapPath = mapPath;
	baseTexturePath = effectiveBaseTexturePath.wstring();
	heightMapFilePath = newHeightMapPath.wstring();
	splattingDataPath = newSplattingDataPath.wstring();
	sceneFilePath = newSceneFilePath.wstring();

	shader = ResourceManager::GetInstance().Load<Shader>(
		L"MapToolShader", L"Shader/MapToolShader/MapToolShader.fx");
	texture = ResourceManager::GetInstance().Load<Texture>(
		Utils::StringToWString(baseTextureAssetId), baseTexturePath, false);
	if (!shader || !texture)
	{
		statusMessage = "Required terrain shader or base texture is unavailable";
		ReportMapStatus(statusMessage);
		if (restoreOnFailure && previousSnapshot && !restorePrevious())
			ready = false;
		return false;
	}
	if (auto diffuse = shader->GetSRV("DiffuseMap");
		!diffuse || !texture->GetShaderResourceView() ||
		FAILED(diffuse->SetResource(texture->GetShaderResourceView().Get())))
	{
		statusMessage = "Terrain shader does not expose a usable diffuse texture slot";
		ReportMapStatus(statusMessage);
		if (restoreOnFailure && previousSnapshot && !restorePrevious())
			ready = false;
		return false;
	}

	const std::vector<float>* embeddedHeights = document.migratedFromV1
		? nullptr : &document.worldHeights;
	if (!heightMap->Init(rowNum, colNum, heightScale, heightMapFilePath, embeddedHeights))
	{
		statusMessage = "Height data is invalid";
		ReportMapStatus(statusMessage);
		if (restoreOnFailure && previousSnapshot && !restorePrevious())
			ready = false;
		return false;
	}
	rowCellNum = rowNum - 1u;
	colCellNum = colNum - 1u;
	vertexCount = rowNum * colNum;
	faceCount = rowCellNum * colCellNum * 2u;

	if (document.migratedFromV1)
	{
		if (!splatting->Init(splattingDataPath, static_cast<int>(rowNum), static_cast<int>(colNum),
			document.migratedFromV1))
		{
			statusMessage = "Legacy splat data is invalid or unavailable";
			ReportMapStatus(statusMessage);
			if (restoreOnFailure && previousSnapshot && !restorePrevious())
				ready = false;
			return false;
		}
	}
	else if (!splatting->Init(static_cast<int>(rowNum), static_cast<int>(colNum),
		document.splatTextureAssetIds, document.splatRgba))
	{
		statusMessage = "Splat data is invalid";
		ReportMapStatus(statusMessage);
		if (restoreOnFailure && previousSnapshot && !restorePrevious())
			ready = false;
		return false;
	}

	CreateVertexData();
	CreateIndexData();
	InitFaceNormal();
	GenNormalLookupTable();
	CalcPerVertexNormalsFastLookup();
	if (!splatting->SetVertexByTexture(vertices))
	{
		statusMessage = "Splat data could not be applied to terrain vertices (vertices=" +
			std::to_string(vertices.size()) + ", rgba=" +
			std::to_string(splatting->GetRgba().size()) + ")";
		ReportMapStatus(statusMessage);
		if (restoreOnFailure && previousSnapshot && !restorePrevious())
			ready = false;
		return false;
	}
	if (!spaceDivideTree->Init(shared_from_this(), document.migratedFromV1 || allowLegacyModels))
	{
		statusMessage = "Terrain space partition could not be initialized";
		ReportMapStatus(statusMessage);
		if (restoreOnFailure && previousSnapshot && !restorePrevious())
			ready = false;
		return false;
	}
	if (!document.migratedFromV1)
	{
		const bool objectsImported = spaceDivideTree->ImportObjects(
			document.objects, document.migratedFromV1 || allowLegacyModels);
		if (!objectsImported)
		{
			statusMessage = "One or more object assets could not be restored";
			ReportMapStatus(statusMessage);
			if (restoreOnFailure && previousSnapshot && !restorePrevious())
				ready = false;
			return false;
		}
	}
	CreateLeafNodeIndexList();
	if (!mapRenderer->Init(ComputeTerrainBounds()))
	{
		statusMessage = "Terrain renderer could not be initialized";
		ReportMapStatus(statusMessage);
		if (restoreOnFailure && previousSnapshot && !restorePrevious())
			ready = false;
		return false;
	}
	if (spaceDivideTree->evidenceDebugDraw)
		spaceDivideTree->evidenceDebugDraw->Clear();
	spaceDivideTree->SetMainShaderPass(0u);
	evidencePickFound = false;
	preparedEvidenceView = PortfolioEvidenceView::Count;
	evidenceFrame = 0;
	statusMessage = successMessage;
	this->allowLegacyModelAssets = document.migratedFromV1 || allowLegacyModels;
	ready = true;
	return true;
}

// -------------------------------------------------------------------------------
// ------------------------------private functions -------------------------------
// -------------------------------------------------------------------------------

Cube Terrain::ComputeTerrainBounds() const
{
	Cube result;
	if (vertices.empty())
		return result;
	Vector3 minimum = vertices.front().position;
	Vector3 maximum = vertices.front().position;
	for (const auto& vertex : vertices)
	{
		if (vertex.position.x < minimum.x) minimum.x = vertex.position.x;
		if (vertex.position.y < minimum.y) minimum.y = vertex.position.y;
		if (vertex.position.z < minimum.z) minimum.z = vertex.position.z;
		if (vertex.position.x > maximum.x) maximum.x = vertex.position.x;
		if (vertex.position.y > maximum.y) maximum.y = vertex.position.y;
		if (vertex.position.z > maximum.z) maximum.z = vertex.position.z;
	}
	if (minimum.y == maximum.y) maximum.y += 1.0f;
	result.SetCube(minimum, maximum);
	return result;
}

void Terrain::CreateVertexData()
{
	vertices.resize(vertexCount);

	float fOffSetU = 1.0f / (colNum - 1);
	float fOffSetV = 1.0f / (rowNum - 1);
	float fHalfCols = (colCellNum) * 0.5f;
	float fHalfRows = (rowCellNum) * 0.5f;

	float tY;
	for (int iRow = 0; iRow < rowNum; iRow++)
	{
		for (int iCol = 0; iCol < colNum; iCol++)
		{
			int  iVertexIndex = iRow * colNum + iCol;

			vertices[iVertexIndex].position.x = (iCol - fHalfCols) * cellDistance;
			vertices[iVertexIndex].position.z = -((iRow - fHalfRows) * cellDistance);

			tY = heightMap->GetHeightByIdx(iVertexIndex);
			vertices[iVertexIndex].position.y = tY;

			vertices[iVertexIndex].normal = Vector3(0,1,0);
			vertices[iVertexIndex].color = Vector4(0, 0, 0, 0);
			vertices[iVertexIndex].uv = Vector2(iCol * fOffSetU, iRow * fOffSetV);
		}
	}
}

void Terrain::CreateIndexData()
{
	indices.resize(faceCount * 3);

	int iIndex = 0;
	for (int iRow = 0; iRow < rowCellNum; ++iRow)
	{
		for (int iCol = 0; iCol < colCellNum; ++iCol)
		{
			int nextCol = iCol + 1;
			int nextRow = iRow + 1;

			indices[iIndex + 0] = iRow * colNum + iCol;
			indices[iIndex + 1] = iRow * colNum + nextCol;
			indices[iIndex + 2] = nextRow * colNum + iCol;

			indices[iIndex + 3] = indices[iIndex + 2];
			indices[iIndex + 4] = indices[iIndex + 1];
			indices[iIndex + 5] = nextRow * colNum + nextCol;

			iIndex += 6;
		}
	}
}

void Terrain::InitFaceNormal()
{
	faceNormalList.resize(faceCount);

	for (int i = 0; i < faceCount; i++)
		faceNormalList[i] = Vector3(0, 0, 0);
}

void Terrain::GenNormalLookupTable()
{
	if (normalVectorLookTable.size() > 0)
	{
		normalVectorLookTable.clear();
		normalVectorLookTable.shrink_to_fit();
	}
	UINT buffersize = rowNum * colNum * 6;
	normalVectorLookTable.resize(buffersize);

	for (int i = 0; i < buffersize; i++)
		normalVectorLookTable[i] = -1;

	for (int i = 0; i < faceCount; i++)
	{
		for (int j = 0; j < 3; j++)
		{
			for (int k = 0; k < 6; k++)
			{
				UINT vertex = indices[i * 3 + j];
				if (normalVectorLookTable[vertex * 6 + k] == -1)
				{
					normalVectorLookTable[vertex * 6 + k] = i;
					break;
				}
			}
		}
	}
}

void Terrain::CalcPerVertexNormalsFastLookup()
{
	CalcFaceNormals();

	int j = 0;
	for (int i = 0; i < vertexCount; i++)
	{
		Vector3 avgNormal;
		avgNormal = Vector3(0.0f, 0.0f, 0.0f);

		for (j = 0; j < 6; j++)
		{
			int triIndex;
			triIndex = normalVectorLookTable[i * 6 + j];

			if (triIndex != -1)
				avgNormal += faceNormalList[triIndex];
			else
				break;
		}

		_ASSERT(j > 0);
		avgNormal.x /= (float)j;
		avgNormal.y /= (float)j;
		avgNormal.z /= (float)j;
		avgNormal.Normalize();

		vertices[i].normal = avgNormal;
	}

	//CalcVertexColor(Vector3(0,-1,0));
}

void Terrain::CalcFaceNormals()
{
	int j = 0;
	for (int i = 0; i < faceCount * 3; i += 3)
	{
		DWORD i0 = indices[i];
		DWORD i1 = indices[i + 1];
		DWORD i2 = indices[i + 2];
		faceNormalList[j] = ComputeFaceNormal(i0, i1, i2);
		++j;
	}
}

Vector3 Terrain::ComputeFaceNormal(DWORD dwIndex0, DWORD dwIndex1, DWORD dwIndex2)
{
	Vector3 vNormal;
	Vector3 v0 = vertices[dwIndex1].position - vertices[dwIndex0].position;
	Vector3 v1 = vertices[dwIndex2].position - vertices[dwIndex0].position;

	v0.Cross(v1, vNormal);
	vNormal.Normalize();

	return vNormal;
}

void Terrain::CreateLeafNodeIndexList()
{
	const UINT leafRowCellNum = (rowNum - 1u) >> static_cast<UINT>(devideTreeDepth);

	leafNodeIndexList.resize(leafRowCellNum * leafRowCellNum * 6);

	UINT colNum = leafRowCellNum + 1;

	UINT iIndex = 0;
	for (int iRow = 0; iRow < leafRowCellNum; ++iRow)
	{
		for (int iCol = 0; iCol < leafRowCellNum; ++iCol)
		{
			int nextCol = iCol + 1;
			int nextRow = iRow + 1;

			leafNodeIndexList[iIndex + 0] = iRow * colNum + iCol;
			leafNodeIndexList[iIndex + 1] = iRow * colNum + nextCol;
			leafNodeIndexList[iIndex + 2] = nextRow * colNum + iCol;

			leafNodeIndexList[iIndex + 3] = leafNodeIndexList[iIndex + 2];
			leafNodeIndexList[iIndex + 4] = leafNodeIndexList[iIndex + 1];
			leafNodeIndexList[iIndex + 5] = nextRow * colNum + nextCol;

			iIndex += 6;
		}
	}
}

void Terrain::CalcVertexColor(Vector3 vLightDir)
{
	for (int iRow = 0; iRow < rowNum; iRow++)
	{
		for (int iCol = 0; iCol < colNum; iCol++)
		{

			int  iVertexIndex = iRow * colNum + iCol;

			float fDot = vLightDir.Dot(vertices[iVertexIndex].normal);

			vertices[iVertexIndex].color *= fDot;
			vertices[iVertexIndex].color.w = 0.0f;
		}
	}
}
