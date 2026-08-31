#pragma once

#include "DXCore/MapDocument.h"

class SectionNode;
class Terrain;
class RenderMgr;
class StaticLOD;
class ObjectManager;
class DebugDrawer;

class SpaceDivideTree
{
public:
	int maxDepth = 4;
	
	std::weak_ptr<Terrain> terrain;
	std::shared_ptr<SectionNode> root;

	std::map<int, std::shared_ptr<SectionNode>> leafNodeMap;
	std::vector<int> drawNodeIndexList;

	std::shared_ptr<StaticLOD> staticLOD;
	std::shared_ptr<ObjectManager> objectManager;
	std::shared_ptr<DebugDrawer> debugDraw;
	std::shared_ptr<DebugDrawer> evidenceDebugDraw;

private:
	UINT mainShaderPass = 0;
	bool buildFailed = false;

	// update
	void FindDrawNode();
	bool UpdateVertexList(std::shared_ptr<SectionNode> pNode);

	// build tree
	bool BuildTree(std::shared_ptr<SectionNode> pNode);
	bool SetNeighborNode();
	bool SubDivide(std::shared_ptr<SectionNode> pNode);
	UINT CheckSize(UINT dwSize);
	std::shared_ptr<SectionNode> CreateNode(std::shared_ptr<SectionNode> pParent, DWORD LT, DWORD RT, DWORD LB, DWORD RB);

public:
	void UpdateVertex(std::vector<SHORT> updateNodeIdxList);
	void SaveScene(std::wstring sceneFilePath);
	std::vector<dx::MapObjectRecord> ExportObjects() const;
	bool ImportObjects(const std::vector<dx::MapObjectRecord>& records,
		bool allowLegacy = false);

	void SpawnObject(const Vector3& spawnPoint);
	void ShowObjectUI();

	void ObjectPicking(Ray& ray);
	void ShowObjectPickingUI();

	bool Init(std::shared_ptr<Terrain> owner, bool allowLegacyModels = false);
	void Release();
	void Update();
	void Render(const RenderContext& context = {});
	void SetMainShaderPass(UINT pass) { mainShaderPass = pass; }
	UINT GetMainShaderPass() const { return mainShaderPass; }

	SpaceDivideTree();
	~SpaceDivideTree();
};

