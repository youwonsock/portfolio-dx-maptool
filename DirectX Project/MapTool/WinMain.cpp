#include "pch.h"
#include "WinMain.h"

#include "MapTool.h"
#include "DXCore/AssetLocator.h"

#include <shellapi.h>

#define _CRTDBG_MAP_ALLOC
#include <stdlib.h>
#include <crtdbg.h>

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nShowCmd)
{
	wchar_t executablePath[MAX_PATH]{};
	GetModuleFileNameW(nullptr, executablePath, MAX_PATH);
	std::optional<std::filesystem::path> assetRoot;
	int argumentCount = 0;
	LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &argumentCount);
	for (int index = 1; arguments && index < argumentCount; ++index)
	{
		if (std::wstring_view(arguments[index]) == L"--asset-root" && index + 1 < argumentCount)
			assetRoot = arguments[++index];
	}
	if (arguments)
		LocalFree(arguments);
	dx::AssetLocator::Instance().Initialize(executablePath, assetRoot);

	EngineDesc gameDesc;
	gameDesc.appName = L"MapTool";
	gameDesc.hInstance = hInstance;
	gameDesc.vsync = false;
	gameDesc.width = 1280.0f;
	gameDesc.height = 720.0f;

	gameDesc.app = std::make_shared<MapTool>();

	Engine game(gameDesc);

	_CrtDumpMemoryLeaks();

	return game.GetExitCode();
};
