#include "pch.h"
#include "ObjectManager.h"

#include "SectionNode.h"
#include "DebugDrawer.h"
#include "AssetPipeline/AssetPipeline.h"
#include "DXCore/AssetLocator.h"
#include "DXCore/BinaryIO.h"

#include <shellapi.h>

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

bool ObjectManager::ResolveModelDirectory(const std::string& modelName,
	std::filesystem::path& modelDirectory, std::string& errorMessage) const
{
	const auto assetRoot = dx::AssetLocator::Instance().Root();
	if (assetRoot.empty())
	{
		errorMessage = "asset root is not configured";
		return false;
	}

	std::error_code error;
	const auto modelsRoot = std::filesystem::weakly_canonical(assetRoot / L"Models", error);
	if (error || !std::filesystem::is_directory(modelsRoot, error))
	{
		errorMessage = "model root directory is unavailable";
		return false;
	}

	const std::wstring modelNameWide = Utils::StringToWString(modelName);
	if (modelNameWide.empty())
	{
		errorMessage = "selected model name is invalid";
		return false;
	}

	error.clear();
	const auto candidate = std::filesystem::weakly_canonical(modelsRoot / modelNameWide, error);
	if (error || !std::filesystem::is_directory(candidate, error))
	{
		errorMessage = "selected model directory does not exist";
		return false;
	}

	if (candidate == modelsRoot || candidate.parent_path() != modelsRoot)
	{
		errorMessage = "selected model path is outside the model root";
		return false;
	}

	modelDirectory = candidate;
	return true;
}

bool ObjectManager::IsModelInUse(const std::filesystem::path& modelDirectory) const
{
	for (const auto& object : objectList)
	{
		if (!object || !object->GetModelRenderer())
			continue;

		const auto model = object->GetModelRenderer()->GetModel();
		if (!model)
			continue;

		std::error_code error;
		const auto modelPath = std::filesystem::weakly_canonical(
			std::filesystem::path(model->GetPath()), error);
		if (!error && modelPath.parent_path() == modelDirectory)
			return true;

		// Keep the check useful for legacy model paths that may not have a
		// concrete file extension on disk.
		if (model->GetName() == modelDirectory.filename().wstring())
			return true;
	}

	return false;
}

bool ObjectManager::MoveModelToRecycleBin(const std::filesystem::path& modelDirectory,
	std::string& errorMessage) const
{
	std::wstring source = modelDirectory.wstring();
	source.push_back(L'\0');

	SHFILEOPSTRUCTW operation{};
	operation.wFunc = FO_DELETE;
	operation.pFrom = source.c_str();
	operation.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;

	const int result = SHFileOperationW(&operation);
	if (result != 0 || operation.fAnyOperationsAborted != FALSE)
	{
		errorMessage = "model directory could not be moved to the Recycle Bin (code " +
			std::to_string(result) + ")";
		return false;
	}

	return true;
}

bool ObjectManager::DeleteModelAsset(const std::string& modelName,
	std::string& errorMessage) const
{
	std::filesystem::path modelDirectory;
	if (!ResolveModelDirectory(modelName, modelDirectory, errorMessage))
		return false;

	if (IsModelInUse(modelDirectory))
	{
		errorMessage = "Cannot delete this model because it is used by the current scene.";
		return false;
	}

	return MoveModelToRecycleBin(modelDirectory, errorMessage);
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
	const std::wstring& requestedName, const std::string& animationClip)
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
	if (!animationClip.empty() &&
		!object->GetModelRenderer()->PlayAnimation(Utils::StringToWString(animationClip)))
		ReportObjectError("animation clip '" + animationClip + "' was not found on '" + assetId + "'; first clip was used");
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

bool ObjectManager::ReloadModelAfterAnimationImport(const std::string& requestedAssetId,
	std::string& errorMessage)
{
	auto& locator = dx::AssetLocator::Instance();
	const std::string assetId = locator.CanonicalId(requestedAssetId);
	std::filesystem::path source;
	if (const auto resolved = locator.Resolve(assetId))
		source = *resolved;
	else
	{
		const auto modelName = Utils::StringToWString(assetId);
		const auto folder = locator.Root() / L"Models" / modelName;
		const auto descriptor = folder / (modelName + L".asset.xml");
		source = std::filesystem::is_regular_file(descriptor) ? descriptor : folder / modelName;
	}

	const auto reloaded = ResourceManager::GetInstance().Reload<Model>(
		Utils::StringToWString(assetId), source.wstring(), false);
	if (!reloaded)
	{
		errorMessage = "runtime model reload failed for '" + assetId + "'";
		return false;
	}

	for (const auto& object : objectList)
	{
		if (!object || !object->GetModelRenderer() || !object->GetModelRenderer()->GetModel())
			continue;
		const auto currentName = Utils::WStringToString(
			object->GetModelRenderer()->GetModel()->GetName());
		if (locator.CanonicalId(currentName) != assetId)
			continue;
		object->GetModelRenderer()->SetModel(reloaded);
		object->GetModelRenderer()->SetPass(reloaded->HasAnimation() ? 1 : 0);
	}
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
			{
				selectedModelIdx = static_cast<int>(index);
				modelActionMessage.clear();
			}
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

	ImGui::SameLine();
	const bool hasSelectedModel = selectedModelIdx >= 0 &&
		static_cast<size_t>(selectedModelIdx) < objectModelNameList.size();
	ImGui::BeginDisabled(!hasSelectedModel);
	if (ImGui::Button("Delete Model"))
	{
		pendingDeleteModelName = objectModelNameList[selectedModelIdx];
		modelActionMessage.clear();
		ImGui::OpenPopup("Delete Model");
	}
	ImGui::EndDisabled();

	bool deletePopupOpen = false;
	if (ImGui::BeginPopupModal("Delete Model", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		deletePopupOpen = true;
		ImGui::Text("Delete model: %s", pendingDeleteModelName.c_str());
		ImGui::TextWrapped("Delete this model and move all files to the Recycle Bin?");
		ImGui::TextWrapped("Built-in models may not be available until restored.");

		if (!modelActionMessage.empty())
		{
			ImGui::Spacing();
			ImGui::TextWrapped("%s", modelActionMessage.c_str());
		}

		if (ImGui::Button("Delete", ImVec2(120.f, 0.f)))
		{
			std::string errorMessage;
			if (DeleteModelAsset(pendingDeleteModelName, errorMessage))
			{
				ReadObjectModelNameList();
				selectedModelIdx = -1;
				modelActionMessage = "Model moved to the Recycle Bin.";
				pendingDeleteModelName.clear();
				ImGui::CloseCurrentPopup();
			}
			else
			{
				modelActionMessage = std::move(errorMessage);
			}
		}

		ImGui::SameLine();
		if (ImGui::Button("Cancel", ImVec2(120.f, 0.f)))
		{
			pendingDeleteModelName.clear();
			modelActionMessage.clear();
			ImGui::CloseCurrentPopup();
		}

		ImGui::EndPopup();
	}

	if (!deletePopupOpen && !modelActionMessage.empty())
		ImGui::TextWrapped("%s", modelActionMessage.c_str());
	if (!animationImportMessage.empty() && pendingAnimationSource.empty())
		ImGui::TextWrapped("%s", animationImportMessage.c_str());

	if (ImGuiFileDialog::Instance()->Display("ChooseFileDlgKey"))
	{
		if (ImGuiFileDialog::Instance()->IsOk())
		{
			const std::filesystem::path sourcePath(ImGuiFileDialog::Instance()->GetFilePathName());
			dx::assets::AssetPipeline pipeline;
			const auto inspection = pipeline.InspectFbx(sourcePath);
			if (!inspection)
			{
				animationImportMessage = "FBX inspection failed: " + inspection.message;
			}
			else if (inspection.meshCount > 0)
			{
				dx::assets::AssetImportRequest request;
				request.assetId = dx::assets::MakeSafeIdentifier(sourcePath.stem().string());
				request.meshFile = sourcePath;
				request.outputRoot = dx::AssetLocator::Instance().Root();
				const auto result = pipeline.Import(request);
				if (!result)
					animationImportMessage = "asset import failed [" + request.assetId + "]: " + result.message;
				else
					animationImportMessage = "Model imported successfully.";
				ReadObjectModelNameList();
			}
			else if (inspection.animations.empty())
			{
				animationImportMessage = "The selected FBX contains neither a mesh nor an animation.";
			}
			else
			{
				pendingAnimationSource = sourcePath;
				pendingAnimationChoices = inspection.animations;
				pendingAnimationChoiceIndex = 0;
				pendingAnimationTargetIndex = hasSelectedModel ? selectedModelIdx :
					(objectModelNameList.empty() ? -1 : 0);
				pendingAnimationTargetModel = pendingAnimationTargetIndex >= 0 &&
					static_cast<size_t>(pendingAnimationTargetIndex) < objectModelNameList.size()
					? objectModelNameList[pendingAnimationTargetIndex] : std::string{};
				pendingAnimationClipName = pendingAnimationChoices.front().suggestedClipName;
				std::fill(pendingAnimationClipBuffer.begin(), pendingAnimationClipBuffer.end(), '\0');
				strncpy_s(pendingAnimationClipBuffer.data(), pendingAnimationClipBuffer.size(),
					pendingAnimationClipName.c_str(), _TRUNCATE);
				pendingAnimationReplace = false;
				animationImportMessage.clear();
				ImGui::OpenPopup("Import Animation");
			}
		}
		ImGuiFileDialog::Instance()->Close();
	}

	auto importPendingAnimation = [&](bool replaceExisting)
	{
		if (pendingAnimationTargetModel.empty() || pendingAnimationChoices.empty() ||
			pendingAnimationChoiceIndex < 0 ||
			static_cast<size_t>(pendingAnimationChoiceIndex) >= pendingAnimationChoices.size())
		{
			animationImportMessage = "Select a target model and source animation.";
			return;
		}

		pendingAnimationClipName = pendingAnimationClipBuffer.data();
		dx::assets::AnimationAppendRequest request;
		request.assetId = pendingAnimationTargetModel;
		request.sourceFile = pendingAnimationSource;
		request.outputRoot = dx::AssetLocator::Instance().Root();
		request.clipName = pendingAnimationClipName;
		request.sourceAnimationIndex = pendingAnimationChoices[pendingAnimationChoiceIndex].sourceIndex;
		request.replaceExisting = replaceExisting;

		dx::assets::AssetPipeline pipeline;
		const auto result = pipeline.AppendAnimation(request);
		if (!result)
		{
			if (result.error == dx::assets::AssetImportError::DuplicateClip)
			{
				pendingAnimationReplace = true;
				animationImportMessage = result.message + " Replace it?";
			}
			else
			{
				animationImportMessage = "animation import failed: " + result.message;
			}
			return;
		}

		std::string reloadError;
		if (!ReloadModelAfterAnimationImport(request.assetId, reloadError))
		{
			animationImportMessage = "Animation imported, but live reload failed: " + reloadError;
			ReadObjectModelNameList();
			return;
		}
		animationImportMessage = "Animation imported successfully.";
		ReadObjectModelNameList();
		pendingAnimationReplace = false;
		pendingAnimationSource.clear();
		pendingAnimationChoices.clear();
		ImGui::CloseCurrentPopup();
	};

	if (ImGui::BeginPopupModal("Import Animation", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::Text("Animation source: %s", pendingAnimationSource.filename().string().c_str());
		if (ImGui::BeginCombo("Target model", pendingAnimationTargetModel.empty()
			? "Select model" : pendingAnimationTargetModel.c_str()))
		{
			for (size_t index = 0; index < objectModelNameList.size(); ++index)
			{
				const bool selected = pendingAnimationTargetIndex == static_cast<int>(index);
				if (ImGui::Selectable(objectModelNameList[index].c_str(), selected))
				{
					pendingAnimationTargetIndex = static_cast<int>(index);
					pendingAnimationTargetModel = objectModelNameList[index];
				}
				if (selected) ImGui::SetItemDefaultFocus();
			}
			ImGui::EndCombo();
		}

		if (pendingAnimationChoices.size() > 1 &&
			ImGui::BeginCombo("Source animation",
				(pendingAnimationChoices[pendingAnimationChoiceIndex].sourceName.empty()
					? pendingAnimationChoices[pendingAnimationChoiceIndex].suggestedClipName
					: pendingAnimationChoices[pendingAnimationChoiceIndex].sourceName).c_str()))
		{
			for (size_t index = 0; index < pendingAnimationChoices.size(); ++index)
			{
				const bool selected = pendingAnimationChoiceIndex == static_cast<int>(index);
				const auto label = pendingAnimationChoices[index].sourceName.empty()
					? pendingAnimationChoices[index].suggestedClipName
					: pendingAnimationChoices[index].sourceName;
				if (ImGui::Selectable(label.c_str(), selected))
				{
					const auto previousSuggestedName = pendingAnimationChoices[pendingAnimationChoiceIndex].suggestedClipName;
					const std::string currentClipName = pendingAnimationClipBuffer.data();
					pendingAnimationChoiceIndex = static_cast<int>(index);
					if (currentClipName.empty() || currentClipName == previousSuggestedName)
					{
						pendingAnimationClipName = pendingAnimationChoices[index].suggestedClipName;
						strncpy_s(pendingAnimationClipBuffer.data(), pendingAnimationClipBuffer.size(),
							pendingAnimationClipName.c_str(), _TRUNCATE);
					}
				}
				if (selected) ImGui::SetItemDefaultFocus();
			}
			ImGui::EndCombo();
		}

		ImGui::InputText("Clip name", pendingAnimationClipBuffer.data(), pendingAnimationClipBuffer.size());
		if (!animationImportMessage.empty())
			ImGui::TextWrapped("%s", animationImportMessage.c_str());

		if (!pendingAnimationReplace)
		{
			if (ImGui::Button("Import", ImVec2(120.f, 0.f)))
				importPendingAnimation(false);
		}
		else
		{
			if (ImGui::Button("Replace", ImVec2(120.f, 0.f)))
				importPendingAnimation(true);
			ImGui::SameLine();
			if (ImGui::Button("Cancel replacement", ImVec2(140.f, 0.f)))
			{
				pendingAnimationReplace = false;
				animationImportMessage.clear();
			}
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel", ImVec2(120.f, 0.f)))
		{
			pendingAnimationReplace = false;
			pendingAnimationSource.clear();
			pendingAnimationChoices.clear();
			animationImportMessage.clear();
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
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
		record.animationClip = Utils::WStringToString(
			object->GetModelRenderer()->GetCurrentAnimationName());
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
		success = AddObject(record.assetId, record.transform, L"", record.animationClip) && success;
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
	if (animationSelectionObject.lock() != pickObject)
	{
		animationSelectionObject = pickObject;
		pendingObjectAnimationClip = pickObject && pickObject->GetModelRenderer()
			? pickObject->GetModelRenderer()->GetCurrentAnimationName() : L"";
	}

	if (pickObject)
	{
		ImGui::Text("Object Position");
		auto transform = pickObject->GetTransform();
		Vector3 position = transform->GetLocalPosition();
		Vector3 rotation = transform->GetLocalRotation();
		Vector3 scale = transform->GetLocalScale();
		int changed = 0;
		if (ImGui::BeginTable("ObjectTransformTable", 4,
			ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerV))
		{
			ImGui::TableSetupColumn("Transform", ImGuiTableColumnFlags_WidthFixed, 90.0f);
			ImGui::TableSetupColumn("X");
			ImGui::TableSetupColumn("Y");
			ImGui::TableSetupColumn("Z");
			const auto drawRow = [&changed](const char* label, Vector3& value)
			{
				float* components[] = {&value.x, &value.y, &value.z};
				ImGui::TableNextRow();
				ImGui::TableSetColumnIndex(0);
				ImGui::TextUnformatted(label);
				for (int axis = 0; axis < 3; ++axis)
				{
					ImGui::TableSetColumnIndex(axis + 1);
					ImGui::PushItemWidth(-FLT_MIN);
					const std::string id = "##" + std::string(label) + std::to_string(axis);
					changed += ImGui::InputFloat(id.c_str(), components[axis]);
					ImGui::PopItemWidth();
				}
			};
			drawRow("Position", position);
			drawRow("Rotation", rotation);
			drawRow("Scale", scale);
			ImGui::EndTable();
		}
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
			animationSelectionObject.reset();
			pendingObjectAnimationClip.clear();
			objectCount = static_cast<int>(objectList.size());
			selectedObjectIdx = objectList.empty() ? -1 : selectedObjectIdx % objectCount;
		}

		ImGui::Separator();
		ImGui::Text("Available Animations");
		const auto renderer = pickObject ? pickObject->GetModelRenderer() : nullptr;
		const auto model = renderer ? renderer->GetModel() : nullptr;
		if (model && model->GetAnimationCount() > 0)
		{
			if (!model->GetAnimationByName(pendingObjectAnimationClip))
				pendingObjectAnimationClip = renderer->GetCurrentAnimationName();

			if (ImGui::BeginListBox("##AvailableAnimations",
				ImVec2(-FLT_MIN, 5 * ImGui::GetTextLineHeightWithSpacing())))
			{
				for (const auto& animation : model->GetAnimations())
				{
					if (!animation) continue;
					const bool selected = pendingObjectAnimationClip == animation->name;
					if (ImGui::Selectable(Utils::WStringToString(animation->name).c_str(), selected))
						pendingObjectAnimationClip = animation->name;
					if (selected) ImGui::SetItemDefaultFocus();
				}
				ImGui::EndListBox();
			}

			ImGui::BeginDisabled(pendingObjectAnimationClip.empty());
			if (ImGui::Button("Apply"))
				renderer->PlayAnimation(pendingObjectAnimationClip, true, 1.0f, true);
			ImGui::EndDisabled();
		}
		else
		{
			ImGui::TextDisabled("No available animations");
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
