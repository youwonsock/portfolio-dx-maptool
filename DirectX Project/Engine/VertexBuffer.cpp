#include "pch.h"
#include "VertexBuffer.h"

VertexBuffer::VertexBuffer()
{
}

VertexBuffer::~VertexBuffer()
{
	Release();
}

void VertexBuffer::Release()
{
	vertexBuffer.Reset();
	device.Reset();
	stride = 0;
	offset = 0;
	vertexCount = 0;
	slot = 0;
	cpuWrite = false;
	gpuWrite = false;
}

void VertexBuffer::PushData()
{
	if (!Global::g_immediateContext || !vertexBuffer)
		return;
	Global::g_immediateContext->IASetVertexBuffers(slot, 1, vertexBuffer.GetAddressOf(), &stride, &offset);
}
