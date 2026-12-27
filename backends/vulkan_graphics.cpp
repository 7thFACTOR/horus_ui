#include "vulkan_graphics.h"
#include <vulkan/vulkan.h>
#include <iostream>
#include <stdexcept>
#include <string.h>
#include <cmath>
#include <limits>
#include <SDL3/SDL_vulkan.h>
#include <vector>
#include <map>
#include <fstream>
#include <array>
#include <cstdint>
#include <cstddef>
#include <algorithm>
#include <utility>

namespace hui
{

#define HUI_VK_MAX_FRAMES_IN_FLIGHT 2


// -------------------------------------------------------------------------
// swapchain & pipeline per-window
// -------------------------------------------------------------------------
struct SwapchainContext
{
	VkSurfaceKHR surface = VK_NULL_HANDLE;
	VkSwapchainKHR swapchain = VK_NULL_HANDLE;
	std::vector<VkImage> images;
	std::vector<VkImageView> imageViews;
	std::vector<VkFramebuffer> framebuffers;
	VkRenderPass renderPass = VK_NULL_HANDLE;
	VkExtent2D extent = { 0, 0 };
	VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;
	VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
	VkPipeline pipeline = VK_NULL_HANDLE;
	VkDescriptorSetLayout descriptorSetLayout = VK_NULL_HANDLE;
	VkDescriptorPool descriptorPools[HUI_VK_MAX_FRAMES_IN_FLIGHT] = {};
	u32 descriptorPoolCapacities[HUI_VK_MAX_FRAMES_IN_FLIGHT] = {};
	VkSampler sampler = VK_NULL_HANDLE;
	// per-frame and per-image synchronization
	std::vector<VkSemaphore> imageAvailableSemaphores;     // per-image (acquire)
	std::vector<VkSemaphore> renderFinishedSemaphores;     // per-image (signal + present wait)
	std::vector<VkSemaphore> retiredAcquireSemaphores;     // acquire semaphores replaced after failed submits
	VkFence inFlightFences[HUI_VK_MAX_FRAMES_IN_FLIGHT] = {};          // per-frame in-flight fence
	std::vector<VkFence> imagesInFlight;                   // per-image fence tracking (stores fence used when that image was submitted)
	uint32_t currentFrame = 0;
	uint32_t acquireSemIndex = 0;
	VkCommandBuffer commandBuffers[HUI_VK_MAX_FRAMES_IN_FLIGHT] = {};
	u32 commandBufferCount = 0;
	VkBuffer vertexBuffers[HUI_VK_MAX_FRAMES_IN_FLIGHT] = {};
	VkDeviceMemory vertexBufferMemories[HUI_VK_MAX_FRAMES_IN_FLIGHT] = {};
	u32 vertexBufferCounts[HUI_VK_MAX_FRAMES_IN_FLIGHT] = {};
	bool vSync = true;
};

// format-dependent objects shared by every swapchain using the same format.
// recreating these (especially the graphics pipeline) on every resize is very expensive
struct SharedSwapchainResources
{
	VkRenderPass renderPass = VK_NULL_HANDLE;
	VkDescriptorSetLayout descriptorSetLayout = VK_NULL_HANDLE;
	VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
	VkPipeline pipeline = VK_NULL_HANDLE;
	VkSampler sampler = VK_NULL_HANDLE;
};

// --- global Vulkan State ---
static VkInstance instance = VK_NULL_HANDLE;
static VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
static VkDevice device = VK_NULL_HANDLE;
static VkQueue graphicsQueue = VK_NULL_HANDLE;
static VkCommandPool commandPool = VK_NULL_HANDLE;
static VkDebugUtilsMessengerEXT debugMessenger = VK_NULL_HANDLE;
static u32 graphicsQueueFamilyIndex = 0;

static Rect currentViewport;
static Color clearColor = Color::black;
static void* g_currentWindow = nullptr;
static std::map<void*, SwapchainContext> g_swapchains; // keyed by SDL_Window*
static std::map<VkFormat, SharedSwapchainResources> g_sharedResources;
static VulkanTexture* g_defaultWhiteTexture = nullptr;
static bool g_defaultWhiteTextureOwned = false;
// pending deferred destroys to avoid racing the OS/driver
static std::vector<void*> g_pendingSwapchainDestroys;

// small utility
static bool checkErrorVK(VkResult result, const char* where)
{
	if (result != VK_SUCCESS)
	{
		printf("[%s] Vulkan Error: %d\n", where, result);
		return false;
	}

	return true;
}

// forward-declare debug utils helper
static VkResult createDebugUtilsMessengerEXT(VkInstance inst, const VkDebugUtilsMessengerCreateInfoEXT* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDebugUtilsMessengerEXT* pMessenger)
{
	auto func = (PFN_vkCreateDebugUtilsMessengerEXT)vkGetInstanceProcAddr(inst, "vkCreateDebugUtilsMessengerEXT");
	if (func != nullptr) {
		return func(inst, pCreateInfo, pAllocator, pMessenger);
	}
	return VK_ERROR_EXTENSION_NOT_PRESENT;
}

static void destroyDebugUtilsMessengerEXT(VkInstance inst, VkDebugUtilsMessengerEXT messenger, const VkAllocationCallbacks* pAllocator)
{
    auto func = (PFN_vkDestroyDebugUtilsMessengerEXT)vkGetInstanceProcAddr(inst, "vkDestroyDebugUtilsMessengerEXT");
    if (func != nullptr) {
        func(inst, messenger, pAllocator);
    }
}

static VKAPI_ATTR VkBool32 VKAPI_CALL debugCallback(
	VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity,
	VkDebugUtilsMessageTypeFlagsEXT messageType,
	const VkDebugUtilsMessengerCallbackDataEXT* pCallbackData,
	void* pUserData)
{
	(void)messageSeverity;
	(void)messageType;
	(void)pUserData;
	fprintf(stderr, "VULKAN_VALIDATION: %s\n", pCallbackData->pMessage);
	return VK_FALSE;
}

// find memory type
uint32_t findMemoryType(uint32_t typeFilter, VkMemoryPropertyFlags properties)
{
	VkPhysicalDeviceMemoryProperties memProperties;
	vkGetPhysicalDeviceMemoryProperties(physicalDevice, &memProperties);

	for (uint32_t i = 0; i < memProperties.memoryTypeCount; i++)
	{
		if ((typeFilter & (1 << i)) && (memProperties.memoryTypes[i].propertyFlags & properties) == properties)
		{
			return i;
		}
	}
	throw std::runtime_error("Failed to find suitable memory type!");
}

// one-time command helpers
static VkCommandBuffer beginSingleTimeCommands()
{
	if (!device || commandPool == VK_NULL_HANDLE) return VK_NULL_HANDLE;

	VkCommandBufferAllocateInfo allocInfo{};
	allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
	allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	allocInfo.commandPool = commandPool;
	allocInfo.commandBufferCount = 1;

	VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
	if (vkAllocateCommandBuffers(device, &allocInfo, &commandBuffer) != VK_SUCCESS || commandBuffer == VK_NULL_HANDLE)
		return VK_NULL_HANDLE;

	VkCommandBufferBeginInfo beginInfo{};
	beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

	if (vkBeginCommandBuffer(commandBuffer, &beginInfo) != VK_SUCCESS)
	{
		vkFreeCommandBuffers(device, commandPool, 1, &commandBuffer);
		return VK_NULL_HANDLE;
	}

	return commandBuffer;
}

static void endSingleTimeCommands(VkCommandBuffer commandBuffer)
{
	if (!device || commandBuffer == VK_NULL_HANDLE) return;

	vkEndCommandBuffer(commandBuffer);

	VkSubmitInfo submitInfo{};
	submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	submitInfo.commandBufferCount = 1;
	submitInfo.pCommandBuffers = &commandBuffer;

	vkQueueSubmit(graphicsQueue, 1, &submitInfo, VK_NULL_HANDLE);
	vkQueueWaitIdle(graphicsQueue);

	vkFreeCommandBuffers(device, commandPool, 1, &commandBuffer);
}

// buffer creation helper
static void createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags properties, VkBuffer& buffer, VkDeviceMemory& bufferMemory)
{
	if (!device) return;

	VkBufferCreateInfo bufferInfo{};
	bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	bufferInfo.size = size;
	bufferInfo.usage = usage;
	bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

	if (!checkErrorVK(vkCreateBuffer(device, &bufferInfo, nullptr, &buffer), "createBuffer vkCreateBuffer"))
	{
		buffer = VK_NULL_HANDLE;
		return;
	}

	VkMemoryRequirements memRequirements{};
	vkGetBufferMemoryRequirements(device, buffer, &memRequirements);

	VkMemoryAllocateInfo allocInfo{};
	allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	allocInfo.allocationSize = memRequirements.size;
	allocInfo.memoryTypeIndex = findMemoryType(memRequirements.memoryTypeBits, properties);

	if (!checkErrorVK(vkAllocateMemory(device, &allocInfo, nullptr, &bufferMemory), "createBuffer vkAllocateMemory"))
	{
		bufferMemory = VK_NULL_HANDLE;
		vkDestroyBuffer(device, buffer, nullptr);
		buffer = VK_NULL_HANDLE;
		return;
	}

	if (!checkErrorVK(vkBindBufferMemory(device, buffer, bufferMemory, 0), "createBuffer vkBindBufferMemory"))
	{
		vkDestroyBuffer(device, buffer, nullptr);
		vkFreeMemory(device, bufferMemory, nullptr);
		buffer = VK_NULL_HANDLE;
		bufferMemory = VK_NULL_HANDLE;
		return;
	}
}

// image utilities
static void transitionImageLayout(VkImage image, VkFormat format, VkImageLayout oldLayout, VkImageLayout newLayout)
{
	VkCommandBuffer cmd = beginSingleTimeCommands();
	if (cmd == VK_NULL_HANDLE) return;

	VkImageMemoryBarrier barrier{};
	barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
	barrier.oldLayout = oldLayout;
	barrier.newLayout = newLayout;
	barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.image = image;
	barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	barrier.subresourceRange.baseMipLevel = 0;
	barrier.subresourceRange.levelCount = 1;
	barrier.subresourceRange.baseArrayLayer = 0;
	barrier.subresourceRange.layerCount = 1;

	VkPipelineStageFlags sourceStage;
	VkPipelineStageFlags destinationStage;

	if (oldLayout == VK_IMAGE_LAYOUT_UNDEFINED && newLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL)
	{
		barrier.srcAccessMask = 0;
		barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;

		sourceStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
		destinationStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
	}
	else if (oldLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL && newLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
	{
		barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
		barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;

		sourceStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
		destinationStage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
	}
	else if (oldLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL && newLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL)
	{
		barrier.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
		barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;

		sourceStage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
		destinationStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
	}
	else
	{
		barrier.srcAccessMask = 0;
		barrier.dstAccessMask = 0;
		sourceStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
		destinationStage = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
	}

	vkCmdPipelineBarrier(
		cmd,
		sourceStage, destinationStage,
		0,
		0, nullptr,
		0, nullptr,
		1, &barrier
	);

	endSingleTimeCommands(cmd);
}

static void copyBufferToImage(VkBuffer buffer, VkImage image, uint32_t width, uint32_t height, VkDeviceSize bufferOffset = 0, uint32_t bufferRowLength = 0, uint32_t bufferImageHeight = 0, int32_t imageOffsetX = 0, int32_t imageOffsetY = 0)
{
	VkCommandBuffer cmd = beginSingleTimeCommands();
	if (cmd == VK_NULL_HANDLE) return;

	VkBufferImageCopy region{};
	region.bufferOffset = bufferOffset;
	region.bufferRowLength = bufferRowLength;
	region.bufferImageHeight = bufferImageHeight;

	region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	region.imageSubresource.mipLevel = 0;
	region.imageSubresource.baseArrayLayer = 0;
	region.imageSubresource.layerCount = 1;

	region.imageOffset = { imageOffsetX, imageOffsetY, 0 };
	region.imageExtent = { width, height, 1 };

	vkCmdCopyBufferToImage(
		cmd,
		buffer,
		image,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		1,
		&region
	);

	endSingleTimeCommands(cmd);
}

// --- vulkanTexture implementation ---
VulkanTexture::VulkanTexture(u32 newWidth, u32 newHeight, Rgba32* pixels) { resize(newWidth,newHeight); updateData(pixels); }
VulkanTexture::VulkanTexture(u32 newWidth, u32 newHeight) { resize(newWidth,newHeight); }
VulkanTexture::~VulkanTexture() { destroy(); }

void VulkanTexture::resize(u32 newWidth, u32 newHeight)
{
	if (!device) return;
	destroy();
	width = newWidth;
	height = newHeight;

	VkImageCreateInfo imageInfo{};
	imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
	imageInfo.imageType = VK_IMAGE_TYPE_2D;
	imageInfo.extent.width = width;
	imageInfo.extent.height = height;
	imageInfo.extent.depth = 1;
	imageInfo.mipLevels = 1;
	imageInfo.arrayLayers = 1;
	imageInfo.format = VK_FORMAT_R8G8B8A8_UNORM;
	imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
	imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	imageInfo.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
	imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;

	if (!checkErrorVK(vkCreateImage(device, &imageInfo, nullptr, &handle), "VulkanTexture::resize vkCreateImage"))
	{
		destroy();
		return;
	}

	VkMemoryRequirements memRequirements{};
	vkGetImageMemoryRequirements(device, handle, &memRequirements);
	VkMemoryAllocateInfo allocInfo{};
	allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	allocInfo.allocationSize = memRequirements.size;
	allocInfo.memoryTypeIndex = findMemoryType(memRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);

	if (!checkErrorVK(vkAllocateMemory(device, &allocInfo, nullptr, &memory), "VulkanTexture::resize vkAllocateMemory"))
	{
		destroy();
		return;
	}

	if (!checkErrorVK(vkBindImageMemory(device, handle, memory, 0), "VulkanTexture::resize vkBindImageMemory"))
	{
		destroy();
		return;
	}

	VkImageViewCreateInfo viewInfo{};
	viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
	viewInfo.image = handle;
	viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
	viewInfo.format = VK_FORMAT_R8G8B8A8_UNORM;
	viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	viewInfo.subresourceRange.baseMipLevel = 0;
	viewInfo.subresourceRange.levelCount = 1;
	viewInfo.subresourceRange.baseArrayLayer = 0;
	viewInfo.subresourceRange.layerCount = 1;

	if (!checkErrorVK(vkCreateImageView(device, &viewInfo, nullptr, &view), "VulkanTexture::resize vkCreateImageView"))
	{
		destroy();
		return;
	}
}

void VulkanTexture::updateData(Rgba32* pixels)
{
	if (!device || !handle || !view || !pixels || width == 0 || height == 0) return;

	VkDeviceSize imageSize = (VkDeviceSize)width * (VkDeviceSize)height * sizeof(Rgba32);

	VkBuffer stagingBuffer = VK_NULL_HANDLE;
	VkDeviceMemory stagingBufferMemory = VK_NULL_HANDLE;
	createBuffer(imageSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, stagingBuffer, stagingBufferMemory);

	if (stagingBuffer == VK_NULL_HANDLE || stagingBufferMemory == VK_NULL_HANDLE)
		return;

	void* data = nullptr;

	if (vkMapMemory(device, stagingBufferMemory, 0, imageSize, 0, &data) != VK_SUCCESS || !data)
	{
		vkDestroyBuffer(device, stagingBuffer, nullptr);
		vkFreeMemory(device, stagingBufferMemory, nullptr);
		return;
	}

	memcpy(data, pixels, (size_t)imageSize);
	vkUnmapMemory(device, stagingBufferMemory);

	transitionImageLayout(handle, VK_FORMAT_R8G8B8A8_UNORM, layout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
	copyBufferToImage(stagingBuffer, handle, width, height);
	transitionImageLayout(handle, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

	if (stagingBuffer != VK_NULL_HANDLE) vkDestroyBuffer(device, stagingBuffer, nullptr);
	if (stagingBufferMemory != VK_NULL_HANDLE) vkFreeMemory(device, stagingBufferMemory, nullptr);
}

void VulkanTexture::updateRectData(const Rect& rect, Rgba32* pixels)
{
	if (!device || !handle || !view || !pixels || width == 0 || height == 0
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

	if (w == 0 || h == 0)
		return;

	const size_t srcStride = (size_t)rect.width * sizeof(Rgba32);
	const size_t rowSize = (size_t)w * sizeof(Rgba32);
	VkDeviceSize regionSize = (VkDeviceSize)rowSize * (VkDeviceSize)h;

	VkBuffer stagingBuffer = VK_NULL_HANDLE;
	VkDeviceMemory stagingBufferMemory = VK_NULL_HANDLE;
	createBuffer(regionSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, stagingBuffer, stagingBufferMemory);

	if (stagingBuffer == VK_NULL_HANDLE || stagingBufferMemory == VK_NULL_HANDLE)
		return;

	void* data = nullptr;

	if (vkMapMemory(device, stagingBufferMemory, 0, regionSize, 0, &data) != VK_SUCCESS || !data)
	{
		vkDestroyBuffer(device, stagingBuffer, nullptr);
		vkFreeMemory(device, stagingBufferMemory, nullptr);
		return;
	}

	u8* dst = (u8*)data;
	const u8* src = (const u8*)pixels;

	for (u32 row = 0; row < h; ++row)
	{
		memcpy(dst, src, rowSize);
		dst += rowSize;
		src += srcStride;
	}

	vkUnmapMemory(device, stagingBufferMemory);

	transitionImageLayout(handle, VK_FORMAT_R8G8B8A8_UNORM, layout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);

	copyBufferToImage(stagingBuffer, handle, w, h, 0, 0, 0, (int32_t)x, (int32_t)y);

	transitionImageLayout(handle, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
	layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

	if (stagingBuffer != VK_NULL_HANDLE) vkDestroyBuffer(device, stagingBuffer, nullptr);
	if (stagingBufferMemory != VK_NULL_HANDLE) vkFreeMemory(device, stagingBufferMemory, nullptr);
}

void VulkanTexture::destroy()
{
	if (!device) return;

	if ((view != VK_NULL_HANDLE || handle != VK_NULL_HANDLE || memory != VK_NULL_HANDLE)
		&& graphicsQueue != VK_NULL_HANDLE)
		vkQueueWaitIdle(graphicsQueue);

	if (view != VK_NULL_HANDLE)
	{
		vkDestroyImageView(device, view, nullptr);
		view = VK_NULL_HANDLE;
	}
	if (handle != VK_NULL_HANDLE)
	{
		vkDestroyImage(device, handle, nullptr);
		handle = VK_NULL_HANDLE;
	}
	if (memory != VK_NULL_HANDLE)
	{
		vkFreeMemory(device, memory, nullptr);
		memory = VK_NULL_HANDLE;
	}
	width = height = 0;
	layout = VK_IMAGE_LAYOUT_UNDEFINED;
}

// vulkanVertexBuffer
VulkanVertexBuffer::VulkanVertexBuffer() {}
VulkanVertexBuffer::VulkanVertexBuffer(u32 count, Vertex* vertices) { create(count); updateData(vertices,0,count); }
VulkanVertexBuffer::~VulkanVertexBuffer() { destroy(); }
void VulkanVertexBuffer::create(u32 count) { destroy(); resize(count); }
void VulkanVertexBuffer::resize(u32 count)
{
	if (!device) return;
	if (count == 0) return;
	destroy();
	VkDeviceSize bufferSize = sizeof(Vertex) * count;
	VkBufferCreateInfo bufferInfo{};
	bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	bufferInfo.size = bufferSize;
	bufferInfo.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
	bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	if (!checkErrorVK(vkCreateBuffer(device, &bufferInfo, nullptr, &handle), "VulkanVertexBuffer::resize vkCreateBuffer"))
	{
		handle = VK_NULL_HANDLE;
		return;
	}

	VkMemoryRequirements memRequirements{};
	vkGetBufferMemoryRequirements(device, handle, &memRequirements);
	VkMemoryAllocateInfo allocInfo{};
	allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	allocInfo.allocationSize = memRequirements.size;
	allocInfo.memoryTypeIndex = findMemoryType(memRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);

	if (!checkErrorVK(vkAllocateMemory(device, &allocInfo, nullptr, &memory), "VulkanVertexBuffer::resize vkAllocateMemory"))
	{
		memory = VK_NULL_HANDLE;
		vkDestroyBuffer(device, handle, nullptr);
		handle = VK_NULL_HANDLE;
		return;
	}

	if (!checkErrorVK(vkBindBufferMemory(device, handle, memory, 0), "VulkanVertexBuffer::resize vkBindBufferMemory"))
	{
		vkDestroyBuffer(device, handle, nullptr);
		vkFreeMemory(device, memory, nullptr);
		handle = VK_NULL_HANDLE;
		memory = VK_NULL_HANDLE;
		return;
	}

	this->count = count;
}
void VulkanVertexBuffer::updateData(Vertex* vertices, u32 startVertexIndex, u32 count)
{
	if (!device || !handle || !memory || !vertices || count == 0) return;
	if (startVertexIndex >= this->count || count > this->count - startVertexIndex) return;

	VkDeviceSize bufferSize = sizeof(Vertex) * count;
	VkDeviceSize offset = sizeof(Vertex) * startVertexIndex;
	void* data = nullptr;

	if (vkMapMemory(device, memory, offset, bufferSize, 0, &data) != VK_SUCCESS || !data)
		return;

	memcpy(data, &vertices[startVertexIndex], (size_t)bufferSize);
	vkUnmapMemory(device, memory);
}
void VulkanVertexBuffer::destroy()
{
	if (!device) return;

	if ((handle != VK_NULL_HANDLE || memory != VK_NULL_HANDLE) && graphicsQueue != VK_NULL_HANDLE)
		vkQueueWaitIdle(graphicsQueue);

	if (handle != VK_NULL_HANDLE) { vkDestroyBuffer(device, handle, nullptr); handle = VK_NULL_HANDLE; }
	if (memory != VK_NULL_HANDLE) { vkFreeMemory(device, memory, nullptr); memory = VK_NULL_HANDLE; }
	count = 0;
}

// shader loader helper
static std::vector<char> readFileBytes(const std::string& filename)
{
	std::ifstream file(filename, std::ios::ate | std::ios::binary);

	if (!file.is_open())
		return {};

	std::streampos endPos = file.tellg();

	if (endPos <= 0)
		return {};

	size_t fileSize = (size_t)endPos;

	if (fileSize > 64u * 1024u * 1024u)
		return {};

	std::vector<char> buffer(fileSize);
	file.seekg(0);
	file.read(buffer.data(), fileSize);

	if (!file)
		return {};

	file.close();
	return buffer;
}

// embedded SPIR-V for ui.vert and ui.frag (single definitions)
static const uint32_t ui_vert_spv[] = {
    0x07230203,0x00010000,0x000d000b,0x00000031,0x00000000,0x00020011,0x00000001,0x0006000b,0x00000001,0x4c534c47,
    0x6474732e,0x3035342e,0x00000000,0x0003000e,0x00000000,0x00000001,0x000b000f,0x00000000,0x00000004,0x6e69616d,
    0x00000000,0x0000000b,0x00000021,0x0000002a,0x0000002b,0x0000002d,0x0000002f,0x00030003,0x00000002,0x000001c2,
    0x000a0004,0x475f4c47,0x4c474f4f,0x70635f45,0x74735f70,0x5f656c79,0x656e696c,0x7269645f,0x69746365,0x00006576,
    0x00080004,0x475f4c47,0x4c474f4f,0x6e695f45,0x64756c63,0x69645f65,0x74636572,0x00657669,0x00040005,0x00000004,
    0x6e69616d,0x00000000,0x00030005,0x00000009,0x0063646e,0x00050005,0x0000000b,0x6f506e69,0x69746973,0x00006e6f,
    0x00040005,0x0000000d,0x68737550,0x00000000,0x00060006,0x0000000d,0x00000000,0x77656976,0x74726f70,0x00000000,
    0x00050006,0x0000000d,0x00000001,0x6d6d7564,0x00000079,0x00030005,0x0000000f,0x00006370,0x00060005,0x0000001f,
    0x505f6c67,0x65567265,0x78657472,0x00000000,0x00060006,0x0000001f,0x00000000,0x505f6c67,0x7469736f,0x006e6f69,
    0x00070006,0x0000001f,0x00000001,0x505f6c67,0x746e696f,0x657a6953,0x00000000,0x00070006,0x0000001f,0x00000002,
    0x435f6c67,0x4470696c,0x61747369,0x0065636e,0x00070006,0x0000001f,0x00000003,0x435f6c67,0x446c6c75,0x61747369,
    0x0065636e,0x00030005,0x00000021,0x00000000,0x00030005,0x0000002a,0x00765576,0x00040005,0x0000002b,0x76556e69,
    0x00000000,0x00040005,0x0000002d,0x6c6f4376,0x0000726f,0x00040005,0x0000002f,0x6f436e69,0x00726f6c,0x00040047,
    0x0000000b,0x0000001e,0x00000000,0x00030047,0x0000000d,0x00000002,0x00050048,0x0000000d,0x00000000,0x00000023,
    0x00000000,0x00050048,0x0000000d,0x00000001,0x00000023,0x00000008,0x00030047,0x0000001f,0x00000002,0x00050048,
    0x0000001f,0x00000000,0x0000000b,0x00000000,0x00050048,0x0000001f,0x00000001,0x0000000b,0x00000001,0x00050048,
    0x0000001f,0x00000002,0x0000000b,0x00000003,0x00050048,0x0000001f,0x00000003,0x0000000b,0x00000004,0x00040047,
    0x0000002a,0x0000001e,0x00000000,0x00040047,0x0000002b,0x0000001e,0x00000001,0x00040047,0x0000002d,0x0000001e,
    0x00000001,0x00040047,0x0000002f,0x0000001e,0x00000002,0x00020013,0x00000002,0x00030021,0x00000003,0x00000002,
    0x00030016,0x00000006,0x00000020,0x00040017,0x00000007,0x00000006,0x00000002,0x00040020,0x00000008,0x00000007,
    0x00000007,0x00040020,0x0000000a,0x00000001,0x00000007,0x0004003b,0x0000000a,0x0000000b,0x00000001,0x0004001e,
    0x0000000d,0x00000007,0x00000007,0x00040020,0x0000000e,0x00000009,0x0000000d,0x0004003b,0x0000000e,0x0000000f,
    0x00000009,0x00040015,0x00000010,0x00000020,0x00000001,0x0004002b,0x00000010,0x00000011,0x00000000,0x00040020,
    0x00000012,0x00000009,0x00000007,0x0004002b,0x00000006,0x00000016,0x40000000,0x0004002b,0x00000006,0x00000018,
    0x3f800000,0x00040017,0x0000001b,0x00000006,0x00000004,0x00040015,0x0000001c,0x00000020,0x00000000,0x0004002b,
    0x0000001c,0x0000001d,0x00000001,0x0004001c,0x0000001e,0x00000006,0x0000001d,0x0006001e,0x0000001f,0x0000001b,
    0x00000006,0x0000001e,0x0000001e,0x00040020,0x00000020,0x00000003,0x0000001f,0x0004003b,0x00000020,0x00000021,
    0x00000003,0x0004002b,0x00000006,0x00000023,0x00000000,0x00040020,0x00000027,0x00000003,0x0000001b,0x00040020,
    0x00000029,0x00000003,0x00000007,0x0004003b,0x00000029,0x0000002a,0x00000003,0x0004003b,0x0000000a,0x0000002b,
    0x00000001,0x0004003b,0x00000027,0x0000002d,0x00000003,0x00040020,0x0000002e,0x00000001,0x0000001b,0x0004003b,
    0x0000002e,0x0000002f,0x00000001,0x00050036,0x00000002,0x00000004,0x00000000,0x00000003,0x000200f8,0x00000005,
    0x0004003b,0x00000008,0x00000009,0x00000007,0x0004003d,0x00000007,0x0000000c,0x0000000b,0x00050041,0x00000012,
    0x00000013,0x0000000f,0x00000011,0x0004003d,0x00000007,0x00000014,0x00000013,0x00050088,0x00000007,0x00000015,
    0x0000000c,0x00000014,0x0005008e,0x00000007,0x00000017,0x00000015,0x00000016,0x00050050,0x00000007,0x00000019,
    0x00000018,0x00000018,0x00050083,0x00000007,0x0000001a,0x00000017,0x00000019,0x0003003e,0x00000009,0x0000001a,
    0x0004003d,0x00000007,0x00000022,0x00000009,0x00050051,0x00000006,0x00000024,0x00000022,0x00000000,0x00050051,
    0x00000006,0x00000025,0x00000022,0x00000001,0x00070050,0x0000001b,0x00000026,0x00000024,0x00000025,0x00000023,
    0x00000018,0x00050041,0x00000027,0x00000028,0x00000021,0x00000011,0x0003003e,0x00000028,0x00000026,0x0004003d,
    0x00000007,0x0000002c,0x0000002b,0x0003003e,0x0000002a,0x0000002c,0x0004003d,0x0000001b,0x00000030,0x0000002f,
    0x0003003e,0x0000002d,0x00000030,0x000100fd,0x00010038
};

static const size_t ui_vert_spv_size = sizeof(ui_vert_spv);

static const uint32_t ui_frag_spv[] = {
    0x07230203,0x00010000,0x0008000b,0x0000001b,0x00000000,0x00020011,0x00000001,0x0006000b,
    0x00000001,0x4c534c47,0x6474732e,0x3035342e,0x00000000,0x0003000e,0x00000000,0x00000001,
    0x0008000f,0x00000004,0x00000004,0x6e69616d,0x00000000,0x00000011,0x00000015,0x00000018,
    0x00030010,0x00000004,0x00000007,0x00030003,0x00000002,0x000001c2,0x00040005,0x00000004,
    0x6e69616d,0x00000000,0x00030005,0x00000009,0x00786574,0x00040005,0x0000000d,0x78655475,
    0x00000000,0x00030005,0x00000011,0x00765576,0x00050005,0x00000015,0x4374756f,0x726f6c6f,
    0x00000000,0x00040005,0x00000018,0x6c6f4376,0x0000726f,0x00040047,0x0000000d,0x00000021,
    0x00000000,0x00040047,0x0000000d,0x00000022,0x00000000,0x00040047,0x00000011,0x0000001e,
    0x00000000,0x00040047,0x00000015,0x0000001e,0x00000000,0x00040047,0x00000018,0x0000001e,
    0x00000001,0x00020013,0x00000002,0x00030021,0x00000003,0x00000002,0x00030016,0x00000006,
    0x00000020,0x00040017,0x00000007,0x00000006,0x00000004,0x00040020,0x00000008,0x00000007,
    0x00000007,0x00090019,0x0000000a,0x00000006,0x00000001,0x00000000,0x00000000,0x00000000,
    0x00000001,0x00000000,0x0003001b,0x0000000b,0x0000000a,0x00040020,0x0000000c,0x00000000,
    0x0000000b,0x0004003b,0x0000000c,0x0000000d,0x00000000,0x00040017,0x0000000f,0x00000006,
    0x00000002,0x00040020,0x00000010,0x00000001,0x0000000f,0x0004003b,0x00000010,0x00000011,
    0x00000001,0x00040020,0x00000014,0x00000003,0x00000007,0x0004003b,0x00000014,0x00000015,
    0x00000003,0x00040020,0x00000017,0x00000001,0x00000007,0x0004003b,0x00000017,0x00000018,
    0x00000001,0x00050036,0x00000002,0x00000004,0x00000000,0x00000003,0x000200f8,0x00000005,
    0x0004003b,0x00000008,0x00000009,0x00000007,0x0004003d,0x0000000b,0x0000000e,0x0000000d,
    0x0004003d,0x0000000f,0x00000012,0x00000011,0x00050057,0x00000007,0x00000013,0x0000000e,
    0x00000012,0x0003003e,0x00000009,0x00000013,0x0004003d,0x00000007,0x00000016,0x00000009,
    0x0004003d,0x00000007,0x00000019,0x00000018,0x00050085,0x00000007,0x0000001a,0x00000016,
    0x00000019,0x0003003e,0x00000015,0x0000001a,0x000100fd,0x00010038
};
static const size_t ui_frag_spv_size = sizeof(ui_frag_spv);

// updated shader loader to attempt on-disk then embedded fallback
static bool ValidateSpirvWords(const uint32_t* pCode, size_t codeSize) noexcept {
    if (pCode == nullptr) {
        return false;
    }
    if (codeSize == 0) {
        return false;
    }
    if ((codeSize % sizeof(uint32_t)) != 0) {
        return false;
    }

    const size_t wordCount = codeSize / sizeof(uint32_t);
    if (wordCount == 0) {
        return false;
    }

    constexpr uint32_t spirvMagic = 0x07230203u;
    if (pCode[0] != spirvMagic) {
        return false;
    }

    if (wordCount > 4) {
        const uint32_t declaredBound = pCode[3];
        if (declaredBound > 10'000'000u) {
            return false;
        }
    }

    return true;
}

static VkShaderModule createShaderModuleFromFileOrEmbedded(const std::string& path, const uint32_t* embeddedWords, size_t embeddedSize)
{
    // try file first; bad or mismatched files fall back to embedded SPIR-V
    auto bytes = readFileBytes(path);
    if (!bytes.empty()
        && ValidateSpirvWords(reinterpret_cast<const uint32_t*>(bytes.data()), bytes.size()))
    {
        VkShaderModuleCreateInfo createInfo{};
        createInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        createInfo.codeSize = bytes.size();
        createInfo.pCode = reinterpret_cast<const uint32_t*>(bytes.data());
        VkShaderModule module = VK_NULL_HANDLE;
        if (vkCreateShaderModule(device, &createInfo, nullptr, &module) == VK_SUCCESS)
            return module;

        printf("Failed to create shader module from %s\n", path.c_str());
    }
    else if (!bytes.empty())
    {
        printf("Ignoring invalid shader file %s\n", path.c_str());
    }

    // fallback to embedded
    if (embeddedWords != nullptr && embeddedSize > 0)
    {
        // validate embedded SPIR-V before calling vkCreateShaderModule
        if (!ValidateSpirvWords(embeddedWords, embeddedSize)) {
            printf("Embedded SPIR-V for %s failed basic validation\n", path.c_str());
            return VK_NULL_HANDLE;
        }

        VkShaderModuleCreateInfo createInfo{};
        createInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        createInfo.codeSize = embeddedSize;
        createInfo.pCode = embeddedWords;

        VkShaderModule module = VK_NULL_HANDLE;
        if (vkCreateShaderModule(device, &createInfo, nullptr, &module) != VK_SUCCESS) {
            printf("Failed to create shader module from embedded data for %s\n", path.c_str());
            return VK_NULL_HANDLE;
        }
        return module;
    }

    // nothing available
    return VK_NULL_HANDLE;
}

// pipeline creation helper (textured pipeline)
static bool createPipelineForSwapchain(SwapchainContext& ctx)
{
	// load shader modules (from disk or embedded)
	auto vertModule = createShaderModuleFromFileOrEmbedded("shaders/ui.vert.spv", ui_vert_spv, ui_vert_spv_size);
	auto fragModule = createShaderModuleFromFileOrEmbedded("shaders/ui.frag.spv", ui_frag_spv, ui_frag_spv_size);
	if (vertModule == VK_NULL_HANDLE || fragModule == VK_NULL_HANDLE)
	{
		if (vertModule != VK_NULL_HANDLE) vkDestroyShaderModule(device, vertModule, nullptr);
		if (fragModule != VK_NULL_HANDLE) vkDestroyShaderModule(device, fragModule, nullptr);
		printf("Shaders not available, cannot create pipeline\n");
		return false;
	}

	// shader stages
	VkPipelineShaderStageCreateInfo vertStage{};
	vertStage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	vertStage.stage = VK_SHADER_STAGE_VERTEX_BIT;
	vertStage.module = vertModule;
	vertStage.pName = "main";

	VkPipelineShaderStageCreateInfo fragStage{};
	fragStage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	fragStage.stage = VK_SHADER_STAGE_FRAGMENT_BIT;
	fragStage.module = fragModule;
	fragStage.pName = "main";

	VkPipelineShaderStageCreateInfo shaderStages[] = { vertStage, fragStage };

	// vertex input (match horus::Vertex)
	VkVertexInputBindingDescription bindingDesc{};
	bindingDesc.binding = 0;
	bindingDesc.stride = sizeof(Vertex);
	bindingDesc.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

	std::array<VkVertexInputAttributeDescription, 3> attr{};
	attr[0].binding = 0; attr[0].location = 0; attr[0].format = VK_FORMAT_R32G32_SFLOAT; attr[0].offset = offsetof(Vertex, position);
	attr[1].binding = 0; attr[1].location = 1; attr[1].format = VK_FORMAT_R32G32_SFLOAT; attr[1].offset = offsetof(Vertex, uv);
	attr[2].binding = 0; attr[2].location = 2; attr[2].format = VK_FORMAT_R8G8B8A8_UNORM; attr[2].offset = offsetof(Vertex, color);

	VkPipelineVertexInputStateCreateInfo vi{};
	vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
	vi.vertexBindingDescriptionCount = 1;
	vi.pVertexBindingDescriptions = &bindingDesc;
	vi.vertexAttributeDescriptionCount = (uint32_t)attr.size();
	vi.pVertexAttributeDescriptions = attr.data();

	VkPipelineInputAssemblyStateCreateInfo ia{};
	ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
	ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
	ia.primitiveRestartEnable = VK_FALSE;

	VkViewport viewport{};
	viewport.x = 0.0f;
	viewport.y = 0.0f;
	viewport.width = (float)ctx.extent.width;
	viewport.height = (float)ctx.extent.height;
	viewport.minDepth = 0.0f;
	viewport.maxDepth = 1.0f;

	VkRect2D scissor{};
	scissor.offset = {0,0};
	scissor.extent = ctx.extent;

	VkPipelineViewportStateCreateInfo vp{};
	vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
	vp.viewportCount = 1;
	vp.pViewports = &viewport;
	vp.scissorCount = 1;
	vp.pScissors = &scissor;

	VkPipelineRasterizationStateCreateInfo rs{};
	rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
	rs.depthClampEnable = VK_FALSE;
	rs.rasterizerDiscardEnable = VK_FALSE;
	rs.polygonMode = VK_POLYGON_MODE_FILL;
	rs.cullMode = VK_CULL_MODE_NONE;
	rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
	rs.depthBiasEnable = VK_FALSE;
	rs.lineWidth = 1.0f;

	VkPipelineMultisampleStateCreateInfo ms{};
	ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
	ms.sampleShadingEnable = VK_FALSE;
	ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

	VkPipelineColorBlendAttachmentState att{};
	att.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
	att.blendEnable = VK_TRUE;
	att.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
	att.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
	att.colorBlendOp = VK_BLEND_OP_ADD;
	att.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
	att.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
	att.alphaBlendOp = VK_BLEND_OP_ADD;

	VkPipelineColorBlendStateCreateInfo cb{};
	cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
	cb.attachmentCount = 1;
	cb.pAttachments = &att;

	// descriptor set layout: combined image sampler at set0 binding0
	VkDescriptorSetLayoutBinding samplerBinding{};
	samplerBinding.binding = 0;
	samplerBinding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	samplerBinding.descriptorCount = 1;
	samplerBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
	samplerBinding.pImmutableSamplers = nullptr;

	VkDescriptorSetLayoutCreateInfo dslci{};
	dslci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
	dslci.bindingCount = 1;
	dslci.pBindings = &samplerBinding;

	if (ctx.descriptorSetLayout == VK_NULL_HANDLE)
		vkCreateDescriptorSetLayout(device, &dslci, nullptr, &ctx.descriptorSetLayout);

	// pipeline layout with push constants for viewport (vec4) if needed
	VkPushConstantRange pushRange{};
	pushRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
	pushRange.offset = 0;
	pushRange.size = sizeof(float) * 4; // px->NDC transform (width,height)

	VkPipelineLayoutCreateInfo plc{};
	plc.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
	plc.setLayoutCount = 1;
	plc.pSetLayouts = &ctx.descriptorSetLayout;
	plc.pushConstantRangeCount = 1;
	plc.pPushConstantRanges = &pushRange;

	if (ctx.pipelineLayout == VK_NULL_HANDLE)
		vkCreatePipelineLayout(device, &plc, nullptr, &ctx.pipelineLayout);

	VkDynamicState dynamicStates[] = {
		VK_DYNAMIC_STATE_VIEWPORT,
		VK_DYNAMIC_STATE_SCISSOR
	};

	VkPipelineDynamicStateCreateInfo dynamicState{};
	dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
	dynamicState.dynamicStateCount = 2;
	dynamicState.pDynamicStates = dynamicStates;

	VkGraphicsPipelineCreateInfo pipelineInfo{};
	pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
	pipelineInfo.stageCount = 2;
	pipelineInfo.pStages = shaderStages;
	pipelineInfo.pVertexInputState = &vi;
	pipelineInfo.pInputAssemblyState = &ia;
	pipelineInfo.pViewportState = &vp;
	pipelineInfo.pRasterizationState = &rs;
	pipelineInfo.pMultisampleState = &ms;
	pipelineInfo.pColorBlendState = &cb;
	pipelineInfo.pDynamicState = &dynamicState;
	pipelineInfo.layout = ctx.pipelineLayout;
	pipelineInfo.renderPass = ctx.renderPass;
	pipelineInfo.subpass = 0;

	VkPipeline pipe = VK_NULL_HANDLE;
	if (vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &pipe) != VK_SUCCESS)
	{
		printf("Failed to create graphics pipeline\n");
		vkDestroyShaderModule(device, vertModule, nullptr);
		vkDestroyShaderModule(device, fragModule, nullptr);
		return false;
	}
	ctx.pipeline = pipe;

	// cleanup shader modules
	vkDestroyShaderModule(device, vertModule, nullptr);
	vkDestroyShaderModule(device, fragModule, nullptr);

	// create a sampler if not present
	if (ctx.sampler == VK_NULL_HANDLE)
	{
		VkSamplerCreateInfo sci{};
		sci.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
		sci.magFilter = VK_FILTER_LINEAR;
		sci.minFilter = VK_FILTER_LINEAR;
		sci.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
		sci.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
		sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
		sci.anisotropyEnable = VK_FALSE;
		sci.borderColor = VK_BORDER_COLOR_INT_OPAQUE_WHITE;
		sci.unnormalizedCoordinates = VK_FALSE;
		sci.compareEnable = VK_FALSE;
		sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;

		if (!checkErrorVK(vkCreateSampler(device, &sci, nullptr, &ctx.sampler), "create sampler"))
		{
			ctx.sampler = VK_NULL_HANDLE;
			ctx.pipeline = VK_NULL_HANDLE;
			vkDestroyPipeline(device, pipe, nullptr);
			return false;
		}
	}

	return true;
}

// create render pass
static bool createRenderPassForSwapchain(SwapchainContext& ctx)
{
	if (ctx.renderPass != VK_NULL_HANDLE) return true;

	VkAttachmentDescription colorAttachment{};
	colorAttachment.format = ctx.format;
	colorAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
	colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
	colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
	colorAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	colorAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
	colorAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	colorAttachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

	VkAttachmentReference colorAttachmentRef{};
	colorAttachmentRef.attachment = 0;
	colorAttachmentRef.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

	VkSubpassDescription subpass{};
	subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
	subpass.colorAttachmentCount = 1;
	subpass.pColorAttachments = &colorAttachmentRef;

	VkRenderPassCreateInfo rpci{};
	rpci.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
	rpci.attachmentCount = 1;
	rpci.pAttachments = &colorAttachment;
	rpci.subpassCount = 1;
	rpci.pSubpasses = &subpass;

	if (vkCreateRenderPass(device, &rpci, nullptr, &ctx.renderPass) != VK_SUCCESS)
	{
		printf("Failed to create render pass\n");
		return false;
	}
	return true;
}

// create framebuffers for swapchain images
static bool createFramebuffersForSwapchain(SwapchainContext& ctx)
{
	ctx.framebuffers.resize(ctx.imageViews.size());
	for (size_t i = 0; i < ctx.imageViews.size(); ++i)
	{
		VkImageView attachments[] = { ctx.imageViews[i] };
		VkFramebufferCreateInfo fci{};
		fci.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
		fci.renderPass = ctx.renderPass;
		fci.attachmentCount = 1;
		fci.pAttachments = attachments;
		fci.width = ctx.extent.width;
		fci.height = ctx.extent.height;
		fci.layers = 1;
		if (vkCreateFramebuffer(device, &fci, nullptr, &ctx.framebuffers[i]) != VK_SUCCESS)
		{
			printf("Failed to create framebuffer\n");
			for (size_t j = 0; j < i; ++j)
			{
				if (ctx.framebuffers[j] != VK_NULL_HANDLE)
					vkDestroyFramebuffer(device, ctx.framebuffers[j], nullptr);
			}
			ctx.framebuffers.clear();
			return false;
		}
	}
	return true;
}

// build (or reuse) the format-dependent objects once per format so resizing a
// swapchain does not recreate the render pass, layouts, sampler and pipeline
static SharedSwapchainResources& getOrCreateSharedResources(VkFormat format, VkExtent2D extent)
{
	auto it = g_sharedResources.find(format);

	if (it == g_sharedResources.end())
		it = g_sharedResources.emplace(format, SharedSwapchainResources{}).first;

	SharedSwapchainResources& res = it->second;

	if (res.renderPass == VK_NULL_HANDLE)
	{
		SwapchainContext tmp{};
		tmp.format = format;
		createRenderPassForSwapchain(tmp);
		res.renderPass = tmp.renderPass;
	}

	// retry pipeline creation if it failed earlier (for example, shaders not yet available)
	if (res.pipeline == VK_NULL_HANDLE)
	{
		SwapchainContext tmp{};
		tmp.format = format;
		tmp.extent = extent;
		tmp.renderPass = res.renderPass;
		tmp.descriptorSetLayout = res.descriptorSetLayout;
		tmp.pipelineLayout = res.pipelineLayout;
		tmp.sampler = res.sampler;
		createPipelineForSwapchain(tmp);
		res.descriptorSetLayout = tmp.descriptorSetLayout;
		res.pipelineLayout = tmp.pipelineLayout;
		res.pipeline = tmp.pipeline;
		res.sampler = tmp.sampler;
	}

	return res;
}

// destroy all shared resources (must run after every swapchain is gone)
static void destroySharedResources()
{
	for (auto& pair : g_sharedResources)
	{
		SharedSwapchainResources& res = pair.second;
		if (res.pipeline != VK_NULL_HANDLE) vkDestroyPipeline(device, res.pipeline, nullptr);
		if (res.pipelineLayout != VK_NULL_HANDLE) vkDestroyPipelineLayout(device, res.pipelineLayout, nullptr);
		if (res.descriptorSetLayout != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(device, res.descriptorSetLayout, nullptr);
		if (res.renderPass != VK_NULL_HANDLE) vkDestroyRenderPass(device, res.renderPass, nullptr);
		if (res.sampler != VK_NULL_HANDLE) vkDestroySampler(device, res.sampler, nullptr);
		res = SharedSwapchainResources{};
	}

	g_sharedResources.clear();
}

// forward declarations
static bool createSwapchainResources(SwapchainContext& ctx, VkSurfaceKHR surface, u32 width, u32 height, bool vSync, VkSwapchainKHR oldSwapchain);
static void cancelPendingSwapchainDestroy(void* sdlWindow);

// release the per-window resources of a swapchain context. the format-shared
// objects (render pass, pipeline, layouts, sampler) are left alone. the caller
// must have synchronized the queue first
static void destroySwapchainResources(SwapchainContext& ctx)
{
	for (int i = 0; i < HUI_VK_MAX_FRAMES_IN_FLIGHT; i++)
	{
		if (ctx.vertexBuffers[i] != VK_NULL_HANDLE) { vkDestroyBuffer(device, ctx.vertexBuffers[i], nullptr); ctx.vertexBuffers[i] = VK_NULL_HANDLE; }
		if (ctx.vertexBufferMemories[i] != VK_NULL_HANDLE) { vkFreeMemory(device, ctx.vertexBufferMemories[i], nullptr); ctx.vertexBufferMemories[i] = VK_NULL_HANDLE; }
	}

	for (int i = 0; i < HUI_VK_MAX_FRAMES_IN_FLIGHT; i++)
	{
		if (ctx.descriptorPools[i] != VK_NULL_HANDLE) { vkDestroyDescriptorPool(device, ctx.descriptorPools[i], nullptr); ctx.descriptorPools[i] = VK_NULL_HANDLE; }
		ctx.descriptorPoolCapacities[i] = 0;
	}

	if (commandPool != VK_NULL_HANDLE && ctx.commandBufferCount > 0) {
		vkFreeCommandBuffers(device, commandPool, ctx.commandBufferCount, ctx.commandBuffers);
	}

	ctx.commandBufferCount = 0;

	for (int i = 0; i < HUI_VK_MAX_FRAMES_IN_FLIGHT; i++)
		ctx.commandBuffers[i] = VK_NULL_HANDLE;

	for (auto s : ctx.retiredAcquireSemaphores) if (s != VK_NULL_HANDLE) vkDestroySemaphore(device, s, nullptr);
	for (auto s : ctx.imageAvailableSemaphores) if (s != VK_NULL_HANDLE) vkDestroySemaphore(device, s, nullptr);
	for (auto s : ctx.renderFinishedSemaphores) if (s != VK_NULL_HANDLE) vkDestroySemaphore(device, s, nullptr);
	ctx.retiredAcquireSemaphores.clear();
	ctx.imageAvailableSemaphores.clear();
	ctx.renderFinishedSemaphores.clear();

	for (int i = 0; i < HUI_VK_MAX_FRAMES_IN_FLIGHT; i++)
	{
		if (ctx.inFlightFences[i] != VK_NULL_HANDLE) { vkDestroyFence(device, ctx.inFlightFences[i], nullptr); ctx.inFlightFences[i] = VK_NULL_HANDLE; }
	}

	for (auto fb : ctx.framebuffers) if (fb != VK_NULL_HANDLE) vkDestroyFramebuffer(device, fb, nullptr);
	ctx.framebuffers.clear();

	for (auto iv : ctx.imageViews) if (iv != VK_NULL_HANDLE) vkDestroyImageView(device, iv, nullptr);
	ctx.imageViews.clear();

	// swapchain last
	if (ctx.swapchain != VK_NULL_HANDLE) {
		vkDestroySwapchainKHR(device, ctx.swapchain, nullptr);
		ctx.swapchain = VK_NULL_HANDLE;
	}
}

static void destroySwapchainForWindowImmediate(void* sdlWindow)
{
	auto it = g_swapchains.find(sdlWindow);
	if (it == g_swapchains.end()) return;
	SwapchainContext& ctx = it->second;

	// the graphics/present queue is the only queue, so a single queue idle releases
	// every swapchain image and synchronization object; a device-wide wait is unnecessary
	if (graphicsQueue != VK_NULL_HANDLE) {
		vkQueueWaitIdle(graphicsQueue);
	}

	destroySwapchainResources(ctx);

	g_swapchains.erase(it);

	//printf("Vulkan: swapchain destroyed for window=%p\n", sdlWindow);
}

void resizeSwapchainForSdlWindowVk(void* sdlWindow)
{
	auto it = g_swapchains.find(sdlWindow);
	if (it == g_swapchains.end()) return;
	if (!isVulkanInitialized()) return;

	SwapchainContext& old = it->second;
	if (old.swapchain == VK_NULL_HANDLE) return;

	VkSurfaceKHR surface = old.surface;
	bool vSync = old.vSync;
	VkExtent2D currentExtent = old.extent;

	int w, h;
	SDL_GetWindowSizeInPixels((SDL_Window*)sdlWindow, &w, &h);
	if (w <= 0 || h <= 0) return;

	// skip redundant recreations (duplicate SDL resize events, position-only changes)
	if ((u32)w == currentExtent.width && (u32)h == currentExtent.height) return;

	cancelPendingSwapchainDestroy(sdlWindow);

	// the old swapchain is handed to the driver as oldSwapchain; a single queue idle
	// releases its images without the device-wide stall of a full teardown
	if (graphicsQueue != VK_NULL_HANDLE) vkQueueWaitIdle(graphicsQueue);

	VkSwapchainKHR oldSwapchain = old.swapchain;
	SwapchainContext ctx{};
	if (!createSwapchainResources(ctx, surface, (u32)w, (u32)h, vSync, oldSwapchain))
	{
		// the driver may already have retired the old swapchain, so discard it and
		// let the next present recreate a fresh one
		destroySwapchainResources(old);
		g_swapchains.erase(it);
		return;
	}

	// release the old swapchain resources, then adopt the new context
	it = g_swapchains.find(sdlWindow);
	if (it != g_swapchains.end())
	{
		destroySwapchainResources(it->second);
		it->second = ctx;
	}
	else
	{
		g_swapchains[sdlWindow] = ctx;
	}
}

// flush pending scheduled swapchain destroys
static void flushPendingSwapchainDestroys()
{
	if (g_pendingSwapchainDestroys.empty()) return;
	auto pending = g_pendingSwapchainDestroys;
	g_pendingSwapchainDestroys.clear();
	for (void* w : pending)
	{
		destroySwapchainForWindowImmediate(w);
	}
}

// fill a swapchain context with a swapchain, images, views, framebuffers, sync
// objects and pools. oldSwapchain (if any) is handed to the driver so it can
// reuse resources; the caller owns it and must destroy it afterwards
static bool createSwapchainResources(SwapchainContext& ctx, VkSurfaceKHR surface, u32 width, u32 height, bool vSync, VkSwapchainKHR oldSwapchain)
{
	ctx.surface = surface;
	ctx.vSync = vSync;

	// query surface capabilities
	VkSurfaceCapabilitiesKHR caps{};
	VkResult r = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physicalDevice, surface, &caps);
	if (r != VK_SUCCESS)
	{
		printf("Failed to query surface capabilities: %d\n", r);
		return false;
	}

	// choose extent
	if (caps.currentExtent.width != 0xFFFFFFFF)
	{
		ctx.extent = caps.currentExtent;
	}
	else
	{
		ctx.extent.width = std::max(caps.minImageExtent.width, std::min(caps.maxImageExtent.width, (uint32_t)width));
		ctx.extent.height = std::max(caps.minImageExtent.height, std::min(caps.maxImageExtent.height, (uint32_t)height));
	}

	// query supported surface formats
	uint32_t formatCount = 0;
	r = vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, surface, &formatCount, nullptr);
	if (r != VK_SUCCESS || formatCount == 0)
	{
		printf("vkGetPhysicalDeviceSurfaceFormatsKHR failed or returned 0: %d\n", r);
		return false;
	}
	std::vector<VkSurfaceFormatKHR> formats(formatCount);
	vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, surface, &formatCount, formats.data());

	// pick a non-srgb (UNORM) surface format: the renderer writes sRGB encoded
	// values, so an _SRGB swapchain format would apply a second gamma conversion
	// and wash the colors out (common when running through xwayland)
	VkSurfaceFormatKHR chosenFormat = formats[0];
	if (formatCount == 1 && formats[0].format == VK_FORMAT_UNDEFINED)
	{
		chosenFormat.format = VK_FORMAT_R8G8B8A8_UNORM;
		chosenFormat.colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
	}
	else
	{
		i32 bestUnorm = -1;
		i32 anyUnorm = -1;

		for (u32 i = 0; i < formatCount; i++)
		{
			auto& f = formats[i];
			bool isUnorm = f.format == VK_FORMAT_R8G8B8A8_UNORM || f.format == VK_FORMAT_B8G8R8A8_UNORM;

			if (!isUnorm)
				continue;

			if (f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
			{
				bestUnorm = (i32)i;
				break;
			}

			if (anyUnorm < 0)
				anyUnorm = (i32)i;
		}

		if (bestUnorm >= 0)
			chosenFormat = formats[bestUnorm];
		else if (anyUnorm >= 0)
			chosenFormat = formats[anyUnorm];
	}
	ctx.format = chosenFormat.format;

	// query present modes and choose one
	uint32_t presentModeCount = 0;
	r = vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice, surface, &presentModeCount, nullptr);
	if (r != VK_SUCCESS || presentModeCount == 0)
	{
		printf("vkGetPhysicalDeviceSurfacePresentModesKHR failed or returned 0: %d\n", r);
		return false;
	}
	std::vector<VkPresentModeKHR> presentModes(presentModeCount);
	vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice, surface, &presentModeCount, presentModes.data());

	VkPresentModeKHR chosenPresent = VK_PRESENT_MODE_FIFO_KHR; // guaranteed to be supported
	if (!vSync) {
		// prefer MAILBOX, then IMMEDIATE, then FIFO
		for (auto pm : presentModes) {
			if (pm == VK_PRESENT_MODE_MAILBOX_KHR) { chosenPresent = pm; break; }
			if (pm == VK_PRESENT_MODE_IMMEDIATE_KHR) chosenPresent = pm;
		}
	}
	else {
		chosenPresent = VK_PRESENT_MODE_FIFO_KHR;
	}

	// choose image count (clamp to min/max)
	uint32_t imageCount = caps.minImageCount + 1;
	if (caps.maxImageCount > 0 && imageCount > caps.maxImageCount) imageCount = caps.maxImageCount;

	// create swapchain
	VkSwapchainCreateInfoKHR sci{};
	sci.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
	sci.surface = surface;
	sci.minImageCount = imageCount;
	sci.imageFormat = chosenFormat.format;
	sci.imageColorSpace = chosenFormat.colorSpace;
	sci.imageExtent = ctx.extent;
	sci.imageArrayLayers = 1;
	sci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
	sci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
	sci.preTransform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : caps.currentTransform;
	sci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;

	if (!(caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR))
	{
		if (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR)
			sci.compositeAlpha = VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR;
		else if (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR)
			sci.compositeAlpha = VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR;
		else if (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR)
			sci.compositeAlpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
	}

	sci.presentMode = chosenPresent;
	sci.clipped = VK_TRUE;
	sci.oldSwapchain = oldSwapchain;

	r = vkCreateSwapchainKHR(device, &sci, nullptr, &ctx.swapchain);
	if (r != VK_SUCCESS)
	{
		printf("vkCreateSwapchainKHR failed: %d\n", r);
		return false;
	}

	// get images
	uint32_t gotImageCount = 0;
	r = vkGetSwapchainImagesKHR(device, ctx.swapchain, &gotImageCount, nullptr);
	if (r != VK_SUCCESS || gotImageCount == 0)
	{
		printf("vkGetSwapchainImagesKHR failed or returned 0: %d\n", r);
		vkDestroySwapchainKHR(device, ctx.swapchain, nullptr);
		return false;
	}
	ctx.images.resize(gotImageCount);
	vkGetSwapchainImagesKHR(device, ctx.swapchain, &gotImageCount, ctx.images.data());

	// create image views
	ctx.imageViews.resize(ctx.images.size());
	for (size_t i = 0; i < ctx.images.size(); ++i)
	{
		VkImageViewCreateInfo viewInfo{};
		viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
		viewInfo.image = ctx.images[i];
		viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
		viewInfo.format = ctx.format;
		viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		viewInfo.subresourceRange.baseMipLevel = 0;
		viewInfo.subresourceRange.levelCount = 1;
		viewInfo.subresourceRange.baseArrayLayer = 0;
		viewInfo.subresourceRange.layerCount = 1;
		r = vkCreateImageView(device, &viewInfo, nullptr, &ctx.imageViews[i]);
		if (r != VK_SUCCESS)
		{
			printf("vkCreateImageView failed for index %zu: %d\n", i, r);
			destroySwapchainResources(ctx);
			return false;
		}
	}

	// fetch (build once per format) the shared render pass and pipeline objects
	SharedSwapchainResources& shared = getOrCreateSharedResources(ctx.format, ctx.extent);
	ctx.renderPass = shared.renderPass;
	ctx.descriptorSetLayout = shared.descriptorSetLayout;
	ctx.pipelineLayout = shared.pipelineLayout;
	ctx.pipeline = shared.pipeline;
	ctx.sampler = shared.sampler;

	// create framebuffers
	if (!createFramebuffersForSwapchain(ctx))
	{
		destroySwapchainResources(ctx);
		return false;
	}

	// allocate command buffers
	VkCommandBufferAllocateInfo cbai{};
	cbai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
	cbai.commandPool = commandPool;
	cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	cbai.commandBufferCount = HUI_VK_MAX_FRAMES_IN_FLIGHT;
	r = vkAllocateCommandBuffers(device, &cbai, ctx.commandBuffers);
	if (r != VK_SUCCESS)
	{
		printf("vkAllocateCommandBuffers failed: %d\n", r);
		destroySwapchainResources(ctx);
		return false;
	}
	ctx.commandBufferCount = HUI_VK_MAX_FRAMES_IN_FLIGHT;

	// create sync objects
	VkSemaphoreCreateInfo sciInfo{}; sciInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
	VkFenceCreateInfo fciInfo{}; fciInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO; fciInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

	ctx.imageAvailableSemaphores.resize(ctx.images.size(), VK_NULL_HANDLE);
	for (size_t i = 0; i < ctx.images.size(); i++)
	{
		r = vkCreateSemaphore(device, &sciInfo, nullptr, &ctx.imageAvailableSemaphores[i]);
		if (r != VK_SUCCESS)
		{
			printf("vkCreateSemaphore failed for acquire semaphore %zu: %d\n", i, r);
			destroySwapchainResources(ctx);
			return false;
		}
	}

	ctx.renderFinishedSemaphores.resize(ctx.images.size(), VK_NULL_HANDLE);
	for (size_t i = 0; i < ctx.images.size(); ++i)
	{
		r = vkCreateSemaphore(device, &sciInfo, nullptr, &ctx.renderFinishedSemaphores[i]);
		if (r != VK_SUCCESS)
		{
			printf("vkCreateSemaphore failed for render finished semaphore %zu: %d\n", i, r);
			destroySwapchainResources(ctx);
			return false;
		}
	}

	for (int i = 0; i < HUI_VK_MAX_FRAMES_IN_FLIGHT; i++)
	{
		r = vkCreateFence(device, &fciInfo, nullptr, &ctx.inFlightFences[i]);
		if (r != VK_SUCCESS)
		{
			printf("vkCreateFence failed for in-flight fence %d: %d\n", i, r);
			destroySwapchainResources(ctx);
			return false;
		}
	}

	ctx.imagesInFlight.assign(ctx.images.size(), VK_NULL_HANDLE);
	ctx.currentFrame = 0;

	// descriptor pools
	const u32 descriptorPoolCapacity = 1024;
	VkDescriptorPoolSize poolSizes[] = { { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, descriptorPoolCapacity } };
	VkDescriptorPoolCreateInfo poolInfo{};
	poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
	poolInfo.poolSizeCount = 1;
	poolInfo.pPoolSizes = poolSizes;
	poolInfo.maxSets = descriptorPoolCapacity;
	for (int i = 0; i < HUI_VK_MAX_FRAMES_IN_FLIGHT; i++)
	{
		r = vkCreateDescriptorPool(device, &poolInfo, nullptr, &ctx.descriptorPools[i]);
		if (r != VK_SUCCESS)
		{
			printf("vkCreateDescriptorPool failed for frame %d: %d\n", i, r);
			destroySwapchainResources(ctx);
			return false;
		}
		ctx.descriptorPoolCapacities[i] = descriptorPoolCapacity;
	}

	// render pass / pipeline are shared per format (see getOrCreateSharedResources);
	// if the pipeline is missing rendering stays disabled until shaders become available
	if (ctx.pipeline == VK_NULL_HANDLE)
	{
		printf("Pipeline unavailable for format; rendering will be disabled until shaders are available.\n");
	}

	for (int i = 0; i < HUI_VK_MAX_FRAMES_IN_FLIGHT; i++)
	{
		ctx.vertexBuffers[i] = VK_NULL_HANDLE;
		ctx.vertexBufferMemories[i] = VK_NULL_HANDLE;
		ctx.vertexBufferCounts[i] = 0;
	}

	return true;
}

// cancel any pending scheduled destroy for a window so it cannot later destroy
// a swapchain we just (re)created
static void cancelPendingSwapchainDestroy(void* sdlWindow)
{
	for (size_t i = 0; i < g_pendingSwapchainDestroys.size(); )
	{
		if (g_pendingSwapchainDestroys[i] == sdlWindow)
			g_pendingSwapchainDestroys.erase(g_pendingSwapchainDestroys.begin() + i);
		else
			++i;
	}
}

bool createSwapchainForWindowVk(void* sdlWindow, VkSurfaceKHR surface, u32 width, u32 height, bool vSync)
{
	if (!isVulkanInitialized()) return false;

	cancelPendingSwapchainDestroy(sdlWindow);

	// if a swapchain already exists for this window tear it down first so the old
	// one is not leaked
	if (g_swapchains.find(sdlWindow) != g_swapchains.end())
		destroySwapchainForWindowImmediate(sdlWindow);

	SwapchainContext ctx{};
	if (!createSwapchainResources(ctx, surface, width, height, vSync, VK_NULL_HANDLE))
		return false;

	g_swapchains[sdlWindow] = ctx;
	return true;
}

// replace immediate destroy with scheduler to avoid races with the OS/driver
void destroySwapchainForWindowVk(void* sdlWindow)
{
	// schedule immediate destroy at a safe point (flushPendingSwapchainDestroys will run at next present / shutdown)
	for (auto p : g_pendingSwapchainDestroys) if (p == sdlWindow) return;
	g_pendingSwapchainDestroys.push_back(sdlWindow);
	//printf("Vulkan: scheduled swapchain destroy for window=%p\n", sdlWindow);
}

// contextUpdate/create vertex buffer for context
static bool ensureVertexBuffer(SwapchainContext& ctx, u32 frameIndex, u32 vertexCount)
{
	if (ctx.vertexBufferCounts[frameIndex] >= vertexCount
		&& ctx.vertexBuffers[frameIndex] != VK_NULL_HANDLE
		&& ctx.vertexBufferMemories[frameIndex] != VK_NULL_HANDLE)
		return true;

	// destroy old
	if (ctx.vertexBuffers[frameIndex] != VK_NULL_HANDLE) { vkDestroyBuffer(device, ctx.vertexBuffers[frameIndex], nullptr); ctx.vertexBuffers[frameIndex] = VK_NULL_HANDLE; }
	if (ctx.vertexBufferMemories[frameIndex] != VK_NULL_HANDLE) { vkFreeMemory(device, ctx.vertexBufferMemories[frameIndex], nullptr); ctx.vertexBufferMemories[frameIndex] = VK_NULL_HANDLE; }
	ctx.vertexBufferCounts[frameIndex] = 0;

	VkDeviceSize size = sizeof(Vertex) * vertexCount;
	createBuffer(size, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, ctx.vertexBuffers[frameIndex], ctx.vertexBufferMemories[frameIndex]);

	if (ctx.vertexBuffers[frameIndex] == VK_NULL_HANDLE || ctx.vertexBufferMemories[frameIndex] == VK_NULL_HANDLE)
		return false;

	ctx.vertexBufferCounts[frameIndex] = vertexCount;
	return true;
}

// draw: store vertex data into the global per-window vertex buffer and batches
struct DrawSubmission
{
	std::vector<Vertex> vertices;
	std::vector<RenderBatch> batches;
};
static std::map<void*, DrawSubmission> g_drawSubmissions;

void setCurrentWindowVk(void* sdlWindow)
{
	g_currentWindow = sdlWindow;
}

static void setViewport(const Point& windowSize, const Rect& viewport)
{
	currentViewport = viewport;
}

static void clearBackbuffer(const Color& color)
{
	clearColor = color;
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

static void draw(Vertex* vertices, u32 vertexCount, struct RenderBatch* batches, u32 batchCount)
{
	if (!device || !vertices || vertexCount == 0) return;
	if (batchCount > 0 && !batches) return;

	std::vector<Vertex> expandedVertices;
	std::vector<RenderBatch> expandedBatches;
	bool expanded = false;

	preparePrimitiveBatches(vertices, vertexCount, batches, batchCount, expandedVertices, expandedBatches, expanded);

	void* wnd = g_currentWindow;
	auto& sub = g_drawSubmissions[wnd];

	if (expanded)
	{
		sub.vertices = std::move(expandedVertices);
		sub.batches = std::move(expandedBatches);
	}
	else
	{
		sub.vertices.assign(vertices, vertices + vertexCount);
		sub.batches.clear();
		for (u32 i = 0; i < batchCount; ++i) sub.batches.push_back(batches[i]);
	}
}

static bool ensureDescriptorPoolCapacity(SwapchainContext& ctx, u32 frameIndex, u32 requiredSets)
{
	u32 capacity = ctx.descriptorPoolCapacities[frameIndex];
	u32 targetCapacity = (std::max)(1024u, requiredSets);

	if (ctx.descriptorPools[frameIndex] != VK_NULL_HANDLE && capacity >= targetCapacity)
		return vkResetDescriptorPool(device, ctx.descriptorPools[frameIndex], 0) == VK_SUCCESS;

	if (capacity > 0 && capacity <= (std::numeric_limits<u32>::max)() / 2)
		targetCapacity = (std::max)(targetCapacity, capacity * 2);

	VkDescriptorPoolSize poolSize{ VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, targetCapacity };
	VkDescriptorPoolCreateInfo poolInfo{};
	poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
	poolInfo.poolSizeCount = 1;
	poolInfo.pPoolSizes = &poolSize;
	poolInfo.maxSets = targetCapacity;

	VkDescriptorPool newPool = VK_NULL_HANDLE;
	VkResult result = vkCreateDescriptorPool(device, &poolInfo, nullptr, &newPool);

	if (result != VK_SUCCESS)
	{
		printf("Vulkan: Failed to grow descriptor pool to %u sets: %d\n", targetCapacity, result);

		if (ctx.descriptorPools[frameIndex] != VK_NULL_HANDLE)
		{
			return vkResetDescriptorPool(device, ctx.descriptorPools[frameIndex], 0) == VK_SUCCESS;
		}

		return false;
	}

	if (ctx.descriptorPools[frameIndex] != VK_NULL_HANDLE)
		vkDestroyDescriptorPool(device, ctx.descriptorPools[frameIndex], nullptr);

	ctx.descriptorPools[frameIndex] = newPool;
	ctx.descriptorPoolCapacities[frameIndex] = targetCapacity;

	return true;
}

// present implementation
bool presentSwapchainForWindowVk(void* sdlWindow)
{
	// flush any pending destroys at a safe point before creating/presenting swapchains.
	flushPendingSwapchainDestroys();

	// consume this frame's cached draw submission up front so failed acquires/recreations
	// cannot replay stale geometry during a later present
	DrawSubmission submission;
	auto submissionIter = g_drawSubmissions.find(sdlWindow);

	if (submissionIter != g_drawSubmissions.end())
	{
		submission = std::move(submissionIter->second);
		g_drawSubmissions.erase(submissionIter);
	}

	auto it = g_swapchains.find(sdlWindow);
	if (it == g_swapchains.end())
	{
		VkSurfaceKHR surface = VK_NULL_HANDLE;
		if (createSurfaceForSdlWindowVk(sdlWindow, &surface))
		{
			bool swapchainCreated = false;
			int w, h;
			SDL_GetWindowSizeInPixels((SDL_Window*)sdlWindow, &w, &h);
			if (w > 0 && h > 0)
			{
				swapchainCreated = createSwapchainForWindowVk(sdlWindow, surface, (u32)w, (u32)h, true);
				it = g_swapchains.find(sdlWindow);
			}

			if (!swapchainCreated || it == g_swapchains.end())
				destroySurfaceVk(surface);
		}
	}
	if (it == g_swapchains.end()) return false;
	SwapchainContext& ctx = it->second;
	if (!ctx.swapchain || ctx.extent.width == 0 || ctx.extent.height == 0) return false;

	// 1. wait for the host to finish using the synchronization objects for this frame index
	if (ctx.inFlightFences[ctx.currentFrame] == VK_NULL_HANDLE)
	{
		VkFenceCreateInfo fenceInfo{};
		fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
		fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

		if (vkCreateFence(device, &fenceInfo, nullptr, &ctx.inFlightFences[ctx.currentFrame]) != VK_SUCCESS)
		{
			printf("Vulkan: Failed to recreate in-flight fence for window %p\n", sdlWindow);
			return false;
		}
	}

	vkWaitForFences(device, 1, &ctx.inFlightFences[ctx.currentFrame], VK_TRUE, UINT64_MAX);

	// 2. acquire an image from the swapchain
	uint32_t imageIndex;

	// safe acquire semaphore handling: the vector may be empty in some partial/failed states.
	size_t semCount = ctx.imageAvailableSemaphores.size();
	VkSemaphore acquireSemaphore = VK_NULL_HANDLE;
	if (semCount > 0)
	{
		// ensure acquire index is in-range
		ctx.acquireSemIndex = ctx.acquireSemIndex % static_cast<uint32_t>(semCount);

		if (ctx.imageAvailableSemaphores[ctx.acquireSemIndex] == VK_NULL_HANDLE)
		{
			VkSemaphoreCreateInfo sciInfo{};
			sciInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

			if (vkCreateSemaphore(device, &sciInfo, nullptr, &ctx.imageAvailableSemaphores[ctx.acquireSemIndex]) != VK_SUCCESS)
			{
				printf("Vulkan: Failed to recreate acquire semaphore for window %p\n", sdlWindow);
				return false;
			}
		}

		acquireSemaphore = ctx.imageAvailableSemaphores[ctx.acquireSemIndex];
	}

	VkResult res = vkAcquireNextImageKHR(device, ctx.swapchain, UINT64_MAX, acquireSemaphore, VK_NULL_HANDLE, &imageIndex);

	if (res == VK_ERROR_OUT_OF_DATE_KHR)
	{
		vkDeviceWaitIdle(device);
		VkSurfaceKHR surface = ctx.surface;
		bool vSync = ctx.vSync;
		int w, h;
		SDL_GetWindowSizeInPixels((SDL_Window*)sdlWindow, &w, &h);
		if (w > 0 && h > 0)
		{
			// createSwapchainForWindowVk tears down the old swapchain itself
			createSwapchainForWindowVk(sdlWindow, surface, (u32)w, (u32)h, vSync);
		}
		return false;
	}
	else if (res != VK_SUCCESS && res != VK_SUBOPTIMAL_KHR)
	{
		printf("Vulkan: Failed to acquire swapchain image\n");
		return false;
	}

	// 3. synchronization for the acquired image
	if (ctx.imagesInFlight[imageIndex] != VK_NULL_HANDLE)
	{
		vkWaitForFences(device, 1, &ctx.imagesInFlight[imageIndex], VK_TRUE, UINT64_MAX);
	}
	// mark this image as now being in-flight with the current frame's fence
	ctx.imagesInFlight[imageIndex] = ctx.inFlightFences[ctx.currentFrame];

	// reset or grow the descriptor pool for the batches in this frame
	DrawSubmission* sub = &submission;
	u32 requiredDescriptorSets = sub ? (u32)sub->batches.size() : 0;
	bool descriptorPoolReady = ensureDescriptorPoolCapacity(ctx, ctx.currentFrame, requiredDescriptorSets);

	bool vertexDataReady = false;

	if (sub && !sub->vertices.empty())
	{
		if (ensureVertexBuffer(ctx, ctx.currentFrame, (u32)sub->vertices.size()))
		{
			// copy vertex data
			void* data = nullptr;
			VkDeviceSize bufferSize = sizeof(Vertex) * sub->vertices.size();

			if (vkMapMemory(device, ctx.vertexBufferMemories[ctx.currentFrame], 0, bufferSize, 0, &data) == VK_SUCCESS && data)
			{
				memcpy(data, sub->vertices.data(), (size_t)bufferSize);
				vkUnmapMemory(device, ctx.vertexBufferMemories[ctx.currentFrame]);
				vertexDataReady = true;
			}
		}
	}

	// record command buffer
	VkCommandBuffer commandBuffer = ctx.commandBuffers[ctx.currentFrame];
	vkResetFences(device, 1, &ctx.inFlightFences[ctx.currentFrame]);

	VkCommandBufferBeginInfo cbbi{};
	cbbi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	cbbi.flags = 0;
	vkBeginCommandBuffer(commandBuffer, &cbbi);

	VkClearValue clearValue{};
	clearValue.color = { { clearColor.r, clearColor.g, clearColor.b, clearColor.a } };

	VkRenderPassBeginInfo rpbi{};
	rpbi.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
	rpbi.renderPass = ctx.renderPass;
	rpbi.framebuffer = ctx.framebuffers[imageIndex];
	rpbi.renderArea.offset = { 0,0 };
	rpbi.renderArea.extent = ctx.extent;
	rpbi.clearValueCount = 1;
	rpbi.pClearValues = &clearValue;

	vkCmdBeginRenderPass(commandBuffer, &rpbi, VK_SUBPASS_CONTENTS_INLINE);

	if (sub && !sub->vertices.empty() && vertexDataReady && ctx.pipeline != VK_NULL_HANDLE)
	{
		vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, ctx.pipeline);

		VkViewport viewport{};
		viewport.x = 0.0f;
		viewport.y = 0.0f;
		viewport.width = (float)ctx.extent.width;
		viewport.height = (float)ctx.extent.height;
		viewport.minDepth = 0.0f;
		viewport.maxDepth = 1.0f;
		vkCmdSetViewport(commandBuffer, 0, 1, &viewport);

		VkRect2D scissor{};
		scissor.offset = { 0, 0 };
		scissor.extent = ctx.extent;
		vkCmdSetScissor(commandBuffer, 0, 1, &scissor);

		VkDeviceSize offsets[] = { 0 };
		vkCmdBindVertexBuffers(commandBuffer, 0, 1, &ctx.vertexBuffers[ctx.currentFrame], offsets);

		float pc[4] = { (float)ctx.extent.width, (float)ctx.extent.height, 0.0f, 0.0f };
		vkCmdPushConstants(commandBuffer, ctx.pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(pc), pc);

		for (size_t b = 0; b < sub->batches.size(); ++b)
		{
			RenderBatch& rb = sub->batches[b];
			if (rb.vertexCount == 0) continue;
			VkDescriptorSet descSet = VK_NULL_HANDLE;
			if (descriptorPoolReady && ctx.descriptorPools[ctx.currentFrame] != VK_NULL_HANDLE && ctx.descriptorSetLayout != VK_NULL_HANDLE)
			{
				VkDescriptorSetAllocateInfo dsai{};
				dsai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
				dsai.descriptorPool = ctx.descriptorPools[ctx.currentFrame];
				dsai.descriptorSetCount = 1;
				dsai.pSetLayouts = &ctx.descriptorSetLayout;
				if (vkAllocateDescriptorSets(device, &dsai, &descSet) == VK_SUCCESS)
				{
					VkDescriptorImageInfo imgInfo{};
					imgInfo.sampler = ctx.sampler;
					VkImageView view = VK_NULL_HANDLE;
					if (rb.texture)
					{
						VulkanTexture* vt = (VulkanTexture*)rb.texture;
						if (vt && vt->getView()) view = vt->getView();
					}
					if (view == VK_NULL_HANDLE && g_defaultWhiteTexture) view = g_defaultWhiteTexture->getView();
					imgInfo.imageView = view;
					imgInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

					VkWriteDescriptorSet wds{};
					wds.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
					wds.dstSet = descSet;
					wds.dstBinding = 0;
					wds.dstArrayElement = 0;
					wds.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
					wds.descriptorCount = 1;
					wds.pImageInfo = &imgInfo;
					vkUpdateDescriptorSets(device, 1, &wds, 0, nullptr);
					vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, ctx.pipelineLayout, 0, 1, &descSet, 0, nullptr);
				}
				else
				{
					static bool printedAllocate = false;
					if (!printedAllocate) { printf("Vulkan: Failed to allocate descriptor set for window %p\n", sdlWindow); printedAllocate = true; }
				}
			}

			if (descSet == VK_NULL_HANDLE)
				continue;

			vkCmdDraw(commandBuffer, rb.vertexCount, 1, rb.startVertexIndex, 0);
		}
	}

	vkCmdEndRenderPass(commandBuffer);
	vkEndCommandBuffer(commandBuffer);

	// submit: only wait on the acquire semaphore if we actually provided one
	VkPipelineStageFlags waitStages[] = { VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT };
	VkSubmitInfo submitInfo{};
	submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;

	if (acquireSemaphore != VK_NULL_HANDLE)
	{
		submitInfo.waitSemaphoreCount = 1;
		submitInfo.pWaitSemaphores = &acquireSemaphore;
		submitInfo.pWaitDstStageMask = waitStages;
	}
	else
	{
		submitInfo.waitSemaphoreCount = 0;
		submitInfo.pWaitSemaphores = nullptr;
		submitInfo.pWaitDstStageMask = nullptr;
	}

	submitInfo.commandBufferCount = 1;
	submitInfo.pCommandBuffers = &commandBuffer;

	// use the render-finished semaphore for THIS acquired image (unique per-image)
	VkSemaphore signalSem = VK_NULL_HANDLE;
	if (!ctx.renderFinishedSemaphores.empty() && imageIndex < ctx.renderFinishedSemaphores.size())
		signalSem = ctx.renderFinishedSemaphores[imageIndex];

	if (signalSem != VK_NULL_HANDLE)
	{
		submitInfo.signalSemaphoreCount = 1;
		submitInfo.pSignalSemaphores = &signalSem;
	}
	else
	{
		submitInfo.signalSemaphoreCount = 0;
		submitInfo.pSignalSemaphores = nullptr;
	}

	if (vkQueueSubmit(graphicsQueue, 1, &submitInfo, ctx.inFlightFences[ctx.currentFrame]) != VK_SUCCESS)
	{
		printf("Vulkan: Failed to submit command buffer for window %p\n", sdlWindow);

		// the fence was reset before submission; replace it with a signaled fence so
		// the next present does not wait forever on a submission that never happened
		VkFence brokenFence = ctx.inFlightFences[ctx.currentFrame];
		VkFenceCreateInfo fenceInfo{};
		fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
		fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
		VkFence replacementFence = VK_NULL_HANDLE;

		if (vkCreateFence(device, &fenceInfo, nullptr, &replacementFence) == VK_SUCCESS)
		{
			ctx.inFlightFences[ctx.currentFrame] = replacementFence;
			if (brokenFence != VK_NULL_HANDLE)
				vkDestroyFence(device, brokenFence, nullptr);
		}
		else
		{
			// clear the broken slot; the next present recreates the fence
			ctx.inFlightFences[ctx.currentFrame] = VK_NULL_HANDLE;
			if (brokenFence != VK_NULL_HANDLE)
				vkDestroyFence(device, brokenFence, nullptr);
		}

		// the acquired semaphore was not consumed by the failed submit, so retire it
		// instead of reusing a possibly signaled semaphore on the next acquire
		if (acquireSemaphore != VK_NULL_HANDLE
			&& ctx.acquireSemIndex < ctx.imageAvailableSemaphores.size())
		{
			VkSemaphoreCreateInfo sciInfo{};
			sciInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
			VkSemaphore replacementSemaphore = VK_NULL_HANDLE;

			ctx.retiredAcquireSemaphores.push_back(acquireSemaphore);

			if (vkCreateSemaphore(device, &sciInfo, nullptr, &replacementSemaphore) == VK_SUCCESS)
				ctx.imageAvailableSemaphores[ctx.acquireSemIndex] = replacementSemaphore;
			else
				ctx.imageAvailableSemaphores[ctx.acquireSemIndex] = VK_NULL_HANDLE;
		}

		for (auto& inFlightFence : ctx.imagesInFlight)
		{
			if (inFlightFence == brokenFence || inFlightFence == replacementFence)
				inFlightFence = VK_NULL_HANDLE;
		}

		return false;
	}

	VkPresentInfoKHR presentInfo{};
	presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;

	// present should wait on the SAME render-finished semaphore for this image
	if (signalSem != VK_NULL_HANDLE)
	{
		presentInfo.waitSemaphoreCount = 1;
		presentInfo.pWaitSemaphores = &signalSem;
	}
	else
	{
		presentInfo.waitSemaphoreCount = 0;
		presentInfo.pWaitSemaphores = nullptr;
	}

	presentInfo.swapchainCount = 1;
	VkSwapchainKHR sc = ctx.swapchain;
	presentInfo.pSwapchains = &sc;
	presentInfo.pImageIndices = &imageIndex;
	presentInfo.pResults = nullptr;

	VkResult pres = vkQueuePresentKHR(graphicsQueue, &presentInfo);
	if (pres == VK_ERROR_OUT_OF_DATE_KHR || pres == VK_SUBOPTIMAL_KHR)
	{
		vkDeviceWaitIdle(device);
		VkSurfaceKHR surface = ctx.surface;
		bool vSync = ctx.vSync;
		int w, h;
		SDL_GetWindowSizeInPixels((SDL_Window*)sdlWindow, &w, &h);
		if (w > 0 && h > 0)
		{
			// createSwapchainForWindowVk tears down the old swapchain (which
			// invalidates this local context reference) so end the frame here
			createSwapchainForWindowVk(sdlWindow, surface, (u32)w, (u32)h, vSync);
			return true;
		}
	}
	else if (pres != VK_SUCCESS)
	{
		printf("Vulkan: Failed to present swapchain image %d\n", pres);
		return false;
	}

	ctx.currentFrame = (ctx.currentFrame + 1) % HUI_VK_MAX_FRAMES_IN_FLIGHT;
	// contextUpdate the acquisition index only if we have semaphores
	if (semCount > 0)
	{
		ctx.acquireSemIndex = (ctx.acquireSemIndex + 1) % static_cast<uint32_t>(semCount);
	}
	return true;
}

// set default white texture handle (optional)
void setDefaultWhiteTextureVk(VulkanTexture* tex)
{
	if (g_defaultWhiteTexture && g_defaultWhiteTextureOwned && g_defaultWhiteTexture != tex)
		delete g_defaultWhiteTexture;

	g_defaultWhiteTexture = tex;
	g_defaultWhiteTextureOwned = false;
}

bool initVulkan(Services& services)
{
	printf("Initializing HorusUI Vulkan provider...\n");

	// application info
	VkApplicationInfo appInfo{};
	appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
	appInfo.pApplicationName = "Horus UI";
	appInfo.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
	appInfo.pEngineName = "Horus UI Engine";
	appInfo.engineVersion = VK_MAKE_VERSION(1, 0, 0);
	appInfo.apiVersion = VK_API_VERSION_1_0;

	// sdl instance extensions
	Uint32 sdlExtCount = 0;
	const char* const* sdlExts = SDL_Vulkan_GetInstanceExtensions(&sdlExtCount);
	if (!sdlExts)
	{
		printf("SDL_Vulkan_GetInstanceExtensions failed: %s\n", SDL_GetError());
		return false;
	}

	std::vector<const char*> extensions;
	for (Uint32 i = 0; i < sdlExtCount; ++i)
		extensions.push_back(sdlExts[i]);

	// request debug utils only when the loader exposes it
	bool hasDebugUtilsExtension = false;
	uint32_t availableInstanceExtensionCount = 0;

	if (vkEnumerateInstanceExtensionProperties(nullptr, &availableInstanceExtensionCount, nullptr) == VK_SUCCESS
		&& availableInstanceExtensionCount > 0)
	{
		std::vector<VkExtensionProperties> availableExtensions(availableInstanceExtensionCount);

		if (vkEnumerateInstanceExtensionProperties(nullptr, &availableInstanceExtensionCount, availableExtensions.data()) == VK_SUCCESS)
		{
			for (const auto& availableExtension : availableExtensions)
			{
				if (strcmp(availableExtension.extensionName, VK_EXT_DEBUG_UTILS_EXTENSION_NAME) == 0)
				{
					hasDebugUtilsExtension = true;
					break;
				}
			}
		}
	}

	if (hasDebugUtilsExtension)
		extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);

	// validation layer request only in debug builds, but gracefully fall back
	const char* validationLayer = "VK_LAYER_KHRONOS_validation";
	bool requestValidation =
#if defined(_DEBUG) || defined(DEBUG)
		true;
#else
		false;
#endif

	bool enableValidation = false;
	uint32_t layerCount = 0;
	if (vkEnumerateInstanceLayerProperties(&layerCount, nullptr) == VK_SUCCESS && layerCount > 0)
	{
		std::vector<VkLayerProperties> availableLayers(layerCount);
		vkEnumerateInstanceLayerProperties(&layerCount, availableLayers.data());
		for (auto& layer : availableLayers)
		{
			if (strcmp(layer.layerName, validationLayer) == 0)
			{
				enableValidation = requestValidation;
				break;
			}
		}
	}

	if (requestValidation && !enableValidation)
	{
		printf("Vulkan: validation layer requested but not available. Continuing without validation.\n");
	}

	VkInstanceCreateInfo createInfo{};
	createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
	createInfo.pApplicationInfo = &appInfo;
	createInfo.enabledExtensionCount = (uint32_t)extensions.size();
	createInfo.ppEnabledExtensionNames = extensions.data();

	VkDebugUtilsMessengerCreateInfoEXT debugCreateInfo{};
	if (enableValidation)
	{
		createInfo.enabledLayerCount = 1;
		createInfo.ppEnabledLayerNames = &validationLayer;

		if (hasDebugUtilsExtension)
		{
			debugCreateInfo.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
			debugCreateInfo.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
			debugCreateInfo.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
			debugCreateInfo.pfnUserCallback = debugCallback;
			debugCreateInfo.pUserData = nullptr;
			createInfo.pNext = (VkDebugUtilsMessengerCreateInfoEXT*)&debugCreateInfo;
		}
	}
	else createInfo.enabledLayerCount = 0;

	if (vkCreateInstance(&createInfo, nullptr, &instance) != VK_SUCCESS)
	{
		printf("Failed to create Vulkan instance!\n");
		return false;
	}

	if (enableValidation && hasDebugUtilsExtension)
	{
		if (createDebugUtilsMessengerEXT(instance, &debugCreateInfo, nullptr, &debugMessenger) != VK_SUCCESS)
		{
			printf("Failed to set up debug messenger!\n");
			debugMessenger = VK_NULL_HANDLE;
		}
	}

	// pick physical device
	uint32_t deviceCount = 0;
	vkEnumeratePhysicalDevices(instance, &deviceCount, nullptr);
	if (deviceCount == 0)
	{
		printf("Failed to find GPUs with Vulkan support!\n");
		shutdownVulkan(services);
		return false;
	}
	std::vector<VkPhysicalDevice> devices(deviceCount);
	vkEnumeratePhysicalDevices(instance, &deviceCount, devices.data());

	struct DeviceCandidate {
		VkPhysicalDevice dev;
		int score;
		std::string name;
	};
	std::vector<DeviceCandidate> candidates;

	for (const auto& dev : devices) {
		VkPhysicalDeviceProperties props;
		vkGetPhysicalDeviceProperties(dev, &props);
		VkPhysicalDeviceFeatures feats;
		vkGetPhysicalDeviceFeatures(dev, &feats);

		int score = 0;
		if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) score += 1000;
		if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) score += 500;
		score += props.limits.maxImageDimension2D / 100;

		candidates.push_back({ dev, score, props.deviceName });
	}

	std::sort(candidates.begin(), candidates.end(), [](const DeviceCandidate& a, const DeviceCandidate& b) {
		return a.score > b.score;
	});

	if (!candidates.empty()) {
		physicalDevice = candidates[0].dev;
		printf("Selected GPU: %s (score=%d)\n", candidates[0].name.c_str(), candidates[0].score);
	}
	else {
		printf("Failed to find a suitable Vulkan physical device!\n");
		shutdownVulkan(services);
		return false;
	}

	// find queue family
	uint32_t queueFamilyCount = 0;
	vkGetPhysicalDeviceQueueFamilyProperties(physicalDevice, &queueFamilyCount, nullptr);
	std::vector<VkQueueFamilyProperties> queueFamilies(queueFamilyCount);
	vkGetPhysicalDeviceQueueFamilyProperties(physicalDevice, &queueFamilyCount, queueFamilies.data());
	bool validQueueFound = false;
	for (uint32_t i = 0; i < queueFamilyCount; i++)
	{
		if (queueFamilies[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)
		{
			graphicsQueueFamilyIndex = i;
			validQueueFound = true;
			break;
		}
	}
	if (!validQueueFound) { printf("Failed to find a Vulkan graphics queue family!\n"); shutdownVulkan(services); return false; }

	// create logical device (enable swapchain extension)
	float queuePriority = 1.0f;
	VkDeviceQueueCreateInfo queueCreateInfo{};
	queueCreateInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
	queueCreateInfo.queueFamilyIndex = graphicsQueueFamilyIndex;
	queueCreateInfo.queueCount = 1;
	queueCreateInfo.pQueuePriorities = &queuePriority;

	const char* deviceExtensions[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };

	VkPhysicalDeviceFeatures deviceFeatures{};
	VkDeviceCreateInfo deviceCreateInfo{};
	deviceCreateInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
	deviceCreateInfo.pQueueCreateInfos = &queueCreateInfo;
	deviceCreateInfo.queueCreateInfoCount = 1;
	deviceCreateInfo.pEnabledFeatures = &deviceFeatures;
	deviceCreateInfo.enabledExtensionCount = 1;
	deviceCreateInfo.ppEnabledExtensionNames = deviceExtensions;

	if (vkCreateDevice(physicalDevice, &deviceCreateInfo, nullptr, &device) != VK_SUCCESS)
	{
		printf("Failed to create Vulkan logical device!\n");
		device = VK_NULL_HANDLE;
		shutdownVulkan(services);
		return false;
	}

	vkGetDeviceQueue(device, graphicsQueueFamilyIndex, 0, &graphicsQueue);

	VkCommandPoolCreateInfo poolInfo{};
	poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
	poolInfo.queueFamilyIndex = graphicsQueueFamilyIndex;
	poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;

	if (vkCreateCommandPool(device, &poolInfo, nullptr, &commandPool) != VK_SUCCESS)
	{
		printf("Failed to create Vulkan command pool!\n");
		commandPool = VK_NULL_HANDLE;
		shutdownVulkan(services);
		return false;
	}

	// hook services
	services.setViewport = setViewport;
	services.clearBackbuffer = clearBackbuffer;
	services.draw = draw;
	services.getGfxApiName = []() -> const char* { return "Vulkan"; };

	// create default white texture for batches without a texture
	Rgba32 white = 0xFFFFFFFF;
	g_defaultWhiteTexture = new VulkanTexture(1, 1, &white);
	g_defaultWhiteTextureOwned = true;

	printf("Vulkan Backend initialized successfully.\n");
	return true;
}

void shutdownVulkan(Services& services)
{
	// schedule destroy for all swapchains and remember their surfaces so they can
	// be destroyed after the swapchains are gone
	std::vector<VkSurfaceKHR> surfaces;
	for (auto it = g_swapchains.begin(); it != g_swapchains.end(); ++it)
	{
		VkSurfaceKHR surface = it->second.surface;
		if (surface != VK_NULL_HANDLE && std::find(surfaces.begin(), surfaces.end(), surface) == surfaces.end())
			surfaces.push_back(surface);

		destroySwapchainForWindowVk(it->first);
	}
	// flush scheduled destroys now (will perform waits and actual vkDestroySwapchainKHR)
	flushPendingSwapchainDestroys();

	for (VkSurfaceKHR surface : surfaces)
		destroySurfaceVk(surface);

	// per-window draw data must not outlive the swapchains / device
	g_drawSubmissions.clear();

	if (device != VK_NULL_HANDLE)
	{
		vkDeviceWaitIdle(device);

		// free format-shared objects only after every swapchain is gone
		destroySharedResources();

		if (g_defaultWhiteTexture && g_defaultWhiteTextureOwned)
		{
			delete g_defaultWhiteTexture;
			g_defaultWhiteTexture = nullptr;
			g_defaultWhiteTextureOwned = false;
		}

		if (commandPool != VK_NULL_HANDLE) {
			vkDestroyCommandPool(device, commandPool, nullptr);
			commandPool = VK_NULL_HANDLE;
		}

		vkDestroyDevice(device, nullptr);
		device = VK_NULL_HANDLE;
	}

	if (debugMessenger != VK_NULL_HANDLE)
	{
		destroyDebugUtilsMessengerEXT(instance, debugMessenger, nullptr);
		debugMessenger = VK_NULL_HANDLE;
	}

	if (instance != VK_NULL_HANDLE)
	{
		vkDestroyInstance(instance, nullptr);
		instance = VK_NULL_HANDLE;
	}

	services.setViewport = nullptr;
	services.clearBackbuffer = nullptr;
	services.draw = nullptr;
	services.getGfxApiName = nullptr;
}

bool isVulkanInitialized()
{
	return instance != VK_NULL_HANDLE && device != VK_NULL_HANDLE;
}

bool createSurfaceForSdlWindowVk(void* sdlWindowVoid, VkSurfaceKHR* outSurface)
{
	if (!isVulkanInitialized() || !sdlWindowVoid || !outSurface)
		return false;

	SDL_Window* sdlWindow = (SDL_Window*)sdlWindowVoid;

	VkSurfaceKHR surface = VK_NULL_HANDLE;
	if (!SDL_Vulkan_CreateSurface(sdlWindow, instance, nullptr, &surface))
	{
		//printf("SDL_Vulkan_CreateSurface failed: %s\n", SDL_GetError());
		return false;
	}

	VkBool32 supported = VK_FALSE;
	if (vkGetPhysicalDeviceSurfaceSupportKHR(physicalDevice, graphicsQueueFamilyIndex, surface, &supported) != VK_SUCCESS || !supported)
	{
		printf("VkSurface is not supported by the selected physical device/queue family\n");
		SDL_Vulkan_DestroySurface(instance, surface, nullptr);
		return false;
	}

	*outSurface = surface;
	return true;
}

void destroySurfaceVk(VkSurfaceKHR surface)
{
	if (surface == VK_NULL_HANDLE || instance == VK_NULL_HANDLE) return;

	// ensure any swapchains created for this surface are destroyed first to satisfy the Vulkan spec
	// (all VkSwapchainKHR objects created for a VkSurfaceKHR must be destroyed prior to destroying the surface.)
	for (auto it = g_swapchains.begin(); it != g_swapchains.end(); )
	{
		if (it->second.surface == surface)
		{
			void* wnd = it->first;
			// remove any scheduled deferred destroy for this window (we will destroy immediately here)
			g_pendingSwapchainDestroys.erase(std::remove(g_pendingSwapchainDestroys.begin(), g_pendingSwapchainDestroys.end(), wnd), g_pendingSwapchainDestroys.end());
			// perform immediate destroy (this waits on fences / device idle internally)
			destroySwapchainForWindowImmediate(wnd);
			// restart iteration since destroySwapchainForWindowImmediate erases entries
			it = g_swapchains.begin();
		}
		else
		{
			++it;
		}
	}

	// also flush any other pending destroys to be safe
	flushPendingSwapchainDestroys();

	// now safe to destroy the surface
	SDL_Vulkan_DestroySurface(instance, surface, nullptr);
}

// Destroys everything created for a window: its swapchain, any surface the backend
// created internally, and the caller owned surface (which may be null). Each surface
// is destroyed at most once, and it always happens after its swapchain.
void destroyWindowResourcesVk(void* sdlWindow, VkSurfaceKHR ownedSurface)
{
	// we destroy synchronously now, so drop any scheduled deferred destroy for this window
	g_pendingSwapchainDestroys.erase(std::remove(g_pendingSwapchainDestroys.begin(), g_pendingSwapchainDestroys.end(), sdlWindow), g_pendingSwapchainDestroys.end());

	VkSurfaceKHR internalSurface = VK_NULL_HANDLE;
	auto it = g_swapchains.find(sdlWindow);

	if (it != g_swapchains.end())
	{
		internalSurface = it->second.surface;
		destroySwapchainForWindowImmediate(sdlWindow);
	}

	g_drawSubmissions.erase(sdlWindow);

	// surface created internally by presentSwapchainForWindowVk, not owned by the caller
	if (internalSurface != VK_NULL_HANDLE && internalSurface != ownedSurface)
		destroySurfaceVk(internalSurface);

	if (ownedSurface != VK_NULL_HANDLE)
		destroySurfaceVk(ownedSurface);
}

}