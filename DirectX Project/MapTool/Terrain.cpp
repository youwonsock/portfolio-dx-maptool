#include "pch.h"
#include "Terrain.h"

#include "SpaceDivideTree.h"
#include "SectionNode.h"

#include "HeightMap.h"
#include "Splatting.h"
#include "MapRenderer.h"
#include "Picking.h"
#include "ObjectManager.h"
#include "DebugDrawer.h"
#include "StaticLOD.h"
#include "DXCore/AssetLocator.h"
#include "DXCore/BinaryIO.h"
#include "DXCore/ModelAssetManifest.h"
#include "Engine/Material.h"
#include "Engine/Model.h"
#include "Engine/ModelRenderer.h"
#include "Engine/Texture.h"

#include <cmath>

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
	float spacing, float scale, const std::vector<std::string>& animationClips)
{
	const float half = static_cast<float>(side - 1) * 0.5f;
	for (int row = 0; row < side; ++row)
	{
		for (int col = 0; col < side; ++col)
		{
			const size_t index = static_cast<size_t>(row) * side + col;
			const std::string clip = animationClips.empty()
				? std::string{} : animationClips[index % animationClips.size()];
			const float yaw = animationClips.size() > 1
				? static_cast<float>((index % 4u) * 90u) : 0.0f;
			objects.push_back(MakeEvidenceKnight(
				(static_cast<float>(col) - half) * spacing,
				(static_cast<float>(row) - half) * spacing, yaw, scale, clip));
		}
	}
}
}



// todo : desc를 이용한 초기화를 load로 이전 예정
Terrain::Terrain()
	: Base(ComponentType::Terrain)
{
	// 생성자에서 초기화 할 것들
	{
		heightMap = std::make_shared<HeightMap>();
		splatting = std::make_shared<Splatting>();
		spaceDivideTree = std::make_shared<SpaceDivideTree>();
		picking = std::make_shared<Picking>();
		mapRenderer = std::make_shared<MapRenderer>();

		window_flags |= ImGuiWindowFlags_NoResize;
		window_flags |= ImGuiWindowFlags_NoMove;
		window_flags |= ImGuiWindowFlags_NoCollapse;
		window_flags |= ImGuiWindowFlags_NoBringToFrontOnFocus;
	}
}

Terrain::~Terrain()
{
	Release();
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
			const auto pickHit = picking->FindPickFace(ray, leafNodeIndexList, spaceDivideTree->leafNodeMap);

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
					picking->FindChangeVertex(pickPoint, brushSize, spaceDivideTree->leafNodeMap.size(), pickNode, vertices);
					heightMap->UpdateVertexHeight(vertices, picking->UpdateVertexIdxList, pickPoint, brushSize);
					break;
				case(Mode_Splatting):
					picking->FindChangeVertex(pickPoint, brushSize, spaceDivideTree->leafNodeMap.size(), pickNode, vertices);
					if (!splatting->TillingTexture(pickPoint, brushSize, vertices,
						picking->UpdateVertexIdxList))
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

				if(mode != Mode_Object && mode != Mode_ObjPicking)
					spaceDivideTree->UpdateVertex(picking->UpdateNodeIdxList);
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

bool save = false;
bool load = false;
bool create = false;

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
	case PortfolioEvidenceView::Animation:
		camera.position = Vector3(0.0f, 70.0f, -150.0f);
		camera.rotation = Vector3(20.0f, 0.0f, 0.0f);
		camera.farRange = 1600.0f;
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
	else if (view == PortfolioEvidenceView::Animation)
	{
		AddEvidenceKnightGrid(preset.document.objects, 16, 8.0f, 0.04f,
			{"idle", "run", "slash", "Knight"});
	}
	else if (view == PortfolioEvidenceView::GpuInstancing)
	{
		AddEvidenceKnightGrid(preset.document.objects, 32, 8.0f, 0.035f, {"idle"});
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
		"Animation", "GPU Instancing", "Normal Mapping", "Environment Mapping",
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
	else if (view == PortfolioEvidenceView::Animation)
	{
		std::shared_ptr<Model> animatedModel;
		std::uint32_t instances = 0;
		for (const auto& object : spaceDivideTree->objectManager->objectList)
		{
			if (!object || !object->GetModelRenderer()) continue;
			auto model = object->GetModelRenderer()->GetModel();
			if (model && model->HasAnimation())
			{
				if (!animatedModel) animatedModel = model;
				if (model == animatedModel) ++instances;
			}
		}
		if (animatedModel)
		{
			ImGui::Text("%s: %u bones / %u map instances",
				Utils::WStringToString(animatedModel->GetName()).c_str(),
				animatedModel->GetBoneCount(), instances);
			for (const auto& clip : animatedModel->GetAnimations())
				if (clip) ImGui::Text("%s: %u frames @ %.0f fps (%.2f s)",
					Utils::WStringToString(clip->name).c_str(), clip->frameCount,
					clip->frameRate, clip->duration);
		}
		else
			ImGui::TextUnformatted("No animated model is currently loaded");
		const auto& stats = InstancingManager::GetInstance().GetLastMainStats();
		ImGui::Text("GPU-skinned visible instances: %u", stats.animatedInstances);
		ImGui::TextUnformatted("R32G32B32A32 transform texture / max 4 weights");
	}
	else if (view == PortfolioEvidenceView::GpuInstancing)
	{
		const auto& stats = InstancingManager::GetInstance().GetLastMainStats();
		ImGui::Text("Frustum-visible objects: %u", stats.visibleObjects);
		ImGui::Text("Instance groups: %u", stats.instanceGroups);
		ImGui::Text("Indexed draw batches: %u", stats.drawBatches);
		ImGui::Text("Static instances: %u", stats.staticInstances);
		ImGui::Text("Animated instances: %u", stats.animatedInstances);
		ImGui::TextUnformatted("Same model/material/pass -> one instanced submission group");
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
