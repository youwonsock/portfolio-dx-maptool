#include "pch.h"
#include "InstancingManager.h"

#include "InstancingBuffer.h"
#include "GameObject.h"
#include "MeshRenderer.h"
#include "ModelRenderer.h"
#include "Model.h"

#include "Transform.h"
#include "Shader.h"

bool InstancingManager::Init()
{
	Release();
	sharedBuffer = std::make_shared<InstancingBuffer>();
	if (!sharedBuffer->Init(MAX_MESH_INSTANCE))
	{
		Release();
		return false;
	}
	return true;
}

void InstancingManager::Release()
{
	if (sharedBuffer)
		sharedBuffer->Release();
	sharedBuffer.reset();
	workingStats = {};
	lastMainStats = {};
	lastShadowStats = {};
}

void InstancingManager::Render(std::vector<std::shared_ptr<GameObject>>& gameObjects, bool renderShadow)
{
	this->renderShadow = renderShadow;
	workingStats = {};
	workingStats.visibleObjects = static_cast<std::uint32_t>(std::count_if(
		gameObjects.begin(), gameObjects.end(), [](const auto& object) { return object != nullptr; }));

	ClearData();
	if (!sharedBuffer)
		return;

	RenderMeshRenderer(gameObjects);
	RenderModelRenderer(gameObjects);

	if (renderShadow)
		lastShadowStats = workingStats;
	else
		lastMainStats = workingStats;
}

void InstancingManager::RenderMeshRenderer(std::vector<std::shared_ptr<GameObject>>& gameObjects)
{
	std::map<InstanceID, std::vector<std::shared_ptr<GameObject>>> cache;

	for (auto& gameObject : gameObjects)
	{
		if (!gameObject || !gameObject->GetTransform() || gameObject->GetMeshRenderer() == nullptr)
			continue;

		const InstanceID instanceID = gameObject->GetMeshRenderer()->GetInstanceID();
		cache[instanceID].push_back(gameObject);
	}

	for (auto& pair : cache)
	{
		const std::vector<std::shared_ptr<GameObject>>& gameObjects = pair.second;
		for (size_t begin = 0; begin < gameObjects.size(); begin += MAX_MESH_INSTANCE)
		{
			const size_t end = (std::min)(begin + static_cast<size_t>(MAX_MESH_INSTANCE), gameObjects.size());
			++workingStats.instanceGroups;
			workingStats.staticInstances += static_cast<std::uint32_t>(end - begin);
			++workingStats.drawBatches;
			sharedBuffer->ClearData();
			for (size_t index = begin; index < end; ++index)
			{
				const std::shared_ptr<GameObject>& gameObj = gameObjects[index];
				if (!gameObj || !gameObj->GetTransform())
					continue;

				InstancingData data;
				data.world = gameObj->GetTransform()->GetWorldMatrix();

				if (!sharedBuffer->AddData(data))
					return;
			}
			if (gameObjects[begin] && gameObjects[begin]->GetMeshRenderer())
				gameObjects[begin]->GetMeshRenderer()->RenderInstancing(sharedBuffer);
		}
	}
}

void InstancingManager::RenderModelRenderer(std::vector<std::shared_ptr<GameObject>>& gameObjects)
{
	std::map<InstanceID, std::vector<std::shared_ptr<GameObject>>> cache;

	for(auto& gameObject : gameObjects)
	{
		if (!gameObject || !gameObject->GetTransform() || gameObject->GetModelRenderer() == nullptr)
			continue;

		const InstanceID instanceID = gameObject->GetModelRenderer()->GetInstanceID();
		cache[instanceID].push_back(gameObject);
	}

	// object shader pass 설정, view, proj 설정

	for (auto& pair : cache)
	{
		const std::vector<std::shared_ptr<GameObject>>& groupedObjects = pair.second;
		if (groupedObjects.empty() || !groupedObjects.front() ||
			!groupedObjects.front()->GetModelRenderer())
			continue;
		const InstanceID instanceID = pair.first;
		auto modelRenderer = groupedObjects.front()->GetModelRenderer();

		const bool animated = modelRenderer->GetModel() &&
			modelRenderer->GetModel()->HasAnimation() &&
			modelRenderer->GetModel()->GetAnimationTransformSRV() != nullptr;
		++workingStats.instanceGroups;
		if (animated)
			workingStats.animatedInstances += static_cast<std::uint32_t>(groupedObjects.size());
		else
			workingStats.staticInstances += static_cast<std::uint32_t>(groupedObjects.size());
		const std::uint32_t meshCount = modelRenderer->GetModel()
			? modelRenderer->GetModel()->GetMeshCount() : 0u;
		// Static meshes can use the full shared 1000-instance buffer.  Animated
		// models retain the shader's 500-bone-palette limit per draw.
		const size_t instanceCapacity = animated
			? static_cast<size_t>(MAX_MODEL_INSTANCE)
			: static_cast<size_t>(MAX_MESH_INSTANCE);
		const std::uint32_t chunks = static_cast<std::uint32_t>(
			(groupedObjects.size() + instanceCapacity - 1u) / instanceCapacity);
		workingStats.drawBatches += meshCount * chunks;
		modelRenderer->SetPass(renderShadow ? (animated ? 3 : 2) : (animated ? 1 : 0));

		for (size_t begin = 0; begin < groupedObjects.size(); begin += instanceCapacity)
		{
			auto keyFramesDesc = std::make_shared<InstancedKeyFrameDesc>();
			const size_t end = (std::min)(begin + instanceCapacity, groupedObjects.size());
			sharedBuffer->ClearData();

			for (size_t index = begin; index < end; ++index)
			{
				const auto& gameObject = groupedObjects[index];
				if (!gameObject || !gameObject->GetTransform() || !gameObject->GetModelRenderer())
					continue;
				InstancingData data{gameObject->GetTransform()->GetWorldMatrix()};
				if (!sharedBuffer->AddData(data))
					return;

				keyFramesDesc->keyframes[index - begin] = gameObject->GetModelRenderer()->GetKeyFrameDesc();
			}

			if (animated && !modelRenderer->GetShader()->PushInstancedKeyFrameData(*keyFramesDesc))
				return;
			modelRenderer->RenderInstancing(sharedBuffer);
		}
	}
}

void InstancingManager::ClearData()
{
	if (sharedBuffer)
		sharedBuffer->ClearData();
}
