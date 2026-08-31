#include "pch.h"
#include "MapTool.h"

#include "Engine/EditorCamera.h"

#include "Terrain.h"
#include "SkyBox.h"

bool MapTool::Init()
{
	{
		map = std::make_shared<GameObject>();
		map->GetTransform()->SetWorldRotation(Vector3(0, 0, 0));

		terrain = std::make_shared<Terrain>();
		if (!map->AddComponent(terrain))
		{
			Release();
			return false;
		}
	}

	// skybox
	{
		if (!map->AddComponent(std::make_shared<SkyBox>()))
		{
			Release();
			return false;
		}
	}
		
	if (!map->Init())
	{
		Release();
		return false;
	}

	// camera
	{
		cameraObject = std::make_shared<GameObject>();
		auto camera = std::make_shared<EditorCamera>();
		if (!cameraObject->AddComponent(camera))
		{
			Release();
			return false;
		}

		cameraObject->GetTransform()->SetWorldPosition(Vector3(0, 48, -85));
		cameraObject->GetTransform()->SetWorldRotation(Vector3(24, 0, 0));

		if (!CameraManager::GetInstance().AddCamera(L"MainCamera", cameraObject))
		{
			Release();
			return false;
		}
		if (!CameraManager::GetInstance().SetMainCamera(L"MainCamera"))
		{
			Release();
			return false;
		}
	}
	return true;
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
	// CameraManager owns the registered camera object.  Clear it here as well
	// as in Engine's normal shutdown path so a partially failed MapTool::Init
	// cannot leave a dangling MainCamera registration behind.
	CameraManager::GetInstance().Release();
	if (map) map->Release();
	map.reset();
	terrain.reset();
	cameraObject.reset();
}
