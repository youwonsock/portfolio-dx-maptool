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
	bool useWarp = false;
	std::wstring capturePath;

	Color clearColor = { 0.5f, 0.5f, 0.5f, 1.0f };
private:
	void CreateDevice();						  
	void CreateSwapChain(int wWidth, int wHeight);
	void CreateViewPort(int width, int height, int topLeftX, int topLeftY, int minDepth, int maxDepth);
	void CreateRenderTargetView();
	void CreateDepthStencilView();

public:
	void Init(bool enableVSync = false, bool enableWarp = false);
	void PreRender();
	bool PostRender();
	void SetCapturePath(std::wstring path) { capturePath = std::move(path); }
	bool Release();
	bool HasDebugErrors() const;
};

