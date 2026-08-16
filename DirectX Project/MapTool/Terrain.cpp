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
#include "Engine/Material.h"
#include "Engine/Model.h"
#include "Engine/ModelAnimation.h"
#include "Engine/ModelRenderer.h"
#include "Engine/Texture.h"

#include <bit>

namespace
{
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
}



// todo : desc를 이용한 초기화를 load로 이전 예정
Terrain::Terrain(std::wstring initialPath, PortfolioShowcaseMode mode)
	: Base(ComponentType::Terrain), initialMapPath(std::move(initialPath)), showcaseMode(mode)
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
}

// -------------------------------------------------------------------------------
// ------------------------------component functions -----------------------------
// -------------------------------------------------------------------------------

void Terrain::Init()
{
	ready = LoadMapData(initialMapPath);
}

void Terrain::Update()
{
	{
		if (InputManager::GetInstance().GetMouseState(0) > KeyState::UP)
		{
			auto& ray = CameraManager::GetInstance().GetMainCamera()->GetRay();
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
					splatting->TillingTexture(pickPoint, brushSize, vertices, picking->UpdateVertexIdxList);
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
	UpdateShowcaseDebug();
	UpdateEvidenceDebug();

	// normal test
	//CalcPerVertexNormalsFastLookup();


}

bool save = false;
bool load = false;
bool create = false;

void Terrain::PostUpdate()
{
	if (showcaseMode != PortfolioShowcaseMode::None)
	{
		DrawShowcaseOverlay();
		return;
	}

	if (ImGui::BeginMainMenuBar())
	{
		if (ImGui::BeginMenu("File"))
		{
			if (ImGui::MenuItem("Load high-quality cinematic demo"))
			{
				const auto demo = dx::AssetLocator::Instance().Root() /
					L"MapData" / L"CinematicPortfolio.dxmap";
				LoadMapData(demo.wstring());
				save = false;
				load = false;
				create = false;
			}
			ImGui::Separator();
			if (ImGui::MenuItem("Save"))
			{
				save = true;
				load = false;
				create = false;
				ImGuiFileDialog::Instance()->Close();
			}
			if (ImGui::MenuItem("Load"))
			{
				load = true;
				save = false;
				create = false;
				ImGuiFileDialog::Instance()->Close();
			}
			if (ImGui::MenuItem("Create"))
			{
				create = true;
				save = false;
				load = false;
				ImGuiFileDialog::Instance()->Close();
			}
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu("View"))
		{
			ImGui::MenuItem("Portfolio evidence inspector", nullptr, &showEvidenceInspector);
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
				ImGuiFileDialog::Instance()->OpenDialog("SaveMap", "Save DXMP v2", ".dxmap", mapRoot.string());

				if (ImGuiFileDialog::Instance()->Display("SaveMap", ImGuiWindowFlags_NoCollapse,
					ImVec2(820.0f, 520.0f),
					ImVec2(static_cast<float>(Global::g_windowWidth - 40),
						static_cast<float>(Global::g_windowHeight - 40))))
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
					ImVec2(820.0f, 520.0f),
					ImVec2(static_cast<float>(Global::g_windowWidth - 40),
						static_cast<float>(Global::g_windowHeight - 40))))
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
						LoadMapData(L"");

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
}

void Terrain::Render()
{
	const Cube bounds = ComputeTerrainBounds();
	mapRenderer->BeginShadow(bounds);
	RenderContext shadowContext{RenderPass::Shadow, mapRenderer->GetShadowCamera()};
	spaceDivideTree->Render(shadowContext);
	SceneManager::GetInstance().GetCurrentScene()->RenderShadowMap(shadowContext);
	mapRenderer->EndShadow();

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
	statusMessage = "Saved DXMP v2: " + path.string();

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
	ready = false;
	dx::MapDocument document;
	std::filesystem::path path(requestedPath);
	if (requestedPath.empty())
	{
		document.settings.width = static_cast<std::uint32_t>(mapDataDesc.colNum);
		document.settings.height = static_cast<std::uint32_t>(mapDataDesc.rowNum);
		document.settings.treeDepth = static_cast<std::uint32_t>(
			mapDataDesc.devideTreeDepth < 0 ? 0 : mapDataDesc.devideTreeDepth);
		document.settings.cellDistance = mapDataDesc.cellDistance;
		document.settings.importHeightScale = mapDataDesc.heightScale;
		document.baseTextureAssetId = "TEX_Terrain_Grass";
		document.splatTextureAssetIds = {
			"TEX_Splat_Red", "TEX_Splat_Green", "TEX_Splat_Blue", "TEX_Splat_White"};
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

	const auto validation = dx::Validate(document.settings);
	if (!validation)
	{
		statusMessage = "Invalid map settings: " + validation.message;
		ReportMapStatus(statusMessage);
		return false;
	}

	rowNum = document.settings.height;
	colNum = document.settings.width;
	devideTreeDepth = static_cast<int>(document.settings.treeDepth);
	cellDistance = document.settings.cellDistance;
	heightScale = document.settings.importHeightScale;
	baseTextureAssetId = document.baseTextureAssetId.empty()
		? "TEX_Terrain_Grass" : document.baseTextureAssetId;
	currentMapPath = requestedPath.empty() ? std::filesystem::path{} : path;

	baseTexturePath = ResolveStoredPath(baseTextureAssetId, path).wstring();
	heightMapFilePath.clear();
	splattingDataPath.clear();
	sceneFilePath.clear();
	if (document.migratedFromV1)
	{
		heightMapFilePath = ResolveStoredPath(document.legacySources.heightMapPath, path).wstring();
		splattingDataPath = ResolveStoredPath(document.legacySources.splatDescriptorPath, path).wstring();
		sceneFilePath = ResolveStoredPath(document.legacySources.scenePath, path).wstring();
	}

	shader = ResourceManager::GetInstance().Load<Shader>(L"MapToolShader", L"Shader/MapToolShader/MapToolShader.fx");
	texture = ResourceManager::GetInstance().Load<Texture>(
		Utils::StringToWString(baseTextureAssetId), baseTexturePath, false);
	if (!shader || !texture)
	{
		statusMessage = "Required terrain shader or base texture is unavailable";
		ReportMapStatus(statusMessage);
		return false;
	}
	shader->GetSRV("DiffuseMap")->SetResource(texture->GetShaderResourceView().Get());

	const std::vector<float>* embeddedHeights = document.migratedFromV1 ? nullptr : &document.worldHeights;
	if (!heightMap->Init(rowNum, colNum, heightScale, heightMapFilePath, embeddedHeights))
	{
		statusMessage = "Height data is invalid";
		return false;
	}
	rowCellNum = rowNum - 1u;
	colCellNum = colNum - 1u;
	vertexCount = rowNum * colNum;
	faceCount = rowCellNum * colCellNum * 2u;

	if (document.migratedFromV1)
		splatting->Init(splattingDataPath, static_cast<int>(rowNum), static_cast<int>(colNum));
	else if (!splatting->Init(static_cast<int>(rowNum), static_cast<int>(colNum),
		document.splatTextureAssetIds, document.splatRgba))
	{
		statusMessage = "Splat data is invalid";
		return false;
	}

	CreateVertexData();
	CreateIndexData();
	InitFaceNormal();
	GenNormalLookupTable();
	CalcPerVertexNormalsFastLookup();
	splatting->SetVertexByTexture(vertices);
	spaceDivideTree->Init(shared_from_this());
	if (!document.migratedFromV1 && !spaceDivideTree->ImportObjects(document.objects))
		ReportMapStatus("One or more object assets could not be restored");
	ConfigureCinematicAnimations();
	ConfigureShowcaseAssets();
	spaceDivideTree->SetMainShaderPass(showcaseMode == PortfolioShowcaseMode::Lod ? 1u : 0u);
	CreateLeafNodeIndexList();
	mapRenderer->SetShowcaseMode(showcaseMode);
	mapRenderer->Init(ComputeTerrainBounds());
	statusMessage = document.migratedFromV1
		? "Loaded legacy v1 map (next save writes DXMP v2)" :
		(requestedPath.empty() ? "Created a new map" : "Loaded DXMP v2: " + path.string());
	ready = true;
	RunShowcaseRoundTrip();
	return true;
}

void Terrain::ConfigureCinematicAnimations()
{
	if (!spaceDivideTree || !spaceDivideTree->objectManager)
		return;

	std::uint32_t animatedIndex = 0;
	for (const auto& object : spaceDivideTree->objectManager->objectList)
	{
		if (!object || !object->GetModelRenderer())
			continue;
		auto renderer = object->GetModelRenderer();
		auto model = renderer->GetModel();
		if (!model || model->GetName() != L"SK_StoneGolem_01" || model->GetAnimationCount() == 0)
			continue;

		auto& keyframe = renderer->GetKeyFrameDesc();
		keyframe.animIdx = static_cast<int>(animatedIndex % model->GetAnimationCount());
		const auto animation = model->GetAnimationByIndex(keyframe.animIdx);
		if (animation && animation->frameCount > 0)
		{
			keyframe.currentFrame = (animatedIndex * 13u) % animation->frameCount;
			keyframe.nextFrame = (keyframe.currentFrame + 1u) % animation->frameCount;
			keyframe.ratio = 0.0f;
			keyframe.sumTime = static_cast<float>(animatedIndex % 7u) * 0.003f;
			keyframe.speed = 0.78f + static_cast<float>(animatedIndex % 5u) * 0.12f;
		}
		++animatedIndex;
	}
}

void Terrain::SetEvidenceView(PortfolioEvidenceView view)
{
	evidenceView = view;
	preparedEvidenceView = PortfolioEvidenceView::Count;
	evidenceFrame = 0;
	if (spaceDivideTree && spaceDivideTree->debugDraw)
		spaceDivideTree->debugDraw->Clear();
	if (spaceDivideTree)
		spaceDivideTree->SetMainShaderPass(view == PortfolioEvidenceView::Lod ? 1u : 0u);
	if (view == PortfolioEvidenceView::HeightMap)
		mode = Mode_Height;
	else if (view == PortfolioEvidenceView::TextureSplatting)
		mode = Mode_Splatting;
	UpdateEvidenceDebug(true);
}

void Terrain::UpdateEvidenceDebug(bool force)
{
	if (showcaseMode != PortfolioShowcaseMode::None || !showEvidenceInspector ||
		!spaceDivideTree || !spaceDivideTree->debugDraw)
		return;

	++evidenceFrame;
	const bool dynamicView = evidenceView == PortfolioEvidenceView::FrustumCulling ||
		evidenceView == PortfolioEvidenceView::Lod;
	if (!force && preparedEvidenceView == evidenceView &&
		(!dynamicView || evidenceFrame % 8u != 0u))
		return;

	auto& debug = spaceDivideTree->debugDraw;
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
	const float patchCount = std::pow(2.0f, static_cast<float>(devideTreeDepth));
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
	auto camera = CameraManager::GetInstance().GetMainCamera();
	if (!camera || !camera->GetTransform()) return;
	Vector3 position(0.0f, 48.0f, -85.0f);
	Vector3 rotation(24.0f, 0.0f, 0.0f);
	float farRange = 1000.0f;
	switch (evidenceView)
	{
	case PortfolioEvidenceView::QuadTree:
		position = Vector3(0.0f, 70.0f, -108.0f); rotation = Vector3(30.0f, 0.0f, 0.0f); break;
	case PortfolioEvidenceView::FrustumCulling:
		position = Vector3(-38.0f, 30.0f, -76.0f); rotation = Vector3(18.0f, 22.0f, 0.0f);
		farRange = 190.0f; break;
	case PortfolioEvidenceView::HeightMap:
	case PortfolioEvidenceView::TextureSplatting:
		position = Vector3(-8.0f, 52.0f, -60.0f); rotation = Vector3(34.0f, 8.0f, 0.0f); break;
	case PortfolioEvidenceView::Lod:
		position = Vector3(0.0f, 20.0f, -112.0f); rotation = Vector3(10.0f, 0.0f, 0.0f);
		farRange = 185.0f; break;
	case PortfolioEvidenceView::Animation:
	case PortfolioEvidenceView::GpuInstancing:
		position = Vector3(0.0f, 27.0f, -52.0f); rotation = Vector3(18.0f, 0.0f, 0.0f); break;
	case PortfolioEvidenceView::NormalMapping:
		position = Vector3(-2.0f, 20.0f, -38.0f); rotation = Vector3(14.0f, 0.0f, 0.0f); break;
	case PortfolioEvidenceView::EnvironmentMapping:
		position = Vector3(28.0f, 17.0f, -44.0f); rotation = Vector3(7.0f, 0.0f, 0.0f); break;
	case PortfolioEvidenceView::DepthMapShadow:
		position = Vector3(-18.0f, 32.0f, -58.0f); rotation = Vector3(24.0f, 18.0f, 0.0f); break;
	default: break;
	}
	camera->GetTransform()->SetWorldPosition(position);
	camera->GetTransform()->SetWorldRotation(rotation);
	camera->SetFarRange(farRange);
	preparedEvidenceView = PortfolioEvidenceView::Count;
}

void Terrain::DrawEvidenceInspector()
{
	constexpr const char* labels[] = {
		"QuadTree", "Frustum Culling", "HeightMap", "Texture Splatting", "LOD",
		"Animation", "GPU Instancing", "Normal Mapping", "Environment Mapping",
		"Depth-map Shadow", "Save / Load"};
	ImGui::SetNextWindowPos(ImVec2(16.0f, 40.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(505.0f, 410.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowBgAlpha(0.94f);
	if (!ImGui::Begin("Portfolio evidence inspector", &showEvidenceInspector))
	{
		ImGui::End();
		return;
	}
	ImGui::TextUnformatted("LIVE / manually operated editor session");
	ImGui::TextUnformatted("Blender MCP cinematic assets + 2K PBR textures");
	ImGui::Separator();
	int selected = static_cast<int>(evidenceView);
	ImGui::SetNextItemWidth(245.0f);
	if (ImGui::Combo("Feature", &selected, labels, IM_ARRAYSIZE(labels)))
		SetEvidenceView(static_cast<PortfolioEvidenceView>(selected));
	ImGui::SameLine();
	if (ImGui::Button("Camera preset")) ApplyEvidenceCameraPreset();
	ImGui::Separator();
	ImGui::TextColored(ImVec4(0.20f, 0.92f, 1.00f, 1.0f), "%s",
		PortfolioEvidenceTitle(evidenceView));
	DrawEvidenceDetails(evidenceView);
	ImGui::Separator();
	ImGui::Text("Frame %u / source: %s", evidenceFrame,
		currentMapPath.empty() ? "unsaved map" : currentMapPath.filename().string().c_str());
	ImGui::End();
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
		ImGui::Text("Culled: %zu", totalNodes - visibleNodes);
		ImGui::Text("Test: OBB vs 6 planes");
		ImGui::TextColored(ImVec4(0.15f, 1.0f, 0.35f, 1.0f), "GREEN: submitted");
		ImGui::TextColored(ImVec4(1.0f, 0.20f, 0.12f, 1.0f), "RED: rejected");
		ImGui::TextUnformatted("Move/rotate camera to update");
		ImGui::EndGroup();
	}
	else if (view == PortfolioEvidenceView::HeightMap)
	{
		const auto range = std::minmax_element(vertices.begin(), vertices.end(),
			[](const PNCTVertex& left, const PNCTVertex& right)
			{ return left.position.y < right.position.y; });
		if (range.first != vertices.end())
			ImGui::Text("World height: %.3f .. %.3f m", range.first->position.y, range.second->position.y);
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
			if (model && model->GetName() == L"SK_StoneGolem_01")
			{
				animatedModel = model; ++instances;
			}
		}
		if (animatedModel)
		{
			ImGui::Text("SK_StoneGolem_01: %u runtime rig nodes / %u map instances",
				animatedModel->GetBoneCount(), instances);
			ImGui::TextUnformatted("Blender source rig: 18 deform bones");
			for (const auto& clip : animatedModel->GetAnimations())
				if (clip) ImGui::Text("%s: %u frames @ %.0f fps (%.2f s)",
					Utils::WStringToString(clip->name).c_str(), clip->frameCount,
					clip->frameRate, clip->duration);
		}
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
		std::shared_ptr<Material> material;
		for (const auto& object : spaceDivideTree->objectManager->objectList)
		{
			if (!object || !object->GetModelRenderer()) continue;
			auto model = object->GetModelRenderer()->GetModel();
			if (model && model->GetName() == L"SM_WatchTower_01" && !model->GetMaterials().empty())
			{ material = model->GetMaterials().back(); break; }
		}
		if (material)
		{
			const std::array<std::pair<const char*, std::shared_ptr<Texture>>, 3> maps{
				std::pair{"BC7 Albedo", material->GetDiffuseMap()},
				std::pair{"BC5 Normal", material->GetNormalMap()},
				std::pair{"BC4 Specular", material->GetSpecularMap()}};
			for (std::size_t index = 0; index < maps.size(); ++index)
			{
				ImGui::BeginGroup(); ImGui::TextUnformatted(maps[index].first);
				if (maps[index].second) ImGui::Image(maps[index].second->GetShaderResourceView().Get(), ImVec2(92, 92));
				ImGui::EndGroup(); if (index + 1u < maps.size()) ImGui::SameLine();
			}
		}
		ImGui::TextUnformatted("Imported tangents -> TBN -> BC5 normal reconstruction");
	}
	else if (view == PortfolioEvidenceView::EnvironmentMapping)
	{
		bool enabled = mapRenderer->IsEnvironmentMappingEnabled();
		if (ImGui::Checkbox("Render reflective/refractive probe", &enabled))
			mapRenderer->SetEnvironmentMappingEnabled(enabled);
		ImGui::TextUnformatted("ENV_FantasySky_01: BC7 sRGB cubemap");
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

void Terrain::ConfigureShowcaseAssets()
{
	if (showcaseMode == PortfolioShowcaseMode::None || !spaceDivideTree ||
		!spaceDivideTree->objectManager)
		return;

	std::uint32_t animatedIndex = 0;
	for (const auto& object : spaceDivideTree->objectManager->objectList)
	{
		if (!object || !object->GetModelRenderer())
			continue;
		auto renderer = object->GetModelRenderer();
		auto model = renderer->GetModel();
		if (model && showcaseMode == PortfolioShowcaseMode::AnimationInstancing &&
			model->GetName() != L"TEST_AnimRig4_01")
		{
			SceneManager::GetInstance().GetCurrentScene()->Remove(object);
			continue;
		}
		if (model && showcaseMode == PortfolioShowcaseMode::NormalEnvironment &&
			model->GetName() == L"TEST_AnimRig4_01")
		{
			SceneManager::GetInstance().GetCurrentScene()->Remove(object);
			continue;
		}
		if (!model || model->GetName() != L"TEST_AnimRig4_01" || model->GetAnimationCount() == 0)
			continue;

		auto& keyframe = renderer->GetKeyFrameDesc();
		keyframe.animIdx = static_cast<int>(animatedIndex % model->GetAnimationCount());
		const auto animation = model->GetAnimationByIndex(keyframe.animIdx);
		if (animation && animation->frameCount > 0)
		{
			keyframe.currentFrame = (animatedIndex * 11u) % animation->frameCount;
			keyframe.nextFrame = (keyframe.currentFrame + 1u) % animation->frameCount;
			keyframe.ratio = 0.0f;
			keyframe.sumTime = static_cast<float>(animatedIndex % 5u) * 0.004f;
			keyframe.speed = 0.75f + static_cast<float>(animatedIndex % 4u) * 0.18f;
		}
		++animatedIndex;
	}
}

void Terrain::UpdateShowcaseDebug()
{
	if (showcaseMode == PortfolioShowcaseMode::None || !spaceDivideTree)
		return;
	++showcaseFrame;
	if (showcaseDebugPrepared || showcaseFrame < 3u || !spaceDivideTree->debugDraw)
		return;

	auto& debug = spaceDivideTree->debugDraw;
	debug->Clear();
	if (showcaseMode == PortfolioShowcaseMode::QuadTreeFrustum)
	{
		for (const auto& [index, node] : spaceDivideTree->leafNodeMap)
		{
			if (!node) continue;
			const bool visible = std::find(spaceDivideTree->drawNodeIndexList.begin(),
				spaceDivideTree->drawNodeIndexList.end(), index) != spaceDivideTree->drawNodeIndexList.end();
			debug->DrawBox(node->boundingBox, visible
				? Color(0.10f, 1.00f, 0.45f, 1.0f) : Color(1.00f, 0.20f, 0.16f, 1.0f));
		}
	}
	else if (showcaseMode == PortfolioShowcaseMode::Lod)
	{
		std::vector<std::shared_ptr<SectionNode>> visibleNodes;
		visibleNodes.reserve(spaceDivideTree->drawNodeIndexList.size());
		for (const int index : spaceDivideTree->drawNodeIndexList)
		{
			const auto found = spaceDivideTree->leafNodeMap.find(index);
			if (found != spaceDivideTree->leafNodeMap.end() && found->second)
				visibleNodes.push_back(found->second);
		}
		spaceDivideTree->staticLOD->Prepare(visibleNodes);
		const std::array<Color, 4> colors{
			Color(0.15f, 0.95f, 1.00f, 1.0f), Color(0.25f, 1.00f, 0.30f, 1.0f),
			Color(1.00f, 0.82f, 0.15f, 1.0f), Color(1.00f, 0.25f, 0.18f, 1.0f)};
		for (const auto& node : visibleNodes)
			debug->DrawBox(node->boundingBox, colors[(std::min)(node->lodLevel, 3u)]);
	}
	else if (showcaseMode == PortfolioShowcaseMode::PickingHeightSplatting)
	{
		Ray ray;
		ray.origin = Vector3(0.0f, 120.0f, 0.0f);
		ray.direction = Vector3(0.0f, -1.0f, 0.0f);
		const auto hit = picking->FindPickFace(ray, leafNodeIndexList, spaceDivideTree->leafNodeMap);
		if (hit)
		{
			showcasePickFound = true;
			showcasePickPoint = hit->point;
			showcasePickDistance = hit->distance;
			showcasePickNode = hit->node ? hit->node->nodeIndex : 0u;
			auto selectedNode = hit->node;
			picking->FindChangeVertex(hit->point, 12.0f,
				static_cast<int>(spaceDivideTree->leafNodeMap.size()), selectedNode, vertices);
			if (selectedNode)
				debug->DrawBox(selectedNode->boundingBox, Color(0.10f, 0.95f, 1.00f, 1.0f));

			Cube brushBounds;
			Vector3 brushMinimum(hit->point.x - 12.0f, hit->point.y - 0.35f, hit->point.z - 12.0f);
			Vector3 brushMaximum(hit->point.x + 12.0f, hit->point.y + 0.35f, hit->point.z + 12.0f);
			brushBounds.SetCube(brushMinimum, brushMaximum);
			debug->DrawBox(brushBounds, Color(1.00f, 0.84f, 0.08f, 1.0f));

			Cube hitMarker;
			Vector3 markerMinimum = hit->point - Vector3(0.8f);
			Vector3 markerMaximum = hit->point + Vector3(0.8f);
			hitMarker.SetCube(markerMinimum, markerMaximum);
			debug->DrawBox(hitMarker, Color(1.00f, 0.15f, 0.85f, 1.0f));
		}
	}
	showcaseDebugPrepared = true;
}

void Terrain::DrawShowcaseOverlay()
{
	const ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
		ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings;
	float height = 235.0f;
	if (showcaseMode == PortfolioShowcaseMode::PickingHeightSplatting ||
		showcaseMode == PortfolioShowcaseMode::DepthShadow ||
		showcaseMode == PortfolioShowcaseMode::NormalEnvironment)
		height = 300.0f;
	ImGui::SetNextWindowPos(ImVec2(18.0f, 18.0f), ImGuiCond_Always);
	ImGui::SetNextWindowSize(ImVec2(500.0f, height), ImGuiCond_Always);
	ImGui::SetNextWindowBgAlpha(0.92f);
	if (!ImGui::Begin("Portfolio runtime evidence", nullptr, flags))
	{
		ImGui::End();
		return;
	}
	ImGui::SetScrollX(0.0f);

	ImGui::TextUnformatted(PortfolioShowcaseTitle(showcaseMode));
	ImGui::Separator();

	switch (showcaseMode)
	{
	case PortfolioShowcaseMode::QuadTreeFrustum:
	{
		const auto total = spaceDivideTree->leafNodeMap.size();
		const auto visible = spaceDivideTree->drawNodeIndexList.size();
		ImGui::Text("QuadTree depth: %d / leaf OBB nodes: %zu", devideTreeDepth, total);
		ImGui::Text("Camera frustum result: %zu visible / %zu culled", visible, total - visible);
		ImGui::Text("Collision test: oriented box vs 6 frustum planes");
		ImGui::Spacing();
		ImGui::TextColored(ImVec4(0.10f, 1.00f, 0.45f, 1.0f), "GREEN: submitted terrain nodes");
		ImGui::TextColored(ImVec4(1.00f, 0.20f, 0.16f, 1.0f), "RED: rejected nodes (outside camera frustum)");
		break;
	}
	case PortfolioShowcaseMode::PickingHeightSplatting:
	{
		if (auto* alpha = splatting->GetAlphaSrv())
		{
			ImGui::Image(alpha, ImVec2(150.0f, 150.0f));
			ImGui::SameLine();
		}
		ImGui::BeginGroup();
		ImGui::TextUnformatted("RGBA8 splat control map");
		ImGui::Text("Pick pipeline: Ray -> leaf OBB -> nearest face");
		if (showcasePickFound)
		{
			ImGui::Text("Hit node: %u / distance: %.2f m", showcasePickNode, showcasePickDistance);
			ImGui::Text("World hit: (%.1f, %.1f, %.1f)", showcasePickPoint.x,
				showcasePickPoint.y, showcasePickPoint.z);
			ImGui::Text("12 m brush: %zu vertices / %zu nodes",
				picking->UpdateVertexIdxList.size(), picking->UpdateNodeIdxList.size());
		}
		const auto [minimum, maximum] = std::minmax_element(vertices.begin(), vertices.end(),
			[](const PNCTVertex& left, const PNCTVertex& right)
			{
				return left.position.y < right.position.y;
			});
		if (minimum != vertices.end())
			ImGui::Text("World height range: %.2f .. %.2f m", minimum->position.y, maximum->position.y);
		ImGui::TextUnformatted("CYAN node / YELLOW brush / MAGENTA hit");
		ImGui::EndGroup();
		break;
	}
	case PortfolioShowcaseMode::Lod:
	{
		std::array<std::uint32_t, 8> counts{};
		std::uint32_t stitched = 0;
		for (const int index : spaceDivideTree->drawNodeIndexList)
		{
			const auto found = spaceDivideTree->leafNodeMap.find(index);
			if (found == spaceDivideTree->leafNodeMap.end() || !found->second) continue;
			const auto& node = found->second;
			if (node->lodLevel < counts.size()) ++counts[node->lodLevel];
			if (node->lodType != 0u) ++stitched;
		}
		ImGui::Text("Visible patches: %zu / LOD levels: 0..%u",
			spaceDivideTree->drawNodeIndexList.size(), spaceDivideTree->staticLOD->patchLodCount);
		for (std::uint32_t level = 0; level <= spaceDivideTree->staticLOD->patchLodCount && level < counts.size(); ++level)
			ImGui::Text("LOD%u patches: %u", level, counts[level]);
		ImGui::Text("Neighbor edge-stitch variants active: %u", stitched);
		ImGui::TextUnformatted("Two-phase selection: levels first, edge types second");
		ImGui::TextUnformatted("Wireframe exposes distance-based index-buffer density");
		break;
	}
	case PortfolioShowcaseMode::AnimationInstancing:
	{
		const auto& stats = InstancingManager::GetInstance().GetLastMainStats();
		ImGui::Text("Frustum-visible objects: %u", stats.visibleObjects);
		ImGui::Text("Instance groups: %u / indexed draw batches: %u",
			stats.instanceGroups, stats.drawBatches);
		ImGui::Text("Animated instances: %u / static instances: %u",
			stats.animatedInstances, stats.staticInstances);
		ImGui::Spacing();
		ImGui::TextUnformatted("TEST_AnimRig4_01: 4 bones / max 4 weights per vertex");
		ImGui::TextUnformatted("Clips distributed per instance: Idle / Bend / RootMotion");
		ImGui::TextUnformatted("GPU skinning source: R32G32B32A32 TransformMap texture array");
		break;
	}
	case PortfolioShowcaseMode::NormalEnvironment:
	{
		std::shared_ptr<Material> previewMaterial;
		if (spaceDivideTree->objectManager)
		{
			for (const auto& object : spaceDivideTree->objectManager->objectList)
			{
				if (!object || !object->GetModelRenderer()) continue;
				auto model = object->GetModelRenderer()->GetModel();
				if (model && model->GetName() == L"TEST_StaticMaterials_01" && !model->GetMaterials().empty())
				{
					previewMaterial = model->GetMaterials().front();
					break;
				}
			}
		}
		if (previewMaterial)
		{
			const std::array<std::pair<const char*, std::shared_ptr<Texture>>, 3> maps{
				std::pair{"BC7 Albedo", previewMaterial->GetDiffuseMap()},
				std::pair{"BC5 Normal", previewMaterial->GetNormalMap()},
				std::pair{"BC4 Specular", previewMaterial->GetSpecularMap()}};
			for (std::size_t index = 0; index < maps.size(); ++index)
			{
				ImGui::BeginGroup();
				ImGui::TextUnformatted(maps[index].first);
				if (maps[index].second)
					ImGui::Image(maps[index].second->GetShaderResourceView().Get(), ImVec2(92.0f, 92.0f));
				ImGui::EndGroup();
				if (index + 1u < maps.size()) ImGui::SameLine();
			}
		}
		ImGui::TextUnformatted("Normal path: tangent-space TBN lighting");
		ImGui::TextUnformatted("Reflective cube: cubemap reflection/refraction + Fresnel");
		break;
	}
	case PortfolioShowcaseMode::DepthShadow:
	{
		if (auto* shadow = mapRenderer->GetShadowMapSrv())
		{
			ImGui::Image(shadow, ImVec2(170.0f, 170.0f));
			ImGui::SameLine();
		}
		const auto& stats = InstancingManager::GetInstance().GetLastShadowStats();
		ImGui::BeginGroup();
		ImGui::Text("Depth target: %ux%u", mapRenderer->GetShadowResolution(),
			mapRenderer->GetShadowResolution());
		ImGui::Text("Light-frustum casters: %u", stats.visibleObjects);
		ImGui::Text("Shadow draw batches: %u", stats.drawBatches);
		ImGui::TextUnformatted("Pass order: Shadow -> Main -> UI");
		ImGui::TextUnformatted("Projection: terrain AABB");
		ImGui::TextUnformatted("Stability: light-space texel snapping");
		ImGui::EndGroup();
		break;
	}
	case PortfolioShowcaseMode::SaveLoad:
	{
		ImGui::Text("Source: %s", currentMapPath.filename().string().c_str());
		ImGui::Text("Header: DXMP / little-endian / version %u", dx::MapDocument::CurrentVersion);
		ImGui::Text("Map: %ux%u / tree depth %d / cell %.2f m", colNum, rowNum,
			devideTreeDepth, cellDistance);
		ImGui::Text("Sections: %zu world heights / %zu RGBA bytes / %zu objects",
			heightMap->GetWorldHeights().size(), splatting->GetRgba().size(),
			spaceDivideTree->ExportObjects().size());
		ImGui::Text("Temporary file: %llu bytes", static_cast<unsigned long long>(showcaseRoundTripBytes));
		ImGui::Spacing();
		ImGui::TextColored(showcaseRoundTripPassed
			? ImVec4(0.20f, 1.00f, 0.35f, 1.0f) : ImVec4(1.00f, 0.20f, 0.16f, 1.0f),
			"Atomic-style write + reload + exact compare: %s",
			showcaseRoundTripPassed ? "PASS" : "FAIL");
		ImGui::TextWrapped("%s", showcaseRoundTripStatus.c_str());
		break;
	}
	default:
		break;
	}

	ImGui::Separator();
	ImGui::Text("Runtime frame %u / D3D11 WARP capture", showcaseFrame);
	ImGui::End();
}

void Terrain::RunShowcaseRoundTrip()
{
	if (showcaseMode != PortfolioShowcaseMode::SaveLoad)
		return;

	std::error_code error;
	const auto tempRoot = std::filesystem::temp_directory_path(error);
	if (error)
	{
		showcaseRoundTripStatus = "Could not resolve the temporary directory";
		return;
	}
	const auto path = tempRoot /
		(L"DX_MapTool_Portfolio_" + std::to_wstring(GetCurrentProcessId()) + L".dxmap");
	const auto expected = BuildDocument();
	const auto saveResult = expected.Save(path);
	if (!saveResult)
	{
		showcaseRoundTripStatus = "Save rejected: " + saveResult.status.message;
		return;
	}
	showcaseRoundTripBytes = std::filesystem::file_size(path, error);
	const auto loadResult = dx::MapDocument::Load(path);
	showcaseRoundTripPassed = loadResult && loadResult.document == expected;
	showcaseRoundTripStatus = showcaseRoundTripPassed
		? "All height, splat and TEST_* object records restored exactly"
		: (loadResult ? "Reloaded document differs from the saved source"
			: "Load rejected: " + loadResult.status.message);
	std::filesystem::remove(path, error);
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
