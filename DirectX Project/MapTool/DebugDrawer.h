#pragma once

class DebugDrawer
{
	std::shared_ptr<Shader> shader;

	std::vector<std::shared_ptr<VertexBuffer>> vertexBufferList;
	std::vector<std::shared_ptr<IndexBuffer>> indexBufferList;
	std::vector<D3D11_PRIMITIVE_TOPOLOGY> topologyList;

	void AppendGeometry(const std::vector<PNCTVertex>& vertices,
		const std::vector<UINT>& indices, D3D11_PRIMITIVE_TOPOLOGY topology);

public:
	DebugDrawer();
	~DebugDrawer();
	bool Init();
	void Release();

	void DrawLine(Vector3 start, Vector3 end, Color color);
	void DrawBox(Cube box, Color color);
	void DrawRect(const std::vector<Vector3>& points, Color color);

	void Clear()
	{
		vertexBufferList.clear();
		indexBufferList.clear();
		topologyList.clear();
	}

	void Update();
	void Render();
};
