#pragma once

#include "DXCore/MapDocument.h"

class SectionNode;
class Model;

class DebugDrawer;

class ObjectManager
{
//private:
public:
	std::shared_ptr<Shader> shader = nullptr;
	std::shared_ptr<GameObject> pickObject = nullptr;

	std::vector<std::shared_ptr<GameObject>> objectList;
	std::vector<std::string> objectModelNameList;

	int selectedModelIdx = -1;
	int objectCount = 0;
	int selectedObjectIdx = -1;
	UINT nextObjectSerial = 0;

public:


private:
	void ReadObjectModelNameList();
	std::shared_ptr<Model> LoadAssetModel(const std::string& assetId);
	bool AddObject(const std::string& assetId, const dx::ObjectTransform& transform,
		const std::wstring& objectName = L"");

public:
	void SpawnObject(const Vector3& spawnPoint);
	void ShowObjectPickingUI();
	
	void ObjectPicking(Ray& ray);
	void ShowObjectUI();
	
	bool Save(std::wstring sceneFilePath);
	bool Load(std::wstring sceneFilePath);
	std::vector<dx::MapObjectRecord> ExportRecords() const;
	bool ImportRecords(const std::vector<dx::MapObjectRecord>& records);

	void Init(std::wstring sceneFilePath);


	//show bounding box
	void ShowBoundingBox(std::shared_ptr<DebugDrawer>& debugDraw);

	ObjectManager();
	~ObjectManager();
};

