#include "pch.h"
#include "DebugDrawer.h"

DebugDrawer::DebugDrawer() = default;

DebugDrawer::~DebugDrawer()
{
	Release();
}

bool DebugDrawer::Init()
{
	Release();
	shader = ResourceManager::GetInstance().Load<Shader>(
		L"DebugDrawerShader", L"Shader/MapToolShader/DebugShader.fx");
	return shader != nullptr;
}

void DebugDrawer::Release()
{
	Clear();
	shader.reset();
}

void DebugDrawer::AppendGeometry(const std::vector<PNCTVertex>& vertices,
	const std::vector<UINT>& indices, D3D11_PRIMITIVE_TOPOLOGY topology)
{
	auto vertexBuffer = std::make_shared<VertexBuffer>();
	if (!vertexBuffer->Init(vertices))
		return;
	vertexBufferList.push_back(std::move(vertexBuffer));

	auto indexBuffer = std::make_shared<IndexBuffer>();
	if (!indexBuffer->Init(indices))
	{
		vertexBufferList.pop_back();
		return;
	}
	indexBufferList.push_back(std::move(indexBuffer));
	topologyList.push_back(topology);
}

void DebugDrawer::DrawLine(Vector3 start, Vector3 end, Color color)
{
	const std::vector<PNCTVertex> vertices{
		PNCTVertex(start, Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(end, Vector2::Zero, color, Vector3::Zero)};
	AppendGeometry(vertices, {0u, 1u}, D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
}

void DebugDrawer::DrawBox(Cube box, Color color)
{
	const auto& points = box.points;
	const std::vector<PNCTVertex> vertices{
		PNCTVertex(points[0], Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(points[1], Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(points[3], Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(points[2], Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(points[4], Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(points[5], Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(points[7], Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(points[6], Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(points[4], Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(points[5], Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(points[1], Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(points[0], Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(points[2], Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(points[3], Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(points[7], Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(points[6], Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(points[4], Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(points[0], Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(points[2], Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(points[6], Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(points[1], Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(points[5], Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(points[7], Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(points[3], Vector2::Zero, color, Vector3::Zero)};

	const std::vector<UINT> indices{
		0u, 1u, 2u, 0u, 2u, 3u,
		4u, 5u, 6u, 4u, 6u, 7u,
		8u, 9u, 10u, 8u, 10u, 11u,
		12u, 13u, 14u, 12u, 14u, 15u,
		16u, 17u, 18u, 16u, 18u, 19u,
		20u, 21u, 22u, 20u, 22u, 23u};
	AppendGeometry(vertices, indices, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
}

void DebugDrawer::DrawRect(const std::vector<Vector3>& points, Color color)
{
	if (points.size() < 4u)
		return;

	const std::vector<PNCTVertex> vertices{
		PNCTVertex(points[0], Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(points[1], Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(points[2], Vector2::Zero, color, Vector3::Zero),
		PNCTVertex(points[3], Vector2::Zero, color, Vector3::Zero)};
	AppendGeometry(vertices, {0u, 1u, 2u, 2u, 1u, 3u},
		D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
}

void DebugDrawer::Update()
{
	if (InputManager::GetInstance().GetKeyState(DIK_I) == KeyState::PUSH)
		Clear();
}

void DebugDrawer::Render()
{
	const auto camera = CameraManager::GetInstance().GetMainCamera();
	if (!shader || vertexBufferList.empty() || !camera || !Global::g_immediateContext ||
		vertexBufferList.size() != indexBufferList.size() ||
		vertexBufferList.size() != topologyList.size())
		return;

	Matrix world = Matrix::Identity;
	auto worldVariable = shader->GetMatrix("WorldD");
	auto viewVariable = shader->GetMatrix("ViewD");
	auto projectionVariable = shader->GetMatrix("ProjectionD");
	if (!worldVariable || !viewVariable || !projectionVariable)
		return;
	worldVariable->SetMatrix(reinterpret_cast<float*>(&world));
	viewVariable->SetMatrix(
		reinterpret_cast<float*>(&camera->viewMatrix));
	projectionVariable->SetMatrix(
		reinterpret_cast<float*>(&camera->projectionMatrix));

	for (std::size_t index = 0; index < vertexBufferList.size(); ++index)
	{
		UINT stride = vertexBufferList[index]->GetStride();
		UINT offset = vertexBufferList[index]->GetOffset();
		Global::g_immediateContext->IASetPrimitiveTopology(topologyList[index]);
		Global::g_immediateContext->IASetVertexBuffers(0, 1,
			vertexBufferList[index]->GetVertexBuffer().GetAddressOf(), &stride, &offset);
		Global::g_immediateContext->IASetIndexBuffer(
			indexBufferList[index]->GetIndexBuffer().Get(), DXGI_FORMAT_R32_UINT, 0);
		shader->DrawIndexed(0, 0, indexBufferList[index]->GetIndexCount());
	}
}
