# DirectX 11 MapTool

DirectX 11로 만든 지형 편집 도구입니다. Terrain 편집, 오브젝트 배치, 렌더링 기능을 한 에디터에서 다룹니다. DirectX 11 강의를 기반으로 진행한 1인 프로젝트이며, 구조는 직접 설계하고 고쳐 가며 만들었습니다.

<img src="Docs/Images/feature-heightmap.png" alt="브러시로 Terrain 높이를 편집하는 MapTool 화면" width="75%">

## 목차

- [프로젝트 개요](#프로젝트-개요)
- [개발 과정](#개발-과정)
- [프로젝트 요약](#프로젝트-요약)
- [사용 기술](#사용-기술)
- [클래스 구조 UML](#클래스-구조-uml)
- [기능 상세](#기능-상세)
- [빌드 및 실행](#빌드-및-실행)

## 프로젝트 개요

| 항목 | 내용 |
| --- | --- |
| 개발 형태 | 1인 프로젝트 — 강의 기반으로 진행, 구조는 직접 설계·수정 |
| 개발자 | 유원석 (You Won Sock) |
| GitHub | [youwonsock](https://github.com/youwonsock) |
| 이메일 | qazwsx233434@gmail.com |
| 개발 기간 | 2023.11 ~ 2024.01, 2026.08 ~ 09 재정리 (커밋 이력 기준) |
| 프로젝트 목적 | DirectX 11 기반 Terrain/Map Editor 구현 및 실시간 렌더링 기술 검증 |
| 개발 언어 | C++20, HLSL |
| 개발 도구 | Visual Studio 2022, MSVC v143 (`14.44.35207`), Windows 10/11 SDK |
| 그래픽 API | Direct3D 11, Effects11 |
| 주요 라이브러리 | ImGui, ImGuiFileDialog, Assimp, DirectXTex, DirectXMath, stb |

## 개발 과정

커밋 이력을 기준으로 세 구간으로 나뉩니다.

| 기간 | 내용 |
| --- | --- |
| 2023.11 ~ 12 초 | 강의 진도에 맞춰 엔진 기반을 만들었습니다. 버퍼와 셰이더 기초, 조명과 머티리얼, Assimp 메시 로딩, 애니메이션, ImGui 연동 순서입니다. |
| 2023.12 ~ 2024.01 | `MapTool` 프로젝트를 추가하고 지형 편집 기능을 만들었습니다. HeightMap, Frustum Culling, Picking, Splatting, LOD, 인스턴싱, SkyBox와 환경 매핑, 그림자 순서입니다. |
| 2026.08 ~ 09 | 에셋 파이프라인(`AssetPipeline`)과 에셋 경로·맵 저장 계층(`DXCore`)을 새로 나누고, 필수 에셋이 없으면 바로 실패하도록 정책을 정리했습니다. |

## 프로젝트 요약

MapTool은 지형을 만들고 고치며 오브젝트를 배치하는 에디터입니다. Terrain 렌더링에 필요한 공간 분할, 컬링, LOD, 쉐이딩, 그림자, 애니메이션, 인스턴싱의 결과를 같은 화면에서 확인할 수 있습니다.

주요 작업 흐름은 다음과 같습니다.

1. `AssetLocator`가 `Res/assets.registry`를 읽어 런타임 에셋 경로를 해석합니다.
2. `Engine`이 Window, Graphics, Resource, Input, Scene 수명주기를 초기화합니다.
3. `MapTool`의 `Terrain`이 `MapDocument`를 기반으로 height/splat 데이터와 Terrain runtime을 구성합니다.
4. `SpaceDivideTree`, `ObjectManager`, `MapRenderer`가 Terrain과 배치 오브젝트를 갱신하고 렌더링합니다.
5. `AssetPipeline`이 모델·재질·애니메이션 에셋을 런타임 리소스로 준비합니다.
6. Save/Load는 `DXCore::MapDocument`와 `BinaryIO`를 통해 DXMP 파일로 처리합니다.

## 사용 기술

### Engine

`GameObject`, `Component`, `Scene`을 기반으로 업데이트·렌더링 수명주기를 관리합니다. `CameraManager`, `InputManager`, `ResourceManager`, `Shader`, Buffer 계층, `InstancingManager`가 공통 런타임 기능을 제공합니다.

### DXCore

`AssetLocator`와 registry로 에셋 ID를 경로로 변환하고, `MapDocument`와 `BinaryIO`로 Terrain 설정·height·splat·오브젝트 기록을 저장합니다. 저장 형식은 DXMP v3이고, 이전 형식의 맵 파일도 읽습니다.

### AssetPipeline

Assimp로 FBX를 읽어 mesh, skeleton, material, texture binding, animation clip을 검증하고 MapTool이 사용할 런타임 asset manifest와 바이너리 리소스를 생성합니다. 선언된 필수 리소스가 없으면 자동 대체 없이 임포트를 실패시킵니다.

### MapTool

`Terrain`이 편집 상태와 맵 데이터를 소유하고, `HeightMap`·`Splatting`은 지형 편집 데이터를 관리합니다. `SpaceDivideTree`는 Terrain node와 오브젝트를 공간별로 관리하며, `MapRenderer`는 Terrain/Object shader, SkyBox/cubemap, Environment Mapping probe, depth-map shadow를 담당합니다.

### Direct3D 11 / HLSL

Terrain과 모델을 shader pass로 렌더링하고, constant buffer·texture SRV·structured/instancing buffer를 통해 CPU 데이터를 GPU에 전달합니다. Normal Mapping, Environment Mapping, shadow map, skinning animation은 각각 전용 HLSL 경로를 사용합니다.

### ImGui

Terrain 편집 UI, Object UI, 파일 대화상자와 에셋 선택·배치 인터페이스를 제공합니다.

## 클래스 구조 UML

클래스 구조의 원본은 [`UML.plantuml`](UML.plantuml)에 있습니다. 핵심 소유 관계는 다음과 같습니다.

- `Terrain` → `HeightMap`, `Splatting`, `SpaceDivideTree`, `MapRenderer`
- `SpaceDivideTree` → `SectionNode`, `StaticLOD`, `ObjectManager`
- `MapRenderer` → Terrain/Object shader, SkyBox/cubemap, Environment Mapping probe, shadow resources
- `Shader` → 내부 technique/pass runtime data

<img src="Docs/Images/UML.png" alt="MapTool 클래스 구조 UML" width="75%">

### 클래스별 역할

- `Component`: GameObject에 부착되는 공통 컴포넌트 인터페이스와 생명주기를 제공합니다.
- `Terrain`: 지형 편집 상태와 Terrain runtime을 소유하고 각 지형 기능을 조정합니다.
- `HeightMap`: 정점 높이 데이터를 저장하고 브러시 기반 높이 편집을 처리합니다.
- `Splatting`: RGBA 레이어 weight와 Terrain 재질 혼합 데이터를 관리합니다.
- `SpaceDivideTree`: Terrain을 계층적으로 분할하고 노드 갱신·컬링·LOD 선택을 조정합니다.
- `SectionNode`: 분할된 Terrain 영역의 경계, OBB, vertex/index buffer를 보유합니다.
- `StaticLOD`: 거리 단계별 Terrain index buffer와 edge stitching 데이터를 제공합니다.
- `ObjectManager`: Terrain에 배치된 모델과 GameObject의 생성·갱신을 관리합니다.
- `MapRenderer`: Terrain/Object shader, SkyBox·cubemap, 환경 probe, shadow 자원을 소유하고 렌더링합니다.
- `Shader`: technique/pass 상태와 Draw·Dispatch 실행을 캡슐화합니다.

## 기능 상세

### QuadTree 공간 분할

코드: [`SpaceDivideTree.cpp`](DirectX%20Project/MapTool/SpaceDivideTree.cpp), [`SectionNode.cpp`](DirectX%20Project/MapTool/SectionNode.cpp)

**목적**

Terrain을 계층적인 node로 나누어 필요한 영역만 갱신·렌더링하고, 공간 분할 결과를 시각적으로 확인합니다.

**핵심 구현**

- `SpaceDivideTree`가 root를 네 개의 child node로 재귀 분할합니다.
- 각 `SectionNode`는 corner index, vertex/index buffer, OBB bounding box를 보유합니다.
- 최대 depth에 도달한 node를 leaf로 등록합니다.
- 데모 구성은 `1025×1025` 정점 Terrain과 depth `5`를 사용해 1024개 leaf를 구성합니다.

<img src="Docs/Images/feature-quadtree.png" alt="QuadTree 공간 분할" width="75%">

### Frustum Culling

코드: [`SpaceDivideTree.cpp`](DirectX%20Project/MapTool/SpaceDivideTree.cpp), [`Camera.cpp`](DirectX%20Project/Engine/Camera.cpp)

**목적**

카메라 화면에 포함되는 Terrain node만 제출하고 화면 밖 node를 제외하는 과정을 시각적으로 보여줍니다.

**핵심 구현**

- 카메라 view/projection으로 frustum의 6개 plane을 구성합니다.
- 각 leaf의 OBB와 plane을 비교해 visible node를 선별합니다.
- 제출된 node와 컬링된 node를 서로 다른 색상으로 표시합니다.
- QuadTree와 동일한 Terrain 형상 및 `1025×1025`, depth `5` 환경을 사용합니다.

<img src="Docs/Images/feature-frustum-culling.png" alt="Frustum Culling" width="75%">

### Mouse Picking 및 HeightMap 편집

코드: [`Terrain.cpp`](DirectX%20Project/MapTool/Terrain.cpp), [`HeightMap.cpp`](DirectX%20Project/MapTool/HeightMap.cpp)

**목적**

마우스 위치의 Terrain face를 찾고 브러시 영역의 높이를 실시간으로 수정합니다.

**핵심 구현**

- 카메라 Ray와 Terrain leaf OBB를 먼저 검사합니다.
- 후보 node의 triangle과 Ray를 교차시켜 가장 가까운 hit point를 선택합니다.
- hit point와 brush 크기로 변경 정점 목록을 계산합니다.
- HeightMap 데이터를 수정한 뒤 관련 node vertex buffer를 갱신합니다.
- 데모 구성은 언덕과 평지를 포함한 `1025×1025` Terrain과 기본 brush `10`을 사용합니다.

<img src="Docs/Images/feature-heightmap.png" alt="Mouse Picking 및 HeightMap 편집" width="75%">

### Texture Splatting

코드: [`Splatting.cpp`](DirectX%20Project/MapTool/Splatting.cpp), [`MapToolShader.fx`](Res/Shader/MapToolShader/MapToolShader.fx)

**목적**

Terrain 표면에 여러 재질 레이어를 혼합하고 브러시로 영역별 weight를 편집합니다.

**핵심 구현**

- RGBA 채널을 Grass, Dirt, Rock, Sand 레이어의 weight로 사용합니다.
- shader가 base texture와 4개 splat layer를 weight에 따라 혼합합니다.
- picking으로 선택한 Terrain 영역의 alpha 데이터를 갱신합니다.
- 데모 구성은 `513×513` 정점 Terrain과 depth `4`를 사용합니다.

<img src="Docs/Images/feature-texture-splatting.png" alt="Texture Splatting" width="75%">

### LOD 및 Edge Stitching

코드: [`StaticLOD.cpp`](DirectX%20Project/MapTool/StaticLOD.cpp), [`SpaceDivideTree.cpp`](DirectX%20Project/MapTool/SpaceDivideTree.cpp)

**목적**

카메라 거리별로 Terrain patch의 삼각형 밀도를 변경하면서 인접 patch 경계가 갈라지지 않도록 합니다.

**핵심 구현**

- `StaticLOD`가 LOD 단계별 index buffer를 미리 생성합니다.
- `SpaceDivideTree`가 camera distance에 따라 patch의 LOD를 선택합니다.
- 인접 patch의 LOD 차이를 검사하고 edge stitching index를 사용합니다.
- 데모 구성은 장주기 굴곡 Terrain, 64-cell patch와 wireframe pass를 사용합니다.

<img src="Docs/Images/feature-lod.png" alt="LOD 및 Edge Stitching" width="75%">

### GPU Instancing + Animation

코드: [`InstancingManager.cpp`](DirectX%20Project/Engine/InstancingManager.cpp), [`ObjectShader.fx`](Res/Shader/MapToolShader/ObjectShader.fx)

**목적**

같은 모델을 여러 개 렌더링하면서 인스턴스별 애니메이션 상태를 GPU에서 처리합니다.

**핵심 구현**

- `InstancingManager`가 같은 모델의 GameObject를 하나의 instance group으로 묶습니다.
- 중앙 평지에 Knight 1024개를 생성합니다.
- `idle`, `run`, `slash`, `Knight` clip을 인스턴스마다 다르게 배정합니다.
- animated model은 `MAX_MODEL_INSTANCE=500` 단위로 `500+500+24` 세 chunk를 렌더링합니다.
- animation transform texture와 instancing buffer를 사용해 skinning 데이터를 GPU에 전달합니다.

<img src="Docs/Images/feature-gpu-instancing-animation.png" alt="GPU Instancing 및 Animation" width="75%">

### Normal Mapping

코드: [`ObjectShader.fx`](Res/Shader/MapToolShader/ObjectShader.fx)

**목적**

저해상도 geometry에서도 normal texture를 이용해 표면의 미세한 방향 변화를 표현합니다.

**핵심 구현**

- FBX에서 tangent 데이터를 가져와 tangent-space basis를 구성합니다.
- shader에서 TBN을 통해 normal texture를 world/light 계산에 사용합니다.
- material에 선언된 normal/specular texture만 binding합니다.
- 데모 구성은 서로 다른 yaw를 가진 Knight 3개를 사용합니다.

<img src="Docs/Images/feature-normal-mapping.png" alt="Normal Mapping" width="75%">

### Environment Mapping

코드: [`MapRenderer.cpp`](DirectX%20Project/MapTool/MapRenderer.cpp), [`SkyBox.fx`](Res/Shader/MapToolShader/SkyBox.fx)

**목적**

cubemap을 이용해 반사·굴절 물체가 주변 환경을 샘플링하도록 합니다.

**핵심 구현**

- `ENV_FantasySky_01` cubemap을 reflection/refraction 방향으로 샘플링합니다.
- Fresnel 계수로 반사와 굴절 결과를 혼합합니다.
- SkyBox와 Environment Mapping probe는 `MapRenderer`가 함께 소유합니다.
- 데모 장면에서는 반사를 확인하기 쉽게 probe 구체를 크게 그립니다.

<img src="Docs/Images/feature-environment-mapping.png" alt="Environment Mapping" width="75%">

### Depth-map Shadow

코드: [`MapRenderer.cpp`](DirectX%20Project/MapTool/MapRenderer.cpp)

**목적**

광원 시점에서 만든 depth map을 Terrain과 오브젝트의 main pass에 적용합니다.

**핵심 구현**

- Terrain bounds로 light camera의 view/projection을 계산합니다.
- shadow render target에 Terrain과 오브젝트를 depth pass로 렌더링합니다.
- shadow matrix와 SRV를 Terrain/Object shader에 전달합니다.
- 데모 구성은 평지의 Knight 256개를 shadow caster로 사용합니다.

<img src="Docs/Images/feature-depth-map-shadow.png" alt="Depth-map Shadow" width="75%">

## 빌드 및 실행

### 요구 환경

- Visual Studio 2022 Desktop development with C++ workload
- MSVC `14.44.35207` 및 v143 toolset
- Windows 10/11 SDK
- Git LFS가 설치된 정상 clone

Assimp, DirectXTex, Effects11과 그 의존 라이브러리는 `ThirdParty` 폴더에 들어 있고, 구성은 [`ThirdParty/README.md`](ThirdParty/README.md)에 적었습니다. 정상적인 Git LFS clone 이후에는 package restore나 네트워크 다운로드가 필요하지 않습니다.

### Visual Studio

[`DirectX Project/DirectX Project.sln`](DirectX%20Project/DirectX%20Project.sln)을 열고 `MapTool`을 startup project로 지정한 뒤 `Debug|x64` 또는 `Release|x64`로 빌드합니다.

### Developer PowerShell

```powershell
msbuild ".\DirectX Project\DirectX Project.sln" /m /p:Configuration=Debug /p:Platform=x64
```

Release 빌드는 `Configuration=Release`로 바꿉니다. 실행 파일은 `output/MapTool/<Configuration>/MapTool.exe`에 생성됩니다.

### Asset root

- 기본 asset root: 실행 파일 기준으로 탐색되는 `Res`
- 명시적 root: `--asset-root <path>` 또는 `DX_ASSET_ROOT`
- registry: `Res/assets.registry`
