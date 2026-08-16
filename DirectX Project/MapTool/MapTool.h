#pragma once

#include "PortfolioShowcase.h"

class Terrain;

class MapTool : public IExecute
{
private:
	std::shared_ptr<GameObject> map;

	std::shared_ptr<GameObject> cameraObject;
	std::shared_ptr<Terrain> terrain;
	std::wstring initialMapPath;
	PortfolioShowcaseMode showcaseMode = PortfolioShowcaseMode::None;

public:
	explicit MapTool(std::wstring initialMapPath = L"",
		PortfolioShowcaseMode mode = PortfolioShowcaseMode::None)
		: initialMapPath(std::move(initialMapPath)), showcaseMode(mode) {}
	bool IsHealthy() const override;
	// IExecute을(를) 통해 상속됨
	void Init() override;
	void FixedUpdate() override;
	void Update() override;
	void PostUpdate() override;
	void PreRender() override;
	void Render() override;
	void PostRender() override;
	void Release() override;
};

