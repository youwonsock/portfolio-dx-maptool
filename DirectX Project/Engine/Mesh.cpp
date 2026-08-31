#include "pch.h"
#include "Mesh.h"

#include "VertexBuffer.h"
#include "IndexBuffer.h"
#include "Geometry.hpp"
#include "GeometryHelper.h"

bool Mesh::InitBuffers()
{
	if (!Global::g_device || !geometry || geometry->GetVertices().empty() || geometry->GetIndices().empty())
		return false;
	vertexBuffer = std::make_shared<VertexBuffer>();
	if (!vertexBuffer->Init(geometry->GetVertices()))
	{
		vertexBuffer.reset();
		return false;
	}

	indexBuffer = std::make_shared<IndexBuffer>();
	if (!indexBuffer->Init(geometry->GetIndices()))
	{
		indexBuffer.reset();
		vertexBuffer.reset();
		return false;
	}
	return true;
}

Mesh::Mesh() : ResourceBase(ResourceType::Mesh)
{
}

Mesh::~Mesh()
{
}

bool Mesh::CreateCube()
{
	geometry = std::make_shared<Geometry<VertexTextureNormalTangentData>>();
	GeometryHelper::CreateCube(geometry);
	return InitBuffers();
}

bool Mesh::CreateSphere()
{
	geometry = std::make_shared<Geometry<VertexTextureNormalTangentData>>();
	GeometryHelper::CreateSphere(geometry);
	return InitBuffers();
}

bool Mesh::CreateGrid(UINT sizeX, UINT sizeY)
{
	if (sizeX == 0 || sizeY == 0)
		return false;
	geometry = std::make_shared<Geometry<VertexTextureNormalTangentData>>();
	GeometryHelper::CreateGrid(geometry, sizeX, sizeY);
	return InitBuffers();
}

bool Mesh::CreateRactangle()
{
	geometry = std::make_shared<Geometry<VertexTextureNormalTangentData>>();
	GeometryHelper::CreateRectangle(geometry);
	return InitBuffers();
}

void Mesh::SetVertexBuffer(std::shared_ptr<VertexBuffer> vertexBuffer)
{
	this->vertexBuffer = vertexBuffer;
}

std::shared_ptr<VertexBuffer> Mesh::GetVertexBuffer() const
{
	return vertexBuffer;
}

void Mesh::SetIndexBuffer(std::shared_ptr<IndexBuffer> indexBuffer)
{
	this->indexBuffer = indexBuffer;
}

std::shared_ptr<IndexBuffer> Mesh::GetIndexBuffer() const
{
	return indexBuffer;
}
