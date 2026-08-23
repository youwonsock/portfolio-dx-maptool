#include "pch.h"
#include "Texture.h"
#include "DXCore/TextureUpload.h"

namespace
{
void ReportTextureFailure(const std::wstring& path, const wchar_t* stage, HRESULT hr)
{
	const std::wstring message = L"Texture operation failed [" + path + L"] during " + stage +
		L" (HRESULT=" + std::to_wstring(static_cast<unsigned long>(hr)) + L")\n";
	OutputDebugStringW(message.c_str());
}
}

Texture::Texture() : ResourceBase(ResourceType::Texture)
{
}

Texture::~Texture()
{
}

ComPtr<ID3D11Texture2D> Texture::GetTexture2D()
{
    ComPtr<ID3D11Texture2D> texture;
	if (!shaderResourceView)
		return texture;
	shaderResourceView->GetResource((ID3D11Resource**)texture.GetAddressOf());

	return texture;
}

const std::shared_ptr<DirectX::ScratchImage> Texture::GetInfo()
{
    std::shared_ptr<DirectX::ScratchImage> image = std::make_shared<DirectX::ScratchImage>();
    if (!shaderResourceView || !Global::g_device || !Global::g_immediateContext)
        return image;

    ComPtr<ID3D11Texture2D> texture;
    shaderResourceView->GetResource((ID3D11Resource**)texture.ReleaseAndGetAddressOf());
    if (!texture)
        return image;

    HRESULT hr = DirectX::CaptureTexture(Global::g_device.Get(), Global::g_immediateContext.Get(), texture.Get(), *image.get());

    if(FAILED(hr))
		ReportTextureFailure(path, L"GPU texture capture", hr);

	return image;
}


// map, unmap 사용 시 usage 는 dynamic, cpu access flag 는 write
// compute shader 에서는 unordered access view 를 사용하기 떄문에 dynamic 사용 불가능
bool Texture::Load(const std::wstring& path)
{
    this->path = path;

    ComPtr<ID3D11Texture2D> texture;
	ComPtr<ID3D11ShaderResourceView> loadedShaderResourceView;
    auto imageobj = std::make_shared<DirectX::ScratchImage>();
    DirectX::TexMetadata mdata;

    // load dds Texture file
    HRESULT hr = DirectX::GetMetadataFromDDSFile(path.c_str(), DirectX::DDS_FLAGS_NONE, mdata);
    if (SUCCEEDED(hr))
    {
        hr = DirectX::LoadFromDDSFile(path.c_str(), DirectX::DDS_FLAGS_NONE, &mdata, *imageobj);
        if (SUCCEEDED(hr))
        {
            hr = DirectX::CreateShaderResourceViewEx(Global::g_device.Get(), imageobj->GetImages(), imageobj->GetImageCount()
                                                    , mdata, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0
                                                    , CREATETEX_DEFAULT, loadedShaderResourceView.ReleaseAndGetAddressOf());
            if (SUCCEEDED(hr))
            {
				shaderResourceView = loadedShaderResourceView;
                size.x = mdata.width;
                size.y = mdata.height;
                return true;
            }
            else
            {
                ReportTextureFailure(path, L"DDS shader-resource creation", hr);
                return false;
            }
        }
        else
        {
			ReportTextureFailure(path, L"DDS decoding", hr);
            return false;
        }
    }

    // load png, jpg, etc Texture file
    hr = DirectX::GetMetadataFromWICFile(path.c_str(), DirectX::WIC_FLAGS_NONE, mdata);
    if (SUCCEEDED(hr))
    {
        hr = DirectX::LoadFromWICFile(path.c_str(), DirectX::WIC_FLAGS_NONE, &mdata, *imageobj);
        if (SUCCEEDED(hr))
        {
             hr = DirectX::CreateShaderResourceViewEx(Global::g_device.Get(), imageobj->GetImages(), imageobj->GetImageCount()
                                                , mdata, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0
                                                , CREATETEX_DEFAULT, loadedShaderResourceView.ReleaseAndGetAddressOf());
            if (SUCCEEDED(hr))
            {
				shaderResourceView = loadedShaderResourceView;
                size.x = mdata.width;
                size.y = mdata.height;
                return true;
            }
            else
            {
				ReportTextureFailure(path, L"WIC shader-resource creation", hr);
                return false;
            }
        }
        else
        {
			ReportTextureFailure(path, L"WIC decoding", hr);
            return false;
        }
    }

    // load tga Texture file
    hr = DirectX::GetMetadataFromTGAFile(path.c_str(), DirectX::TGA_FLAGS_NONE, mdata);
    if (SUCCEEDED(hr))
    {
        hr = DirectX::LoadFromTGAFile(path.c_str(), DirectX::TGA_FLAGS_NONE, &mdata, *imageobj);
        if (SUCCEEDED(hr))
        {
            hr = DirectX::CreateShaderResourceViewEx(Global::g_device.Get(), imageobj->GetImages(), imageobj->GetImageCount()
                                                , mdata, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0
                                                , CREATETEX_DEFAULT, loadedShaderResourceView.ReleaseAndGetAddressOf());
            if (SUCCEEDED(hr))
            {
				shaderResourceView = loadedShaderResourceView;
                size.x = mdata.width;
                size.y = mdata.height;
                return true;
            }
            else
            {
				ReportTextureFailure(path, L"TGA shader-resource creation", hr);
                return false;
            }
        }
        else
        {
			ReportTextureFailure(path, L"TGA decoding", hr);
            return false;
        }
    }

    return false;
}

void Texture::CreateTexture(int width, int height)
{
	if (width <= 0 || height <= 0)
		return;

    D3D11_TEXTURE2D_DESC desc;
    D3D11_SUBRESOURCE_DATA data;
    ZeroMemory(&desc, sizeof(desc));
    ZeroMemory(&data, sizeof(data));

    std::vector<BYTE> buffer(static_cast<size_t>(width) * height * 4, 0);

	data.pSysMem = buffer.data();
	data.SysMemPitch = width * 4;
	data.SysMemSlicePitch = 0;

	desc.Width = width;
	desc.Height = height;
	desc.MipLevels = 1;
	desc.ArraySize = 1;
    // CPU callers provide pixels in logical RGBA order.  Keep the GPU
    // storage format in the same order so splat mask channels cannot swap.
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	desc.SampleDesc.Count = 1;
	desc.SampleDesc.Quality = 0;
	desc.Usage = D3D11_USAGE_DYNAMIC;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	desc.MiscFlags = 0;

    size.x = width;
    size.y = height;

    ComPtr<ID3D11Texture2D> texture;
	HRESULT hr = Global::g_device->CreateTexture2D(&desc, &data, texture.ReleaseAndGetAddressOf());

    if(FAILED(hr))
    {
        ReportTextureFailure(path, L"dynamic texture creation", hr);
        return;
    }

    ComPtr<ID3D11ShaderResourceView> loadedShaderResourceView;
    hr = Global::g_device->CreateShaderResourceView(texture.Get(), nullptr, loadedShaderResourceView.ReleaseAndGetAddressOf());

    if (FAILED(hr))
    {
        ReportTextureFailure(path, L"dynamic shader-resource creation", hr);
        return;
    }

    shaderResourceView = loadedShaderResourceView;

}

bool Texture::UpdateTexture(const std::vector<BYTE>& colors)
{
	if (shaderResourceView == nullptr)
		return false;

    ComPtr<ID3D11Texture2D> texture;
    shaderResourceView->GetResource((ID3D11Resource**)texture.ReleaseAndGetAddressOf());
	if (texture == nullptr)
		return false;

    D3D11_TEXTURE2D_DESC desc;
    texture->GetDesc(&desc);
	const bool isRgba8 = desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM ||
		desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
	const bool isBgra8 = desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM ||
		desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
	if (!isRgba8 && !isBgra8)
		return false;
	const auto requiredSize = dx::TextureByteCount(desc.Width, desc.Height);
	if (!requiredSize || colors.size() < *requiredSize)
		return false;

    D3D11_MAPPED_SUBRESOURCE mappedResource;
    ZeroMemory(&mappedResource, sizeof(D3D11_MAPPED_SUBRESOURCE));
	
    HRESULT hr = Global::g_immediateContext->Map(texture.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mappedResource);

    if (FAILED(hr))
	{
		ReportTextureFailure(path, L"dynamic texture map", hr);
		return false;
	}
	if (mappedResource.RowPitch < static_cast<std::size_t>(desc.Width) * 4u)
	{
		Global::g_immediateContext->Unmap(texture.Get(), 0);
		return false;
	}

    BYTE* mappedData = reinterpret_cast<BYTE*>(mappedResource.pData);

	for (UINT row = 0; row < desc.Height; ++row)
	{
		const size_t sourceOffset = static_cast<size_t>(row) * desc.Width * 4;
		BYTE* destination = mappedData + static_cast<size_t>(row) * mappedResource.RowPitch;
		if (isRgba8)
		{
			memcpy(destination, colors.data() + sourceOffset, static_cast<size_t>(desc.Width) * 4);
		}
		else
		{
			for (UINT column = 0; column < desc.Width; ++column)
			{
				const BYTE* source = colors.data() + sourceOffset + static_cast<size_t>(column) * 4u;
				BYTE* target = destination + static_cast<size_t>(column) * 4u;
				target[0] = source[2];
				target[1] = source[1];
				target[2] = source[0];
				target[3] = source[3];
			}
		}
	}

	Global::g_immediateContext->Unmap(texture.Get(), 0);
	return true;
}

void Texture::SaveTexture(const std::wstring& path)
{
    std::shared_ptr<DirectX::ScratchImage> srcimage = GetInfo();
	if (!srcimage || srcimage->GetImageCount() == 0 || !srcimage->GetImages())
		return;

    DirectX::SaveToWICFile(srcimage->GetImages(), srcimage->GetImageCount(),
        DirectX::WIC_FLAGS_NONE, DirectX::GetWICCodec(DirectX::WIC_CODEC_PNG),
        path.c_str());
}

void Texture::GetTextureRGBAData(std::vector<BYTE>& colors)
{
    colors.clear();
    const auto info = GetInfo();
    if (!info || info->GetImageCount() == 0)
        return;

    const auto metadata = info->GetMetadata();
    const DirectX::Image* image = info->GetImage(0, 0, 0);
    if (!image || !image->pixels || metadata.width == 0 || metadata.height == 0)
        return;

    size_t width = metadata.width;
    size_t height = metadata.height;

    const bool isRgba8 = metadata.format == DXGI_FORMAT_R8G8B8A8_UNORM ||
        metadata.format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    const bool isBgra8 = metadata.format == DXGI_FORMAT_B8G8R8A8_UNORM ||
        metadata.format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    bool swapRedBlue = isBgra8;

    DirectX::ScratchImage converted;
    if (!isRgba8 && !isBgra8)
    {
        const HRESULT hr = DirectX::Convert(*image, DXGI_FORMAT_R8G8B8A8_UNORM,
            DirectX::TEX_FILTER_DEFAULT, 0.5f, converted);
        if (FAILED(hr))
        {
            ReportTextureFailure(path, L"RGBA readback conversion", hr);
            return;
        }
        image = converted.GetImage(0, 0, 0);
        if (!image || !image->pixels)
            return;
        const auto convertedMetadata = converted.GetMetadata();
        width = convertedMetadata.width;
        height = convertedMetadata.height;
        swapRedBlue = false;
    }

    if (width > (std::numeric_limits<UINT>::max)() ||
        height > (std::numeric_limits<UINT>::max)())
        return;
    const auto requiredSize = dx::TextureByteCount(
        static_cast<UINT>(width), static_cast<UINT>(height));
    if (!requiredSize || image->rowPitch < width * 4u)
        return;
    colors.resize(*requiredSize);

    for (size_t row = 0; row < height; ++row)
    {
        const BYTE* sourceRow = image->pixels + row * image->rowPitch;
        BYTE* destinationRow = colors.data() + row * width * 4u;
        for (size_t column = 0; column < width; ++column)
        {
            const BYTE* source = sourceRow + column * 4u;
            BYTE* destination = destinationRow + column * 4u;
            if (swapRedBlue)
            {
                destination[0] = source[2];
                destination[1] = source[1];
                destination[2] = source[0];
                destination[3] = source[3];
            }
            else
            {
                memcpy(destination, source, 4u);
            }
        }
    }
}

bool Texture::LoadCubemapTexture(const std::wstring& path)
{
    this->path = path;

    ComPtr<ID3D11Texture2D> texture;
	ComPtr<ID3D11ShaderResourceView> loadedShaderResourceView;
    auto imageobj = std::make_shared<DirectX::ScratchImage>();
    DirectX::TexMetadata mdata;

    // load dds Texture file
    HRESULT hr = DirectX::GetMetadataFromDDSFile(path.c_str(), DirectX::DDS_FLAGS_NONE, mdata);
    if (SUCCEEDED(hr))
    {
        hr = DirectX::LoadFromDDSFile(path.c_str(), DirectX::DDS_FLAGS_NONE, &mdata, *imageobj);
        if (SUCCEEDED(hr))
        {
            hr = DirectX::CreateShaderResourceViewEx(Global::g_device.Get(), imageobj->GetImages(), imageobj->GetImageCount()
                , mdata, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0
                , CREATETEX_DEFAULT, loadedShaderResourceView.ReleaseAndGetAddressOf());
            if (SUCCEEDED(hr))
            {
                shaderResourceView = loadedShaderResourceView;
                size.x = mdata.width;
                size.y = mdata.height;
                return true;
            }
            else
            {
                ReportTextureFailure(path, L"cubemap DDS shader-resource creation", hr);
                return false;
            }
        }
        else
        {
            ReportTextureFailure(path, L"cubemap DDS decoding", hr);
            return false;
        }
    }

    // load png, jpg, etc Texture file
    hr = DirectX::GetMetadataFromWICFile(path.c_str(), DirectX::WIC_FLAGS_NONE, mdata);
    if (SUCCEEDED(hr))
    {
        hr = DirectX::LoadFromWICFile(path.c_str(), DirectX::WIC_FLAGS_NONE, &mdata, *imageobj);
        if (SUCCEEDED(hr))
        {
            hr = DirectX::CreateShaderResourceViewEx(Global::g_device.Get(), imageobj->GetImages(), imageobj->GetImageCount()
                , mdata, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0
                , CREATETEX_DEFAULT, loadedShaderResourceView.ReleaseAndGetAddressOf());
            if (SUCCEEDED(hr))
            {
                shaderResourceView = loadedShaderResourceView;
                size.x = mdata.width;
                size.y = mdata.height;
                return true;
            }
            else
            {
                ReportTextureFailure(path, L"cubemap WIC shader-resource creation", hr);
                return false;
            }
        }
        else
        {
            ReportTextureFailure(path, L"cubemap WIC decoding", hr);
            return false;
        }
    }

    // load tga Texture file
    hr = DirectX::GetMetadataFromTGAFile(path.c_str(), DirectX::TGA_FLAGS_NONE, mdata);
    if (SUCCEEDED(hr))
    {
        hr = DirectX::LoadFromTGAFile(path.c_str(), DirectX::TGA_FLAGS_NONE, &mdata, *imageobj);
        if (SUCCEEDED(hr))
        {
            hr = DirectX::CreateShaderResourceViewEx(Global::g_device.Get(), imageobj->GetImages(), imageobj->GetImageCount()
                , mdata, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0
                , CREATETEX_DEFAULT, loadedShaderResourceView.ReleaseAndGetAddressOf());
            if (SUCCEEDED(hr))
            {
                shaderResourceView = loadedShaderResourceView;
                size.x = mdata.width;
                size.y = mdata.height;
                return true;
            }
            else
            {
                ReportTextureFailure(path, L"cubemap TGA shader-resource creation", hr);
                return false;
            }
        }
        else
        {
            ReportTextureFailure(path, L"cubemap TGA decoding", hr);
            return false;
        }
    }

    return false;
}

void Texture::CreateCubemapTexture(UINT width, UINT height)
{
	if (width == 0 || height == 0)
		return;

    D3D11_TEXTURE2D_DESC desc;
	ZeroMemory(&desc, sizeof(desc));
	const size_t faceSize = static_cast<size_t>(width) * height * 4;
	std::vector<BYTE> pixels(faceSize * 6, 0);
	std::array<D3D11_SUBRESOURCE_DATA, 6> data{};
	for (UINT face = 0; face < 6; ++face)
	{
		data[face].pSysMem = pixels.data() + faceSize * face;
		data[face].SysMemPitch = width * 4;
		data[face].SysMemSlicePitch = static_cast<UINT>(faceSize);
	}

	desc.Width = width;
	desc.Height = height;
	desc.MipLevels = 1;
	desc.ArraySize = 6;
	desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	desc.SampleDesc.Count = 1;
	desc.SampleDesc.Quality = 0;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
	desc.CPUAccessFlags = 0;
	desc.MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE;

	size.x = width;
	size.y = height;

	ComPtr<ID3D11Texture2D> texture;
	HRESULT hr = Global::g_device->CreateTexture2D(&desc, data.data(), texture.ReleaseAndGetAddressOf());

	if (FAILED(hr))
	{
		Utils::ShowErrorMessage(hr);
		return;
	}

	hr = Global::g_device->CreateShaderResourceView(texture.Get(), nullptr, shaderResourceView.ReleaseAndGetAddressOf());

	if (FAILED(hr))
		Utils::ShowErrorMessage(hr);

}
