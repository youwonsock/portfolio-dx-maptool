#include "pch.h"
#include "CameraManager.h"

#include "Camera.h"
#include "GameObject.h"

bool CameraManager::AddCamera(std::wstring name, std::shared_ptr<GameObject> camera)
{
	if (name.empty() || !camera || camera->GetCamera() == nullptr)
		return false;

	if (cameraMap.find(name) == cameraMap.end())
	{
		cameraMap.insert(std::make_pair(name, camera));
		return true;
	}

	return false;
}

bool CameraManager::SetMainCamera(std::wstring name)
{
	const auto found = cameraMap.find(name);
	if (found != cameraMap.end() && found->second && found->second->GetCamera())
	{
		mainCamera = found->second;
		return true;
	}

	return false;
}

std::shared_ptr<Camera> CameraManager::GetMainCamera() const
{ 
	return mainCamera ? mainCamera->GetCamera() : nullptr;
}

std::shared_ptr<Camera> CameraManager::GetCamera(std::wstring name) const
{
	const auto found = cameraMap.find(name);
	if (found != cameraMap.end() && found->second)
		return found->second->GetCamera();

	return nullptr;
}

bool CameraManager::Init()
{
	// Init may be called again after a failed scene replacement.  Keep the
	// manager in a known state and release any camera that was initialized
	// before a later camera failed.
	if (cameraMap.empty())
		return false;

	for (auto& [name, camera] : cameraMap)
		if (!camera || !camera->Init())
		{
			Release();
			return false;
		}

	// A camera must be explicitly selected by the application. Picking the
	// first map entry would hide malformed setup and make the active camera
	// depend on std::map ordering.
	if (!mainCamera || !mainCamera->GetCamera())
	{
		Release();
		return false;
	}
	return true;
}

void CameraManager::Update()
{
	for (auto& camera : cameraMap)
		if (camera.second) camera.second->Update();
}

void CameraManager::FixedUpdate()
{
	for (auto& camera : cameraMap)
		if (camera.second) camera.second->FixedUpdate();
}

void CameraManager::PostUpdate()
{
	for (auto& camera : cameraMap)
		if (camera.second) camera.second->PostUpdate();
}

void CameraManager::Release()
{
	for(auto& camera : cameraMap)
		if (camera.second) camera.second->Release();

	cameraMap.clear();
	mainCamera.reset();
}
