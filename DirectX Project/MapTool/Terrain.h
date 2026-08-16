#pragma once

#include "DXCore/MapDocument.h"
#include "PortfolioShowcase.h"

class SpaceDivideTree;
class Picking;
class HeightMap;
class Splatting;
class MapRenderer;
class Picking;
class ObjectManager;

enum Mode
{
	Mode_Height = 0,
	Mode_Splatting,
	Mode_Object,
	Mode_ObjPicking
};

class Terrain : public Component, public std::enable_shared_from_this<Terrain>
{
private:
	using Base = Component;

	// imgui value
	ImGuiWindowFlags window_flags = 0;
	Mode mode = Mode_Height;
	float brushSize = 10.0f;

	struct MapDataDesc
	{
		float heightScale = 1;
		int rowNum = 129;
		int colNum = 129;
		int devideTreeDepth = 2;
		float cellDistance = 1;
	};
	MapDataDesc mapDataDesc;
	std::filesystem::path currentMapPath;
	std::string baseTextureAssetId = "TEX_Terrain_Grass";
	std::string statusMessage;
	std::wstring initialMapPath;
	bool ready = false;
	PortfolioShowcaseMode showcaseMode = PortfolioShowcaseMode::None;
	std::uint32_t showcaseFrame = 0;
	bool showcaseDebugPrepared = false;
	bool showcasePickFound = false;
	Vector3 showcasePickPoint = Vector3::Zero;
	float showcasePickDistance = 0.0f;
	UINT showcasePickNode = 0;
	bool showcaseRoundTripPassed = false;
	std::uintmax_t showcaseRoundTripBytes = 0;
	std::string showcaseRoundTripStatus;
	PortfolioEvidenceView evidenceView = PortfolioEvidenceView::QuadTree;
	PortfolioEvidenceView preparedEvidenceView = PortfolioEvidenceView::Count;
	std::uint32_t evidenceFrame = 0;
	bool showEvidenceInspector = true;
	bool evidencePickFound = false;
	Vector3 evidencePickPoint = Vector3::Zero;
	float evidencePickDistance = 0.0f;
	UINT evidencePickNode = 0;

public:
	UINT rowNum;
	UINT colNum;
	UINT rowCellNum;
	UINT colCellNum;
	UINT vertexCount;
	UINT faceCount;
	float cellDistance;
	float heightScale;

	int devideTreeDepth = 1;

	std::wstring baseTexturePath;
	std::wstring splattingDataPath;
	std::wstring heightMapFilePath;
	std::wstring sceneFilePath;

	std::vector<PNCTVertex> vertices;
	std::vector<UINT> indices;
	std::vector<UINT> leafNodeIndexList;

	std::vector<Vector3> faceNormalList;
	std::vector<int> normalVectorLookTable;

	std::shared_ptr<Shader> shader;
	std::shared_ptr<Texture> texture;

	std::shared_ptr<HeightMap> heightMap;
	std::shared_ptr<Splatting> splatting;
	std::shared_ptr<Picking> picking;
	std::shared_ptr<SpaceDivideTree> spaceDivideTree;

	std::shared_ptr<MapRenderer> mapRenderer;

private:
	// create map data
	void CreateVertexData();
	void CreateIndexData();
	void InitFaceNormal();
	void GenNormalLookupTable();
	void CalcPerVertexNormalsFastLookup();
	void CalcFaceNormals();
	Vector3 ComputeFaceNormal(DWORD dwIndex0, DWORD dwIndex1, DWORD dwIndex2);
	void CreateLeafNodeIndexList();
	Cube ComputeTerrainBounds() const;

	// calc function
	void CalcVertexColor(Vector3 vLightDir);

	bool SaveMapData(const std::wstring& mapDataPath);
	bool LoadMapData(const std::wstring& mapDataPath);
	dx::MapDocument BuildDocument() const;
	void ConfigureShowcaseAssets();
	void ConfigureCinematicAnimations();
	void UpdateShowcaseDebug();
	void DrawShowcaseOverlay();
	void RunShowcaseRoundTrip();
	void UpdateEvidenceDebug(bool force = false);
	void DrawEvidenceInspector();
	void DrawEvidenceDetails(PortfolioEvidenceView view);
	void DrawNodeMiniMap(PortfolioEvidenceView view);
	void ApplyEvidenceCameraPreset();
	void SetEvidenceView(PortfolioEvidenceView view);

public:
	void Init() override;
	void Update() override;
	void PostUpdate() override;
	void Render() override;

	bool IsReady() const { return ready; }
	explicit Terrain(std::wstring initialMapPath = L"",
		PortfolioShowcaseMode mode = PortfolioShowcaseMode::None);
	~Terrain();
};

