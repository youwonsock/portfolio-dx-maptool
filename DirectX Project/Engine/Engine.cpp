#include "pch.h"
#include "Engine.h"

#include "Global.h"
#include "IExecute.h"
#include "ShaderManager.h"

Engine::Engine(EngineDesc& desc)
{
	window->CreateClientWindow(desc.hInstance, desc.appName.c_str(), desc.width, desc.height);

	vSync = desc.vsync;
	app = desc.app;

	Run();
}

bool Engine::EngineInit()
{
	graphics = std::make_shared<Graphics>();

	graphics->Init(vSync);
	window->SetResizeCallback([this](UINT width, UINT height)
	{
		if (graphics)
			graphics->Resize(width, height);
	});

	// Init Manager
	{
		TimeManager::GetInstance().Init();
		if (!InputManager::GetInstance().Init(Global::g_hInstance, Global::g_hWnd, true))
			return false;
		ResourceManager::GetInstance().Init();
		ImGuiManager::GetInstance().Init();
	}

	if (app != nullptr)
	{
		app->Init();
		if (!app->IsHealthy())
			return false;
	}
	else
	{
		Init();
	}

	{
		SceneManager::GetInstance().Init();
		SceneManager::GetInstance().BeginPlay();

		CameraManager::GetInstance().Init();
	}

	return true;
}

/// <summary>
/// not implemented	
/// </summary>
/// <returns></returns>
bool Engine::EngineFixedUpdate()
{
	if (app != nullptr)
	{
		app->FixedUpdate();
	}
	else
	{
		FixedUpdate();
	}

	{
		CameraManager::GetInstance().FixedUpdate();
		SceneManager::GetInstance().FixedUpdate();
	}

	return true;
}

bool Engine::EngineUpdate()
{
	// update manager
	{
		TimeManager::GetInstance().Update();
		InputManager::GetInstance().Update();
		ImGuiManager::GetInstance().Update();
	}

	if (app != nullptr)
	{
		app->Update();
		app->PostUpdate();
	}
	else
	{
		Update();
		PostUpdate();
	}

	{
		CameraManager::GetInstance().Update();
		SceneManager::GetInstance().Update();

		CameraManager::GetInstance().PostUpdate();
		SceneManager::GetInstance().PostUpdate();
	}

	return true;
}

bool Engine::EngineRender()
{
	if (!graphics->IsReadyForRender())
		return true;

	graphics->PreRender();

	if (app != nullptr)
	{
		app->PreRender();
		app->Render();
		app->PostRender();
	}
	else
	{
		PreRender();
		Render();
		PostRender();
	}

	{
		SceneManager::GetInstance().PreRender();
		SceneManager::GetInstance().Render();
		SceneManager::GetInstance().PostRender();
	}

	ImGuiManager::GetInstance().Render();
	return graphics->PostRender();
}

bool Engine::EngineRelease()
{
	if (app != nullptr)
		app->Release();
	else
		Release();

	CameraManager::GetInstance().Release();
	SceneManager::GetInstance().Release();
	InputManager::GetInstance().Release();
	InstancingManager::GetInstance().ClearBuffer();
	ResourceManager::GetInstance().Release();
	ShaderManager::GetInstance().Clear();
	ImGuiManager::GetInstance().Release();

	return graphics->Release();
}

void Engine::Run()
{
	if (!EngineInit())
	{
		exitCode = 1;
		EngineRelease();
		return;
	}

	MSG msg = { 0 };
	while (msg.message != WM_QUIT)
	{
		if (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
		{
			TranslateMessage(&msg);
			DispatchMessage(&msg);
		}
		else
		{
			if (!EngineUpdate())
				break;

			bool fixedUpdateSucceeded = true;
			fixedStepScheduler.Advance(TimeManager::GetInstance().GetDeltaTime(), [&](double)
			{
				if (fixedUpdateSucceeded)
					fixedUpdateSucceeded = EngineFixedUpdate();
			});
			if (!fixedUpdateSucceeded)
				break;

			if (window->IsMinimized() || !graphics->IsReadyForRender())
			{
				WaitMessage();
				continue;
			}

			if (!EngineRender())
			{
				exitCode = 2;
				break;
			}
		}
	}

	if (!EngineRelease() && exitCode == 0)
		exitCode = 3;
}
