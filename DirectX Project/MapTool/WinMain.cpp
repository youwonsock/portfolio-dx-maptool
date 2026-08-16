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
	std::wstring smokeTestMap;
	std::wstring screenshotPath;
	PortfolioShowcaseMode showcaseMode = PortfolioShowcaseMode::None;
	bool useWarp = false;
	int argumentCount = 0;
	LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &argumentCount);
	for (int index = 1; arguments && index < argumentCount; ++index)
	{
		if (std::wstring_view(arguments[index]) == L"--asset-root" && index + 1 < argumentCount)
			assetRoot = arguments[++index];
		else if (std::wstring_view(arguments[index]) == L"--smoke-test" && index + 1 < argumentCount)
			smokeTestMap = arguments[++index];
		else if (std::wstring_view(arguments[index]) == L"--warp")
			useWarp = true;
		else if (std::wstring_view(arguments[index]) == L"--screenshot" && index + 1 < argumentCount)
			screenshotPath = arguments[++index];
		else if (std::wstring_view(arguments[index]) == L"--showcase" && index + 1 < argumentCount)
		{
			const auto parsed = ParsePortfolioShowcaseMode(arguments[++index]);
			if (!parsed)
			{
				LocalFree(arguments);
				return ERROR_INVALID_PARAMETER;
			}
			showcaseMode = *parsed;
		}
	}
	if (arguments)
		LocalFree(arguments);
	dx::AssetLocator::Instance().Initialize(executablePath, assetRoot);

	EngineDesc gameDesc;
	gameDesc.appName = L"MapTool";
	gameDesc.hInstance = hInstance;
	gameDesc.vsync = false;
	gameDesc.width = smokeTestMap.empty() || !screenshotPath.empty() ? 1280.0f : 64.0f;
	gameDesc.height = smokeTestMap.empty() || !screenshotPath.empty() ? 720.0f : 64.0f;
	gameDesc.useWarp = useWarp;
	gameDesc.hiddenWindow = !smokeTestMap.empty();
	gameDesc.frameLimit = smokeTestMap.empty() ? 0u : 120u;
	gameDesc.capturePath = screenshotPath;

	gameDesc.app = std::make_shared<MapTool>(smokeTestMap, showcaseMode);

	Engine game(gameDesc);

	_CrtDumpMemoryLeaks();

	return game.GetExitCode();
};
