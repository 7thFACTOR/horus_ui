#ifdef _WINDOWS
#include "dx12_graphics.h"
#include <d3dcompiler.h>
#include <iostream>
#include <stdexcept>
#include <string.h>
#include <cmath>
#include <limits>
#include <algorithm>
#include <unordered_set>
#include "sdl3_input.h"

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")

#define HUI_DX12_NUM_FRAMES_IN_FLIGHT 3

namespace hui
{
static ID3D12Device* dx12Device = nullptr;
static ID3D12CommandQueue* dx12CommandQueue = nullptr;
static ID3D12CommandAllocator* dx12CommandAllocator = nullptr;
static ID3D12GraphicsCommandList* dx12CommandList = nullptr;
static Rect currentViewport;
static ID3D12RootSignature* rootSignature = nullptr;
static ID3D12PipelineState* pipelineState = nullptr;
static D3D12_CPU_DESCRIPTOR_HANDLE currentRtvHandle = {};

struct PendingDx12TextureRelease
{
    ID3D12Resource* uploadBuffer = nullptr;
    ID3D12Resource* handle = nullptr;
    u32 srvHeapIndex = 0;
};

struct FrameData
{
    ID3D12CommandAllocator* commandAllocator = nullptr;
    UINT64 fenceValue = 0;
    std::vector<Dx12VertexBuffer*> vertexBuffers;
    std::vector<PendingDx12TextureRelease> pendingTextureReleases;
    u32 currentVbIndex = 0;

    Dx12VertexBuffer* getNextVertexBuffer()
	{
        if (currentVbIndex >= vertexBuffers.size())
		{
            vertexBuffers.push_back(new Dx12VertexBuffer());
        }
        
		return vertexBuffers[currentVbIndex++];
    }

    void destroy() {
        if (commandAllocator) { commandAllocator->Release(); commandAllocator = nullptr; }
        for (auto vb : vertexBuffers) { delete vb; }
        vertexBuffers.clear();
        currentVbIndex = 0;
    }
};

static FrameData frames[HUI_DX12_NUM_FRAMES_IN_FLIGHT];
static u32 currentFrameIndex = 0;
static ID3D12DescriptorHeap* srvHeap = nullptr;
static u32 srvHeapIndexCount = 1;
static Dx12Texture* dx12WhiteTexture = nullptr;
static const u32 maxSrvDescriptors = 10000;
static ID3D12CommandAllocator* uploadAllocator = nullptr;
static ID3D12GraphicsCommandList* uploadCmdList = nullptr;
static bool commandListRecording = false;
static std::unordered_set<ID3D12Resource*> rtStateResources;
static ID3D12Fence* globalFence = nullptr;
static UINT64 fenceValue = 0;
static HANDLE fenceEvent = nullptr;
static UINT64 pendingUploadFenceValue = 0; // tracks last submitted (but not waited) upload
static std::vector<u32> freeSrvHeapIndices;

static void flushDX12Queue();
static void submitAndAdvance();

static void releasePendingTextureReleases() {
    for (int i = 0; i < HUI_DX12_NUM_FRAMES_IN_FLIGHT; ++i) {
        for (auto& release : frames[i].pendingTextureReleases) {
            if (release.srvHeapIndex != 0) {
                freeSrvHeapIndices.push_back(release.srvHeapIndex);
                release.srvHeapIndex = 0;
            }
            if (release.uploadBuffer) {
                release.uploadBuffer->Release();
                release.uploadBuffer = nullptr;
            }
            if (release.handle) {
                release.handle->Release();
                release.handle = nullptr;
            }
        }
        frames[i].pendingTextureReleases.clear();
    }
}

Dx12Texture::Dx12Texture(u32 newWidth, u32 newHeight, Rgba32* pixels)
{
	resize(newWidth, newHeight);
	updateData(pixels);
}

Dx12Texture::Dx12Texture(u32 newWidth, u32 newHeight)
{
	resize(newWidth, newHeight);
}

Dx12Texture::~Dx12Texture()
{
	destroy();
}

void Dx12Texture::resize(u32 newWidth, u32 newHeight)
{
	if (!dx12Device) return;

	destroy();

	// on any failure below the texture falls back to slot 0 (white),
	// so it never references a released resource through a stale descriptor
	srvHeapIndex = 0;

	width = newWidth;
	height = newHeight;

	if (srvHeapIndexCount >= maxSrvDescriptors && freeSrvHeapIndices.empty())
	{
		printf("Dx12Texture::resize: descriptor heap exhausted\n");
		return;
	}

	// create texture resource
	D3D12_RESOURCE_DESC desc{};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	desc.Alignment = 0;
	desc.Width = width;
	desc.Height = height;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	desc.SampleDesc.Count = 1;
	desc.SampleDesc.Quality = 0;
	desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
	desc.Flags = D3D12_RESOURCE_FLAG_NONE;

	D3D12_HEAP_PROPERTIES heapProps{};
	heapProps.Type = D3D12_HEAP_TYPE_DEFAULT;

	if (FAILED(dx12Device->CreateCommittedResource(
		&heapProps,
		D3D12_HEAP_FLAG_NONE,
		&desc,
		D3D12_RESOURCE_STATE_COPY_DEST,
		nullptr,
		IID_PPV_ARGS(&handle))))
	{
		printf("Dx12Texture::resize failed to create texture resource\n");
		return;
	}

	UINT rowPitch = width * 4;
	UINT alignedPitch = (rowPitch + 255) & ~255;
	UINT64 uploadBufferSize = alignedPitch * height;
	
	D3D12_HEAP_PROPERTIES uploadHeapProps{};
	uploadHeapProps.Type = D3D12_HEAP_TYPE_UPLOAD;

	D3D12_RESOURCE_DESC uploadDesc{};
	uploadDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	uploadDesc.Alignment = 0;
	uploadDesc.Width = uploadBufferSize;
	uploadDesc.Height = 1;
	uploadDesc.DepthOrArraySize = 1;
	uploadDesc.MipLevels = 1;
	uploadDesc.Format = DXGI_FORMAT_UNKNOWN;
	uploadDesc.SampleDesc.Count = 1;
	uploadDesc.SampleDesc.Quality = 0;
	uploadDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	uploadDesc.Flags = D3D12_RESOURCE_FLAG_NONE;

	if (FAILED(dx12Device->CreateCommittedResource(
		&uploadHeapProps,
		D3D12_HEAP_FLAG_NONE,
		&uploadDesc,
		D3D12_RESOURCE_STATE_GENERIC_READ,
		nullptr,
		IID_PPV_ARGS(&uploadBuffer))))
	{
		printf("Dx12Texture::resize failed to create upload buffer\n");

		if (handle)
		{
			handle->Release();
			handle = nullptr;
		}

		return;
	}

	u32 assignedSrvIndex = 0;

	if (!freeSrvHeapIndices.empty())
	{
		assignedSrvIndex = freeSrvHeapIndices.back();
		freeSrvHeapIndices.pop_back();
	}
	else
	{
		assignedSrvIndex = srvHeapIndexCount++;
	}

	this->srvHeapIndex = assignedSrvIndex;

	D3D12_SHADER_RESOURCE_VIEW_DESC srvViewDesc{};
	srvViewDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	srvViewDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	srvViewDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srvViewDesc.Texture2D.MipLevels = 1;
	
	D3D12_CPU_DESCRIPTOR_HANDLE handleCpu = srvHeap->GetCPUDescriptorHandleForHeapStart();
	handleCpu.ptr += this->srvHeapIndex * dx12Device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	
	dx12Device->CreateShaderResourceView(handle, &srvViewDesc, handleCpu);
}

void Dx12Texture::updateData(Rgba32* pixels)
{
	if (!dx12Device || !handle || !uploadBuffer || !pixels) return;

	// ensure the fence + event exist (created lazily)
	if (!globalFence) {
		dx12Device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&globalFence));
		fenceEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
	}

	// wait for the PREVIOUS upload to finish before resetting the upload allocator.
	// we do NOT wait for the current upload — it is submitted asynchronously and
	// will complete on the GPU before any draw commands issued after this point
	// (queue ordering guarantees this).
	if (pendingUploadFenceValue > 0 && globalFence->GetCompletedValue() < pendingUploadFenceValue) {
		globalFence->SetEventOnCompletion(pendingUploadFenceValue, fenceEvent);
		WaitForSingleObject(fenceEvent, INFINITE);
	}

	UINT rowPitch = width * sizeof(Rgba32);
	UINT alignedPitch = (rowPitch + 255) & ~255;

	D3D12_RANGE readRange{ 0, 0 };
	void* mappedData = nullptr;
	bool mapped = false;
	if (SUCCEEDED(uploadBuffer->Map(0, &readRange, &mappedData)) && mappedData)
	{
		u8* dst = (u8*)mappedData;
		u8* src = (u8*)pixels;
		for (u32 y = 0; y < height; ++y) {
			memcpy(dst, src, rowPitch);
			dst += alignedPitch;
			src += rowPitch;
		}
		uploadBuffer->Unmap(0, nullptr);
		mapped = true;
	}

	if (!mapped)
		return;

	uploadAllocator->Reset();
	uploadCmdList->Reset(uploadAllocator, nullptr);

	// if already uploaded the texture is in PIXEL_SHADER_RESOURCE state;
	// transition it back to COPY_DEST before copying.
	if (isUploaded) {
		D3D12_RESOURCE_BARRIER toCopyDest{};
		toCopyDest.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		toCopyDest.Transition.pResource = handle;
		toCopyDest.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
		toCopyDest.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
		toCopyDest.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		uploadCmdList->ResourceBarrier(1, &toCopyDest);
	}

	D3D12_TEXTURE_COPY_LOCATION dst{};
	dst.pResource = handle;
	dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	dst.SubresourceIndex = 0;

	D3D12_TEXTURE_COPY_LOCATION src{};
	src.pResource = uploadBuffer;
	src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;

	D3D12_RESOURCE_DESC desc = handle->GetDesc();
	dx12Device->GetCopyableFootprints(&desc, 0, 1, 0, &src.PlacedFootprint, nullptr, nullptr, nullptr);
	uploadCmdList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);

	// transition to PIXEL_SHADER_RESOURCE so it is ready for drawing.
	D3D12_RESOURCE_BARRIER toSRV{};
	toSRV.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	toSRV.Transition.pResource = handle;
	toSRV.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
	toSRV.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	toSRV.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
	uploadCmdList->ResourceBarrier(1, &toSRV);
	uploadCmdList->Close();

	ID3D12CommandList* ppCmds[] = { uploadCmdList };
	dx12CommandQueue->ExecuteCommandLists(1, ppCmds);

	// signal the fence async — do NOT wait here. Any draw commands submitted
	// after this on the same queue are guaranteed to execute after this upload.
	fenceValue++;
	pendingUploadFenceValue = fenceValue;
	dx12CommandQueue->Signal(globalFence, fenceValue);

	isUploaded = true;
}

void Dx12Texture::updateRectData(const Rect& rect, Rgba32* pixels)
{
	if (!dx12Device || !handle || !uploadBuffer || !pixels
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

	if (w == 0 || h == 0) return;

	const size_t srcStride = (size_t)rect.width * sizeof(Rgba32);

	// ensure the fence + event exist (created lazily)
	if (!globalFence) {
		dx12Device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&globalFence));
		fenceEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
	}

	// wait for the PREVIOUS upload to finish before resetting the upload allocator.
	// we do NOT wait for the current upload — it is submitted asynchronously and
	// will complete on the GPU before any draw commands issued after this point
	// (queue ordering guarantees this).
	if (pendingUploadFenceValue > 0 && globalFence->GetCompletedValue() < pendingUploadFenceValue) {
		globalFence->SetEventOnCompletion(pendingUploadFenceValue, fenceEvent);
		WaitForSingleObject(fenceEvent, INFINITE);
	}

	UINT rowPitch = w * sizeof(Rgba32);
	UINT alignedPitch = (rowPitch + 255) & ~255;

	D3D12_RANGE readRange{ 0, 0 };
	void* mappedData = nullptr;
	bool mapped = false;
	if (SUCCEEDED(uploadBuffer->Map(0, &readRange, &mappedData)) && mappedData)
	{
		u8* dst = (u8*)mappedData;
		u8* src = (u8*)pixels;
		for (u32 row = 0; row < h; ++row) {
			memcpy(dst, src, rowPitch);
			dst += alignedPitch;
			src += srcStride;
		}
		uploadBuffer->Unmap(0, nullptr);
		mapped = true;
	}

	if (!mapped)
		return;

	uploadAllocator->Reset();
	uploadCmdList->Reset(uploadAllocator, nullptr);

	// if already uploaded the texture is in PIXEL_SHADER_RESOURCE state;
	// transition it back to COPY_DEST before copying.
	if (isUploaded) {
		D3D12_RESOURCE_BARRIER toCopyDest{};
		toCopyDest.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
		toCopyDest.Transition.pResource = handle;
		toCopyDest.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
		toCopyDest.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
		toCopyDest.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
		uploadCmdList->ResourceBarrier(1, &toCopyDest);
	}

	D3D12_TEXTURE_COPY_LOCATION dst{};
	dst.pResource = handle;
	dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	dst.SubresourceIndex = 0;

	D3D12_TEXTURE_COPY_LOCATION src{};
	src.pResource = uploadBuffer;
	src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
	src.PlacedFootprint.Offset = 0;
	src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	src.PlacedFootprint.Footprint.Width = w;
	src.PlacedFootprint.Footprint.Height = h;
	src.PlacedFootprint.Footprint.Depth = 1;
	src.PlacedFootprint.Footprint.RowPitch = alignedPitch;

	uploadCmdList->CopyTextureRegion(&dst, x, y, 0, &src, nullptr);

	// transition to PIXEL_SHADER_RESOURCE so it is ready for drawing.
	D3D12_RESOURCE_BARRIER toSRV{};
	toSRV.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	toSRV.Transition.pResource = handle;
	toSRV.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
	toSRV.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	toSRV.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
	uploadCmdList->ResourceBarrier(1, &toSRV);
	uploadCmdList->Close();

	ID3D12CommandList* ppCmds[] = { uploadCmdList };
	dx12CommandQueue->ExecuteCommandLists(1, ppCmds);

	// signal the fence async — do NOT wait here. Any draw commands submitted
	// after this on the same queue are guaranteed to execute after this upload.
	fenceValue++;
	pendingUploadFenceValue = fenceValue;
	dx12CommandQueue->Signal(globalFence, fenceValue);

	isUploaded = true;
}

void Dx12Texture::destroy()
{
	isUploaded = false;

	if (commandListRecording && (uploadBuffer || handle || srvHeapIndex != 0))
	{
		PendingDx12TextureRelease release;
		release.uploadBuffer = uploadBuffer;
		release.handle = handle;
		release.srvHeapIndex = srvHeapIndex;
		frames[currentFrameIndex].pendingTextureReleases.push_back(release);
		uploadBuffer = nullptr;
		handle = nullptr;
		srvHeapIndex = 0;
		return;
	}

	if ((uploadBuffer || handle) && dx12CommandQueue)
		flushDX12Queue();

	if (srvHeapIndex != 0)
	{
		freeSrvHeapIndices.push_back(srvHeapIndex);
		srvHeapIndex = 0;
	}

	if (uploadBuffer)
	{
		uploadBuffer->Release();
		uploadBuffer = nullptr;
	}
	if (handle)
	{
		handle->Release();
		handle = nullptr;
	}
}

Dx12VertexBuffer::Dx12VertexBuffer() {}

Dx12VertexBuffer::Dx12VertexBuffer(u32 count, Vertex* vertices)
{
	create(count);
	updateData(vertices, 0, count);
}

Dx12VertexBuffer::~Dx12VertexBuffer()
{
	destroy();
}

void Dx12VertexBuffer::create(u32 count)
{
	destroy();
	resize(count);
}

void Dx12VertexBuffer::resize(u32 count)
{
	if (!dx12Device) return;
	if (count == 0) return;

	destroy();
	this->count = count;

	UINT bufferSize = sizeof(Vertex) * count;

	D3D12_HEAP_PROPERTIES heapProps{};
	heapProps.Type = D3D12_HEAP_TYPE_UPLOAD; // using upload heap for frequent updates

	D3D12_RESOURCE_DESC desc{};
	desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	desc.Alignment = 0;
	desc.Width = bufferSize;
	desc.Height = 1;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = DXGI_FORMAT_UNKNOWN;
	desc.SampleDesc.Count = 1;
	desc.SampleDesc.Quality = 0;
	desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	desc.Flags = D3D12_RESOURCE_FLAG_NONE;

	if (FAILED(dx12Device->CreateCommittedResource(
		&heapProps,
		D3D12_HEAP_FLAG_NONE,
		&desc,
		D3D12_RESOURCE_STATE_GENERIC_READ,
		nullptr,
		IID_PPV_ARGS(&handle))))
	{
		printf("Dx12VertexBuffer::resize failed to create vertex buffer\n");
		this->count = 0;
		return;
	}

	view.BufferLocation = handle->GetGPUVirtualAddress();
	view.StrideInBytes = sizeof(Vertex);
	view.SizeInBytes = bufferSize;
}

void Dx12VertexBuffer::updateData(Vertex* vertices, u32 startVertexIndex, u32 count)
{
	if (!dx12Device || !handle || !vertices || count == 0) return;
	if (startVertexIndex >= this->count || count > this->count - startVertexIndex) return;

	void* mappedData = nullptr;
	D3D12_RANGE readRange{0, 0};
	if (SUCCEEDED(handle->Map(0, &readRange, &mappedData)))
	{
		Vertex* dest = (Vertex*)mappedData;
		memcpy(dest + startVertexIndex, vertices + startVertexIndex, sizeof(Vertex) * count);
		handle->Unmap(0, nullptr);
	}
}

void Dx12VertexBuffer::destroy()
{
	if (handle)
	{
		handle->Release();
		handle = nullptr;
	}
	count = 0;
}

static void setViewport(const Point& windowSize, const Rect& viewport)
{
	currentViewport = viewport;
	if (dx12CommandList)
	{
		D3D12_VIEWPORT vp{};
		vp.TopLeftX = viewport.x;
		vp.TopLeftY = viewport.y;
		vp.Width = viewport.width;
		vp.Height = viewport.height;
		vp.MinDepth = 0.0f;
		vp.MaxDepth = 1.0f;
		dx12CommandList->RSSetViewports(1, &vp);

        D3D12_RECT scissor{};
        scissor.left = (LONG)viewport.x;
        scissor.top = (LONG)viewport.y;
        scissor.right = (LONG)(viewport.x + viewport.width);
        scissor.bottom = (LONG)(viewport.y + viewport.height);
		dx12CommandList->RSSetScissorRects(1, &scissor);
	}
}

static void clearBackbuffer(const Color& color)
{
	if (!dx12CommandList || !currentRtvHandle.ptr) return;
	float clearColor[4] = { color.r, color.g, color.b, color.a };
	dx12CommandList->ClearRenderTargetView(currentRtvHandle, clearColor, 0, nullptr);
}

static void preparePrimitiveBatches(
	Vertex* vertices,
	u32 vertexCount,
	RenderBatch* batches,
	u32 batchCount,
	std::vector<Vertex>& outVertices,
	std::vector<RenderBatch>& outBatches,
	bool& expanded)
{
	expanded = false;

	if (!vertices || !batches)
		return;

	for (u32 i = 0; i < batchCount; i++)
	{
		if (batches[i].primitiveType != RenderBatch::PrimitiveType::TriangleList && batches[i].vertexCount >= 3)
		{
			expanded = true;
			break;
		}
	}

	if (!expanded)
		return;

	outVertices.assign(vertices, vertices + vertexCount);
	outBatches.assign(batches, batches + batchCount);

	for (auto& batch : outBatches)
	{
		if (batch.primitiveType == RenderBatch::PrimitiveType::TriangleList || batch.vertexCount < 3)
		{
			if (batch.primitiveType != RenderBatch::PrimitiveType::TriangleList)
				batch.vertexCount = 0;

			continue;
		}

		if (batch.startVertexIndex >= vertexCount || batch.vertexCount > vertexCount - batch.startVertexIndex
			|| batch.vertexCount > (std::numeric_limits<u32>::max)() / 3 + 2)
		{
			batch.vertexCount = 0;
			continue;
		}

		u32 start = batch.startVertexIndex;
		u32 sourceCount = batch.vertexCount;
		u32 newStart = (u32)outVertices.size();

		if (batch.primitiveType == RenderBatch::PrimitiveType::TriangleStrip)
		{
			for (u32 t = 0; t + 2 < sourceCount; t++)
			{
				u32 i0 = start + t;
				u32 i1 = start + t + 1;
				u32 i2 = start + t + 2;

				if (t & 1)
					std::swap(i0, i1);

				outVertices.push_back(vertices[i0]);
				outVertices.push_back(vertices[i1]);
				outVertices.push_back(vertices[i2]);
			}
		}
		else
		{
			for (u32 t = 1; t + 1 < sourceCount; t++)
			{
				outVertices.push_back(vertices[start]);
				outVertices.push_back(vertices[start + t]);
				outVertices.push_back(vertices[start + t + 1]);
			}
		}

		batch.startVertexIndex = newStart;
		batch.vertexCount = (sourceCount - 2) * 3;
		batch.primitiveType = RenderBatch::PrimitiveType::TriangleList;
	}
}

static void draw(Vertex* vertices, u32 vertexCount, struct RenderBatch* batches, u32 count)
{
	if (!dx12CommandList || !commandListRecording) return;
	if (!vertices || vertexCount == 0 || !batches || count == 0) return;

	std::vector<Vertex> expandedVertices;
	std::vector<RenderBatch> expandedBatches;
	bool expanded = false;

	preparePrimitiveBatches(vertices, vertexCount, batches, count, expandedVertices, expandedBatches, expanded);

	Vertex* uploadVertices = expanded ? expandedVertices.data() : vertices;
	u32 uploadVertexCount = expanded ? (u32)expandedVertices.size() : vertexCount;

	dx12CommandList->SetGraphicsRootSignature(rootSignature);
	dx12CommandList->SetPipelineState(pipelineState);
	dx12CommandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

	auto vb = frames[currentFrameIndex].getNextVertexBuffer();
	if (vb->count < uploadVertexCount) vb->resize(uploadVertexCount);
	if (!vb->handle) return;
	vb->updateData(uploadVertices, 0, uploadVertexCount);
	dx12CommandList->IASetVertexBuffers(0, 1, &vb->view);

	f32 m[16] = { 0 };
	m[0] = 2.0f / currentViewport.width;
	m[5] = -2.0f / currentViewport.height;
	m[10] = 1.0f;
	m[12] = -1.0f;
	m[13] = 1.0f;
	m[15] = 1.0f;
	dx12CommandList->SetGraphicsRoot32BitConstants(0, 16, m, 0);

	ID3D12DescriptorHeap* heaps[] = { srvHeap };
	dx12CommandList->SetDescriptorHeaps(1, heaps);

	// iterate batches and draw
	RenderBatch* drawBatches = expanded ? expandedBatches.data() : batches;
	u32 drawBatchCount = expanded ? (u32)expandedBatches.size() : count;

    for (u32 i = 0; i < drawBatchCount; i++) {
        auto& batch = drawBatches[i];
        if (batch.vertexCount == 0) continue;
        
        u32 texIndex = 0;
        if (batch.texture) {
            auto tex = (Dx12Texture*)batch.texture;
            texIndex = tex->srvHeapIndex;
        }
        
        D3D12_GPU_DESCRIPTOR_HANDLE gpuHandle = srvHeap->GetGPUDescriptorHandleForHeapStart();
        gpuHandle.ptr += texIndex * dx12Device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
		dx12CommandList->SetGraphicsRootDescriptorTable(1, gpuHandle);
		dx12CommandList->DrawInstanced(batch.vertexCount, 1, batch.startVertexIndex, 0);
    }
}

static void flushDX12Queue() {
    if (!dx12Device || !dx12CommandQueue) return;

    if (!globalFence) {
		dx12Device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&globalFence));
        fenceEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    }
    
    fenceValue++;
	dx12CommandQueue->Signal(globalFence, fenceValue);
    
    if (globalFence->GetCompletedValue() < fenceValue) {
        globalFence->SetEventOnCompletion(fenceValue, fenceEvent);
        WaitForSingleObject(fenceEvent, INFINITE);
    }
}

static void submitAndAdvance() {
    if (!commandListRecording) return;
	dx12CommandList->Close();
    ID3D12CommandList* ppCommandLists[] = { dx12CommandList };
	dx12CommandQueue->ExecuteCommandLists(1, ppCommandLists);
    
    if (!globalFence) {
		dx12Device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&globalFence));
        fenceEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    }

    fenceValue++;
    frames[currentFrameIndex].fenceValue = fenceValue;
	dx12CommandQueue->Signal(globalFence, fenceValue);
    
    currentFrameIndex = (currentFrameIndex + 1) % HUI_DX12_NUM_FRAMES_IN_FLIGHT;
    commandListRecording = false;
}

static void beginRecordingIfNeeded() {
    if (commandListRecording) return;
    
    if (!globalFence) {
		dx12Device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&globalFence));
        fenceEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    }

    // the command list is shared between frame slots, so wait for all submitted work
    // before resetting either it or the current frame allocator
    if (globalFence->GetCompletedValue() < fenceValue) {
        globalFence->SetEventOnCompletion(fenceValue, fenceEvent);
        WaitForSingleObject(fenceEvent, INFINITE);
    }

    releasePendingTextureReleases();

    frames[currentFrameIndex].commandAllocator->Reset();
	dx12CommandList->Reset(frames[currentFrameIndex].commandAllocator, pipelineState);
    frames[currentFrameIndex].currentVbIndex = 0;
    commandListRecording = true;
}

void dx12PreResize(ID3D12Resource** buffers, int count)
{
    if (commandListRecording) {
        submitAndAdvance();
    }
    flushDX12Queue();
    
    for (int i = 0; i < count; i++) {
        if (buffers[i]) {
            rtStateResources.erase(buffers[i]);
        }
    }
}

void dx12SetCurrentRenderTarget(SIZE_T rtvPtr, ID3D12Resource* backBuffer)
{
    if (commandListRecording) {
        submitAndAdvance();
    }

    beginRecordingIfNeeded();

    currentRtvHandle.ptr = rtvPtr;
    if (backBuffer) {
        if (rtStateResources.find(backBuffer) == rtStateResources.end()) {
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition.pResource = backBuffer;
            barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
            barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
            barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
			dx12CommandList->ResourceBarrier(1, &barrier);
            rtStateResources.insert(backBuffer);
        }
    }
    
    if (rtvPtr != 0) {
		dx12CommandList->OMSetRenderTargets(1, &currentRtvHandle, FALSE, nullptr);
    }
}

void dx12PreparePresent(ID3D12Resource* backBuffer)
{
    if (commandListRecording) {
        if (backBuffer) {
            if (rtStateResources.find(backBuffer) != rtStateResources.end()) {
                D3D12_RESOURCE_BARRIER barrier{};
                barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                barrier.Transition.pResource = backBuffer;
                barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
                barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
                barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
				dx12CommandList->ResourceBarrier(1, &barrier);
                rtStateResources.erase(backBuffer);
            }
        }
        submitAndAdvance();
    }
}

void createWindowDx12(HWND hwnd, SdlWindowProxy* proxy, const Rect& rect)
{
	if (!proxy || !dx12CommandQueue || !dx12Device)
		return;

	DXGI_SWAP_CHAIN_DESC1 sd{};
	sd.BufferCount = 2;
	sd.Width = rect.width;
	sd.Height = rect.height;
	sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
	sd.SampleDesc.Count = 1;

	IDXGIFactory4* factory = nullptr;
	IDXGISwapChain1* swapChain1 = nullptr;
	IDXGISwapChain3* swapchain = nullptr;

	if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || !factory)
	{
		printf("Dx12 createWindow: CreateDXGIFactory1 failed\n");
		return;
	}

	if (FAILED(factory->CreateSwapChainForHwnd(dx12CommandQueue, hwnd, &sd, nullptr, nullptr, &swapChain1)) || !swapChain1)
	{
		printf("Dx12 createWindow: CreateSwapChainForHwnd failed\n");
		factory->Release();
		return;
	}

	if (FAILED(swapChain1->QueryInterface(IID_PPV_ARGS(&swapchain))) || !swapchain)
	{
		printf("Dx12 createWindow: QueryInterface failed\n");
		swapChain1->Release();
		factory->Release();
		return;
	}

	proxy->dx12SwapChain = swapchain;
	swapChain1->Release();
	factory->Release();

	D3D12_DESCRIPTOR_HEAP_DESC rtvHeapDesc{};
	rtvHeapDesc.NumDescriptors = 2;
	rtvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
	rtvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
	ID3D12DescriptorHeap* rtvHeap = nullptr;

	if (FAILED(dx12Device->CreateDescriptorHeap(&rtvHeapDesc, IID_PPV_ARGS(&rtvHeap))) || !rtvHeap)
	{
		printf("Dx12 createWindow: CreateDescriptorHeap failed\n");
		swapchain->Release();
		proxy->dx12SwapChain = nullptr;
		return;
	}

	proxy->dx12RTVHeap = rtvHeap;

	SIZE_T rtvDescriptorSize = dx12Device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
	D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = rtvHeap->GetCPUDescriptorHandleForHeapStart();
	
	for (UINT n = 0; n < 2; n++) {
		ID3D12Resource* backBuffer = nullptr;
		if (FAILED(swapchain->GetBuffer(n, IID_PPV_ARGS(&backBuffer))) || !backBuffer)
			continue;
		dx12Device->CreateRenderTargetView(backBuffer, nullptr, rtvHandle);
		backBuffer->Release();
		rtvHandle.ptr += rtvDescriptorSize;
	}

	proxy->dx12CurrentBackBuffer = swapchain->GetCurrentBackBufferIndex();
}

void destroyWindowDx12(SdlWindowProxy* proxy)
{
	auto sc = (IDXGISwapChain3*)proxy->dx12SwapChain;

	if (sc)
	{
		// submit/flush pending work and forget the cached barrier state of the backbuffers
		// before the swapchain releases them
		ID3D12Resource* buffers[2] = { nullptr, nullptr };
		sc->GetBuffer(0, IID_PPV_ARGS(&buffers[0]));
		sc->GetBuffer(1, IID_PPV_ARGS(&buffers[1]));
		dx12PreResize(buffers, 2);

		if (buffers[0]) buffers[0]->Release();
		if (buffers[1]) buffers[1]->Release();

		sc->Release();
		proxy->dx12SwapChain = nullptr;
	}

	if (proxy->dx12RTVHeap)
	{
		((ID3D12DescriptorHeap*)proxy->dx12RTVHeap)->Release();
		proxy->dx12RTVHeap = nullptr;
	}

	proxy->dx12RTV = nullptr;
	proxy->dx12CurrentBackBuffer = 0;

	// if this window was bound, nothing may keep pointing at its freed heap
	currentRtvHandle = {};
}

void setCurrentWindowDx12(SdlWindowProxy* proxy)
{
	if (proxy && proxy->dx12RTVHeap && proxy->dx12SwapChain && dx12Device)
	{
		auto sc = (IDXGISwapChain3*)proxy->dx12SwapChain;
		proxy->dx12CurrentBackBuffer = sc->GetCurrentBackBufferIndex();

		auto heap = (ID3D12DescriptorHeap*)proxy->dx12RTVHeap;
		SIZE_T size = dx12Device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
		D3D12_CPU_DESCRIPTOR_HANDLE handle = heap->GetCPUDescriptorHandleForHeapStart();
	
		handle.ptr += size * proxy->dx12CurrentBackBuffer;

		ID3D12Resource* backBuffer = nullptr;
		
		sc->GetBuffer(proxy->dx12CurrentBackBuffer, IID_PPV_ARGS(&backBuffer));
		dx12SetCurrentRenderTarget(handle.ptr, backBuffer);

		if (backBuffer) backBuffer->Release();
	}
	else
	{
		currentRtvHandle = {};

		if (dx12CommandList && commandListRecording)
			dx12CommandList->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
	}
}

void resizeSwapchainForSdlWindowDx12(SdlWindowProxy* proxy)
{
	if (!proxy || !proxy->dx12SwapChain || !proxy->dx12RTVHeap || !dx12Device)
		return;

	auto sc = (IDXGISwapChain3*)proxy->dx12SwapChain;

	ID3D12Resource* b1 = nullptr;
	ID3D12Resource* b2 = nullptr;
	sc->GetBuffer(0, IID_PPV_ARGS(&b1));
	sc->GetBuffer(1, IID_PPV_ARGS(&b2));

	extern void dx12PreResize(ID3D12Resource * *buffers, int count);
	ID3D12Resource* buffers[2] = { b1, b2 };
	dx12PreResize(buffers, 2);

	if (b1) b1->Release();
	if (b2) b2->Release();

	if (FAILED(sc->ResizeBuffers(0, 0, 0, DXGI_FORMAT_UNKNOWN, 0)))
	{
		printf("Dx12 resizeSwapchain: ResizeBuffers failed\n");
		return;
	}

	auto rtvHeap = (ID3D12DescriptorHeap*)proxy->dx12RTVHeap;
	SIZE_T rtvDescriptorSize = dx12Device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
	D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = rtvHeap->GetCPUDescriptorHandleForHeapStart();
	for (UINT n = 0; n < 2; n++) {
		ID3D12Resource* backBuffer = nullptr;
		if (FAILED(sc->GetBuffer(n, IID_PPV_ARGS(&backBuffer))) || !backBuffer)
			continue;
		dx12Device->CreateRenderTargetView(backBuffer, nullptr, rtvHandle);
		backBuffer->Release();
		rtvHandle.ptr += rtvDescriptorSize;
	}

	proxy->dx12CurrentBackBuffer = sc->GetCurrentBackBufferIndex();
}

bool initDx12(Services& services)
{
	printf("Initializing HorusUI Direct3D 12 provider...\n");

	if (!dx12Device)
	{
#if defined(_DEBUG)
		ID3D12Debug* debugController;
		if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debugController)))) {
			debugController->EnableDebugLayer();
			debugController->Release();
		}
#endif
		IDXGIFactory4* factory = nullptr;

		if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || !factory)
		{
			printf("Direct3D 12: CreateDXGIFactory1 failed!\n");
			return false;
		}

		IDXGIAdapter1* adapter = nullptr;

		for (UINT i = 0;; ++i) {
			if (FAILED(factory->EnumAdapters1(i, &adapter)) || !adapter) {
				adapter = nullptr;
				break;
			}
			DXGI_ADAPTER_DESC1 desc;
			adapter->GetDesc1(&desc);
			if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) {
				adapter->Release();
				adapter = nullptr;
				continue;
			}
			if (SUCCEEDED(D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dx12Device)))) break;
			adapter->Release(); adapter = nullptr;
		}
		if (dx12Device) {
			D3D12_COMMAND_QUEUE_DESC queueDesc{};
			queueDesc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
			queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;

			if (FAILED(dx12Device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&dx12CommandQueue))) || !dx12CommandQueue
				|| FAILED(dx12Device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&dx12CommandAllocator))) || !dx12CommandAllocator
				|| FAILED(dx12Device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, dx12CommandAllocator, nullptr, IID_PPV_ARGS(&dx12CommandList))) || !dx12CommandList)
			{
				printf("Direct3D 12 command object creation failed!\n");
				if (dx12CommandList) { dx12CommandList->Release(); dx12CommandList = nullptr; }
				if (dx12CommandAllocator) { dx12CommandAllocator->Release(); dx12CommandAllocator = nullptr; }
				if (dx12CommandQueue) { dx12CommandQueue->Release(); dx12CommandQueue = nullptr; }
				dx12Device->Release();
				dx12Device = nullptr;
			}
			else
			{
				dx12CommandList->Close();

				for (int i = 0; i < HUI_DX12_NUM_FRAMES_IN_FLIGHT; ++i) {
					if (FAILED(dx12Device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&frames[i].commandAllocator))) || !frames[i].commandAllocator)
					{
						printf("Direct3D 12 frame allocator creation failed!\n");
						for (int j = 0; j < HUI_DX12_NUM_FRAMES_IN_FLIGHT; ++j)
							frames[j].destroy();
						dx12CommandList->Release(); dx12CommandList = nullptr;
						dx12CommandAllocator->Release(); dx12CommandAllocator = nullptr;
						dx12CommandQueue->Release(); dx12CommandQueue = nullptr;
						dx12Device->Release();
						dx12Device = nullptr;
						break;
					}
					frames[i].fenceValue = 0;
				}
				currentFrameIndex = 0;
			}
		}
		if (adapter) adapter->Release();
		if (factory) factory->Release();
	}

	if (!dx12Device)
	{
		printf("Direct3D 12 device creation failed!\n");
		return false;
	}

	D3D12_DESCRIPTOR_HEAP_DESC srvHeapDesc{};
	srvHeapDesc.NumDescriptors = maxSrvDescriptors;
	srvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
	srvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;

	if (FAILED(dx12Device->CreateDescriptorHeap(&srvHeapDesc, IID_PPV_ARGS(&srvHeap))) || !srvHeap)
	{
		printf("Direct3D 12 SRV heap creation failed!\n");
		shutdownDx12(services);
		return false;
	}

	if (FAILED(dx12Device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&uploadAllocator))) || !uploadAllocator
		|| FAILED(dx12Device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, uploadAllocator, nullptr, IID_PPV_ARGS(&uploadCmdList))) || !uploadCmdList)
	{
		printf("Direct3D 12 upload command objects creation failed!\n");
		shutdownDx12(services);
		return false;
	}

	uploadCmdList->Close();

	// create a 1x1 white default texture, it always owns SRV slot 0
	// (used when no texture is bound during draw) and must stay alive until shutdown
	freeSrvHeapIndices.clear();
	srvHeapIndexCount = 0;
	dx12WhiteTexture = new Dx12Texture(1, 1);

	Rgba32 white = 0xFFFFFFFF;
	dx12WhiteTexture->updateData(&white);


	D3D12_DESCRIPTOR_RANGE range{};
	range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	range.NumDescriptors = 1;
	range.BaseShaderRegister = 0;
	range.RegisterSpace = 0;
	range.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

	D3D12_ROOT_PARAMETER rootParameters[2]{};
	// parameter 0: root constants for MVP
	rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	rootParameters[0].Constants.ShaderRegister = 0;
	rootParameters[0].Constants.RegisterSpace = 0;
	rootParameters[0].Constants.Num32BitValues = 16;
	rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;

	// parameter 1: descriptor table for Texture SRV
	rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	rootParameters[1].DescriptorTable.NumDescriptorRanges = 1;
	rootParameters[1].DescriptorTable.pDescriptorRanges = &range;
	rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	D3D12_STATIC_SAMPLER_DESC sampler{};
	sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
	sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	sampler.MipLODBias = 0;
	sampler.MaxAnisotropy = 0;
	sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
	sampler.BorderColor = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
	sampler.MinLOD = 0.0f;
	sampler.MaxLOD = D3D12_FLOAT32_MAX;
	sampler.ShaderRegister = 0;
	sampler.RegisterSpace = 0;
	sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	D3D12_ROOT_SIGNATURE_DESC rootSignatureDesc{};
	rootSignatureDesc.NumParameters = 2;
	rootSignatureDesc.pParameters = rootParameters;
	rootSignatureDesc.NumStaticSamplers = 1;
	rootSignatureDesc.pStaticSamplers = &sampler;
	rootSignatureDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

	ID3DBlob* signature = nullptr;
	ID3DBlob* error = nullptr;
	if (FAILED(D3D12SerializeRootSignature(&rootSignatureDesc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &error)) || !signature) {
		if (error) { printf("Root Signature Error: %s\n", (char*)error->GetBufferPointer()); error->Release(); }
		shutdownDx12(services);
		return false;
	}
	HRESULT rootSignatureResult = dx12Device->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(), IID_PPV_ARGS(&rootSignature));
	signature->Release();
	if (FAILED(rootSignatureResult) || !rootSignature) {
		printf("Direct3D 12 root signature creation failed!\n");
		shutdownDx12(services);
		return false;
	}

	const char* shaderSource = R"(
cbuffer constants : register(b0) {
    matrix mvp;
};
struct VS_INPUT {
    float2 pos : POSITION;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
};
struct PS_INPUT {
    float4 pos : SV_POSITION;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
};
PS_INPUT VSMain(VS_INPUT input) {
    PS_INPUT output;
    output.pos = mul(mvp, float4(input.pos, 0.0f, 1.0f));
    output.uv  = input.uv;
    output.color = input.color;
    return output;
}
Texture2D tex : register(t0);
SamplerState smp : register(s0);
float4 PSMain(PS_INPUT input) : SV_TARGET {
    return input.color * tex.Sample(smp, input.uv);
}
)";

	ID3DBlob* vsBlob = nullptr;
	ID3DBlob* psBlob = nullptr;
	HRESULT vsResult = D3DCompile(shaderSource, strlen(shaderSource), nullptr, nullptr, nullptr, "VSMain", "vs_5_0", 0, 0, &vsBlob, &error);
	if (FAILED(vsResult) || !vsBlob) {
		if (error) { printf("VS Compile Error: %s\n", (char*)error->GetBufferPointer()); error->Release(); error = nullptr; }
		printf("Direct3D 12 vertex shader compilation failed!\n");
		shutdownDx12(services);
		return false;
	}
	if (error) { printf("VS Compile Error: %s\n", (char*)error->GetBufferPointer()); error->Release(); error = nullptr; }
	HRESULT psResult = D3DCompile(shaderSource, strlen(shaderSource), nullptr, nullptr, nullptr, "PSMain", "ps_5_0", 0, 0, &psBlob, &error);
	if (FAILED(psResult) || !psBlob) {
		if (error) { printf("PS Compile Error: %s\n", (char*)error->GetBufferPointer()); error->Release(); error = nullptr; }
		printf("Direct3D 12 pixel shader compilation failed!\n");
		vsBlob->Release();
		shutdownDx12(services);
		return false;
	}
	if (error) { printf("PS Compile Error: %s\n", (char*)error->GetBufferPointer()); error->Release(); error = nullptr; }

	D3D12_INPUT_ELEMENT_DESC inputLayout[] = {
		{ "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 8, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM,  0, 16, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }
	};

	D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc{};
	psoDesc.InputLayout = { inputLayout, 3 };
	psoDesc.pRootSignature = rootSignature;
	psoDesc.VS = { vsBlob->GetBufferPointer(), vsBlob->GetBufferSize() };
	psoDesc.PS = { psBlob->GetBufferPointer(), psBlob->GetBufferSize() };
	
	psoDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
	psoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
	psoDesc.RasterizerState.FrontCounterClockwise = FALSE;
	psoDesc.RasterizerState.DepthBias = D3D12_DEFAULT_DEPTH_BIAS;
	psoDesc.RasterizerState.DepthBiasClamp = D3D12_DEFAULT_DEPTH_BIAS_CLAMP;
	psoDesc.RasterizerState.SlopeScaledDepthBias = D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS;
	psoDesc.RasterizerState.DepthClipEnable = TRUE;
	psoDesc.RasterizerState.MultisampleEnable = FALSE;
	psoDesc.RasterizerState.AntialiasedLineEnable = FALSE;
	psoDesc.RasterizerState.ForcedSampleCount = 0;
	psoDesc.RasterizerState.ConservativeRaster = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;
	
	psoDesc.BlendState.AlphaToCoverageEnable = FALSE;
	psoDesc.BlendState.IndependentBlendEnable = FALSE;
	for (UINT i = 0; i < D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i) {
		psoDesc.BlendState.RenderTarget[i].BlendEnable = FALSE;
		psoDesc.BlendState.RenderTarget[i].LogicOpEnable = FALSE;
		psoDesc.BlendState.RenderTarget[i].SrcBlend = D3D12_BLEND_ONE;
		psoDesc.BlendState.RenderTarget[i].DestBlend = D3D12_BLEND_ZERO;
		psoDesc.BlendState.RenderTarget[i].BlendOp = D3D12_BLEND_OP_ADD;
		psoDesc.BlendState.RenderTarget[i].SrcBlendAlpha = D3D12_BLEND_ONE;
		psoDesc.BlendState.RenderTarget[i].DestBlendAlpha = D3D12_BLEND_ZERO;
		psoDesc.BlendState.RenderTarget[i].BlendOpAlpha = D3D12_BLEND_OP_ADD;
		psoDesc.BlendState.RenderTarget[i].LogicOp = D3D12_LOGIC_OP_NOOP;
		psoDesc.BlendState.RenderTarget[i].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	}

	psoDesc.BlendState.RenderTarget[0].BlendEnable = TRUE;
	psoDesc.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_SRC_ALPHA;
	psoDesc.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
	psoDesc.BlendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
	psoDesc.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
	psoDesc.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
	psoDesc.BlendState.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;

	psoDesc.DepthStencilState.DepthEnable = FALSE;
	psoDesc.DepthStencilState.StencilEnable = FALSE;
	psoDesc.SampleMask = UINT_MAX;
	psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	psoDesc.NumRenderTargets = 1;
	psoDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
	psoDesc.SampleDesc.Count = 1;

	HRESULT psoResult = dx12Device->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&pipelineState));
	vsBlob->Release();
	psBlob->Release();
	if (FAILED(psoResult) || !pipelineState) {
		printf("Direct3D 12 pipeline state creation failed!\n");
		shutdownDx12(services);
		return false;
	}

	services.setViewport = setViewport;
	services.clearBackbuffer = clearBackbuffer;
	services.draw = draw;
	services.getGfxApiName = []() -> const char* { return "Direct3D 12"; };

	printf("Direct3D 12 backend initialized successfully.\n");
	return true;
}

void shutdownDx12(Services& services)
{
    flushDX12Queue();
    releasePendingTextureReleases();

	if (dx12WhiteTexture) { delete dx12WhiteTexture; dx12WhiteTexture = nullptr; }

    for (int i = 0; i < HUI_DX12_NUM_FRAMES_IN_FLIGHT; ++i) {
        frames[i].destroy();
        frames[i].fenceValue = 0;
    }

	if (rootSignature) { rootSignature->Release(); rootSignature = nullptr; }
	if (pipelineState) { pipelineState->Release(); pipelineState = nullptr; }

	if (globalFence) { globalFence->Release(); globalFence = nullptr; }
	if (fenceEvent) { CloseHandle(fenceEvent); fenceEvent = nullptr; }

	if (srvHeap) { srvHeap->Release(); srvHeap = nullptr; }
	if (uploadCmdList) { uploadCmdList->Release(); uploadCmdList = nullptr; }
	if (uploadAllocator) { uploadAllocator->Release(); uploadAllocator = nullptr; }

	if (dx12CommandList)
	{
		dx12CommandList->Release();
		dx12CommandList = nullptr;
	}

	if (dx12CommandAllocator)
	{
		dx12CommandAllocator->Release();
		dx12CommandAllocator = nullptr;
	}

	if (dx12CommandQueue)
	{
		dx12CommandQueue->Release();
		dx12CommandQueue = nullptr;
	}

	if (dx12Device)
	{
		dx12Device->Release();
		dx12Device = nullptr;
	}

	pendingUploadFenceValue = 0;
	fenceValue = 0;
	commandListRecording = false;
	currentFrameIndex = 0;
	currentRtvHandle = {};
	rtStateResources.clear();

	services.setViewport = nullptr;
	services.clearBackbuffer = nullptr;
	services.draw = nullptr;
	services.getGfxApiName = nullptr;
}

}
#endif // _WINDOWS
