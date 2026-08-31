#include "pch.h"
#include "SpaceDivideTree.h"

#include "SectionNode.h"
#include "Terrain.h"
#include "StaticLOD.h"
#include "ObjectManager.h"
#include "DebugDrawer.h"

SpaceDivideTree::SpaceDivideTree()
{
    staticLOD = std::make_shared<StaticLOD>();
    objectManager = std::make_shared<ObjectManager>();
}

SpaceDivideTree::~SpaceDivideTree()
{
	Release();
}

// -------------------------------------------------------------------------------
// ------------------------------component functions -----------------------------
// -------------------------------------------------------------------------------

void SpaceDivideTree::Release()
{
    if (root)
    {
        root->Release();
        root.reset();
    }

    leafNodeMap.clear();
    drawNodeIndexList.clear();

    if (staticLOD)
    {
        staticLOD->Release();
        staticLOD->cellNum = 0;
        staticLOD->patchLodCount = 0;
    }

    debugDraw.reset();
    evidenceDebugDraw.reset();

    // ObjectManager owns the Scene entries as well as its bookkeeping list.
    if (objectManager)
		objectManager->Release();

    terrain.reset();
    mainShaderPass = 0;
	buildFailed = false;
}

bool SpaceDivideTree::Init(std::shared_ptr<Terrain> owner, bool allowLegacyModels)
{
	Release();
	if (!owner)
		return false;

	debugDraw = std::make_shared<DebugDrawer>();
	evidenceDebugDraw = std::make_shared<DebugDrawer>();
	if (!debugDraw->Init() || !evidenceDebugDraw->Init())
	{
		Release();
		return false;
	}

    terrain = owner;
    maxDepth = owner->devideTreeDepth;

	root = CreateNode(nullptr, 0, owner->rowCellNum
        , owner->rowNum * owner->colCellNum
        , owner->rowNum * owner->colNum - 1);
	if (!root)
	{
		Release();
		return false;
	}
	buildFailed = false;
	if (!BuildTree(root) || buildFailed || leafNodeMap.empty())
	{
		Release();
		return false;
	}

    // set neighbor node
    if (!SetNeighborNode())
	{
		Release();
		return false;
	}

    // lod
	if (!staticLOD || !staticLOD->Init(owner->rowNum, maxDepth))
	{
		Release();
		return false;
	}


    // object manager
	if (!objectManager || !objectManager->Init(owner->sceneFilePath, allowLegacyModels))
	{
		Release();
		return false;
	}
	return true;
}

void SpaceDivideTree::Update()
{
	if (!CameraManager::GetInstance().GetMainCamera())
		return;
	if (debugDraw)
		debugDraw->Update();

	if (InputManager::GetInstance().GetKeyState(DIK_P) == KeyState::PUSH)
	{
		const auto& frustum = CameraManager::GetInstance().GetMainCamera()->GetFrustum();
		const std::array<std::vector<Vector3>, 6> faces{
			std::vector<Vector3>{frustum.frustumCorners[1], frustum.frustumCorners[2],
				frustum.frustumCorners[0], frustum.frustumCorners[3]},
			std::vector<Vector3>{frustum.frustumCorners[5], frustum.frustumCorners[6],
				frustum.frustumCorners[4], frustum.frustumCorners[7]},
			std::vector<Vector3>{frustum.frustumCorners[5], frustum.frustumCorners[1],
				frustum.frustumCorners[4], frustum.frustumCorners[0]},
			std::vector<Vector3>{frustum.frustumCorners[2], frustum.frustumCorners[6],
				frustum.frustumCorners[3], frustum.frustumCorners[7]},
			std::vector<Vector3>{frustum.frustumCorners[5], frustum.frustumCorners[6],
				frustum.frustumCorners[1], frustum.frustumCorners[2]},
			std::vector<Vector3>{frustum.frustumCorners[0], frustum.frustumCorners[3],
				frustum.frustumCorners[4], frustum.frustumCorners[7]}};
		for (const auto& face : faces)
			debugDraw->DrawRect(face, Color(0.0f, 1.0f, 0.0f, 1.0f));

		for (const int index : drawNodeIndexList)
		{
			const auto found = leafNodeMap.find(index);
			if (found != leafNodeMap.end() && found->second)
				debugDraw->DrawBox(found->second->boundingBox, Color(1.0f, 0.0f, 0.0f, 1.0f));
		}
		if (objectManager)
			objectManager->ShowBoundingBox(debugDraw);
	}

	FindDrawNode();
}


void SpaceDivideTree::Render(const RenderContext& context)
{
	std::vector<int> shadowNodeIndices;
	const std::vector<int>* visibleIndices = &drawNodeIndexList;
	if (context.pass == RenderPass::Shadow)
	{
		shadowNodeIndices.reserve(leafNodeMap.size());
		for (const auto& [index, node] : leafNodeMap)
		{
			bool visible = node != nullptr;
			if (visible && context.cullingCamera)
			{
				auto& frustum = context.cullingCamera->GetFrustum();
				for (const auto& plane : frustum.planes)
				{
					if (!Collision::CubeToPlane(node->boundingBox, plane))
					{
						visible = false;
						break;
					}
				}
			}
			if (visible) shadowNodeIndices.push_back(index);
		}
		visibleIndices = &shadowNodeIndices;
	}

	std::vector<std::shared_ptr<SectionNode>> drawNodes;
	drawNodes.reserve(visibleIndices->size());
	for (const auto index : *visibleIndices)
	{
		const auto found = leafNodeMap.find(index);
		if (found != leafNodeMap.end()) drawNodes.push_back(found->second);
	}
	if (!staticLOD)
		return;
	staticLOD->Prepare(drawNodes);

	for (const auto index : *visibleIndices)
	{
		auto found = leafNodeMap.find(index);
		if (found == leafNodeMap.end() || !found->second)
			continue;
		auto& node = found->second;
		node->indexBuffer = staticLOD ? staticLOD->GetLodIndexBuffer(node) : nullptr;
		if (!node->indexBuffer)
			continue;
		node->Render(context.pass == RenderPass::Shadow ? 2u : mainShaderPass);
	}

	if (context.pass == RenderPass::Main)
	{
		if (debugDraw)
			debugDraw->Render();
		if (evidenceDebugDraw)
			evidenceDebugDraw->Render();
	}
}

// -------------------------------------------------------------------------------
// ------------------------------ tree functions -----------------------------
// -------------------------------------------------------------------------------

void SpaceDivideTree::ShowObjectUI()
{
    objectManager->ShowObjectUI();
}

void SpaceDivideTree::ObjectPicking(Ray& ray)
{
    objectManager->ObjectPicking(ray);
}

void SpaceDivideTree::ShowObjectPickingUI()
{
    objectManager->ShowObjectPickingUI();
}

void SpaceDivideTree::SpawnObject(const Vector3& spawnPoint)
{
    objectManager->SpawnObject(spawnPoint);
}

void SpaceDivideTree::UpdateVertex(std::vector<SHORT> updateNodeIdxList)
{
    for (auto& idx : updateNodeIdxList)
    {
		auto found = leafNodeMap.find(static_cast<int>(idx));
		if (found == leafNodeMap.end() || !found->second)
			return;
		auto& node = found->second;

		if (!UpdateVertexList(node))
			return;
        node->SetBoundingBox();
        if (!node->UpdateVertexBuffer())
            return;
    }
}

void SpaceDivideTree::SaveScene(std::wstring sceneFilePath)
{
    objectManager->Save(sceneFilePath);
}

std::vector<dx::MapObjectRecord> SpaceDivideTree::ExportObjects() const
{
	return objectManager ? objectManager->ExportRecords() : std::vector<dx::MapObjectRecord>{};
}

bool SpaceDivideTree::ImportObjects(const std::vector<dx::MapObjectRecord>& records,
	bool allowLegacy)
{
	return objectManager && objectManager->ImportRecords(records, allowLegacy);
}

void SpaceDivideTree::FindDrawNode()
{
    drawNodeIndexList.clear();

    const auto mainCamera = CameraManager::GetInstance().GetMainCamera();
	if (!mainCamera)
		return;
	const auto& frustum = mainCamera->GetFrustum();

	for (const auto& [index, node] : leafNodeMap)
    {
		if (!node)
			continue;
		bool isDraw = true;

        for (int j = 0; j < 6; ++j)
        {
            if (!Collision::CubeToPlane(node->boundingBox, frustum.planes[j]))
            {
                isDraw = false;
                break;
            }
        }

        if(isDraw)
			drawNodeIndexList.push_back(static_cast<int>(node->nodeIndex));
	}
}


// -------------------------------------------------------------------------------
// ------------------------------build tree functions ----------------------------
// -------------------------------------------------------------------------------

bool SpaceDivideTree::BuildTree(std::shared_ptr<SectionNode> pNode)
{
    if (!pNode || buildFailed)
		return false;
    if (SubDivide(pNode))
    {
        for (int iNode = 0; iNode < 4; ++iNode)
            if (iNode >= pNode->childNodeList.size() || !BuildTree(pNode->childNodeList[iNode]))
				return false;
    }
	return !buildFailed;
}

bool SpaceDivideTree::SubDivide(std::shared_ptr<SectionNode> pNode)
{
    if (pNode == nullptr) return false;

    auto& conerIndexList = pNode->cornerIndexList;
    UINT width = terrain.lock()->rowNum;

    // 최대 깊이 한도로 제한한다.
    if (maxDepth <= pNode->depth)
    {
        pNode->isLeafNode = true;
        
        if (!UpdateVertexList(pNode))
		{
			buildFailed = true;
			return false;
		}

        if (!pNode->InitVertexBuffer())
		{
			buildFailed = true;
            return false;
		}
        pNode->SetBoundingBox();

        leafNodeMap.insert(std::make_pair(pNode->nodeIndex, pNode));

        return false;
    }

    // 우상귀 = 좌측코너 + 스플릿크기
    // 우하귀 = 우상귀 + ( 스플릿 크기 * 전체맵 가로크기 )

    UINT dwOffsetX = (conerIndexList[1] - conerIndexList[0]);
    UINT dwOffsetZ = ((conerIndexList[2] - conerIndexList[0]) / width);

	UINT dwWidthSplit = CheckSize(dwOffsetX);
	UINT dwHeightplit = CheckSize(dwOffsetZ);
    UINT dwSplitCenter = (conerIndexList[0] + dwWidthSplit) + (dwHeightplit * width);

    UINT dwEdgeCenter[4];
    dwEdgeCenter[0] = conerIndexList[0] + dwWidthSplit;
    dwEdgeCenter[1] = conerIndexList[1] + dwHeightplit * width;
    dwEdgeCenter[2] = conerIndexList[2] + dwWidthSplit;
    dwEdgeCenter[3] = conerIndexList[0] + dwHeightplit * width;

    pNode->childNodeList.push_back(CreateNode(pNode, conerIndexList[0],
        dwEdgeCenter[0],
        dwEdgeCenter[3],
        dwSplitCenter));

    pNode->childNodeList.push_back(CreateNode(pNode, dwEdgeCenter[0],
		conerIndexList[1],
        dwSplitCenter,
        dwEdgeCenter[1]));

    pNode->childNodeList.push_back(CreateNode(pNode, dwEdgeCenter[3],
        dwSplitCenter,
		conerIndexList[2],
        dwEdgeCenter[2]));

    pNode->childNodeList.push_back(CreateNode(pNode, dwSplitCenter,
        dwEdgeCenter[1],
        dwEdgeCenter[2],
	    conerIndexList[3]));
	if (std::any_of(pNode->childNodeList.begin(), pNode->childNodeList.end(),
		[](const auto& child) { return child == nullptr; }))
	{
		buildFailed = true;
		return false;
	}

    return true;
}

bool SpaceDivideTree::SetNeighborNode()
{
    //최하단 LowQuality 패치의 기준
    for (auto& [nodeIndex, pNode] : leafNodeMap)
    {
		if (!pNode)
			return false;

        DWORD dwNumPatchCount = (DWORD)pow(2.0f, (float)pNode->depth);
        DWORD dwNeighborCol = 0;
        DWORD dwNeighborRow = 0;

        pNode->neighborNodeList.resize(4);

        if (pNode->element.y > 0)  //상
        {
            dwNeighborCol = pNode->element.x;
            dwNeighborRow = (pNode->element.y - 1) * dwNumPatchCount;
            auto iter = leafNodeMap.find(dwNeighborRow + dwNeighborCol);

			if (iter == leafNodeMap.end() || !iter->second) return false;

            pNode->neighborNodeList[3] = iter->second;
        }
        if (pNode->element.y < dwNumPatchCount - 1) // 하
        {
            dwNeighborCol = pNode->element.x;
            dwNeighborRow = (pNode->element.y + 1) * dwNumPatchCount;
            auto iter = leafNodeMap.find(dwNeighborRow + dwNeighborCol);
			if (iter == leafNodeMap.end() || !iter->second) return false;
            pNode->neighborNodeList[2] = iter->second;
        }
        if (pNode->element.x > 0) // 좌
        {
            dwNeighborCol = pNode->element.x - 1;
            dwNeighborRow = pNode->element.y * dwNumPatchCount;
            auto iter = leafNodeMap.find(dwNeighborRow + dwNeighborCol);
			if (iter == leafNodeMap.end() || !iter->second) return false;
            pNode->neighborNodeList[1] = iter->second;
        }
        if (pNode->element.x < dwNumPatchCount - 1) // 우
        {
            dwNeighborCol = pNode->element.x + 1;
            dwNeighborRow = pNode->element.y * dwNumPatchCount;
            auto iter = leafNodeMap.find(dwNeighborRow + dwNeighborCol);
			if (iter == leafNodeMap.end() || !iter->second) return false;
            pNode->neighborNodeList[0] = iter->second;
        }
    }
	return true;
}

bool SpaceDivideTree::UpdateVertexList(std::shared_ptr<SectionNode> pNode)
{
    auto terrainOwner = terrain.lock();
	if (!terrainOwner || !pNode || pNode->cornerIndexList.size() < 4u)
		return false;
	int iNumCols = terrainOwner->colNum;
    int iStartRow = pNode->cornerIndexList[0] / iNumCols;
    int iEndRow = pNode->cornerIndexList[2] / iNumCols;
    int iStartCol = pNode->cornerIndexList[0] % iNumCols;
    int iEndCol = pNode->cornerIndexList[1] % iNumCols;

    int iNumColCell = iEndCol - iStartCol;
    int iNumRowCell = iEndRow - iStartRow;
    pNode->vertices.resize((iEndCol - iStartCol + 1) * (iEndRow - iStartRow + 1));

    int iIndex = 0;
    auto& terrainVertexList = terrainOwner->vertices;
	if (iStartRow < 0 || iStartCol < 0 || iEndRow < iStartRow || iEndCol < iStartCol ||
		static_cast<size_t>(iEndRow) * iNumCols + iEndCol >= terrainVertexList.size())
		return false;
    for (int iRow = iStartRow; iRow <= iEndRow; iRow++)
    {
        for (int iCol = iStartCol; iCol <= iEndCol; iCol++)
        {
            int iCurrentIndex = iRow * iNumCols + iCol;
            pNode->vertices[iIndex++] = terrainVertexList[iCurrentIndex];
        }
    }
	return true;
}

UINT SpaceDivideTree::CheckSize(UINT dwSize)
{
    float fCount = 0;
    DWORD dwChecker = dwSize / 2;
    if (dwChecker <= 0) return 0;

    while (dwChecker != 0)
    {
        dwChecker >>= 1;
        fCount += 1.0f;
    }
    float fMinimum = pow(2.0f, fCount - 1.0f);
    float fMaximum = pow(2.0f, fCount);
    // fMin = abs( fMin - P0 ) - abs( P1 - fMin );
    // fMax = abs( fMax - P0 ) - abs( P1 - fMax );
    // return min( fMin, fMax );
    float fMin = fabs(fMinimum - fabs(((float)dwSize - fMinimum)));
    float fMax = fabs(fMaximum - fabs(((float)dwSize - fMaximum)));

    // 비교값이 같다면 작은 분할크기를 반환한다. 예) fMin=1 : fMax=1 => fMinimum=2 : fMaximum=4
    if (fMin <= fMax)
    {
        return (UINT)fMinimum;
    }
    return (UINT)fMaximum;
}

std::shared_ptr<SectionNode> SpaceDivideTree::CreateNode(std::shared_ptr<SectionNode> pParent, DWORD LT, DWORD RT, DWORD LB, DWORD RB)
{
	const auto terrainOwner = terrain.lock();
	if (!terrainOwner || RT <= LT || LB <= LT || RB <= LB)
		return nullptr;
    SectionNodeDesc desc;

    desc.pParent = pParent;
    desc.LT = LT;
    desc.RT = RT;
    desc.LB = LB;
    desc.RB = RB;
    desc.colNum = terrainOwner->colNum;

    std::shared_ptr<SectionNode> NewNode = std::make_shared<SectionNode>(desc);

    return NewNode;
}
