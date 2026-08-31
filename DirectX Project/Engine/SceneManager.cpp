#include "pch.h"
#include "SceneManager.h"

bool SceneManager::Init()
{
	if (!currentScene || !currentScene->Init())
	{
		if (currentScene) currentScene->Release();
		return false;
	}
	return true;
}

void SceneManager::BeginPlay()
{
	if (currentScene)
		currentScene->BeginPlay();
}

void SceneManager::FixedUpdate()
{
	if (currentScene)
		currentScene->FixedUpdate();
}

void SceneManager::Update()
{
	if (currentScene)
		currentScene->Update();
}

void SceneManager::PostUpdate()
{
	if (currentScene)
		currentScene->PostUpdate();
}

void SceneManager::PreRender()
{
	if (currentScene)
		currentScene->PreRender();
}

void SceneManager::Render()
{
	if (currentScene)
		currentScene->Render();
}

void SceneManager::PostRender()
{
	if (currentScene)
		currentScene->PostRender();
}

void SceneManager::Release()
{
	if (currentScene)
		currentScene->Release();
}
