#pragma once

// direct x header
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_2.h>

#include <dinput.h>

// direct 2d header
#include <d2d1.h>
#include <d2d1helper.h>
#include <dwrite.h>

// direct x math header
#include <DirectXMath.h>
#include <DirectXPackedVector.h>
#include <DirectXCollision.h>
#ifndef XM_CONSTEXPR
#define XM_CONSTEXPR
#endif
using namespace DirectX;
using namespace DirectX::PackedVector;

//for ComPtr
#include <wrl.h>

// additional Lib header
#include <DirectXTex.h>
#include <Effects11/d3dx11effect.h>

#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>

#include "EXLibHeaders.h"

// link direct x library
#pragma comment (lib, "d3d11.lib")
#pragma comment (lib, "d3dcompiler.lib")
#pragma comment (lib, "dxgi.lib")

#pragma comment (lib, "dinput8.lib")
#pragma comment (lib, "dxguid.lib")
#pragma comment (lib, "Shell32.lib")

// link direct 2d library
#pragma comment (lib, "d2d1.lib")
#pragma comment (lib, "dwrite.lib")

// link additional Lib library
#pragma comment(lib, "DirectXTex.lib")
#pragma comment(lib, "Effects11.lib")
#ifdef _DEBUG
#pragma comment(lib, "assimp-vc143-mtd.lib")
#pragma comment(lib, "minizipsd.lib")
#pragma comment(lib, "zsd.lib")
#else
#pragma comment(lib, "assimp-vc143-mt.lib")
#pragma comment(lib, "minizips.lib")
#pragma comment(lib, "zs.lib")
#endif
#pragma comment(lib, "poly2tri.lib")
#pragma comment(lib, "polyclipping.lib")
#pragma comment(lib, "pugixml.lib")

using namespace DirectX;						// for DirectXMath
using namespace Microsoft::WRL;					// for ComPtr
using namespace tinyxml2;						// for tinyxml2	
