#include "pch.h"
#include "InstancingManager.h"

#include "InstancingBuffer.h"
#include "GameObject.h"
#include "MeshRenderer.h"
#include "ModelRenderer.h"
#include "ModelAnimator.h"
#include "Model.h"

#include "Transform.h"
#include "Shader.h"

void InstancingManager::Render(std::vector<std::shared_ptr<GameObject>>& gameObjects, bool renderShadow)
{
	this->renderShadow = renderShadow;
	workingStats = {};
	workingStats.visibleObjects = static_cast<std::uint32_t>(gameObjects.size());

	ClearData();
	ClearBuffer();

	RenderMeshRenderer(gameObjects);
	RenderModelRenderer(gameObjects);
	RenderAnimRenderer(gameObjects);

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
		if (gameObject->GetMeshRenderer() == nullptr)
			continue;

		const InstanceID instanceID = gameObject->GetMeshRenderer()->GetInstanceID();
		cache[instanceID].push_back(gameObject);
	}

	for (auto& pair : cache)
	{
		const std::vector<std::shared_ptr<GameObject>>& gameObjects = pair.second;
		++workingStats.instanceGroups;
		workingStats.staticInstances += static_cast<std::uint32_t>(gameObjects.size());
		++workingStats.drawBatches;

		const InstanceID instanceID = pair.first;

		for(int i = 0; i < gameObjects.size(); ++i)
		{
			const std::shared_ptr<GameObject>& gameObj = gameObjects[i];

			InstancingData data;
			data.world = gameObj->GetTransform()->GetWorldMatrix();

			AddData(instanceID, data);
		}

		std::shared_ptr<InstancingBuffer>& buffer = buffers[instanceID];
		gameObjects[0]->GetMeshRenderer()->RenderInstancing(buffer);
	}
}

void InstancingManager::RenderModelRenderer(std::vector<std::shared_ptr<GameObject>>& gameObjects)
{
	std::map<InstanceID, std::vector<std::shared_ptr<GameObject>>> cache;

	for(auto& gameObject : gameObjects)
	{
		if (gameObject->GetModelRenderer() == nullptr)
			continue;

		const InstanceID instanceID = gameObject->GetModelRenderer()->GetInstanceID();
		cache[instanceID].push_back(gameObject);
	}

	// object shader pass 설정, view, proj 설정

	for (auto& pair : cache)
	{
		const std::vector<std::shared_ptr<GameObject>>& groupedObjects = pair.second;
		const InstanceID instanceID = pair.first;
		auto modelRenderer = groupedObjects.front()->GetModelRenderer();

		const bool animated = modelRenderer->GetModel() && modelRenderer->GetModel()->HasAnimation();
		++workingStats.instanceGroups;
		if (animated)
			workingStats.animatedInstances += static_cast<std::uint32_t>(groupedObjects.size());
		else
			workingStats.staticInstances += static_cast<std::uint32_t>(groupedObjects.size());
		const std::uint32_t meshCount = modelRenderer->GetModel()
			? modelRenderer->GetModel()->GetMeshCount() : 0u;
		const std::uint32_t chunks = static_cast<std::uint32_t>(
			(groupedObjects.size() + MAX_MODEL_INSTANCE - 1u) / MAX_MODEL_INSTANCE);
		workingStats.drawBatches += meshCount * chunks;
		modelRenderer->SetPass(renderShadow ? (animated ? 3 : 2) : (animated ? 1 : 0));

		for (size_t begin = 0; begin < groupedObjects.size(); begin += MAX_MODEL_INSTANCE)
		{
			auto keyFramesDesc = std::make_shared<InstancedKeyFrameDesc>();
			const size_t end = (std::min)(begin + static_cast<size_t>(MAX_MODEL_INSTANCE), groupedObjects.size());

			if (buffers.find(instanceID) == buffers.end())
				buffers[instanceID] = std::make_shared<InstancingBuffer>();
			std::shared_ptr<InstancingBuffer>& buffer = buffers[instanceID];
			buffer->ClearData();

			for (size_t index = begin; index < end; ++index)
			{
				const auto& gameObject = groupedObjects[index];
				InstancingData data{gameObject->GetTransform()->GetWorldMatrix()};
				buffer->AddData(data);

				if (!renderShadow)
					gameObject->GetModelRenderer()->UpdateKeyframeDesc();
				keyFramesDesc->keyframes[index - begin] = gameObject->GetModelRenderer()->GetKeyFrameDesc();
			}

			modelRenderer->GetShader()->PushInstancedKeyFrameData(*keyFramesDesc);
			modelRenderer->RenderInstancing(buffer);
		}
	}
}

void InstancingManager::RenderAnimRenderer(std::vector<std::shared_ptr<GameObject>>& gameObjects)
{
	std::map<InstanceID, std::vector<std::shared_ptr<GameObject>>> cache;

	for (auto& gameObject : gameObjects)
	{
		if (gameObject->GetModelAnimator() == nullptr)
			continue;

		const InstanceID instanceID = gameObject->GetModelAnimator()->GetInstanceID();
		cache[instanceID].push_back(gameObject);
	}

	for (auto& pair : cache)
	{
		const std::vector<std::shared_ptr<GameObject>>& groupedObjects = pair.second;
		const InstanceID instanceID = pair.first;
		auto animator = groupedObjects.front()->GetModelAnimator();
		++workingStats.instanceGroups;
		workingStats.animatedInstances += static_cast<std::uint32_t>(groupedObjects.size());
		const std::uint32_t meshCount = animator->GetModel()
			? animator->GetModel()->GetMeshCount() : 0u;
		const std::uint32_t chunks = static_cast<std::uint32_t>(
			(groupedObjects.size() + MAX_MODEL_INSTANCE - 1u) / MAX_MODEL_INSTANCE);
		workingStats.drawBatches += meshCount * chunks;

		for (size_t begin = 0; begin < groupedObjects.size(); begin += MAX_MODEL_INSTANCE)
		{
			auto tweenDesc = std::make_shared<InstancedTweenDesc>();
			const size_t end = (std::min)(begin + static_cast<size_t>(MAX_MODEL_INSTANCE), groupedObjects.size());

			if (buffers.find(instanceID) == buffers.end())
				buffers[instanceID] = std::make_shared<InstancingBuffer>();
			std::shared_ptr<InstancingBuffer>& buffer = buffers[instanceID];
			buffer->ClearData();

			for (size_t index = begin; index < end; ++index)
			{
				const auto& gameObject = groupedObjects[index];
				InstancingData data{gameObject->GetTransform()->GetWorldMatrix()};
				buffer->AddData(data);

				if (!renderShadow)
					gameObject->GetModelAnimator()->UpdateTweenData();
				tweenDesc->tweens[index - begin] = gameObject->GetModelAnimator()->GetTweenDesc();
			}

			animator->GetShader()->PushInstancedTweenData(*tweenDesc);
			animator->RenderInstancing(buffer);
		}
	}
}

void InstancingManager::AddData(InstanceID instanceID, InstancingData& data)
{
	if (buffers.find(instanceID) == buffers.end())
		buffers[instanceID] = std::make_shared<InstancingBuffer>();

	buffers[instanceID]->AddData(data);
}

void InstancingManager::ClearData()
{
	for(auto& buffer : buffers)
	{
		buffer.second->ClearData();
	}
}

void InstancingManager::ClearBuffer()
{
	buffers.clear();
}
