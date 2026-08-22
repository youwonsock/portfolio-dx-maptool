#include "pch.h"
#include "MapTool.h"

#include "Engine/EditorCamera.h"

#include "Terrain.h"
#include "SkyBox.h"

void MapTool::Init()
{
	{
		map = std::make_shared<GameObject>();
		map->GetTransform()->SetWorldRotation(Vector3(0, 0, 0));

		terrain = std::make_shared<Terrain>();
		map->AddComponent(terrain);
	}

	// skybox
	{
		map->AddComponent(std::make_shared<SkyBox>());
	}
		
	map->Init();

	// camera
	{
		cameraObject = std::make_shared<GameObject>();
		auto camera = std::make_shared<EditorCamera>();
		cameraObject->AddComponent(camera);

		cameraObject->GetTransform()->SetWorldPosition(Vector3(0, 48, -85));
		cameraObject->GetTransform()->SetWorldRotation(Vector3(24, 0, 0));

		CameraManager::GetInstance().AddCamera(L"MainCamera", cameraObject);
	}
}

void MapTool::FixedUpdate()
{
	map->FixedUpdate();
}

void MapTool::Update()
{
	{
		std::wstring str = std::to_wstring(TimeManager::GetInstance().GetFPS());
		SetWindowText(Global::g_hWnd, str.c_str());
	}

	map->Update();
}

void MapTool::PostUpdate()
{
	map->PostUpdate();
}

void MapTool::PreRender()
{
	map->PreRender();
}

void MapTool::Render()
{
	map->Render();
}

void MapTool::PostRender()
{
	map->PostRender();
}

void MapTool::Release()
{
	if (map) map->Release();
	map.reset();
	terrain.reset();
	cameraObject.reset();
}

bool MapTool::IsHealthy() const
{
	return terrain && terrain->IsReady();
}
