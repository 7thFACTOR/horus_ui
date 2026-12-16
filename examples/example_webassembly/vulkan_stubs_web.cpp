#include "sdl3_input.h"
#include "vulkan_graphics.h"

// the SDL backend references the Vulkan helpers in runtime branches; the web build
// only uses WebGL, so provide inert stubs to satisfy the linker
namespace hui
{
bool isVulkanInitialized()
{
	return false;
}

void resizeSwapchainForSdlWindowVk(void* sdlWindow)
{
}

void setCurrentWindowVk(void* sdlWindow)
{
}

bool createSurfaceForSdlWindowVk(void* sdlWindow, VkSurfaceKHR* outSurface)
{
	return false;
}

bool createSwapchainForWindowVk(void* sdlWindow, VkSurfaceKHR surface, u32 width, u32 height, bool vSync)
{
	return false;
}

bool presentSwapchainForWindowVk(void* sdlWindow)
{
	return false;
}

void destroyWindowResourcesVk(void* sdlWindow, VkSurfaceKHR ownedSurface)
{
}

}
