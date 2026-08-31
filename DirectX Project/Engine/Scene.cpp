#include "pch.h"
#include "Scene.h"

#include "GameObject.h"

#include "Collision.h"
#include "Transform.h"
#include "Camera.h"

bool Scene::Init()
{
	for (auto& gameObject : gameObjects)
	{
		if (!gameObject || !gameObject->Init())
		{
			Release();
			return false;
		}
	}
	return true;
}

void Scene::BeginPlay()
{
	for (auto& gameObject : gameObjects)
		if (gameObject) gameObject->BeginPlay();
}

void Scene::FixedUpdate()
{
	for (auto& gameObject : gameObjects)
		if (gameObject) gameObject->FixedUpdate();
}

void Scene::Update()
{
	for (auto& gameObject : gameObjects)
		if (gameObject) gameObject->Update();
}

void Scene::PostUpdate()
{
	for (auto& gameObject : gameObjects)
		if (gameObject) gameObject->PostUpdate();
}

void Scene::PreRender()
{
	for (auto& gameObject : gameObjects)
		if (gameObject) gameObject->PreRender();
}

void Scene::Render()
{
	Render({RenderPass::Main, CameraManager::GetInstance().GetMainCamera().get()});
}

void Scene::Render(const RenderContext& context)
{
	/*for (auto& gameObjects : gameObjectsMap)
	{
		for (auto& gameObject : gameObjects.second)
			gameObject->Render();
	}
	return;*/

	//instance render
	std::vector<std::shared_ptr<GameObject>> temp;
	Camera* camera = context.cullingCamera;
	if (!camera)
		camera = CameraManager::GetInstance().GetMainCamera().get();
	if (!camera)
		return;
	auto& frustum = camera->GetFrustum();

	for (auto& gameObject : gameObjects)
	{
		if (!gameObject || !gameObject->GetTransform())
			continue;
		bool isDraw = true;

		for (int j = 0; j < 6; ++j)
		{
			if (!Collision::CubeToPlane(gameObject->GetTransform()->GetBoundingBox(), frustum.planes[j]))
			{
				isDraw = false;
				break;
			}
		}

		if (isDraw)
			temp.push_back(gameObject);
	}
	
	InstancingManager::GetInstance().Render(temp);
}

void Scene::PostRender()
{
	for (auto& gameObject : gameObjects)
		if (gameObject) gameObject->PostRender();
}

void Scene::Release()
{
	for (auto& gameObject : gameObjects)
		if (gameObject) gameObject->Release();
	gameObjects.clear();
	lights.clear();
}

bool Scene::Add(std::shared_ptr<GameObject> gameObject)
{
	if (!gameObject)
		return false;
	const auto result = gameObjects.insert(gameObject);
	if (!result.second)
		return false;

	if (gameObject->GetLight() != nullptr)
		lights.insert(gameObject);
	return true;
}

void Scene::Remove(std::shared_ptr<GameObject> gameObject)
{
	if (!gameObject)
		return;
	const auto removed = gameObjects.erase(gameObject);
	if (removed > 0)
		gameObject->Release();

	if (gameObject->GetLight() != nullptr)
		lights.erase(gameObject);
}

void Scene::ClearScene()
{
	for (auto& gameObject : gameObjects)
		if (gameObject)
			gameObject->Release();
	gameObjects.clear();
	lights.clear();
}

void Scene::RenderShadowMap(const RenderContext& context)
{
	std::vector<std::shared_ptr<GameObject>> temp;
	for (auto& gameObject : gameObjects)
	{
		if (!gameObject || !gameObject->GetTransform())
			continue;
		bool visible = true;
		if (context.cullingCamera)
		{
			auto& frustum = context.cullingCamera->GetFrustum();
			for (const auto& plane : frustum.planes)
			{
				if (!Collision::CubeToPlane(gameObject->GetTransform()->GetBoundingBox(), plane))
				{
					visible = false;
					break;
				}
			}
		}
		if (visible) temp.push_back(gameObject);
	}

	InstancingManager::GetInstance().Render(temp, true);
}

