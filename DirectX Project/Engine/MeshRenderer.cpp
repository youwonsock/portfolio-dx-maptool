#include "pch.h"
#include "MeshRenderer.h"

#include "ResourceHeader.h"
#include "Transform.h"
#include "Camera.h"
#include "VertexBuffer.h"
#include "IndexBuffer.h"

#include "InstancingBuffer.h"

MeshRenderer::MeshRenderer() : Base(ComponentType::MeshRenderer)
{
}
MeshRenderer::~MeshRenderer()
{
	Release();
}

bool MeshRenderer::Init()
{
	return mesh && material && material->GetShader() &&
		mesh->GetVertexBuffer() && mesh->GetIndexBuffer() &&
		mesh->GetVertexBuffer()->GetVertexBuffer() &&
		mesh->GetIndexBuffer()->GetIndexBuffer();
}

void MeshRenderer::Release()
{
	mesh.reset();
	material.reset();
	pass = 0;
}

void MeshRenderer::SetMesh(std::shared_ptr<Mesh> mesh)
{
	this->mesh = mesh;
}
void MeshRenderer::SetMaterial(std::shared_ptr<Material> material)
{
	this->material = material;
}

void MeshRenderer::SetPass(UINT pass)
{
	this->pass = pass;
}

std::shared_ptr<Mesh> MeshRenderer::GetMesh() const
{
	return mesh;
}
std::shared_ptr<Material> MeshRenderer::GetMaterial() const
{
	return material;
}

UINT MeshRenderer::GetPass() const
{
	return pass;
}

std::wstring MeshRenderer::GetMeshName() const
{ 
	return mesh ? mesh->GetName() : std::wstring{};
}

InstanceID MeshRenderer::GetInstanceID() const
{
	return std::make_pair(reinterpret_cast<std::uintptr_t>(mesh.get()),
		reinterpret_cast<std::uintptr_t>(material.get()));
}

void MeshRenderer::RenderInstancing(std::shared_ptr<class InstancingBuffer>& instancingBuffer)
{
	if (mesh == nullptr || material == nullptr || !mesh->GetVertexBuffer() ||
		!mesh->GetIndexBuffer() || !mesh->GetVertexBuffer()->GetVertexBuffer() ||
		!mesh->GetIndexBuffer()->GetIndexBuffer() || !instancingBuffer ||
		!Global::g_immediateContext)
		return;

	auto shader = material->GetShader();
	if (shader == nullptr)
		return;

	if (!material->Update())
		return;

	mesh->GetVertexBuffer()->PushData();
	mesh->GetIndexBuffer()->PushData();

	if (!instancingBuffer->PushData())
		return;

	shader->DrawIndexedInstanced(0, pass, mesh->GetIndexBuffer()->GetIndexCount(),instancingBuffer->GetDataCount());
}
