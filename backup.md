# DX_MapTool

DirectX 11 기반 지형·씬 편집 도구입니다. 기존 [포트폴리오에 공개된 기능](https://github.com/youwonsock/portfolio-dx-maptool#portfolio)을 보존하면서 x64 빌드, Assimp 에셋 파이프라인, 안전한 DXMP v2 저장 형식, 재현 가능한 Blender 에셋 제작 흐름을 추가했습니다.

![Blender MCP 고품질 에셋](Docs/Images/Assets/HQ_CinematicAssets.png)

![GPU 스키닝 애니메이션 런타임](Docs/Images/Portfolio/HQ/animation.gif)

## 지원 기능

| 영역 | 지원 내용 |
| --- | --- |
| 지형 | HeightMap 생성·편집, 피킹, RGBA Splatting |
| 공간 분할 | QuadTree, OBB/Plane Frustum Culling |
| LOD | 거리 기반 LOD, 2단계 이웃 경계 stitch로 균열 방지 |
| 모델 | 정적·스키닝 애니메이션, 모델별 인스턴싱 |
| 셰이딩 | Normal Mapping, Environment Mapping |
| 그림자 | 광원 카메라 기반 Depth-map Shadow, 2048px, texel snapping |
| 문서 | 기존 v1 읽기, 섹션 기반 DXMP v2 저장·불러오기 |

렌더 순서는 `Shadow → Main → UI`이며 Shadow 패스는 메인 카메라가 아닌 광원 카메라로 지형과 오브젝트를 컬링합니다. 기존 Tower·Cerberus·Ship 런타임 데이터도 legacy alias로 계속 읽습니다.

## 원본 포트폴리오 기능별 수동 런타임 증빙

아래 GIF는 [원본 포트폴리오의 모든 구현 항목](https://github.com/youwonsock/portfolio-dx-maptool#portfolio)을 각각 분리해 검증한 결과입니다. Debug|x64 `MapTool.exe`의 일반 편집기 창을 Computer Use로 직접 실행하고, 마우스·키보드로 데모 로드, 기능 선택, 카메라 이동, 지형 편집, 토글, 저장·불러오기를 수행했습니다.

증빙 프레임에는 `--showcase`, `--smoke-test`, `--screenshot`, WARP 숨김 창, 런타임 frame-grabber를 사용하지 않았습니다. `scripts/build-manual-evidence-gifs.py`는 Computer Use가 반환한 실제 GUI 프레임을 축소·GIF 인코딩만 하며 MapTool을 실행하거나 캡처하지 않습니다.

### QuadTree 공간 분할

![QuadTree 공간 분할](Docs/Images/Portfolio/HQ/quadtree.gif)

129×129 지형을 depth 4, 256개 leaf OBB, leaf당 8×8 patch로 분할합니다. 청록색 경계는 현재 편집기에서 렌더한 실제 leaf bounds입니다.

### Frustum Culling

![Frustum Culling](Docs/Images/Portfolio/HQ/frustum-culling.gif)

카메라 OBB/6-plane 판정을 직접 갱신했습니다. far range 190m에서는 `165 visible / 91 culled`, 90m에서는 `71 visible / 185 culled`로 바뀌며 미니맵의 초록/빨강 판정도 함께 변합니다.

### 마우스 피킹과 HeightMap 편집

![마우스 피킹과 HeightMap 편집](Docs/Images/Portfolio/HQ/heightmap.gif)

왼쪽 드래그로 실제 terrain ray pick과 sculpt를 수행했습니다. nearest hit가 node 184의 `(5.4, 6.2, -25.8)`에서 node 136/152의 편집 지점으로 이동하며 CPU 높이와 GPU vertex buffer가 즉시 갱신됩니다.

### Texture Splatting

![RGBA Texture Splatting](Docs/Images/Portfolio/HQ/texture-splatting.gif)

66,564-byte RGBA8 control map에 4번 레이어를 직접 페인팅했습니다. R/G/B/A는 각각 ForestSoil, GrassRock, CliffRock, Snow의 안정적인 asset ID로 연결됩니다.

### LOD와 이웃 경계 Stitch

![거리 기반 LOD](Docs/Images/Portfolio/HQ/lod.gif)

카메라 이동 전후 실제 active index density를 wireframe으로 비교합니다. 혼합 구간은 `LOD0 7 / LOD1 83 / LOD2 114 / LOD3 0`, stitched boundary 22개이며 모든 node LOD를 먼저 확정한 뒤 이웃 stitch를 계산합니다.

### Animation

![GPU 스키닝 애니메이션](Docs/Images/Portfolio/HQ/animation.gif)

Blender MCP로 제작한 `SK_StoneGolem_01`의 18 deform bone을 런타임 23-node rig로 변환했습니다. Idle 90, Walk 61, Attack 45프레임을 30fps로 제공하며 GIF는 32개 map instance 중 frustum-visible 26개의 실제 GPU skinning 연속 프레임입니다.

### GPU Instancing

![GPU Instancing](Docs/Images/Portfolio/HQ/gpu-instancing.gif)

같은 model/material/pass를 한 submission group으로 묶습니다. 캡처 시점의 실제 통계는 frustum-visible 51개, instance group 4개, indexed draw batch 10개, static 25개, animated 26개입니다.

### Normal Mapping

![Tangent-space Normal Mapping](Docs/Images/Portfolio/HQ/normal-mapping.gif)

BC7 Albedo, BC5 Normal, BC4 Specular SRV와 imported tangent/TBN 경로를 표시하고 `Enable tangent-space normal map`을 직접 끄고 켜 표면 조명 변화를 확인했습니다.

### Environment Mapping

![HDRI Environment Mapping](Docs/Images/Portfolio/HQ/environment-mapping.gif)

Blender MCP가 Poly Haven 4K CC0 HDRI를 2048px 여섯 면으로 렌더한 `ENV_FantasySky_01` BC7 sRGB cubemap입니다. 구형 단색 큐브 대신 구체 프로브에서 reflection, refraction, Fresnel blend를 직접 토글해 방향별 반사를 확인했습니다.

### Depth-map Shadow

![Depth-map Shadow](Docs/Images/Portfolio/HQ/depth-map-shadow.gif)

지형 AABB와 texel snapping을 적용한 광원 카메라의 2048×2048 depth map을 표시합니다. 94개 light-frustum caster와 10개 shadow draw batch를 렌더하며 토글 전후 투영 그림자가 명확히 바뀝니다.

### Save / Load

![DXMP v2 Save와 Load](Docs/Images/Portfolio/HQ/save-load.gif)

일반 편집기 UI에서 DXMP v2 문서를 불러와 `129×129 / depth 4 / 16,644 heights / 66,564 splat bytes / 94 objects` 섹션과 원본 경로를 확인합니다. `Save as...`와 `Load...`도 같은 UI 경로를 사용합니다.

## 개발 환경

- Windows x64
- Visual Studio 2022, MSVC v143 14.44.35207, C++20
- DirectX 11 및 Effects11
- PowerShell 7 또는 Windows PowerShell 5.1
- Git LFS
- Blender 5.2(검증 환경, 에셋을 재생성할 때만 필요)

의존성은 고정된 `vcpkg.json` baseline으로 `x64-windows-static-md` triplet을 사용합니다. Assimp, DirectXTex tools, Effects11, Catch2가 자동 복원됩니다. Win32/x86 구성은 지원하지 않습니다.

## 처음 빌드하기

저장소 루트의 PowerShell에서 실행합니다.

```powershell
./scripts/bootstrap.ps1 -Configuration Debug
./scripts/bootstrap.ps1 -Configuration Release
```

bootstrap은 VS2022 C++ 도구, Windows SDK, vcpkg, Git LFS를 확인하고 의존성 복원, x64 솔루션 빌드, Catch2 테스트, Effects11 셰이더 컴파일, FantasyDemo와 TestAssets의 120프레임 WARP 진단까지 수행합니다. 이 자동 진단은 HRESULT·리소스 회귀를 찾기 위한 보조 수단이며 위 기능별 GIF 증빙에는 사용하지 않았습니다. 빠른 빌드만 필요하면 `-SkipValidation`을 사용할 수 있습니다.

Visual Studio에서는 [DirectX Project.sln](DirectX%20Project/DirectX%20Project.sln)을 열고 `Debug|x64` 또는 `Release|x64`를 선택합니다.

## 실행, 회귀 테스트와 수동 검수

```powershell
./output/MapTool/Debug/MapTool.exe --asset-root ./Res
./scripts/compile-shaders.ps1 -Configuration Debug
./output/Tests/Debug/Tests.exe
```

기능 증빙을 다시 만들 때는 `MapTool.exe`의 일반 창에서 `Res/MapData/CinematicPortfolio.dxmap`을 불러온 뒤 `Portfolio evidence inspector`의 각 항목을 선택합니다. 카메라 이동, 편집, 토글, Save/Load는 Computer Use의 실제 마우스·키보드 입력으로 수행하고 반환된 GUI 프레임만 `scripts/build-manual-evidence-gifs.py`로 GIF 인코딩합니다. 자동 WARP 스모크 테스트는 CI 보조 진단으로만 유지합니다.

## Blender와 에셋 파이프라인

권위 원본은 `Assets/Blender`의 `.blend`와 생성 스크립트입니다. `Assets/Export`의 FBX는 언제든 다시 만들 수 있는 중간 산출물이므로 Git에서 제외됩니다.

```text
.blend + 생성 스크립트
  → -Z Forward / Y Up, meter, transform 적용, 삼각화된 FBX
  → Assimp AssetPipeline
  → .mesh + .anim + materials XML + asset descriptor
  → DirectXTex BC7 sRGB / BC5 / BC4 DDS
```

Blender가 설치된 환경에서 전체 에셋을 재생성합니다.

```powershell
./scripts/build-assets.ps1 -Configuration Debug
```

Blender MCP로 작업할 때는 다음 스크립트를 Blender에서 실행한 뒤 같은 빌드 스크립트에 `-SkipBlender`를 지정하면 됩니다.

- `Assets/Blender/Environment/generate_environment.py`
- `Assets/Blender/Cinematic/generate_cinematic_assets.py` — 고품질 판타지 모델·리그·2K PBR 재질
- `Assets/Blender/Fixtures/generate_fixtures.py` — Assimp 회귀 fixture를 다시 만들 때 사용
- `Assets/Blender/TestData/generate_test_assets.py` — 방향성 텍스처, 다중 재질 정적 메쉬, 4본 애니메이션 테스트 데이터를 다시 만들 때 사용

제공 고품질 에셋은 `ENV_FantasySky_01`, `SM_WatchTower_01`, `SM_Pine_01`, `SM_Rock_01`, `SK_StoneGolem_01`입니다. Blender 원본 기준 triangle 수는 각각 26,124 / 19,502 / 6,400 / 11,818이며 Stone Golem은 18 deform bone과 Idle 90 / Walk 61 / Attack 45프레임을 30fps로 포함합니다. 모델과 지형은 2048px Albedo/Normal/Specular PBR 소스를 사용하고, 환경은 4K EXR HDRI를 면당 2048px BC7 sRGB cubemap으로 변환합니다.

PBR/HDRI 원본은 Blender MCP에서 내려받은 Poly Haven CC0 데이터입니다. 사용 ID와 URL은 `Assets/Blender/Cinematic/Textures/*/*.json` 및 `Assets/Blender/Environment/ENV_FantasySky_01.json`에 고정되어 있으며 Belfast Sunset, Aerial Grass Rock, Brown Mud Leaves, Aerial Rocks, Snow, Castle Brick, Wooden Planks, Willow Bark, Green Metal Rust를 사용합니다.

추가 테스트 데이터는 `Assets/Blender/TestData`의 원본에서 생성되고 `Res/assets.registry`의 asset ID로 바로 사용할 수 있습니다.

- `TEX_TEST_UVGrid_512`: UV 방향·반전·타일 경계를 판별하는 512×512 BC7 sRGB 그리드
- `TEX_TEST_NonSquare_256x128`: width/height 및 row pitch를 검증하는 256×128 BC7 sRGB 텍스처
- `TEX_TEST_NormalRG_256x128`: tangent 방향을 검증하는 256×128 BC5 normal map
- `TEX_TEST_SpecularRamp_256x128`: 채널과 선형 샘플링을 검증하는 256×128 BC4 ramp
- `TEST_StaticMaterials_01`: 4개 mesh, 2개 material, 비균일 node transform과 112 triangle을 가진 정적 모델
- `TEST_AnimRig4_01`: Root→MidA→MidB→Tip 4본, 정점당 최대 4 weight, Idle 60/Bend 45/RootMotion 30프레임을 가진 애니메이션 모델

개별 FBX는 MapTool과 동일한 `AssetPipeline` 구현을 쓰는 CLI로 변환합니다.

```powershell
./output/AssetPipelineCli/Debug/AssetPipelineCli.exe import `
  --asset-id SK_StoneGolem_01 `
  --mesh Assets/Export/Cinematic/SK_StoneGolem_01_Mesh.fbx `
  --clip Idle=Assets/Export/Cinematic/SK_StoneGolem_01_Idle.fbx `
  --clip Walk=Assets/Export/Cinematic/SK_StoneGolem_01_Walk.fbx `
  --clip Attack=Assets/Export/Cinematic/SK_StoneGolem_01_Attack.fbx `
  --output Res
```

Autodesk FBX SDK는 제거됐지만 FBX 파일 형식은 제거되지 않았습니다. FBX는 계속 Assimp의 입력 형식이며 `.mesh`와 `.anim`으로 변환됩니다. 즉 잃는 것은 독점 SDK 의존성뿐이고, 재생성 가능한 FBX 중간 파일과 Blender 원본, 런타임 결과는 각각의 역할대로 유지됩니다.

## Assimp 변환 규칙

- 공통: left-handed 변환, winding·UV flip을 각각 한 번만 적용하고 triangulate, vertex join, tangent 계산, 구조 검증 수행
- 정적 메시: `OptimizeMeshes`만 추가 허용
- 스키닝·애니메이션: bone/node 계층을 바꾸는 `Debone`, `OptimizeGraph`, `FindInstances` 금지
- 최대 250 node/bone, 500 keyframe 및 정점당 최대 4개 bone weight 검증
- 실패 시 staging 산출물을 제거하고 구조화된 오류 반환

`TEST_AxisStatic`, `TEST_Material`, `TEST_Skeleton` fixture가 축, meter 단위, UV, normal/tangent, winding, Root→Tip 계층, weight, Idle 60프레임, Walk 30프레임을 자동 검증합니다. 추가로 `TEST_StaticMaterials_01`과 `TEST_AnimRig4_01`은 다중 mesh/material, 비균일 node transform, 4본·4 weight, 세 animation clip을 검증하며 독립 DDS fixture는 비정사각 크기와 BC7/BC5/BC4 형식을 검사합니다.

## DXMP v2 문서

DXMP v2는 little-endian magic/version과 길이가 명시된 섹션으로 구성됩니다.

- 맵 크기, tree depth, cell distance, import용 height scale
- base/splat texture asset ID
- 월드 공간 `float32` 높이 배열
- RGBA8 splat 배열
- 오브젝트 asset ID와 position/rotation/scale

높이 PNG는 import·preview 용도이고 권위 데이터는 문서 안의 월드 높이입니다. `heightScale`은 이미지 최초 import에만 적용됩니다. 저장은 같은 디렉터리의 임시 파일 작성, 재검증, 원자적 교체 순서로 수행합니다. v1은 읽기 전용이며 다시 저장하면 v2가 됩니다.

데모·테스트 문서를 재생성하려면 다음 명령을 사용합니다.

```powershell
./output/MapDocumentCli/Debug/MapDocumentCli.exe create-demo `
  --output ./Res/MapData/FantasyDemo.dxmap

./output/MapDocumentCli/Debug/MapDocumentCli.exe create-test-assets `
  --output ./Res/MapData/TestAssets.dxmap

./output/MapDocumentCli/Debug/MapDocumentCli.exe create-portfolio-showcase `
  --output ./Res/MapData/PortfolioShowcase.dxmap
```

`TestAssets.dxmap`은 데이터 파이프라인 회귀용이며 포트폴리오 시각 증빙은 `CinematicPortfolio.dxmap`을 일반 편집기에서 수동 검수합니다.

## 주요 코드 경계

- `DXCore`: `BinaryReader/BinaryWriter`, `MapDocument`, `AssetLocator`, fixed-step/검증 유틸리티
- `AssetPipeline`: Assimp 기반 FBX→런타임 변환의 단일 구현
- `Engine`: DirectX 11 실행, 리소스, 모델·애니메이션·인스턴싱
- `MapTool`: 지형 편집, QuadTree/LOD, 피킹, splatting, 렌더 패스
- `Tests`: 포맷, 안정성, Blender fixture, 피킹, 텍스처, timing/VSync 회귀 테스트

리소스는 실행 파일 위치 또는 `--asset-root`를 기준으로 `AssetLocator`가 찾습니다. 누락된 asset은 asset ID와 해석 경로를 기록하고 체커보드/기본 큐브맵으로 대체합니다.

## 현재 검증 기준

- Debug|x64 및 Release|x64 전체 솔루션 빌드
- Catch2 16 test case, 178 assertion 전체 통과(Debug/Release)
- Effects11 `.fx` 36개 전부 컴파일
- Computer Use로 Debug|x64 일반 편집기를 직접 조작한 11개 기능별 GIF 증빙
- QuadTree, Frustum Culling, HeightMap·Picking, Texture Splatting, LOD, Animation, GPU Instancing, Normal Mapping, Environment Mapping, Depth-map Shadow, Save/Load 수동 검수
- v1 fixture load, v2 exact round-trip, 잘린 파일·과도한 길이·비정상 값 거부
- Blender fixture와 Assimp 출력 비교 및 Autodesk SDK 링크/헤더 부재 확인

새 변경이 포트폴리오 기능 중 하나를 회귀시키면 해당 단계는 완료된 것으로 취급하지 않습니다.

## 원저자

- 유원석(You Won Sock)
- [GitHub](https://github.com/youwonsock)
