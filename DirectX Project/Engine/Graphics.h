#pragma once

#include "Types.h"
#include "Viewport.h"

class Graphics
{
private:
	ComPtr<ID3D11Device>			pDevice;				
	ComPtr<ID3D11DeviceContext>     pImmediateContext;		
	ComPtr<IDXGISwapChain1>		    pSwapChain;				

	ComPtr<ID3D11RenderTargetView>  pRenderTargetView;		
	ComPtr<ID3D11Texture2D>			pDepthStencilBuffer;
	ComPtr<ID3D11DepthStencilView>  pDepthStencilView;

	Viewport viewport;
	bool vSync = false;
	bool renderReady = false;
	bool resizePending = false;

	Color clearColor = { 0.5f, 0.5f, 0.5f, 1.0f };
private:
	void CreateDevice();						  
	void CreateSwapChain(int wWidth, int wHeight);
	void CreateViewPort(float width, float height, float topLeftX, float topLeftY, float minDepth, float maxDepth);
	bool CreateRenderTargetView();
	bool CreateDepthStencilView(UINT width, UINT height);

public:
	void Init(bool enableVSync = false);
	bool Resize(UINT width, UINT height);
	bool IsReadyForRender() const { return renderReady; }
	void PreRender();
	bool PostRender();
	bool Release();
	bool HasDebugErrors() const;
};

