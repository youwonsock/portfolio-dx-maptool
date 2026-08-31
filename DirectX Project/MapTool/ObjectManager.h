#pragma once

#include <filesystem>
#include <array>
#include <string>

#include "AssetPipeline/AssetPipeline.h"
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

private:
	std::string pendingDeleteModelName;
	std::string modelActionMessage;
	std::string animationImportMessage;
	std::filesystem::path pendingAnimationSource;
	std::vector<dx::assets::FbxAnimationInfo> pendingAnimationChoices;
	std::string pendingAnimationClipName;
	std::array<char, 129> pendingAnimationClipBuffer{};
	std::string pendingAnimationTargetModel;
	int pendingAnimationChoiceIndex = 0;
	int pendingAnimationTargetIndex = -1;
	bool pendingAnimationReplace = false;
	std::weak_ptr<GameObject> animationSelectionObject;
	std::wstring pendingObjectAnimationClip;

public:


private:
	void ReadObjectModelNameList();
	std::shared_ptr<Model> LoadAssetModel(const std::string& assetId, bool allowLegacy = false);
	std::shared_ptr<GameObject> CreateObject(const std::string& assetId,
		const dx::ObjectTransform& transform, const std::wstring& objectName,
		const std::string& animationClip, bool allowLegacy = false);
	bool AddObject(const std::string& assetId, const dx::ObjectTransform& transform,
		const std::wstring& objectName = L"", const std::string& animationClip = {},
		bool allowLegacy = false);
	bool ReloadModelAfterAnimationImport(const std::string& assetId, std::string& errorMessage);
	bool ResolveModelDirectory(const std::string& modelName,
		std::filesystem::path& modelDirectory, std::string& errorMessage) const;
	bool IsModelInUse(const std::filesystem::path& modelDirectory) const;
	bool MoveModelToRecycleBin(const std::filesystem::path& modelDirectory,
		std::string& errorMessage) const;
	bool DeleteModelAsset(const std::string& modelName, std::string& errorMessage) const;

public:
	void SpawnObject(const Vector3& spawnPoint);
	void ShowObjectPickingUI();
	void ShowBoundingBox(const std::shared_ptr<DebugDrawer>& debugDraw);
	
	void ObjectPicking(Ray& ray);
	void ShowObjectUI();
	
	bool Save(std::wstring sceneFilePath);
	bool Load(std::wstring sceneFilePath, bool allowLegacy = false);
	std::vector<dx::MapObjectRecord> ExportRecords() const;
	bool ImportRecords(const std::vector<dx::MapObjectRecord>& records,
		bool allowLegacy = false);

	bool Init(std::wstring sceneFilePath, bool allowLegacy = false);
	void Release();

	ObjectManager();
	~ObjectManager();
};

