#pragma once

#include "Singleton.hpp"

#include "Scene.h"

class SceneManager : public Singleton<SceneManager>
{
private:
	friend class Singleton<SceneManager>;
	SceneManager() {};

	std::shared_ptr<Scene> currentScene = std::make_shared<Scene>();

public:
	~SceneManager() {};

	bool Init();
	void BeginPlay();

	void FixedUpdate();
	void Update();
	void PostUpdate();

	void PreRender();
	void Render();
	void PostRender();

	void Release();

	template<typename T>
	bool ChangeScene(std::shared_ptr<T> scene)
	{
		if (!scene || !scene->Init())
			return false;

		currentScene->Release();
		currentScene = std::move(scene);
		currentScene->BeginPlay();
		return true;
	}

	std::shared_ptr<Scene> GetCurrentScene() { return currentScene; }
};

