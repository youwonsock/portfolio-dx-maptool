#pragma once

#include "DXCore/MapDocument.h"
#include "Diagnostics/PortfolioDiagnostics.h"

class SpaceDivideTree;
class SectionNode;
class HeightMap;
class Splatting;
class MapRenderer;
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
	std::string baseTextureAssetId = "TEX_Terrain_Default";
	std::shared_ptr<Texture> retiredBaseTexture;
	std::string statusMessage;
	std::vector<UINT> updateVertexIdxList;
	std::vector<SHORT> updateNodeIdxList;
	bool ready = false;
	bool save = false;
	bool load = false;
	bool create = false;

	PortfolioEvidenceView evidenceView = PortfolioEvidenceView::QuadTree;
	PortfolioEvidenceView preparedEvidenceView = PortfolioEvidenceView::Count;
	std::uint32_t evidenceFrame = 0;
	bool showEvidenceInspector = false;
	bool evidencePickFound = false;
	Vector3 evidencePickPoint = Vector3::Zero;
	float evidencePickDistance = 0.0f;
	UINT evidencePickNode = 0;

	struct EvidenceCameraPreset
	{
		Vector3 position = Vector3::Zero;
		Vector3 rotation = Vector3::Zero;
		float farRange = 1000.0f;
	};

	struct EvidencePreset
	{
		PortfolioEvidenceView view = PortfolioEvidenceView::Count;
		dx::MapDocument document;
		Mode editorMode = Mode_ObjPicking;
		float brushSize = 10.0f;
		EvidenceCameraPreset camera;
		UINT shaderPass = 0;
	};

	struct EvidenceSessionSnapshot
	{
		dx::MapDocument document;
		std::filesystem::path mapPath;
		bool allowLegacyModelAssets = false;
		Mode editorMode = Mode_ObjPicking;
		float brushSize = 10.0f;
		Vector3 cameraPosition = Vector3::Zero;
		Vector3 cameraRotation = Vector3::Zero;
		float cameraFarRange = 1000.0f;
		bool cameraValid = false;
		bool normalMappingEnabled = true;
		bool environmentMappingEnabled = true;
		bool environmentProbeVisible = true;
		float environmentProbeScale = 4.0f;
		bool shadowEnabled = true;
		UINT shaderPass = 0;
	};

	struct TerrainPickHit
	{
		std::shared_ptr<SectionNode> node;
		Vector3 point = Vector3::Zero;
		float distance = 0.0f;
	};

	EvidenceSessionSnapshot evidenceSnapshot;
	bool evidenceSessionActive = false;
	float evidenceApplyMilliseconds = 0.0f;
	bool allowLegacyModelAssets = false;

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
	std::optional<TerrainPickHit> FindTerrainHit(const Ray& ray) const;
	bool CollectBrushSelection(const Vector3& centerPos, float findRange,
		const std::shared_ptr<SectionNode>& pickNode);

	// calc function
	void CalcVertexColor(Vector3 vLightDir);

	bool SaveMapData(const std::wstring& mapDataPath);
	bool LoadMapData(const std::wstring& mapDataPath);
	dx::MapDocument BuildDocument() const;
	bool ApplyMapDocument(const dx::MapDocument& document,
		const std::filesystem::path& sourcePath, bool strictObjectAssets,
		const std::string& successMessage, bool restoreOnFailure = true,
		bool allowLegacyModels = false);
	bool ApplyMapDocumentInternal(const dx::MapDocument& document,
		const std::filesystem::path& sourcePath, bool strictObjectAssets,
		const std::string& successMessage, bool restoreOnFailure,
		bool allowLegacyModels);
	bool BuildEvidencePreset(PortfolioEvidenceView view, EvidencePreset& preset) const;
	bool ApplyEvidencePreset(PortfolioEvidenceView view);
	void CaptureEvidenceSession();
	void CaptureSessionSnapshot(EvidenceSessionSnapshot& snapshot) const;
	bool RestoreSessionSnapshot(const EvidenceSessionSnapshot& snapshot,
		const std::string& successMessage);
	bool RestoreEvidenceSession();
	EvidenceCameraPreset GetEvidenceCameraPreset(PortfolioEvidenceView view) const;
	void SetEvidenceCamera(const EvidenceCameraPreset& camera);
	bool EndEvidenceSession(bool selectSaveLoad);

	void SetEvidenceView(PortfolioEvidenceView view);
	void UpdateEvidenceDebug(bool force = false);
	void DrawEvidenceInspector();
	void DrawEvidenceDetails(PortfolioEvidenceView view);
	void DrawNodeMiniMap(PortfolioEvidenceView view);
	void ApplyEvidenceCameraPreset();
	void ClearEvidenceDebug();
	void ShowDefaultTextureUI();

public:
	bool Init() override;
	void Update() override;
	void PostUpdate() override;
	void Render() override;
	void Release() override;

	bool IsReady() const { return ready; }
	Terrain();
	~Terrain();
};

