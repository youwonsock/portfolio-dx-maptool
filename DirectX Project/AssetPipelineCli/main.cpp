#include "AssetPipeline/AssetPipeline.h"

#include <Windows.h>

#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace
{
std::string Utf8(const std::wstring& value)
{
    if (value.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                                         static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    if (size <= 0) return {};
    std::string result(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()),
                        result.data(), size, nullptr, nullptr);
    return result;
}

int PrintUsage()
{
    std::wcerr << L"Usage: AssetPipelineCli import --asset-id <id> --mesh <mesh.fbx> "
                  L"[--clip Name=<clip.fbx>]... --output <runtime-root>\n";
    return 2;
}
}

int wmain(int argc, wchar_t* argv[])
{
    if (argc < 2 || std::wstring(argv[1]) != L"import")
        return PrintUsage();

    dx::assets::AssetImportRequest request;
    for (int i = 2; i < argc; ++i)
    {
        const std::wstring option = argv[i];
        if ((option == L"--asset-id" || option == L"--mesh" || option == L"--clip" || option == L"--output") && i + 1 >= argc)
            return PrintUsage();

        if (option == L"--asset-id")
            request.assetId = Utf8(argv[++i]);
        else if (option == L"--mesh")
            request.meshFile = argv[++i];
        else if (option == L"--output")
            request.outputRoot = argv[++i];
        else if (option == L"--clip")
        {
            const std::wstring value = argv[++i];
            const auto separator = value.find(L'=');
            if (separator == std::wstring::npos || separator == 0 || separator + 1 >= value.size())
                return PrintUsage();
            request.clips.push_back({Utf8(value.substr(0, separator)), value.substr(separator + 1)});
        }
        else
            return PrintUsage();
    }

    dx::assets::AssetPipeline pipeline;
    const auto result = pipeline.Import(request);
    if (!result)
    {
        std::cerr << "{\"ok\":false,\"error\":" << static_cast<int>(result.error)
                  << ",\"message\":\"" << result.message << "\"}\n";
        for (const auto& diagnostic : result.diagnostics)
            std::cerr << diagnostic << '\n';
        return 1;
    }

    std::cout << "{\"ok\":true,\"assetId\":\"" << request.assetId
              << "\",\"meshes\":" << result.summary.meshCount
              << ",\"vertices\":" << result.summary.vertexCount
              << ",\"triangles\":" << result.summary.triangleCount
              << ",\"bones\":" << result.summary.boneCount
              << ",\"clips\":" << result.summary.clips.size() << "}\n";
    return 0;
}
