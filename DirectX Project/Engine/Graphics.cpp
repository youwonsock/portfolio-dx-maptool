#include "pch.h"
#include "Graphics.h"

#include "DXCore/Presentation.h"
#include "ExLib.h"

void Graphics::CreateViewPort(float width, float height, float topLeftX, float topLeftY, float minDepth, float maxDepth)
{
    viewport.SetViewport(width, height, topLeftX, topLeftY, minDepth, maxDepth);
}

bool Graphics::CreateRenderTargetView()
{
	if (!pSwapChain || !pDevice)
		return false;
    // get back buffer
    ComPtr<ID3D11Texture2D> pBackBuffer;
    HRESULT hr = pSwapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), (LPVOID*)pBackBuffer.ReleaseAndGetAddressOf()); 

    if (FAILED(hr))
    {
        Utils::ShowErrorMessage(hr);
		return false;
	}

    // set render target view
    hr = pDevice->CreateRenderTargetView(pBackBuffer.Get(), NULL, pRenderTargetView.ReleaseAndGetAddressOf()); 
    if (FAILED(hr))
    {
        Utils::ShowErrorMessage(hr);
		return false;
	}
	return true;
}

bool Graphics::CreateDepthStencilView(UINT width, UINT height)
{
	if (!pDevice || width == 0 || height == 0)
		return false;
    // set depth stencil description
	D3D11_TEXTURE2D_DESC depthStencilDesc; 
	ZeroMemory(&depthStencilDesc, sizeof(D3D11_TEXTURE2D_DESC)); 
	depthStencilDesc.Width = width;
	depthStencilDesc.Height = height;
	depthStencilDesc.MipLevels = 1; 
	depthStencilDesc.ArraySize = 1; 
	depthStencilDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT; 
	depthStencilDesc.SampleDesc.Count = 1; 
	depthStencilDesc.SampleDesc.Quality = 0; 
	depthStencilDesc.Usage = D3D11_USAGE_DEFAULT; 
	depthStencilDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL; 
	depthStencilDesc.CPUAccessFlags = 0; 
	depthStencilDesc.MiscFlags = 0; 

	// create depth stencil buffer
	HRESULT hr = pDevice->CreateTexture2D(&depthStencilDesc, NULL, pDepthStencilBuffer.ReleaseAndGetAddressOf()); 
	if (FAILED(hr))
	{
        Utils::ShowErrorMessage(hr);
		return false;
	}

	// set depth stencil view description
	D3D11_DEPTH_STENCIL_VIEW_DESC depthStencilViewDesc; 
	ZeroMemory(&depthStencilViewDesc, sizeof(D3D11_DEPTH_STENCIL_VIEW_DESC)); 
	depthStencilViewDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT; 
	depthStencilViewDesc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D; 
	depthStencilViewDesc.Texture2D.MipSlice = 0; 

	// create depth stencil view
	hr = pDevice->CreateDepthStencilView(pDepthStencilBuffer.Get(), &depthStencilViewDesc, pDepthStencilView.ReleaseAndGetAddressOf()); 
	if (FAILED(hr))
	{
        Utils::ShowErrorMessage(hr);
		return false;
	}
	return true;
}

bool Graphics::CreateDevice()
{
    D3D_FEATURE_LEVEL featureLevel = D3D_FEATURE_LEVEL_11_0; // set feature level (directx version) : we use directx 11
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;           // for dx write

#ifdef _DEBUG
    flags |= D3D11_CREATE_DEVICE_DEBUG;
    
    //flags |= D3D11_CREATE_DEVICE_DEBUGGABLE; ???
#endif // !_DEBUG

    HRESULT hr = D3D11CreateDevice(
        nullptr,
		D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        flags,
        &featureLevel, 1,
        D3D11_SDK_VERSION,
        pDevice.ReleaseAndGetAddressOf(),
        nullptr,
        pImmediateContext.ReleaseAndGetAddressOf());

    if (FAILED(hr))
    {
        OutputDebugStringW((L"D3D11CreateDevice failed: " + std::to_wstring(hr) + L"\n").c_str());
        return false;
    }

    Global::g_device = pDevice;
    Global::g_immediateContext = pImmediateContext;
	return true;
}

bool Graphics::CreateSwapChain(int wWidth, int wHeight)
{
	if (!pDevice || !Global::g_hWnd || wWidth <= 0 || wHeight <= 0)
		return false;
    // create IDXGIFactory2 for use CreateSwapChainHwnd
    IDXGIFactory2* pDxgiFactory = nullptr;
    HRESULT hr = CreateDXGIFactory1(__uuidof(IDXGIFactory2), (LPVOID*)&pDxgiFactory);

    if (FAILED(hr)) // failed to create IDXGIFactory2
		return false;

    // set swap chain(back buffer) description
    DXGI_SWAP_CHAIN_DESC1 swapChainDesc;  
    ZeroMemory(&swapChainDesc, sizeof(DXGI_SWAP_CHAIN_DESC1)); 
    swapChainDesc.Width = wWidth; 
    swapChainDesc.Height = wHeight; 
    swapChainDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; 
    swapChainDesc.SampleDesc.Count = 1; 
    swapChainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; 
    swapChainDesc.BufferCount = 1; 

    // create swap chain
    hr = pDxgiFactory->CreateSwapChainForHwnd(
        pDevice.Get(),
        Global::g_hWnd,
        &swapChainDesc,
        nullptr,
        nullptr,
        pSwapChain.ReleaseAndGetAddressOf()
    );
    pDxgiFactory->Release();

    if (FAILED(hr)) // failed to create swap chain
        return false;
	return true;
}

bool Graphics::Init(bool enableVSync)
{
	Release();
	vSync = enableVSync;
	renderReady = false;
	resizePending = false;
	if (!Global::g_hWnd || Global::g_windowWidth <= 0 || Global::g_windowHeight <= 0)
		return false;
	if (!CreateDevice() || !CreateSwapChain(Global::g_windowWidth, Global::g_windowHeight))
	{
		Release();
		return false;
	}

	if (!CreateRenderTargetView() ||
		!CreateDepthStencilView(static_cast<UINT>(Global::g_windowWidth), static_cast<UINT>(Global::g_windowHeight)))
	{
		resizePending = true;
		Release();
		return false;
	}

    CreateViewPort(static_cast<float>(Global::g_windowWidth), static_cast<float>(Global::g_windowHeight), 0.0f, 0.0f, 0.0f, 1.0f);
	renderReady = true;
	return true;
}

bool Graphics::Resize(UINT width, UINT height)
{
	if (width == 0 || height == 0)
	{
		renderReady = false;
		resizePending = true;
		return false;
	}
	if (!pSwapChain || !pDevice || !pImmediateContext)
	{
		resizePending = true;
		return false;
	}
	if (renderReady && !resizePending &&
		static_cast<UINT>(Global::g_windowWidth) == width &&
		static_cast<UINT>(Global::g_windowHeight) == height)
	{
		return true;
	}

	renderReady = false;
	pImmediateContext->OMSetRenderTargets(0, nullptr, nullptr);
	pImmediateContext->Flush();
	pRenderTargetView.Reset();
	pDepthStencilView.Reset();
	pDepthStencilBuffer.Reset();

	const HRESULT resizeResult = pSwapChain->ResizeBuffers(
		0, width, height, DXGI_FORMAT_UNKNOWN, 0);
	if (FAILED(resizeResult))
	{
		OutputDebugStringW((L"ResizeBuffers failed: " + std::to_wstring(resizeResult) + L"\n").c_str());
		resizePending = true;
		return false;
	}

	if (!CreateRenderTargetView() || !CreateDepthStencilView(width, height))
	{
		resizePending = true;
		return false;
	}

	CreateViewPort(static_cast<float>(width), static_cast<float>(height), 0.0f, 0.0f, 0.0f, 1.0f);
	Global::g_windowWidth = static_cast<int>(width);
	Global::g_windowHeight = static_cast<int>(height);
	resizePending = false;
	renderReady = true;
	return true;
}

void Graphics::PreRender()
{
	if (!renderReady || !pImmediateContext || !pRenderTargetView || !pDepthStencilView)
		return;

    pImmediateContext->OMSetRenderTargets(1, pRenderTargetView.GetAddressOf(), pDepthStencilView.Get());
    pImmediateContext->ClearRenderTargetView(pRenderTargetView.Get(), (float*)&clearColor);
    pImmediateContext->ClearDepthStencilView(pDepthStencilView.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);

    viewport.RSSetViewport();
                
}

bool Graphics::PostRender()
{
	if (!renderReady)
		return true;
	if (!pSwapChain)
		return false;

	const HRESULT result = pSwapChain->Present(dx::PresentSyncInterval(vSync), 0);
	if (FAILED(result))
	{
		OutputDebugStringW((L"Present failed: " + std::to_wstring(result) + L"\n").c_str());
		return false;
	}
	return true;
}

bool Graphics::HasDebugErrors() const
{
	if (!pDevice)
		return false;

	ComPtr<ID3D11InfoQueue> infoQueue;
	if (FAILED(pDevice.As(&infoQueue)) || !infoQueue)
		return false;
	const UINT64 count = infoQueue->GetNumStoredMessages();
	for (UINT64 index = 0; index < count; ++index)
	{
		SIZE_T length = 0;
		if (FAILED(infoQueue->GetMessage(index, nullptr, &length)) || length == 0) continue;
		std::vector<BYTE> storage(length);
		auto* message = reinterpret_cast<D3D11_MESSAGE*>(storage.data());
		if (FAILED(infoQueue->GetMessage(index, message, &length))) continue;
		if (message->Severity == D3D11_MESSAGE_SEVERITY_ERROR ||
			message->Severity == D3D11_MESSAGE_SEVERITY_CORRUPTION)
		{
			OutputDebugStringA(message->pDescription);
			OutputDebugStringA("\n");
			return true;
		}
	}
	return false;
}

bool Graphics::Release()
{
	renderReady = false;
	resizePending = false;
	const bool hadErrors = HasDebugErrors();
	if (pImmediateContext)
	{
		pImmediateContext->ClearState();
		pImmediateContext->Flush();
	}
	pDepthStencilView.Reset();
	pDepthStencilBuffer.Reset();
	pRenderTargetView.Reset();
	pSwapChain.Reset();
	pImmediateContext.Reset();
	Global::g_immediateContext.Reset();
#ifdef _DEBUG
	if (pDevice)
	{
		ComPtr<ID3D11Debug> debug;
		if (SUCCEEDED(pDevice.As(&debug)) && debug)
			debug->ReportLiveDeviceObjects(D3D11_RLDO_DETAIL | D3D11_RLDO_IGNORE_INTERNAL);
	}
#endif
	Global::g_device.Reset();
	pDevice.Reset();
	return !hadErrors;
}
