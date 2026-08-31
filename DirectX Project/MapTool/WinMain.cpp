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
		if (std::wstring_view(arguments[index]) == L"--asset-root")
		{
			assetRoot = index + 1 < argumentCount
				? std::optional<std::filesystem::path>(arguments[++index])
				: std::optional<std::filesystem::path>(std::filesystem::path{});
		}
	}
	if (arguments)
		LocalFree(arguments);
	if (!dx::AssetLocator::Instance().Init(executablePath, assetRoot))
	{
		const std::wstring message = L"Asset initialization failed: " +
			Utils::StringToWString(dx::AssetLocator::Instance().LastError());
		MessageBoxW(nullptr, message.c_str(), L"MapTool", MB_OK | MB_ICONERROR);
		return 1;
	}

	EngineDesc gameDesc;
	gameDesc.appName = L"MapTool";
	gameDesc.hInstance = hInstance;
	gameDesc.vsync = false;
	gameDesc.width = 1280.0f;
	gameDesc.height = 720.0f;

	gameDesc.app = std::make_shared<MapTool>();

	int exitCode = 1;
	{
		Engine game(gameDesc);
		exitCode = game.GetExitCode();
	}
	dx::AssetLocator::Instance().Release();

	_CrtDumpMemoryLeaks();

	return exitCode;
};
