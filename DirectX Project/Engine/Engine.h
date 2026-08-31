#pragma once

#include "Graphics.h"
#include "Window.h"
#include "DXCore/FixedStep.h"

class IExecute;

struct EngineDesc
{
	std::shared_ptr<IExecute> app = nullptr;
	std::wstring appName = L"GameCoding";
	HINSTANCE hInstance = 0;
	float width = 800;
	float height = 600;
	bool vsync = false;
};

class Engine
{
private:
	bool vSync = false;
	int exitCode = 0;
	bool windowInitialized = false;
	bool graphicsInitialized = false;
	bool timeInitialized = false;
	bool inputInitialized = false;
	bool resourcesInitialized = false;
	bool imguiInitialized = false;
	bool instancingInitialized = false;
	bool appInitialized = false;
	bool sceneInitialized = false;
	bool cameraInitialized = false;
	bool released = false;
	dx::FixedStepScheduler fixedStepScheduler;
	std::shared_ptr<IExecute> app = nullptr;

public:
	std::shared_ptr<Window> window = std::make_shared<Window>();
	std::shared_ptr<Graphics> graphics = std::make_shared<Graphics>();

private:
	bool EngineInit();
	bool EngineFixedUpdate();
	bool EngineUpdate();
	bool EngineRender();
	bool EngineRelease();

public:
	// constructor
	Engine() {};				// use define GAME_RUN : mean use [inheritance(is-a)]
	Engine(EngineDesc& desc);	// if use this constructor : mean use [composition(has-a)]
	~Engine() { EngineRelease(); }

	// override these functions in child class
	virtual bool Init()			{ return true; };

	virtual void FixedUpdate()	{};
	virtual void Update()		{};
	virtual void PostUpdate()	{};

	virtual void PreRender()	{};
	virtual void Render()		{};
	virtual void PostRender()	{};

	virtual void Release()		{};

	void Run();
	int GetExitCode() const { return exitCode; }
};


#define GAME_RUN(str, width, height) int APIENTRY wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPWSTR lpCmdLine, int nCmdShow)\
{\
	Sample sample;\
	if (!sample.window->Init(hInstance, L#str, width, height)) return 1; \
	sample.Run();\
	return sample.GetExitCode(); };\

