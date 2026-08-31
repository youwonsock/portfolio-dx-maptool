#include "pch.h"
#include "Engine.h"

#include "Global.h"
#include "IExecute.h"
#include "ShaderManager.h"

Engine::Engine(EngineDesc& desc)
{
	if (!window->Init(desc.hInstance, desc.appName.c_str(), desc.width, desc.height))
	{
		exitCode = 1;
		return;
	}
	windowInitialized = true;

	vSync = desc.vsync;
	app = desc.app;

	Run();
}

bool Engine::EngineInit()
{
	released = false;
	if (!windowInitialized || !window || !Global::g_hWnd)
		return false;
	graphics = std::make_shared<Graphics>();

	if (!graphics->Init(vSync))
		return false;
	graphicsInitialized = true;
	window->SetResizeCallback([this](UINT width, UINT height)
	{
		if (graphics)
			graphics->Resize(width, height);
	});

	// Init Manager
	{
		TimeManager::GetInstance().Init();
		timeInitialized = true;
		if (!InputManager::GetInstance().Init(Global::g_hInstance, Global::g_hWnd, true))
			return false;
		inputInitialized = true;
		if (!ResourceManager::GetInstance().Init())
			return false;
		resourcesInitialized = true;
		if (!ImGuiManager::GetInstance().Init())
			return false;
		imguiInitialized = true;
		if (!InstancingManager::GetInstance().Init())
			return false;
		instancingInitialized = true;
	}

	if (app != nullptr)
	{
		// The app owns cleanup for a partially completed Init.  Mark the stage
		// before entering it so EngineRelease can still invoke its idempotent
		// Release when an implementation reports failure.
		appInitialized = true;
		if (!app->Init())
			return false;
	}
	else
	{
		appInitialized = true;
		if (!Init())
			return false;
	}

	{
		sceneInitialized = true;
		if (!SceneManager::GetInstance().Init())
			return false;
		SceneManager::GetInstance().BeginPlay();

		cameraInitialized = true;
		if (!CameraManager::GetInstance().Init())
			return false;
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
		if (!InputManager::GetInstance().Update())
		{
			exitCode = exitCode == 0 ? 2 : exitCode;
			return false;
		}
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
	if (!graphics || !graphics->IsReadyForRender())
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
	if (released)
		return true;
	released = true;

	if (cameraInitialized)
	{
		CameraManager::GetInstance().Release();
		cameraInitialized = false;
	}
	if (sceneInitialized)
	{
		SceneManager::GetInstance().Release();
		sceneInitialized = false;
	}
	if (appInitialized)
	{
		if (app != nullptr)
			app->Release();
		else
			Release();
		appInitialized = false;
	}
	if (instancingInitialized)
	{
		InstancingManager::GetInstance().Release();
		instancingInitialized = false;
	}
	if (imguiInitialized)
	{
		ImGuiManager::GetInstance().Release();
		imguiInitialized = false;
	}
	if (resourcesInitialized)
	{
		ResourceManager::GetInstance().Release();
		ShaderManager::GetInstance().Release();
		resourcesInitialized = false;
	}
	if (inputInitialized)
	{
		InputManager::GetInstance().Release();
		inputInitialized = false;
	}
	if (timeInitialized)
	{
		TimeManager::GetInstance().Release();
		timeInitialized = false;
	}
	const bool graphicsResult = graphicsInitialized && graphics
		? graphics->Release() : true;
	graphicsInitialized = false;
	if (windowInitialized && window)
	{
		window->Release();
		windowInitialized = false;
	}
	return graphicsResult;
}

void Engine::Run()
{
	// The inheritance-style GAME_RUN macro initializes the public Window before
	// entering Run.  Record that already-completed stage so the same fail-fast
	// cleanup path is used for both engine construction styles.
	if (!windowInitialized && window && window->IsInitialized())
		windowInitialized = true;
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
			{
				exitCode = exitCode == 0 ? 2 : exitCode;
				break;
			}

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
