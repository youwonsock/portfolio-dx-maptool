#pragma once

#include "Singleton.hpp"
#include "Types.h" 

class InstancingBuffer;
class GameObject;

struct InstancingData;

struct InstancingFrameStats
{
	std::uint32_t visibleObjects = 0;
	std::uint32_t instanceGroups = 0;
	std::uint32_t staticInstances = 0;
	std::uint32_t animatedInstances = 0;
	std::uint32_t drawBatches = 0;
};

class InstancingManager : public Singleton<InstancingManager>
{
private:
	friend class Singleton<InstancingManager>;
	InstancingManager() {};

	std::map<InstanceID, std::shared_ptr<InstancingBuffer>> buffers;

	bool renderShadow = false;
	InstancingFrameStats workingStats;
	InstancingFrameStats lastMainStats;
	InstancingFrameStats lastShadowStats;
public:


private:
	void RenderMeshRenderer(std::vector<std::shared_ptr<GameObject>>& gameObjects);
	void RenderModelRenderer(std::vector<std::shared_ptr<GameObject>>& gameObjects);
	void RenderAnimRenderer(std::vector<std::shared_ptr<GameObject>>& gameObjects);

	void AddData(InstanceID instanceID, InstancingData& data);

public:
	void Render(std::vector<std::shared_ptr<GameObject>>& gameObjects, bool renderShadow = false);
	void ClearData();
	void ClearBuffer();
	const InstancingFrameStats& GetLastMainStats() const { return lastMainStats; }
	const InstancingFrameStats& GetLastShadowStats() const { return lastShadowStats; }
};

