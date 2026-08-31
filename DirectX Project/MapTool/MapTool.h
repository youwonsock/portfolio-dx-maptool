#pragma once

#include "Engine/IExecute.h"

class Terrain;

class MapTool : public IExecute
{
private:
	std::shared_ptr<GameObject> map;

	std::shared_ptr<GameObject> cameraObject;
	std::shared_ptr<Terrain> terrain;

public:
	bool Init() override;
	void FixedUpdate() override;
	void Update() override;
	void PostUpdate() override;
	void PreRender() override;
	void Render() override;
	void PostRender() override;
	void Release() override;
};

