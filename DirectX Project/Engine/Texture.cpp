#include "pch.h"
#include "Texture.h"
#include "DXCore/TextureUpload.h"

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
    ComPtr<ID3D11Texture2D> texture;
    shaderResourceView->GetResource((ID3D11Resource**)texture.ReleaseAndGetAddressOf());

    std::shared_ptr<DirectX::ScratchImage> image = std::make_shared<DirectX::ScratchImage>();
    HRESULT hr = DirectX::CaptureTexture(Global::g_device.Get(), Global::g_immediateContext.Get(), texture.Get(), *image.get());

    if(FAILED(hr))
		Utils::ShowErrorMessage(hr);

	return image;
}


// map, unmap 사용 시 usage 는 dynamic, cpu access flag 는 write
// compute shader 에서는 unordered access view 를 사용하기 떄문에 dynamic 사용 불가능
bool Texture::Load(const std::wstring& path)
{
    this->path = path;

    ComPtr<ID3D11Texture2D> texture;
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
                                                    , CREATETEX_DEFAULT, shaderResourceView.ReleaseAndGetAddressOf());
            if (SUCCEEDED(hr))
            {
                size.x = mdata.width;
                size.y = mdata.height;
                return true;
            }
            else
            {
                Utils::ShowErrorMessage(hr);
                return false;
            }
        }
        else
        {
            Utils::ShowErrorMessage(hr);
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
                                                , CREATETEX_DEFAULT, shaderResourceView.ReleaseAndGetAddressOf());
            if (SUCCEEDED(hr))
            {
                size.x = mdata.width;
                size.y = mdata.height;
                return true;
            }
            else
            {
                Utils::ShowErrorMessage(hr);
                return false;
            }
        }
        else
        {
            Utils::ShowErrorMessage(hr);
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
                                                , CREATETEX_DEFAULT, shaderResourceView.ReleaseAndGetAddressOf());
            if (SUCCEEDED(hr))
            {
                size.x = mdata.width;
                size.y = mdata.height;
                return true;
            }
            else
            {
                Utils::ShowErrorMessage(hr);
                return false;
            }
        }
        else
        {
            Utils::ShowErrorMessage(hr);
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
	desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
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
        Utils::ShowErrorMessage(hr);

    hr = Global::g_device->CreateShaderResourceView(texture.Get(), nullptr, shaderResourceView.ReleaseAndGetAddressOf());

    if (FAILED(hr))
        Utils::ShowErrorMessage(hr);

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
	const auto requiredSize = dx::TextureByteCount(desc.Width, desc.Height);
	if (!requiredSize || colors.size() < *requiredSize)
		return false;

    D3D11_MAPPED_SUBRESOURCE mappedResource;
    ZeroMemory(&mappedResource, sizeof(D3D11_MAPPED_SUBRESOURCE));
	
    HRESULT hr = Global::g_immediateContext->Map(texture.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mappedResource);

    if (FAILED(hr))
	{
		Utils::ShowErrorMessage(hr);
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
		memcpy(destination, colors.data() + sourceOffset, static_cast<size_t>(desc.Width) * 4);
	}

	Global::g_immediateContext->Unmap(texture.Get(), 0);
	return true;
}

void Texture::SaveTexture(const std::wstring& path)
{
    std::shared_ptr<DirectX::ScratchImage> srcimage = GetInfo();

    DirectX::SaveToWICFile(srcimage->GetImages(), srcimage->GetImageCount(),
        DirectX::WIC_FLAGS_NONE, DirectX::GetWICCodec(DirectX::WIC_CODEC_PNG),
        path.c_str());
}

void Texture::GetTextureRGBAData(std::vector<BYTE>& colors)
{
    auto& info = GetInfo();
    auto mData = info->GetMetadata();
    auto images = info->GetImages();

    UINT rowNum = mData.height;
    UINT colNum = mData.width;

    colors.resize(rowNum * colNum * 4);
    BYTE* pTexels = (BYTE*)images->pixels;

    for (UINT i = 0; i < rowNum; i++)
    {
        UINT rowStart = i * images->rowPitch;
        UINT colorRowStart = i * 4 * mData.width;
        for (UINT j = 0; j < colNum; j++)
        {
            UINT colStart = j * 4;

            colors[colorRowStart + colStart + 0] = pTexels[rowStart + colStart + 0];
            colors[colorRowStart + colStart + 1] = pTexels[rowStart + colStart + 1];
            colors[colorRowStart + colStart + 2] = pTexels[rowStart + colStart + 2];
            colors[colorRowStart + colStart + 3] = pTexels[rowStart + colStart + 3];
        }
    }
}

bool Texture::LoadCubemapTexture(const std::wstring& path)
{
    this->path = path;

    ComPtr<ID3D11Texture2D> texture;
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
                , CREATETEX_DEFAULT, shaderResourceView.ReleaseAndGetAddressOf());
            if (SUCCEEDED(hr))
            {
                size.x = mdata.width;
                size.y = mdata.height;
                return true;
            }
            else
            {
                Utils::ShowErrorMessage(hr);
                return false;
            }
        }
        else
        {
            Utils::ShowErrorMessage(hr);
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
                , CREATETEX_DEFAULT, shaderResourceView.ReleaseAndGetAddressOf());
            if (SUCCEEDED(hr))
            {
                size.x = mdata.width;
                size.y = mdata.height;
                return true;
            }
            else
            {
                Utils::ShowErrorMessage(hr);
                return false;
            }
        }
        else
        {
            Utils::ShowErrorMessage(hr);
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
                , CREATETEX_DEFAULT, shaderResourceView.ReleaseAndGetAddressOf());
            if (SUCCEEDED(hr))
            {
                size.x = mdata.width;
                size.y = mdata.height;
                return true;
            }
            else
            {
                Utils::ShowErrorMessage(hr);
                return false;
            }
        }
        else
        {
            Utils::ShowErrorMessage(hr);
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
