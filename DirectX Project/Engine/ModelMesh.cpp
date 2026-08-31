#include "pch.h"
#include "ModelMesh.h"

#include "Geometry.hpp"
#include "VertexBuffer.h"
#include "IndexBuffer.h"

bool ModelMesh::InitBuffers()
{
	if (!geometry || geometry->GetVertices().empty() || geometry->GetIndices().empty())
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

void ModelMesh::MakeGeometry()
{
	geometry = std::make_shared<Geometry<ModelVertexType>>();
}
