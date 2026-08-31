#pragma once

#include "Struct.h"

class GameObject;

class Scene
{
private:
	 std::unordered_set<std::shared_ptr<GameObject>> gameObjects;
	 std::unordered_set<std::shared_ptr<GameObject>> lights;

public:
	virtual bool Init();
	virtual void BeginPlay();

	virtual void FixedUpdate();
	virtual void Update();
	virtual void PostUpdate();
	virtual void PreRender();
	virtual void Render();
	virtual void Render(const RenderContext& context);
	virtual void PostRender();

	virtual void Release();

	virtual bool Add(std::shared_ptr<GameObject> gameObject);
	virtual void Remove(std::shared_ptr<GameObject> gameObject);
	virtual void ClearScene();

	//shadow
	void RenderShadowMap(const RenderContext& context);
};

