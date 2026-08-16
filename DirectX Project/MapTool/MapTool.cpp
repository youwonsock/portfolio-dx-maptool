#include "pch.h"
#include "MapTool.h"

#include "Engine/TestCamera.h"

#include "Terrain.h"
#include "SkyBox.h"

void MapTool::Init()
{
	{
		map = std::make_shared<GameObject>();
		map->GetTransform()->SetWorldRotation(Vector3(0, 0, 0));

		terrain = std::make_shared<Terrain>(initialMapPath, showcaseMode);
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
		auto camera = std::make_shared<TestCamera>();
		camera->SetUiVisible(showcaseMode == PortfolioShowcaseMode::None);
		cameraObject->AddComponent(camera);

		Vector3 cameraPosition(0, 48, -85);
		Vector3 cameraRotation(24, 0, 0);
		switch (showcaseMode)
		{
		case PortfolioShowcaseMode::QuadTreeFrustum:
			cameraPosition = Vector3(0, 62, -94);
			cameraRotation = Vector3(29, 0, 0);
			camera->SetFarRange(190.0f);
			break;
		case PortfolioShowcaseMode::PickingHeightSplatting:
			cameraPosition = Vector3(0, 54, -62);
			cameraRotation = Vector3(35, 0, 0);
			break;
		case PortfolioShowcaseMode::Lod:
			cameraPosition = Vector3(0, 24, -104);
			cameraRotation = Vector3(12, 0, 0);
			camera->SetFarRange(220.0f);
			break;
		case PortfolioShowcaseMode::AnimationInstancing:
			cameraPosition = Vector3(0, 34, -30);
			cameraRotation = Vector3(25, 0, 0);
			break;
		case PortfolioShowcaseMode::NormalEnvironment:
			cameraPosition = Vector3(0, 28, -62);
			cameraRotation = Vector3(24, 0, 0);
			break;
		case PortfolioShowcaseMode::DepthShadow:
			cameraPosition = Vector3(0, 29, -58);
			cameraRotation = Vector3(22, 0, 0);
			break;
		case PortfolioShowcaseMode::SaveLoad:
			cameraPosition = Vector3(0, 48, -78);
			cameraRotation = Vector3(28, 0, 0);
			break;
		default:
			break;
		}
		cameraObject->GetTransform()->SetWorldPosition(cameraPosition);
		cameraObject->GetTransform()->SetWorldRotation(cameraRotation);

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
