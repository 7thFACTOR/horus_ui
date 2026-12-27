#ifdef _WINDOWS
#include "dx11_graphics.h"
#include <iostream>
#include <stdexcept>
#include <string.h>
#include <cmath>
#include <limits>
#include <vector>
#include <d3dcompiler.h>
#include "sdl3_input.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")

namespace hui
{
static ID3D11Device* dx11Device = nullptr;
static ID3D11DeviceContext* dx11DeviceContext = nullptr;
static Rect currentViewport;
static ID3D11VertexShader* vertexShader = nullptr;
static ID3D11PixelShader* pixelShader = nullptr;
static ID3D11InputLayout* inputLayout = nullptr;
static ID3D11Buffer* constantBuffer = nullptr;
static ID3D11SamplerState* samplerState = nullptr;
static ID3D11BlendState* blendState = nullptr;
static ID3D11RasterizerState* rasterizerState = nullptr;
static ID3D11DepthStencilState* depthStencilState = nullptr;

struct Dx11SharedVertexBuffer
{
    ID3D11Buffer* handle = nullptr;
    u32 count = 0;
    
    void resize(u32 newCount) {
        if (!dx11Device) return;
        if (handle) { handle->Release(); handle = nullptr; }
        count = 0;
        if (newCount == 0) return;

        D3D11_BUFFER_DESC desc{};
        desc.Usage = D3D11_USAGE_DYNAMIC;
        desc.ByteWidth = sizeof(Vertex) * newCount;
        desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(dx11Device->CreateBuffer(&desc, nullptr, &handle)) || !handle)
        {
            handle = nullptr;
            return;
        }
        count = newCount;
    }

    void destroy() {
        if (handle) { handle->Release(); handle = nullptr; }
        count = 0;
    }
};
static Dx11SharedVertexBuffer sharedVb;

static const char* uiShaderSource = R"(
cbuffer constants : register(b0) {
    matrix mvp;
};
Texture2D tex : register(t0);
SamplerState smp : register(s0);

struct VS_INPUT {
    float2 pos : POSITION;
    float2 uv  : TEXCOORD0;
    float4 color : COLOR0;
};
struct PS_INPUT {
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
    float4 color : COLOR0;
};

PS_INPUT VSMain(VS_INPUT input) {
    PS_INPUT output;
    output.pos = mul(mvp, float4(input.pos, 0.0f, 1.0f));
    output.uv  = input.uv;
    output.color = input.color;
    return output;
}

float4 PSMain(PS_INPUT input) : SV_TARGET {
    return input.color * tex.Sample(smp, input.uv);
}
)";

Dx11Texture::Dx11Texture(u32 newWidth, u32 newHeight, Rgba32* pixels)
{
	resize(newWidth, newHeight);
	updateData(pixels);
}

Dx11Texture::Dx11Texture(u32 newWidth, u32 newHeight)
{
	resize(newWidth, newHeight);
}

Dx11Texture::~Dx11Texture()
{
	destroy();
}

void Dx11Texture::resize(u32 newWidth, u32 newHeight)
{
	if (!dx11Device) return;

	destroy();

	width = newWidth;
	height = newHeight;

	// create texture
	D3D11_TEXTURE2D_DESC desc{};
	desc.Width = width;
	desc.Height = height;
	desc.MipLevels = 1;
	desc.ArraySize = 1;
	desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	desc.SampleDesc.Count = 1;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	desc.CPUAccessFlags = 0;

	if (FAILED(dx11Device->CreateTexture2D(&desc, nullptr, &handle)))
	{
		printf("Dx11Texture::resize failed to create texture\n");
		return;
	}

	// create shader resource view
	D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
	srvDesc.Format = desc.Format;
	srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
	srvDesc.Texture2D.MipLevels = 1;

	if (FAILED(dx11Device->CreateShaderResourceView(handle, &srvDesc, &view)))
	{
		printf("Dx11Texture::resize failed to create shader resource view\n");
	}
}

void Dx11Texture::updateData(Rgba32* pixels)
{
	if (!dx11DeviceContext || !handle || !pixels) return;

	dx11DeviceContext->UpdateSubresource(handle, 0, nullptr, pixels, width * sizeof(Rgba32), 0);
}

void Dx11Texture::updateRectData(const Rect& rect, Rgba32* pixels)
{
	if (!dx11DeviceContext || !handle || !pixels
		|| !std::isfinite(rect.x) || !std::isfinite(rect.y)
		|| !std::isfinite(rect.width) || !std::isfinite(rect.height)
		|| rect.width <= 0.0f || rect.height <= 0.0f
		|| rect.x < 0.0f || rect.y < 0.0f)
		return;

	if ((f64)rect.x >= (f64)width || (f64)rect.y >= (f64)height)
		return;

	if ((f64)rect.width >= (f64)((std::numeric_limits<size_t>::max)() / sizeof(Rgba32)))
		return;

	u32 x = (u32)rect.x;
	u32 y = (u32)rect.y;

	f64 remainingW = (f64)(width - x);
	f64 remainingH = (f64)(height - y);
	u32 w = (u32)((f64)rect.width < remainingW ? (f64)rect.width : remainingW);
	u32 h = (u32)((f64)rect.height < remainingH ? (f64)rect.height : remainingH);

	if (!w || !h)
		return;

	const size_t srcStride = (size_t)rect.width * sizeof(Rgba32);

	D3D11_BOX box{};
	box.left = x;
	box.top = y;
	box.right = x + w;
	box.bottom = y + h;
	box.front = 0;
	box.back = 1;

	dx11DeviceContext->UpdateSubresource(handle, 0, &box, pixels, (UINT)srcStride, 0);
}

void Dx11Texture::destroy()
{
	if (view)
	{
		view->Release();
		view = nullptr;
	}
	if (handle)
	{
		handle->Release();
		handle = nullptr;
	}
}

Dx11VertexBuffer::Dx11VertexBuffer() {}

Dx11VertexBuffer::Dx11VertexBuffer(u32 count, Vertex* vertices)
{
	create(count);
	updateData(vertices, 0, count);
}

Dx11VertexBuffer::~Dx11VertexBuffer()
{
	destroy();
}

void Dx11VertexBuffer::create(u32 count)
{
	destroy();
	resize(count);
}

void Dx11VertexBuffer::resize(u32 count)
{
	if (!dx11Device) return;
	if (count == 0) return;

	destroy();
	this->count = count;
	shadow.resize(count);

	D3D11_BUFFER_DESC desc{};
	desc.Usage = D3D11_USAGE_DYNAMIC;
	desc.ByteWidth = sizeof(Vertex) * count;
	desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

	if (FAILED(dx11Device->CreateBuffer(&desc, nullptr, &handle)))
	{
		printf("Dx11VertexBuffer::resize failed to create vertex buffer\n");
	}
}

void Dx11VertexBuffer::updateData(Vertex* vertices, u32 startVertexIndex, u32 count)
{
	if (!dx11DeviceContext || !handle || !vertices || count == 0) return;
	if (startVertexIndex >= shadow.size() || count > shadow.size() - startVertexIndex) return;

	memcpy(shadow.data() + startVertexIndex, vertices + startVertexIndex, sizeof(Vertex) * count);

	D3D11_MAPPED_SUBRESOURCE mappedResource;
	if (SUCCEEDED(dx11DeviceContext->Map(handle, 0, D3D11_MAP_WRITE_DISCARD, 0, &mappedResource)))
	{
		memcpy(mappedResource.pData, shadow.data(), sizeof(Vertex) * shadow.size());
		dx11DeviceContext->Unmap(handle, 0);
	}
}

void Dx11VertexBuffer::destroy()
{
	if (handle)
	{
		handle->Release();
		handle = nullptr;
	}
	shadow.clear();
	count = 0;
}

static void setViewport(const Point& windowSize, const Rect& viewport)
{
	currentViewport = viewport;
	if (dx11DeviceContext)
	{
		D3D11_VIEWPORT vp{};
		vp.TopLeftX = viewport.x;
		vp.TopLeftY = viewport.y;
		vp.Width = viewport.width;
		vp.Height = viewport.height;
		vp.MinDepth = 0.0f;
		vp.MaxDepth = 1.0f;
		dx11DeviceContext->RSSetViewports(1, &vp);
	}
}

static void clearBackbuffer(const Color& color)
{
	if (!dx11DeviceContext) return;
	
	ID3D11RenderTargetView* rtv = nullptr;
	dx11DeviceContext->OMGetRenderTargets(1, &rtv, nullptr);
	if (rtv)
	{
		float clearColor[4] = { color.r, color.g, color.b, color.a };
		dx11DeviceContext->ClearRenderTargetView(rtv, clearColor);
		rtv->Release();
	}
}

static void draw(Vertex* vertices, u32 vertexCount, struct RenderBatch* batches, u32 count)
{
	if (!dx11DeviceContext || !dx11Device
		|| !vertexShader || !pixelShader || !inputLayout || !constantBuffer
		|| !samplerState || !blendState || !rasterizerState || !depthStencilState
		|| !vertices || vertexCount == 0 || !batches || count == 0)
		return;

	// D3D11 has no triangle-fan topology, expand fan batches into triangle lists
	std::vector<Vertex> expandedVertices;
	std::vector<RenderBatch> expandedBatches;
	Vertex* drawVertices = vertices;
	u32 drawVertexCount = vertexCount;
	RenderBatch* drawBatches = batches;
	bool hasFan = false;

	for (u32 i = 0; i < count; i++)
	{
		if (batches[i].primitiveType == RenderBatch::PrimitiveType::TriangleFan && batches[i].vertexCount >= 3)
		{
			hasFan = true;
			break;
		}
	}

	if (hasFan)
	{
		expandedVertices.assign(vertices, vertices + vertexCount);
		expandedBatches.assign(batches, batches + count);

		for (auto& batch : expandedBatches)
		{
			if (batch.primitiveType != RenderBatch::PrimitiveType::TriangleFan)
				continue;

			if (batch.vertexCount < 3
				|| batch.startVertexIndex >= vertexCount
				|| batch.vertexCount > vertexCount - batch.startVertexIndex
				|| batch.vertexCount > (std::numeric_limits<u32>::max)() / 3 + 2)
			{
				batch.vertexCount = 0;
				continue;
			}

			u32 start = batch.startVertexIndex;
			u32 sourceCount = batch.vertexCount;
			u32 newStart = (u32)expandedVertices.size();

			for (u32 t = 1; t + 1 < sourceCount; t++)
			{
				expandedVertices.push_back(vertices[start]);
				expandedVertices.push_back(vertices[start + t]);
				expandedVertices.push_back(vertices[start + t + 1]);
			}

			batch.startVertexIndex = newStart;
			batch.vertexCount = (sourceCount - 2) * 3;
			batch.primitiveType = RenderBatch::PrimitiveType::TriangleList;
		}

		drawVertices = expandedVertices.data();
		drawVertexCount = (u32)expandedVertices.size();
		drawBatches = expandedBatches.data();
	}

	if (sharedVb.count < drawVertexCount) sharedVb.resize(drawVertexCount);
	if (!sharedVb.handle || sharedVb.count < drawVertexCount)
		return;

	D3D11_MAPPED_SUBRESOURCE mappedResource;
	if (FAILED(dx11DeviceContext->Map(sharedVb.handle, 0, D3D11_MAP_WRITE_DISCARD, 0, &mappedResource)) || !mappedResource.pData)
		return;

	memcpy(mappedResource.pData, drawVertices, sizeof(Vertex) * drawVertexCount);
	dx11DeviceContext->Unmap(sharedVb.handle, 0);

	f32 m[4][4] = { 0 };
	m[0][0] = 2.0f / currentViewport.width;
	m[1][1] = -2.0f / currentViewport.height;
	m[2][2] = 1.0f;
	m[3][0] = -1.0f;
	m[3][1] = 1.0f;
	m[3][3] = 1.0f;

	if (FAILED(dx11DeviceContext->Map(constantBuffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mappedResource)) || !mappedResource.pData)
		return;

	memcpy(mappedResource.pData, m, sizeof(m));
	dx11DeviceContext->Unmap(constantBuffer, 0);

	dx11DeviceContext->IASetInputLayout(inputLayout);
	UINT stride = sizeof(Vertex);
	UINT offset = 0;
	dx11DeviceContext->IASetVertexBuffers(0, 1, &sharedVb.handle, &stride, &offset);

	dx11DeviceContext->VSSetShader(vertexShader, nullptr, 0);
	dx11DeviceContext->VSSetConstantBuffers(0, 1, &constantBuffer);
	dx11DeviceContext->PSSetShader(pixelShader, nullptr, 0);
	dx11DeviceContext->PSSetSamplers(0, 1, &samplerState);

	dx11DeviceContext->OMSetBlendState(blendState, nullptr, 0xffffffff);
	dx11DeviceContext->OMSetDepthStencilState(depthStencilState, 0);
	dx11DeviceContext->RSSetState(rasterizerState);

	for (u32 i = 0; i < count; i++)
	{
		auto& batch = drawBatches[i];
		D3D11_PRIMITIVE_TOPOLOGY top = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
		if (batch.primitiveType == RenderBatch::PrimitiveType::TriangleStrip) top = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP;

		dx11DeviceContext->IASetPrimitiveTopology(top);

		auto srv = (ID3D11ShaderResourceView*)batch.texture;
		if (srv)
		{
			dx11DeviceContext->PSSetShaderResources(0, 1, &srv);
		}

		dx11DeviceContext->Draw(batch.vertexCount, batch.startVertexIndex);
	}
}

static bool createDx11RenderTargetView(SdlWindowProxy* proxy)
{
	if (!proxy || !proxy->dx11SwapChain || !dx11Device)
		return false;

	auto sc = (IDXGISwapChain*)proxy->dx11SwapChain;
	ID3D11Texture2D* backBuffer = nullptr;
	if (FAILED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&backBuffer)) || !backBuffer)
		return false;

	ID3D11RenderTargetView* rtv = nullptr;
	bool created = SUCCEEDED(dx11Device->CreateRenderTargetView(backBuffer, nullptr, &rtv)) && rtv;

	backBuffer->Release();

	if (!created)
		return false;

	proxy->dx11RTV = rtv;
	return true;
}

void resizeSwapchainForSdlWindowDx11(SdlWindowProxy* proxy)
{
	if (!proxy || !proxy->dx11SwapChain || !dx11DeviceContext || !dx11Device)
		return;

	dx11DeviceContext->OMSetRenderTargets(0, nullptr, nullptr);
	
	if (proxy->dx11RTV) {
		((ID3D11RenderTargetView*)proxy->dx11RTV)->Release();
		proxy->dx11RTV = nullptr;
	}

	auto sc = (IDXGISwapChain*)proxy->dx11SwapChain;
	if (FAILED(sc->ResizeBuffers(0, 0, 0, DXGI_FORMAT_UNKNOWN, 0)))
	{
		// resize failed, try to restore a render target for the existing back buffer
		createDx11RenderTargetView(proxy);
		return;
	}

	createDx11RenderTargetView(proxy);
}

void createWindowDx11(HWND hwnd, SdlWindowProxy* proxy, const Rect& rect)
{
	if (!proxy || !dx11Device)
		return;

	DXGI_SWAP_CHAIN_DESC sd{};
	sd.BufferCount = 2;
	sd.BufferDesc.Width = rect.width;
	sd.BufferDesc.Height = rect.height;
	sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	sd.BufferDesc.RefreshRate.Numerator = 60;
	sd.BufferDesc.RefreshRate.Denominator = 1;
	sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	sd.OutputWindow = hwnd;
	sd.SampleDesc.Count = 1;
	sd.SampleDesc.Quality = 0;
	sd.Windowed = TRUE;
	sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;

	IDXGIDevice* dxgiDevice = nullptr;
	if (FAILED(dx11Device->QueryInterface(__uuidof(IDXGIDevice), (void**)&dxgiDevice)) || !dxgiDevice)
		return;

	IDXGIAdapter* dxgiAdapter = nullptr;
	if (FAILED(dxgiDevice->GetParent(__uuidof(IDXGIAdapter), (void**)&dxgiAdapter)) || !dxgiAdapter)
	{
		dxgiDevice->Release();
		return;
	}

	IDXGIFactory* dxgiFactory = nullptr;
	if (FAILED(dxgiAdapter->GetParent(__uuidof(IDXGIFactory), (void**)&dxgiFactory)) || !dxgiFactory)
	{
		dxgiAdapter->Release();
		dxgiDevice->Release();
		return;
	}

	IDXGISwapChain* swapchain = nullptr;
	if (FAILED(dxgiFactory->CreateSwapChain(dx11Device, &sd, &swapchain)) || !swapchain)
	{
		dxgiFactory->Release();
		dxgiAdapter->Release();
		dxgiDevice->Release();
		return;
	}

	proxy->dx11SwapChain = swapchain;

	ID3D11Texture2D* backBuffer = nullptr;
	if (SUCCEEDED(swapchain->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&backBuffer)) && backBuffer)
	{
		ID3D11RenderTargetView* rtv = nullptr;
		if (SUCCEEDED(dx11Device->CreateRenderTargetView(backBuffer, nullptr, &rtv)))
			proxy->dx11RTV = rtv;

		backBuffer->Release();
	}

	dxgiFactory->Release();
	dxgiAdapter->Release();
	dxgiDevice->Release();
}

void destroyWindowDx11(SdlWindowProxy* proxy)
{
	// unbind the view so no reference to it survives the release
	if (dx11DeviceContext)
		dx11DeviceContext->OMSetRenderTargets(0, nullptr, nullptr);

	if (proxy->dx11RTV)
	{
		((ID3D11RenderTargetView*)proxy->dx11RTV)->Release();
		proxy->dx11RTV = nullptr;
	}

	if (proxy->dx11SwapChain)
	{
		if (dx11DeviceContext)
			dx11DeviceContext->Flush();

		((IDXGISwapChain*)proxy->dx11SwapChain)->Release();
		proxy->dx11SwapChain = nullptr;
	}
}

void setCurrentWindowDx11(SdlWindowProxy* proxy)
{
	if (!proxy || !dx11DeviceContext)
		return;

	if (!proxy->dx11RTV && proxy->dx11SwapChain && dx11Device)
		createDx11RenderTargetView(proxy);

	if (proxy->dx11RTV) {
		ID3D11RenderTargetView* rtv[] = { (ID3D11RenderTargetView*)proxy->dx11RTV };
		dx11DeviceContext->OMSetRenderTargets(1, rtv, nullptr);
	}
	else {
		dx11DeviceContext->OMSetRenderTargets(0, nullptr, nullptr);
	}
}

bool initDx11(Services& services)
{
	printf("Initializing HorusUI Direct3D 11 provider...\n");

	if (!dx11Device)
	{
		UINT createDeviceFlags = 0;
#ifdef _DEBUG
		createDeviceFlags |= D3D11_CREATE_DEVICE_DEBUG;
#endif
		D3D_FEATURE_LEVEL featureLevel = D3D_FEATURE_LEVEL_11_0;
		HRESULT deviceResult = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, createDeviceFlags, &featureLevel, 1, D3D11_SDK_VERSION, &dx11Device, nullptr, &dx11DeviceContext);

		if (FAILED(deviceResult) || !dx11Device || !dx11DeviceContext)
		{
			if (dx11DeviceContext) { dx11DeviceContext->Release(); dx11DeviceContext = nullptr; }
			if (dx11Device) { dx11Device->Release(); dx11Device = nullptr; }
		}
	}

	if (!dx11Device || !dx11DeviceContext)
	{
		printf("Direct3D 11 device creation failed!\n");
		return false;
	}

	// compile shaders
	ID3DBlob* vsBlob = nullptr;
	ID3DBlob* psBlob = nullptr;
	ID3DBlob* errBlob = nullptr;
	HRESULT compileResult = D3DCompile(uiShaderSource, strlen(uiShaderSource), nullptr, nullptr, nullptr, "VSMain", "vs_5_0", 0, 0, &vsBlob, &errBlob);
	if (errBlob) { printf("DX11 VS Error: %s\n", (char*)errBlob->GetBufferPointer()); errBlob->Release(); errBlob = nullptr; }
	if (FAILED(compileResult) || !vsBlob)
	{
		if (vsBlob) { vsBlob->Release(); vsBlob = nullptr; }
		printf("Direct3D 11 vertex shader compilation failed!\n");
		shutdownDx11(services);
		return false;
	}

	HRESULT shaderResult = dx11Device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &vertexShader);
	if (FAILED(shaderResult) || !vertexShader)
	{
		printf("Direct3D 11 vertex shader creation failed!\n");
		vsBlob->Release();
		shutdownDx11(services);
		return false;
	}

	compileResult = D3DCompile(uiShaderSource, strlen(uiShaderSource), nullptr, nullptr, nullptr, "PSMain", "ps_5_0", 0, 0, &psBlob, &errBlob);
	if (errBlob) { printf("DX11 PS Error: %s\n", (char*)errBlob->GetBufferPointer()); errBlob->Release(); errBlob = nullptr; }
	if (FAILED(compileResult) || !psBlob)
	{
		if (psBlob) { psBlob->Release(); psBlob = nullptr; }
		printf("Direct3D 11 pixel shader compilation failed!\n");
		vsBlob->Release();
		shutdownDx11(services);
		return false;
	}

	shaderResult = dx11Device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &pixelShader);
	if (FAILED(shaderResult) || !pixelShader)
	{
		printf("Direct3D 11 pixel shader creation failed!\n");
		vsBlob->Release();
		psBlob->Release();
		shutdownDx11(services);
		return false;
	}

	D3D11_INPUT_ELEMENT_DESC layout[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
	HRESULT layoutResult = dx11Device->CreateInputLayout(layout, 3, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &inputLayout);

    vsBlob->Release();
    psBlob->Release();

	if (FAILED(layoutResult) || !inputLayout)
	{
		printf("Direct3D 11 input layout creation failed!\n");
		shutdownDx11(services);
		return false;
	}

    D3D11_BUFFER_DESC cbDesc{};
    cbDesc.ByteWidth = sizeof(f32) * 16;
    cbDesc.Usage = D3D11_USAGE_DYNAMIC;
    cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	HRESULT bufferResult = dx11Device->CreateBuffer(&cbDesc, nullptr, &constantBuffer);

	if (FAILED(bufferResult) || !constantBuffer)
	{
		printf("Direct3D 11 constant buffer creation failed!\n");
		shutdownDx11(services);
		return false;
	}

    D3D11_SAMPLER_DESC sampDesc{};
    sampDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampDesc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampDesc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	HRESULT stateResult = dx11Device->CreateSamplerState(&sampDesc, &samplerState);

	if (FAILED(stateResult) || !samplerState)
	{
		printf("Direct3D 11 sampler state creation failed!\n");
		shutdownDx11(services);
		return false;
	}

    D3D11_BLEND_DESC blendDesc{};
    blendDesc.RenderTarget[0].BlendEnable = TRUE;
    blendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    blendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    blendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    blendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    blendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    blendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
	stateResult = dx11Device->CreateBlendState(&blendDesc, &blendState);

	if (FAILED(stateResult) || !blendState)
	{
		printf("Direct3D 11 blend state creation failed!\n");
		shutdownDx11(services);
		return false;
	}

    D3D11_RASTERIZER_DESC rsDesc{};
    rsDesc.FillMode = D3D11_FILL_SOLID;
    rsDesc.CullMode = D3D11_CULL_NONE;
    rsDesc.ScissorEnable = FALSE;
    rsDesc.DepthClipEnable = FALSE;
	stateResult = dx11Device->CreateRasterizerState(&rsDesc, &rasterizerState);

	if (FAILED(stateResult) || !rasterizerState)
	{
		printf("Direct3D 11 rasterizer state creation failed!\n");
		shutdownDx11(services);
		return false;
	}

    D3D11_DEPTH_STENCIL_DESC dsDesc{};
    dsDesc.DepthEnable = FALSE;
    dsDesc.StencilEnable = FALSE;
	stateResult = dx11Device->CreateDepthStencilState(&dsDesc, &depthStencilState);

	if (FAILED(stateResult) || !depthStencilState)
	{
		printf("Direct3D 11 depth stencil state creation failed!\n");
		shutdownDx11(services);
		return false;
	}

	services.setViewport = setViewport;
	services.clearBackbuffer = clearBackbuffer;
	services.draw = draw;
	services.getGfxApiName = []() -> const char* { return "Direct3D 11"; };

	printf("Direct3D 11 backend initialized successfully.\n");
	return true;
}

void shutdownDx11(Services& services)
{
	sharedVb.destroy();
	if (vertexShader) { vertexShader->Release(); vertexShader = nullptr; }
	if (pixelShader) { pixelShader->Release(); pixelShader = nullptr; }
	if (inputLayout) { inputLayout->Release(); inputLayout = nullptr; }
	if (constantBuffer) { constantBuffer->Release(); constantBuffer = nullptr; }
	if (samplerState) { samplerState->Release(); samplerState = nullptr; }
	if (blendState) { blendState->Release(); blendState = nullptr; }
	if (rasterizerState) { rasterizerState->Release(); rasterizerState = nullptr; }
	if (depthStencilState) { depthStencilState->Release(); depthStencilState = nullptr; }

	if (dx11DeviceContext)
	{
		dx11DeviceContext->ClearState();
		dx11DeviceContext->Release();
		dx11DeviceContext = nullptr;
	}

	if (dx11Device)
	{
		dx11Device->Release();
		dx11Device = nullptr;
	}

	services.setViewport = nullptr;
	services.clearBackbuffer = nullptr;
	services.draw = nullptr;
	services.getGfxApiName = nullptr;
}

}
#endif // _WINDOWS
