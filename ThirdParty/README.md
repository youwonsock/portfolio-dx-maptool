# Bundled offline dependencies

`ThirdParty` is the complete native dependency bundle used by this repository. After a normal Git LFS clone has completed, the Visual Studio solution builds without vcpkg, package restore, or network access.

The bundle is x64-only and was built for MSVC `14.44.35207`: `/MDd` for Debug and `/MD` for Release. PDB files and package-manager metadata are intentionally excluded.

| Location | Contents |
| --- | --- |
| `include` | Public headers for every direct and transitive dependency |
| `lib/x64-debug`, `lib/x64-release` | Import libraries plus static-only Effects11 and polyclipping libraries |
| `runtime/x64-debug`, `runtime/x64-release` | Assimp's six-DLL closure and DirectXTex.dll |
| `tools/directxtex` | `texconv.exe`, `texassemble.exe`, and `texadiag.exe` |
| `licenses` | Original license text, mapped per package in `manifest.json` |

Assimp, DirectXTex, poly2tri, minizip, zlib, kubazip, and pugixml use DLLs. Effects11 and polyclipping are static-only upstream packages. DirectXMath, RapidJSON, stb, and utfcpp are header-only. Exact package versions, provenance, and SHA-256 values for every bundled header, library, DLL, tool, and license are in `manifest.json`.

Do not replace individual files in this directory. `manifest.json` records the expected SHA-256 value and provenance for every bundled file; MSBuild also fails before linking when a required import library or runtime DLL is missing.
