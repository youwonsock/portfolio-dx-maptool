#include "pch.h"
#include "ObjectManager.h"

#include "SectionNode.h"
#include "DebugDrawer.h"
#include "AssetPipeline/AssetPipeline.h"
#include "DXCore/AssetLocator.h"
#include "DXCore/BinaryIO.h"

namespace
{
constexpr std::uint32_t MaximumSceneObjects = 1'000'000u;

Vector3 ToVector(const dx::Float3& value)
{
	return {value.x, value.y, value.z};
}

dx::Float3 ToFloat3(const Vector3& value)
{
	return {value.x, value.y, value.z};
}

void ReportObjectError(const std::string& message)
{
	const std::wstring text = L"ObjectManager: " + Utils::StringToWString(message) + L"\n";
	OutputDebugStringW(text.c_str());
}

std::filesystem::path FbxSourceRoot()
{
	std::error_code error;
	wchar_t configured[32768]{};
	const DWORD configuredLength = GetEnvironmentVariableW(
		L"DX_SOURCE_ROOT", configured, static_cast<DWORD>(_countof(configured)));
	if (configuredLength > 0 && configuredLength < _countof(configured))
	{
		const std::filesystem::path path(std::wstring(configured, configuredLength));
		if (std::filesystem::is_directory(path, error))
			return path;
	}

	const auto assetRoot = dx::AssetLocator::Instance().Root();
	error.clear();
	const std::filesystem::path candidates[] = {
		assetRoot.parent_path() / L"Assets" / L"Source",
		std::filesystem::current_path(error) / L"Assets" / L"Source",
		assetRoot / L"Assets" / L"Source"};
	for (const auto& candidate : candidates)
	{
		error.clear();
		if (std::filesystem::is_directory(candidate, error))
			return candidate;
	}
	return assetRoot;
}
}

void ObjectManager::Init(std::wstring sceneFilePath)
{
	shader = ResourceManager::GetInstance().Load<Shader>(L"ObjectShader", L"Shader/MapToolShader/ObjectShader.fx");
	objectCount = 0;
	nextObjectSerial = 0;
	ReadObjectModelNameList();
	Load(sceneFilePath);
}

void ObjectManager::ReadObjectModelNameList()
{
	objectModelNameList.clear();
	const auto path = dx::AssetLocator::Instance().Root() / L"Models";
	std::error_code error;
	if (!std::filesystem::is_directory(path, error))
		return;
	for (const auto& entry : std::filesystem::directory_iterator(path, error))
	{
		if (error) break;
		if (entry.is_directory(error))
			objectModelNameList.push_back(entry.path().filename().string());
	}
	std::sort(objectModelNameList.begin(), objectModelNameList.end());
}

std::shared_ptr<Model> ObjectManager::LoadAssetModel(const std::string& requestedAssetId)
{
	auto& locator = dx::AssetLocator::Instance();
	const std::string assetId = locator.CanonicalId(requestedAssetId);
	if (const auto resolved = locator.Resolve(assetId))
	{
		return ResourceManager::GetInstance().Load<Model>(Utils::StringToWString(assetId),
			resolved->wstring(), false);
	}

	const auto modelName = Utils::StringToWString(requestedAssetId);
	const auto folder = locator.Root() / L"Models" / modelName;
	const auto descriptor = folder / (modelName + L".asset.xml");
	const auto source = std::filesystem::is_regular_file(descriptor)
		? descriptor : folder / modelName;
	return ResourceManager::GetInstance().Load<Model>(modelName, source.wstring(), false);
}

bool ObjectManager::AddObject(const std::string& assetId, const dx::ObjectTransform& transform,
	const std::wstring& requestedName)
{
	const auto model = LoadAssetModel(assetId);
	if (!model || !shader)
	{
		ReportObjectError("missing object asset '" + assetId + "': " +
			dx::AssetLocator::Instance().LastError());
		return false;
	}

	auto object = std::make_shared<GameObject>();
	object->AddComponent(std::make_shared<ModelRenderer>(shader));
	object->GetModelRenderer()->SetModel(model);
	object->GetModelRenderer()->SetPass(model->HasAnimation() ? 1 : 0);
	object->GetTransform()->SetWorldPosition(ToVector(transform.position));
	object->GetTransform()->SetWorldRotation({
		XMConvertToDegrees(transform.rotationRadians.x),
		XMConvertToDegrees(transform.rotationRadians.y),
		XMConvertToDegrees(transform.rotationRadians.z)});
	object->GetTransform()->SetWorldScale(ToVector(transform.scale));
	object->objectName = requestedName.empty()
		? Utils::StringToWString(assetId) + std::to_wstring(nextObjectSerial++)
		: requestedName;
	objectList.push_back(object);
	SceneManager::GetInstance().GetCurrentScene()->Add(object);
	objectCount = static_cast<int>(objectList.size());
	return true;
}

void ObjectManager::SpawnObject(const Vector3& spawnPoint)
{
	if (selectedModelIdx < 0 || static_cast<size_t>(selectedModelIdx) >= objectModelNameList.size())
		return;
	dx::ObjectTransform transform;
	transform.position = ToFloat3(spawnPoint);
	AddObject(objectModelNameList[selectedModelIdx], transform);
}

void ObjectManager::ObjectPicking(Ray& ray)
{
	pickObject.reset();
	selectedObjectIdx = -1;
	for (size_t index = 0; index < objectList.size(); ++index)
	{
		if (Collision::CubeToRay(objectList[index]->GetTransform()->GetBoundingBox(), ray))
		{
			pickObject = objectList[index];
			selectedObjectIdx = static_cast<int>(index);
			return;
		}
	}
}

void ObjectManager::ShowObjectUI()
{
	ImGui::Text("Model List");
	if (ImGui::BeginListBox("Model List", ImVec2(-FLT_MIN, 25 * ImGui::GetTextLineHeightWithSpacing())))
	{
		for (size_t index = 0; index < objectModelNameList.size(); ++index)
		{
			const bool selected = selectedModelIdx == static_cast<int>(index);
			if (ImGui::Selectable(objectModelNameList[index].c_str(), selected))
				selectedModelIdx = static_cast<int>(index);
			if (selected) ImGui::SetItemDefaultFocus();
		}
		ImGui::EndListBox();
	}

	if (ImGui::Button("Import FBX File"))
	{
		const auto sourceRoot = FbxSourceRoot();
		ImGuiFileDialog::Instance()->OpenDialog("ChooseFileDlgKey", "Choose File",
			"FBX files(*.fbx *.FBX){.fbx,.FBX}", sourceRoot.string());
	}
	if (ImGuiFileDialog::Instance()->Display("ChooseFileDlgKey"))
	{
		if (ImGuiFileDialog::Instance()->IsOk())
		{
			const std::filesystem::path sourcePath(ImGuiFileDialog::Instance()->GetFilePathName());
			dx::assets::AssetImportRequest request;
			request.assetId = sourcePath.stem().string();
			request.meshFile = sourcePath;
			request.outputRoot = dx::AssetLocator::Instance().Root();
			dx::assets::AssetPipeline pipeline;
			const auto result = pipeline.Import(request);
			if (!result) ReportObjectError("asset import failed [" + request.assetId + "]: " + result.message);
			ReadObjectModelNameList();
		}
		ImGuiFileDialog::Instance()->Close();
	}
}

std::vector<dx::MapObjectRecord> ObjectManager::ExportRecords() const
{
	std::vector<dx::MapObjectRecord> records;
	records.reserve(objectList.size());
	for (const auto& object : objectList)
	{
		if (!object || !object->GetModelRenderer() || !object->GetModelRenderer()->GetModel())
			continue;
		dx::MapObjectRecord record;
		record.assetId = dx::AssetLocator::Instance().CanonicalId(
			Utils::WStringToString(object->GetModelRenderer()->GetModel()->GetName()));
		const auto transform = object->GetTransform();
		record.transform.position = ToFloat3(transform->GetWorldPosition());
		const Vector3 rotationDegrees = transform->GetWorldRotation();
		record.transform.rotationRadians = {
			XMConvertToRadians(rotationDegrees.x), XMConvertToRadians(rotationDegrees.y),
			XMConvertToRadians(rotationDegrees.z)};
		record.transform.scale = ToFloat3(transform->GetWorldScale());
		records.push_back(std::move(record));
	}
	return records;
}

bool ObjectManager::ImportRecords(const std::vector<dx::MapObjectRecord>& records)
{
	if (records.size() > MaximumSceneObjects)
		return false;
	objectList.clear();
	pickObject.reset();
	selectedObjectIdx = -1;
	SceneManager::GetInstance().GetCurrentScene()->ClearScene();
	nextObjectSerial = 0;
	bool success = true;
	for (const auto& record : records)
		success = AddObject(record.assetId, record.transform) && success;
	objectCount = static_cast<int>(objectList.size());
	return success;
}

bool ObjectManager::Save(std::wstring sceneFilePath)
{
	if (sceneFilePath.empty())
		return false;
	const auto records = ExportRecords();
	dx::BinaryWriter writer(sceneFilePath);
	if (!writer.IsOpen() || !writer.Write(static_cast<std::uint32_t>(records.size())))
		return false;
	for (const auto& record : records)
	{
		if (!writer.WriteString(record.assetId) || !writer.Write(std::uint32_t{1}) ||
			!writer.WriteString(record.assetId) || !writer.Write(record.transform.position))
			return false;
		dx::Float3 degrees{
			XMConvertToDegrees(record.transform.rotationRadians.x),
			XMConvertToDegrees(record.transform.rotationRadians.y),
			XMConvertToDegrees(record.transform.rotationRadians.z)};
		if (!writer.Write(degrees) || !writer.Write(record.transform.scale))
			return false;
	}
	return writer.Flush();
}

bool ObjectManager::Load(std::wstring sceneFilePath)
{
	objectList.clear();
	pickObject.reset();
	selectedObjectIdx = -1;
	SceneManager::GetInstance().GetCurrentScene()->ClearScene();
	objectCount = 0;
	if (sceneFilePath.empty())
		return true;

	dx::BinaryReader reader(sceneFilePath, 256ull * 1024ull * 1024ull);
	if (!reader.IsOpen())
		return false;
	std::uint32_t totalCount = 0;
	if (!reader.Read(totalCount) || totalCount > MaximumSceneObjects)
		return false;
	std::vector<dx::MapObjectRecord> records;
	records.reserve(totalCount);
	while (records.size() < totalCount)
	{
		std::string modelName;
		std::uint32_t groupCount = 0;
		if (!reader.ReadString(modelName, 32u * 1024u) || !reader.Read(groupCount) ||
			groupCount == 0 || groupCount > totalCount - records.size())
			return false;
		for (std::uint32_t index = 0; index < groupCount; ++index)
		{
			std::string objectName;
			dx::MapObjectRecord record;
			dx::Float3 degrees;
			if (!reader.ReadString(objectName, 32u * 1024u) ||
				!reader.Read(record.transform.position) || !reader.Read(degrees) ||
				!reader.Read(record.transform.scale))
				return false;
			record.assetId = dx::AssetLocator::Instance().CanonicalId(modelName);
			record.transform.rotationRadians = {
				XMConvertToRadians(degrees.x), XMConvertToRadians(degrees.y), XMConvertToRadians(degrees.z)};
			records.push_back(std::move(record));
		}
	}
	return ImportRecords(records);
}

void ObjectManager::ShowObjectPickingUI()
{
	if (selectedObjectIdx >= 0 && static_cast<size_t>(selectedObjectIdx) < objectList.size())
		pickObject = objectList[selectedObjectIdx];
	if (pickObject)
	{
		ImGui::Text("Object Position");
		auto transform = pickObject->GetTransform();
		Vector3 position = transform->GetLocalPosition();
		Vector3 rotation = transform->GetLocalRotation();
		Vector3 scale = transform->GetLocalScale();
		int changed = 0;
		ImGui::Text("Position");
		changed += ImGui::InputFloat("Position X ##", &position.x);
		changed += ImGui::InputFloat("Position Y ##", &position.y);
		changed += ImGui::InputFloat("Position Z ##", &position.z);
		ImGui::Text("Rotate");
		changed += ImGui::InputFloat("Rotate X ##", &rotation.x);
		changed += ImGui::InputFloat("Rotate Y ##", &rotation.y);
		changed += ImGui::InputFloat("Rotate Z ##", &rotation.z);
		ImGui::Text("Scale");
		changed += ImGui::InputFloat("Scale X ##", &scale.x);
		changed += ImGui::InputFloat("Scale Y ##", &scale.y);
		changed += ImGui::InputFloat("Scale Z ##", &scale.z);
		if (changed > 0)
		{
			transform->SetLocalPosition(position);
			transform->SetLocalRotation(rotation);
			transform->SetLocalScale(scale);
		}
		if (ImGui::Button("delete"))
		{
			const auto found = std::find(objectList.begin(), objectList.end(), pickObject);
			if (found != objectList.end()) objectList.erase(found);
			SceneManager::GetInstance().GetCurrentScene()->Remove(pickObject);
			pickObject.reset();
			objectCount = static_cast<int>(objectList.size());
			selectedObjectIdx = objectList.empty() ? -1 : selectedObjectIdx % objectCount;
		}
	}
	else
	{
		ImGui::Text("[ Pick Object = nullptr ]");
	}

	ImGui::Text("SceneObject List");
	if (ImGui::BeginListBox("SceneObject List", ImVec2(-FLT_MIN, 10 * ImGui::GetTextLineHeightWithSpacing())))
	{
		for (size_t index = 0; index < objectList.size(); ++index)
		{
			const bool selected = selectedObjectIdx == static_cast<int>(index);
			if (ImGui::Selectable(Utils::WStringToString(objectList[index]->objectName).c_str(), selected))
			{
				pickObject = objectList[index];
				selectedObjectIdx = static_cast<int>(index);
			}
			if (selected) ImGui::SetItemDefaultFocus();
		}
		ImGui::EndListBox();
	}
}

void ObjectManager::ShowBoundingBox(const std::shared_ptr<DebugDrawer>& debugDraw)
{
	if (!debugDraw)
		return;
	for (const auto& object : objectList)
	{
		if (object && object->GetTransform())
			debugDraw->DrawBox(object->GetTransform()->GetBoundingBox(), Color(0.0f, 0.0f, 1.0f, 1.0f));
	}
}

ObjectManager::ObjectManager() = default;
ObjectManager::~ObjectManager() = default;
