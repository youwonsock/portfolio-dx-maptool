#pragma once

class SectionNode;

struct PickHit
{
	std::shared_ptr<SectionNode> node;
	Vector3 point = Vector3::Zero;
	float distance = 0.0f;
};

class Picking
{
public:
	std::vector<UINT> UpdateVertexIdxList;
	std::vector<SHORT> UpdateNodeIdxList;

public:
	void FindChangeVertex(Vector3 centerPos, float findRange, int leafNodeNum
							, std::shared_ptr<SectionNode>& pickNode
							, std::vector<PNCTVertex>& vertexList);

	std::optional<PickHit> FindPickFace(const Ray& ray, const std::vector<UINT>& leafNodeIdxList,
		const std::map<int, std::shared_ptr<SectionNode>>& leafNodeMap) const;
};

