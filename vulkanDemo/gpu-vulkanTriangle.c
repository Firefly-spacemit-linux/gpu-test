/* Minimal Vulkan rotating-color triangle demo
 * Requires Vulkan SDK. Built with CMake.
 * This is intentionally small and omits many production checks; it's for demo/testing.
 * Modified to use EGL/Wayland instead of GLFW
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdbool.h>
#include <unistd.h>
#include <assert.h>
#include <sys/time.h>

// Include Vulkan first to avoid conflicts
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_wayland.h>

// Wayland and EGL headers
#include <wayland-client.h>
#include <wayland-egl.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>

#include "xdg-shell-client-protocol.h"
#include "vulkan_utils.h"
// Include utils_egl header
#include "utils_egl.h"

static const char *VERT_SPV_INSTALL = "/usr/data/vert.spv";
static const char *FRAG_SPV_INSTALL = "/usr/data/frag.spv";
static const char *VERT_SPV_LOCAL = "vert.spv";
static const char *FRAG_SPV_LOCAL = "frag.spv";

// Simple helper to read SPIR-V file
char *read_file(const char *path, size_t *out_size) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = malloc(size);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, size, f) != (size_t)size) { free(buf); fclose(f); return NULL; }
    fclose(f);
    *out_size = size;
    return buf;
}

// Try to read SPV file: first from install path, then fallback to local path
char *read_spv_file(const char *install_path, const char *local_path, size_t *out_size) {
    char *buf = read_file(install_path, out_size);
    if (buf) return buf;
    return read_file(local_path, out_size);
}

// Cleanup function to properly free all allocated resources
void cleanup_resources(VulkanAppState* appState, struct Window* window) {
    if (appState->device != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(appState->device);
        
        if (appState->inFlightFence != VK_NULL_HANDLE) vkDestroyFence(appState->device, appState->inFlightFence, NULL);
        if (appState->imageAvailableSemaphore != VK_NULL_HANDLE) vkDestroySemaphore(appState->device, appState->imageAvailableSemaphore, NULL);
        if (appState->renderFinishedSemaphore != VK_NULL_HANDLE) vkDestroySemaphore(appState->device, appState->renderFinishedSemaphore, NULL);
        
        if (appState->commandPool != VK_NULL_HANDLE) vkDestroyCommandPool(appState->device, appState->commandPool, NULL);
        
        if (appState->vertexBuffer != VK_NULL_HANDLE) vkDestroyBuffer(appState->device, appState->vertexBuffer, NULL);
        if (appState->vertexBufferMemory != VK_NULL_HANDLE) vkFreeMemory(appState->device, appState->vertexBufferMemory, NULL);
        
        if (appState->graphicsPipeline != VK_NULL_HANDLE) vkDestroyPipeline(appState->device, appState->graphicsPipeline, NULL);
        if (appState->pipelineLayout != VK_NULL_HANDLE) vkDestroyPipelineLayout(appState->device, appState->pipelineLayout, NULL);
        if (appState->renderPass != VK_NULL_HANDLE) vkDestroyRenderPass(appState->device, appState->renderPass, NULL);
        
        if (appState->vertShaderModule != VK_NULL_HANDLE) vkDestroyShaderModule(appState->device, appState->vertShaderModule, NULL);
        if (appState->fragShaderModule != VK_NULL_HANDLE) vkDestroyShaderModule(appState->device, appState->fragShaderModule, NULL);
        
        if (appState->swapChainFramebuffers) {
            for (uint32_t i = 0; i < appState->swapChainImageCount; i++) {
                if (appState->swapChainFramebuffers[i] != VK_NULL_HANDLE) 
                    vkDestroyFramebuffer(appState->device, appState->swapChainFramebuffers[i], NULL);
            }
            free(appState->swapChainFramebuffers);
        }
        
        if (appState->depthImageView != VK_NULL_HANDLE) vkDestroyImageView(appState->device, appState->depthImageView, NULL);
        if (appState->depthImage != VK_NULL_HANDLE) vkDestroyImage(appState->device, appState->depthImage, NULL);
        if (appState->depthImageMemory != VK_NULL_HANDLE) vkFreeMemory(appState->device, appState->depthImageMemory, NULL);
        
        if (appState->swapChainImageViews) {
            for (uint32_t i = 0; i < appState->swapChainImageCount; i++) {
                if (appState->swapChainImageViews[i] != VK_NULL_HANDLE) 
                    vkDestroyImageView(appState->device, appState->swapChainImageViews[i], NULL);
            }
            free(appState->swapChainImageViews);
        }
    }
    
    if (appState->swapChain != VK_NULL_HANDLE) vkDestroySwapchainKHR(appState->device, appState->swapChain, NULL);
    
    if (appState->surface != VK_NULL_HANDLE) vkDestroySurfaceKHR(appState->instance, appState->surface, NULL);
    if (appState->device != VK_NULL_HANDLE) vkDestroyDevice(appState->device, NULL);
    if (appState->instance != VK_NULL_HANDLE) vkDestroyInstance(appState->instance, NULL);
    
    free(appState->swapChainImages);
}

// Create Vulkan surface from Wayland surface
static VkResult create_vulkan_surface(VulkanAppState* appState, struct Window* window) {
    VkWaylandSurfaceCreateInfoKHR surfaceCreateInfo = {0};
    surfaceCreateInfo.sType = VK_STRUCTURE_TYPE_WAYLAND_SURFACE_CREATE_INFO_KHR;
    surfaceCreateInfo.display = window->display->display;
    surfaceCreateInfo.surface = window->surface;
    
    return vkCreateWaylandSurfaceKHR(appState->instance, &surfaceCreateInfo, NULL, &appState->surface);
}

// Function to print FPS statistics
void print_fps(VulkanAppState* appState) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    double currentTime = tv.tv_sec + tv.tv_usec / 1000000.0;
    appState->frameCount++;
    
    // Initialize lastFpsTime on first call
    if (appState->lastFpsTime == 0.0) {
        appState->lastFpsTime = currentTime;
        return;
    }
    
    // Set default benchmark interval if not set
    if (appState->benchmarkInterval == 0) {
        appState->benchmarkInterval = 5; // Print FPS every 5 seconds
    }
    
    // Check if it's time to print FPS
    if (currentTime - appState->lastFpsTime > appState->benchmarkInterval) {
        double fps = (double)appState->frameCount / (currentTime - appState->lastFpsTime);
        printf("%d frames in %d seconds: %.2f fps\n", 
               appState->frameCount, 
               appState->benchmarkInterval, 
               fps);
        
        // Reset counters
        appState->lastFpsTime = currentTime;
        appState->frameCount = 0;
    }
}

int main(void) {
    VulkanAppState appState = {0}; // Initialize all members to VK_NULL_HANDLE/0
    struct Display display = {0};
    struct Window window = {0};
    
    // Initialize window using utils_egl functions
    window.geometry.width = 800;
    window.geometry.height = 600;
    window.window_size.width = 800;
    window.window_size.height = 600;
    window.display = &display;
    display.window = &window; // Set the window pointer in display
    
    // Create window using utils_egl
    if (create_window(&window, &display, 0) < 0) {
        fprintf(stderr, "Failed to create window\n");
        cleanup_resources(&appState, NULL);
        return 1;
    }

    VkResult res;

    // Create Vulkan instance
    VkApplicationInfo appInfo = {0};
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName = "VulkanTriangle";
    appInfo.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
    appInfo.pEngineName = "NoEngine";
    appInfo.engineVersion = VK_MAKE_VERSION(1, 0, 0);
    appInfo.apiVersion = VK_API_VERSION_1_0;

    // Required extensions for Wayland
    const char *instanceExts[] = { 
        VK_KHR_SURFACE_EXTENSION_NAME,
        VK_KHR_WAYLAND_SURFACE_EXTENSION_NAME
    };

    // Check if the required extensions are supported
    uint32_t extensionCount = 0;
    vkEnumerateInstanceExtensionProperties(NULL, &extensionCount, NULL);
    VkExtensionProperties *extensions = malloc(sizeof(VkExtensionProperties) * extensionCount);
    vkEnumerateInstanceExtensionProperties(NULL, &extensionCount, extensions);
    
    bool waylandSurfaceSupported = false;
    for (uint32_t i = 0; i < extensionCount; i++) {
        if (strcmp(extensions[i].extensionName, VK_KHR_WAYLAND_SURFACE_EXTENSION_NAME) == 0) {
            waylandSurfaceSupported = true;
            break;
        }
    }
    free(extensions);
    
    if (!waylandSurfaceSupported) {
        fprintf(stderr, "VK_KHR_wayland_surface extension not supported\n");
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }

    VkInstanceCreateInfo instInfo = {0};
    instInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    instInfo.pApplicationInfo = &appInfo;
    instInfo.enabledExtensionCount = 2;
    instInfo.ppEnabledExtensionNames = instanceExts;

    res = vkCreateInstance(&instInfo, NULL, &appState.instance);
    if (res != VK_SUCCESS) {
        fprintf(stderr, "vkCreateInstance failed: %d\n", res);
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }

    // Create surface
    res = create_vulkan_surface(&appState, &window);
    if (res != VK_SUCCESS) {
        fprintf(stderr, "Failed to create surface: %d\n", res);
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }

    // Pick physical device
    uint32_t gpuCount = 0;
    vkEnumeratePhysicalDevices(appState.instance, &gpuCount, NULL);
    if (gpuCount == 0) { 
        fprintf(stderr, "No GPU found\n"); 
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1; 
    }
    VkPhysicalDevice *gpus = malloc(sizeof(VkPhysicalDevice) * gpuCount);
    if (!gpus) {
        fprintf(stderr, "Failed to allocate memory for GPUs\n");
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }
    res = vkEnumeratePhysicalDevices(appState.instance, &gpuCount, gpus);
    if (res != VK_SUCCESS) {
        fprintf(stderr, "Failed to enumerate physical devices: %d\n", res);
        free(gpus);
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }
    appState.physicalDevice = gpus[0];
    free(gpus);

    // Find queue family that supports graphics and present
    uint32_t queueCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(appState.physicalDevice, &queueCount, NULL);
    VkQueueFamilyProperties *qprops = malloc(sizeof(VkQueueFamilyProperties) * queueCount);
    if (!qprops) {
        fprintf(stderr, "Failed to allocate memory for queue properties\n");
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }
    vkGetPhysicalDeviceQueueFamilyProperties(appState.physicalDevice, &queueCount, qprops);
    int graphicsIndex = -1;
    for (uint32_t i = 0; i < queueCount; ++i) {
        VkBool32 present = 0;
        vkGetPhysicalDeviceSurfaceSupportKHR(appState.physicalDevice, i, appState.surface, &present);
        if ((qprops[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present) { graphicsIndex = i; break; }
    }
    free(qprops);
    if (graphicsIndex < 0) { 
        fprintf(stderr, "No suitable queue\n"); 
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1; 
    }

    float qprio = 1.0f;
    VkDeviceQueueCreateInfo qinfo = {0};
    qinfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    qinfo.queueFamilyIndex = graphicsIndex;
    qinfo.queueCount = 1;
    qinfo.pQueuePriorities = &qprio;

    VkDeviceCreateInfo devInfo = {0};
    devInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    devInfo.queueCreateInfoCount = 1;
    devInfo.pQueueCreateInfos = &qinfo;

    // enable surface extension for present
    const char *devExts[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
    devInfo.enabledExtensionCount = 1;
    devInfo.ppEnabledExtensionNames = devExts;

    res = vkCreateDevice(appState.physicalDevice, &devInfo, NULL, &appState.device);
    if (res != VK_SUCCESS) { 
        fprintf(stderr, "vkCreateDevice failed: %d\n", res); 
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1; 
    }

    vkGetDeviceQueue(appState.device, graphicsIndex, 0, &appState.graphicsQueue);

    // Create swapchain
    VkSurfaceCapabilitiesKHR caps;
    res = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(appState.physicalDevice, appState.surface, &caps);
    if (res != VK_SUCCESS) {
        fprintf(stderr, "Failed to get surface capabilities: %d\n", res);
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }

    // Find surface format with alpha channel support for transparent window
    uint32_t fmtCount = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(appState.physicalDevice, appState.surface, &fmtCount, NULL);
    VkSurfaceFormatKHR *fmts = malloc(sizeof(VkSurfaceFormatKHR) * fmtCount);
    if (!fmts) {
        fprintf(stderr, "Failed to allocate memory for surface formats\n");
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }
    vkGetPhysicalDeviceSurfaceFormatsKHR(appState.physicalDevice, appState.surface, &fmtCount, fmts);
    
    // Prefer format with alpha channel support
    VkSurfaceFormatKHR format;
    bool foundAlphaFormat = false;
    for (uint32_t i = 0; i < fmtCount; i++) {
        if (fmts[i].format == VK_FORMAT_B8G8R8A8_UNORM || 
            fmts[i].format == VK_FORMAT_R8G8B8A8_UNORM) {
            format = fmts[i];
            foundAlphaFormat = true;
            break;
        }
    }
    
    // If no alpha format found, use the first available format
    if (!foundAlphaFormat) {
        format = fmts[0];
    }
    free(fmts);

    VkExtent2D extent = {800, 600};
    if (caps.currentExtent.width != UINT32_MAX) extent = caps.currentExtent;

    VkSwapchainCreateInfoKHR scinfo = {0};
    scinfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    scinfo.surface = appState.surface;
    scinfo.minImageCount = caps.minImageCount + 1;
    scinfo.imageFormat = format.format;
    scinfo.imageColorSpace = format.colorSpace;
    scinfo.imageExtent = extent;
    scinfo.imageArrayLayers = 1;
    scinfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    scinfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    scinfo.preTransform = caps.currentTransform;
    scinfo.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    scinfo.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    scinfo.clipped = VK_TRUE;

    res = vkCreateSwapchainKHR(appState.device, &scinfo, NULL, &appState.swapChain);
    if (res != VK_SUCCESS) { 
        fprintf(stderr, "swapchain create failed %d\n", res); 
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1; 
    }

    vkGetSwapchainImagesKHR(appState.device, appState.swapChain, &appState.swapChainImageCount, NULL);
    appState.swapChainImages = malloc(sizeof(VkImage) * appState.swapChainImageCount);
    if (!appState.swapChainImages) {
        fprintf(stderr, "Failed to allocate memory for swapchain images\n");
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }
    vkGetSwapchainImagesKHR(appState.device, appState.swapChain, &appState.swapChainImageCount, appState.swapChainImages);

    // Create image views
    appState.swapChainImageViews = malloc(sizeof(VkImageView) * appState.swapChainImageCount);
    if (!appState.swapChainImageViews) {
        fprintf(stderr, "Failed to allocate memory for image views\n");
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }
    for (uint32_t i = 0; i < appState.swapChainImageCount; ++i) {
        appState.swapChainImageViews[i] = VK_NULL_HANDLE;
    }
    
    for (uint32_t i = 0; i < appState.swapChainImageCount; ++i) {
        VkImageViewCreateInfo iv = {0};
        iv.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        iv.image = appState.swapChainImages[i];
        iv.viewType = VK_IMAGE_VIEW_TYPE_2D;
        iv.format = format.format;
        iv.components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
        iv.components.g = VK_COMPONENT_SWIZZLE_IDENTITY;
        iv.components.b = VK_COMPONENT_SWIZZLE_IDENTITY;
        iv.components.a = VK_COMPONENT_SWIZZLE_IDENTITY;
        iv.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        iv.subresourceRange.baseMipLevel = 0;
        iv.subresourceRange.levelCount = 1;
        iv.subresourceRange.baseArrayLayer = 0;
        iv.subresourceRange.layerCount = 1;
        res = vkCreateImageView(appState.device, &iv, NULL, &appState.swapChainImageViews[i]);
        if (res != VK_SUCCESS) {
            fprintf(stderr, "Failed to create image view %d: %d\n", i, res);
            cleanup_resources(&appState, &window);
            destroy_window(&window, &display);
            return 1;
        }
    }

    // Create render pass with depth attachment
    VkAttachmentDescription atts[2] = {0};
    // Color attachment with transparency support
    atts[0].format = format.format;
    atts[0].samples = VK_SAMPLE_COUNT_1_BIT;
    atts[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    atts[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    atts[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    atts[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    atts[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    atts[0].finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    // Ensure color attachment supports alpha channel
    atts[0].flags = 0;
    
    // Depth attachment
    atts[1].format = VK_FORMAT_D32_SFLOAT; // Use 32-bit floating point depth format
    atts[1].samples = VK_SAMPLE_COUNT_1_BIT;
    atts[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    atts[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    atts[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    atts[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    atts[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    atts[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkAttachmentReference colorRef = {0};
    colorRef.attachment = 0;
    colorRef.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    
    VkAttachmentReference depthRef = {1};
    depthRef.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkSubpassDescription sub = {0};
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1;
    sub.pColorAttachments = &colorRef;
    sub.pDepthStencilAttachment = &depthRef;

    VkRenderPassCreateInfo rpinfo = {0};
    rpinfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    rpinfo.attachmentCount = 2; // Color and depth attachments
    rpinfo.pAttachments = atts;
    rpinfo.subpassCount = 1;
    rpinfo.pSubpasses = &sub;

    res = vkCreateRenderPass(appState.device, &rpinfo, NULL, &appState.renderPass);
    if (res != VK_SUCCESS) {
        fprintf(stderr, "Failed to create render pass: %d\n", res);
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }

    // Create depth image and view
    VkImageCreateInfo depthInfo = {0};
    depthInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    depthInfo.imageType = VK_IMAGE_TYPE_2D;
    depthInfo.extent.width = extent.width;
    depthInfo.extent.height = extent.height;
    depthInfo.extent.depth = 1;
    depthInfo.mipLevels = 1;
    depthInfo.arrayLayers = 1;
    depthInfo.format = VK_FORMAT_D32_SFLOAT;
    depthInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    depthInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    depthInfo.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    depthInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    depthInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    res = vkCreateImage(appState.device, &depthInfo, NULL, &appState.depthImage);
    if (res != VK_SUCCESS) {
        fprintf(stderr, "Failed to create depth image: %d\n", res);
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }
    
    // Allocate depth image memory
    VkMemoryRequirements depthMemReq;
    vkGetImageMemoryRequirements(appState.device, appState.depthImage, &depthMemReq);
    VkMemoryAllocateInfo depthMemAlloc = {0};
    depthMemAlloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    depthMemAlloc.allocationSize = depthMemReq.size;
    
    // Get physical device memory properties
    VkPhysicalDeviceMemoryProperties memProps;
    vkGetPhysicalDeviceMemoryProperties(appState.physicalDevice, &memProps);
    
    // Find suitable memory type for depth buffer
    int depthMemTypeIndex = -1;
    for (uint32_t i = 0; i < memProps.memoryTypeCount; i++) {
        if ((depthMemReq.memoryTypeBits & (1 << i)) && 
            (memProps.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) {
            depthMemTypeIndex = i;
            break;
        }
    }
    if (depthMemTypeIndex < 0) {
        fprintf(stderr, "No suitable depth memory type\n"); 
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }
    depthMemAlloc.memoryTypeIndex = depthMemTypeIndex;
    res = vkAllocateMemory(appState.device, &depthMemAlloc, NULL, &appState.depthImageMemory);
    if (res != VK_SUCCESS) {
        fprintf(stderr, "Failed to allocate depth image memory: %d\n", res);
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }
    vkBindImageMemory(appState.device, appState.depthImage, appState.depthImageMemory, 0);
    
    // Create depth image view
    VkImageViewCreateInfo depthViewInfo = {0};
    depthViewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    depthViewInfo.image = appState.depthImage;
    depthViewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
    depthViewInfo.format = VK_FORMAT_D32_SFLOAT;
    depthViewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    depthViewInfo.subresourceRange.baseMipLevel = 0;
    depthViewInfo.subresourceRange.levelCount = 1;
    depthViewInfo.subresourceRange.baseArrayLayer = 0;
    depthViewInfo.subresourceRange.layerCount = 1;
    res = vkCreateImageView(appState.device, &depthViewInfo, NULL, &appState.depthImageView);
    if (res != VK_SUCCESS) {
        fprintf(stderr, "Failed to create depth image view: %d\n", res);
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }

    // Create framebuffers with depth attachment
    appState.swapChainFramebuffers = malloc(sizeof(VkFramebuffer) * appState.swapChainImageCount);
    if (!appState.swapChainFramebuffers) {
        fprintf(stderr, "Failed to allocate memory for framebuffers\n");
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }
    for (uint32_t i = 0; i < appState.swapChainImageCount; ++i) {
        appState.swapChainFramebuffers[i] = VK_NULL_HANDLE;
    }
    
    for (uint32_t i = 0; i < appState.swapChainImageCount; ++i) {
        VkImageView attachments[2] = { appState.swapChainImageViews[i], appState.depthImageView };
        VkFramebufferCreateInfo fb = {0};
        fb.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        fb.renderPass = appState.renderPass;
        fb.attachmentCount = 2; // Color and depth attachments
        fb.pAttachments = attachments;
        fb.width = extent.width;
        fb.height = extent.height;
        fb.layers = 1;
        res = vkCreateFramebuffer(appState.device, &fb, NULL, &appState.swapChainFramebuffers[i]);
        if (res != VK_SUCCESS) {
            fprintf(stderr, "Failed to create framebuffer %d: %d\n", i, res);
            cleanup_resources(&appState, &window);
            destroy_window(&window, &display);
            return 1;
        }
    }

    // Load shaders
    size_t vsSize=0, fsSize=0;
    char *vsCode = read_spv_file(VERT_SPV_INSTALL, VERT_SPV_LOCAL, &vsSize);
    char *fsCode = read_spv_file(FRAG_SPV_INSTALL, FRAG_SPV_LOCAL, &fsSize);
    if (!vsCode || !fsCode) { 
        fprintf(stderr, "Failed to load SPV\n"); 
        free(vsCode);
        free(fsCode);
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1; 
    }

    VkShaderModuleCreateInfo smi = {0};
    smi.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    smi.codeSize = vsSize;
    smi.pCode = (const uint32_t*)vsCode;
    res = vkCreateShaderModule(appState.device, &smi, NULL, &appState.vertShaderModule);
    if (res != VK_SUCCESS) {
        fprintf(stderr, "Failed to create vertex shader module: %d\n", res);
        free(vsCode);
        free(fsCode);
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }

    smi.codeSize = fsSize;
    smi.pCode = (const uint32_t*)fsCode;
    res = vkCreateShaderModule(appState.device, &smi, NULL, &appState.fragShaderModule);
    if (res != VK_SUCCESS) {
        fprintf(stderr, "Failed to create fragment shader module: %d\n", res);
        free(vsCode);
        free(fsCode);
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }
    
    free(vsCode);
    free(fsCode);

    // Pipeline (vertex input: hardcoded in shader via location 0; we'll create a tiny vertex buffer)
    VkPipelineLayoutCreateInfo pli = {0};
    pli.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    // push constant range: 16 bytes for angle + padding (4 floats) + 16 bytes for vec3 = 32 bytes
    VkPushConstantRange pcr = {VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 32};
    pli.pushConstantRangeCount = 1;
    pli.pPushConstantRanges = &pcr;
    res = vkCreatePipelineLayout(appState.device, &pli, NULL, &appState.pipelineLayout);
    if (res != VK_SUCCESS) {
        fprintf(stderr, "Failed to create pipeline layout: %d\n", res);
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }

    VkPipelineShaderStageCreateInfo stages[2] = {};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = appState.vertShaderModule;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = appState.fragShaderModule;
    stages[1].pName = "main";

    VkPipelineVertexInputStateCreateInfo vis = {0};
    vis.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    // single binding, 3 floats per vertex (x, y, z)
    VkVertexInputBindingDescription bind = {0};
    bind.binding = 0; bind.stride = sizeof(float)*3; bind.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    VkVertexInputAttributeDescription attr = {0};
    attr.location = 0; attr.binding = 0; attr.format = VK_FORMAT_R32G32B32_SFLOAT; attr.offset = 0;
    vis.vertexBindingDescriptionCount = 1; vis.pVertexBindingDescriptions = &bind;
    vis.vertexAttributeDescriptionCount = 1; vis.pVertexAttributeDescriptions = &attr;

    VkPipelineInputAssemblyStateCreateInfo ias = {0};
    ias.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    ias.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkViewport viewport = {0};
    viewport.x = 0; viewport.y = 0; viewport.width = (float)extent.width; viewport.height = (float)extent.height; viewport.minDepth = 0.0f; viewport.maxDepth = 1.0f;
    VkRect2D scissor = {{0,0}, extent};
    VkPipelineViewportStateCreateInfo vp = {0};
    vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    vp.viewportCount = 1; vp.pViewports = &viewport; vp.scissorCount = 1; vp.pScissors = &scissor;

    VkPipelineRasterizationStateCreateInfo rs = {0};
    rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.lineWidth = 1.0f;
    /* Disable face culling so triangle is visible under different drivers/ICDs */
    rs.cullMode = VK_CULL_MODE_NONE;
    /* Use counter-clockwise as front face (our vertices are CCW) */
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;

    VkPipelineMultisampleStateCreateInfo ms = {0}; ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO; ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    // Add depth testing state
    VkPipelineDepthStencilStateCreateInfo ds = {0};
    ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    ds.depthTestEnable = VK_TRUE;       // Enable depth testing
    ds.depthWriteEnable = VK_TRUE;      // Enable depth writing
    ds.depthCompareOp = VK_COMPARE_OP_LESS;  // Depth compare operation: pass if less than
    ds.depthBoundsTestEnable = VK_FALSE;
    ds.stencilTestEnable = VK_FALSE;

    // Enable color blending for transparency support
    VkPipelineColorBlendAttachmentState cba = {0};
    cba.colorWriteMask = 0xF;
    cba.blendEnable = VK_TRUE; // Enable blending
    cba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA; // Source color blend factor
    cba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA; // Destination color blend factor
    cba.colorBlendOp = VK_BLEND_OP_ADD; // Color blend operation
    cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE; // Source alpha blend factor
    cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA; // Destination alpha blend factor
    cba.alphaBlendOp = VK_BLEND_OP_ADD; // Alpha blend operation
    
    VkPipelineColorBlendStateCreateInfo cb = {0};
    cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    cb.attachmentCount = 1;
    cb.pAttachments = &cba;

    VkGraphicsPipelineCreateInfo gpci = {0};
    gpci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    gpci.stageCount = 2; gpci.pStages = stages;
    gpci.pVertexInputState = &vis;
    gpci.pInputAssemblyState = &ias;
    gpci.pViewportState = &vp;
    gpci.pRasterizationState = &rs;
    gpci.pMultisampleState = &ms;
    gpci.pDepthStencilState = &ds;
    gpci.pColorBlendState = &cb;
    gpci.layout = appState.pipelineLayout;
    gpci.renderPass = appState.renderPass;
    gpci.subpass = 0;

    res = vkCreateGraphicsPipelines(appState.device, VK_NULL_HANDLE, 1, &gpci, NULL, &appState.graphicsPipeline);
    if (res != VK_SUCCESS) { 
        fprintf(stderr, "pipeline create failed: %d\n", res); 
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1; 
    }

    // Vertex buffer (3D triangle)
    float vertices[] = { 
        0.0f, 0.5f, 0.0f,   // top
        -0.5f, -0.5f, 0.0f, // bottom left
        0.5f, -0.5f, 0.0f   // bottom right
    };
    VkBufferCreateInfo bci = {0};
    bci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bci.size = sizeof(vertices);
    bci.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    res = vkCreateBuffer(appState.device, &bci, NULL, &appState.vertexBuffer);
    if (res != VK_SUCCESS) {
        fprintf(stderr, "Failed to create vertex buffer: %d\n", res);
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }
    
    VkMemoryRequirements memReq;
    vkGetBufferMemoryRequirements(appState.device, appState.vertexBuffer, &memReq);
    VkMemoryAllocateInfo mai = {0};
    mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mai.allocationSize = memReq.size;
    // find host visible memory type
    vkGetPhysicalDeviceMemoryProperties(appState.physicalDevice, &memProps);
    int memTypeIndex = -1;
    for (uint32_t i=0;i<memProps.memoryTypeCount;i++){
        if ((memReq.memoryTypeBits & (1<<i)) && (memProps.memoryTypes[i].propertyFlags & (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))== (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) { memTypeIndex = i; break; }
    }
    if (memTypeIndex < 0) {
        fprintf(stderr, "No suitable memory type\n"); 
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }
    mai.memoryTypeIndex = memTypeIndex;
    res = vkAllocateMemory(appState.device, &mai, NULL, &appState.vertexBufferMemory);
    if (res != VK_SUCCESS) {
        fprintf(stderr, "Failed to allocate vertex buffer memory: %d\n", res);
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }
    vkBindBufferMemory(appState.device, appState.vertexBuffer, appState.vertexBufferMemory, 0);
    void *p; 
    res = vkMapMemory(appState.device, appState.vertexBufferMemory, 0, sizeof(vertices), 0, &p);
    if (res != VK_SUCCESS) {
        fprintf(stderr, "Failed to map vertex buffer memory: %d\n", res);
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }
    memcpy(p, vertices, sizeof(vertices)); 
    vkUnmapMemory(appState.device, appState.vertexBufferMemory);

    // Command pool and buffers
    VkCommandPoolCreateInfo pc = {0};
    pc.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pc.queueFamilyIndex = graphicsIndex;
    pc.flags = 0;
    res = vkCreateCommandPool(appState.device, &pc, NULL, &appState.commandPool);
    if (res != VK_SUCCESS) {
        fprintf(stderr, "Failed to create command pool: %d\n", res);
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }

    VkCommandBufferAllocateInfo cbi = {0};
    cbi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    cbi.commandPool = appState.commandPool;
    cbi.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cbi.commandBufferCount = 1;
    VkCommandBuffer cmdBuf;
    res = vkAllocateCommandBuffers(appState.device, &cbi, &cmdBuf);
    if (res != VK_SUCCESS) {
        fprintf(stderr, "Failed to allocate command buffers: %d\n", res);
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }

    // Sync objects
    VkSemaphoreCreateInfo sci = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO}; 
    res = vkCreateSemaphore(appState.device, &sci, NULL, &appState.imageAvailableSemaphore);
    if (res != VK_SUCCESS) {
        fprintf(stderr, "Failed to create image available semaphore: %d\n", res);
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }
    res = vkCreateSemaphore(appState.device, &sci, NULL, &appState.renderFinishedSemaphore);
    if (res != VK_SUCCESS) {
        fprintf(stderr, "Failed to create render done semaphore: %d\n", res);
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }
    
    VkFenceCreateInfo fci = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO}; fci.flags = VK_FENCE_CREATE_SIGNALED_BIT; 
    res = vkCreateFence(appState.device, &fci, NULL, &appState.inFlightFence);
    if (res != VK_SUCCESS) {
        fprintf(stderr, "Failed to create fence: %d\n", res);
        cleanup_resources(&appState, &window);
        destroy_window(&window, &display);
        return 1;
    }

    // Main loop
    struct timeval tv;
    gettimeofday(&tv, NULL);
    appState.startTime = tv.tv_sec + tv.tv_usec / 1000000.0;
    appState.lastFpsTime = 0.0;
    appState.frameCount = 0;
    appState.benchmarkInterval = 5; // Print FPS every 5 seconds
    
    while (global_state.running) {
        // Process Wayland events
        if (wl_display_dispatch_pending(display.display) == -1) {
            break;
        }
        
        res = vkWaitForFences(appState.device, 1, &appState.inFlightFence, VK_TRUE, UINT64_MAX);
        if (res != VK_SUCCESS) {
            fprintf(stderr, "Failed to wait for fence: %d\n", res);
            break;
        }
        vkResetFences(appState.device, 1, &appState.inFlightFence);

        uint32_t imageIndex;
        res = vkAcquireNextImageKHR(appState.device, appState.swapChain, UINT64_MAX, appState.imageAvailableSemaphore, VK_NULL_HANDLE, &imageIndex);
        if (res != VK_SUCCESS && res != VK_SUBOPTIMAL_KHR) {
            fprintf(stderr, "Failed to acquire next image: %d\n", res);
            break;
        }

        res = vkResetCommandBuffer(cmdBuf, 0);
        if (res != VK_SUCCESS) {
            fprintf(stderr, "Failed to reset command buffer: %d\n", res);
            break;
        }
        VkCommandBufferBeginInfo cbbi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO}; 
        res = vkBeginCommandBuffer(cmdBuf, &cbbi);
        if (res != VK_SUCCESS) {
            fprintf(stderr, "Failed to begin command buffer: %d\n", res);
            break;
        }

        // Color and depth clear values
        VkClearValue clearValues[2] = {};
        clearValues[0].color = (VkClearColorValue){{0.0f, 0.0f, 0.0f, 1.0f}};
        clearValues[1].depthStencil = (VkClearDepthStencilValue){1.0f, 0};
        VkRenderPassBeginInfo rbi = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        rbi.renderPass = appState.renderPass;
        rbi.framebuffer = appState.swapChainFramebuffers[imageIndex];
        rbi.renderArea.offset.x = 0;
        rbi.renderArea.offset.y = 0;
        rbi.renderArea.extent = extent;
        rbi.clearValueCount = 2;
        rbi.pClearValues = clearValues;
        vkCmdBeginRenderPass(cmdBuf, &rbi, VK_SUBPASS_CONTENTS_INLINE);

        vkCmdBindPipeline(cmdBuf, VK_PIPELINE_BIND_POINT_GRAPHICS, appState.graphicsPipeline);
        VkDeviceSize offsets[1] = {0}; vkCmdBindVertexBuffers(cmdBuf, 0, 1, &appState.vertexBuffer, offsets);

        // compute angle and color
        gettimeofday(&tv, NULL);
        double now = tv.tv_sec + tv.tv_usec / 1000000.0;
        float angle = (float)((now - appState.startTime) * 1.0);
        // Use relative time for color animation to ensure smooth color transitions
        float relativeTime = (float)(now - appState.startTime);
        float r = 0.5f + 0.5f * sinf(relativeTime * 1.3f);
        float g = 0.5f + 0.5f * sinf(relativeTime * 2.1f + 2.0f);
        float b = 0.5f + 0.5f * sinf(relativeTime * 3.7f + 4.0f);
        // push constants: GLSL std140 packs the vec3 at 16-byte boundary.
        // We must match that layout on the CPU side. Use explicit padding so the vec3
        // starts at offset 16 and the total size fits within our 32-byte push constant range.
        struct {
            float a;           /* offset 0 */
            float _pad0[3];    /* padding to offset 16 */
            float rgb[3];      /* offset 16 */
            float _pad1;       /* pad to make size 32 */
        } pc = { angle, {0.0f, 0.0f, 0.0f}, {r, g, b}, 0.0f };
        vkCmdPushConstants(cmdBuf, appState.pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);

        vkCmdDraw(cmdBuf, 3, 1, 0, 0);
        vkCmdEndRenderPass(cmdBuf);
        res = vkEndCommandBuffer(cmdBuf);
        if (res != VK_SUCCESS) {
            fprintf(stderr, "Failed to end command buffer: %d\n", res);
            break;
        }

        VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.waitSemaphoreCount = 1;
        si.pWaitSemaphores = &appState.imageAvailableSemaphore;
        VkPipelineStageFlags waitStages[] = {VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT};
        si.pWaitDstStageMask = waitStages;
        si.signalSemaphoreCount = 1;
        si.pSignalSemaphores = &appState.renderFinishedSemaphore;
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cmdBuf;
        res = vkQueueSubmit(appState.graphicsQueue, 1, &si, appState.inFlightFence);
        if (res != VK_SUCCESS) {
            fprintf(stderr, "Failed to submit queue: %d\n", res);
            break;
        }

        VkPresentInfoKHR pi = {VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        pi.waitSemaphoreCount = 1;
        pi.pWaitSemaphores = &appState.renderFinishedSemaphore;
        pi.swapchainCount = 1;
        pi.pSwapchains = &appState.swapChain;
        pi.pImageIndices = &imageIndex;

        res = vkQueuePresentKHR(appState.graphicsQueue, &pi);
        if (res != VK_SUCCESS && res != VK_SUBOPTIMAL_KHR) {
            fprintf(stderr, "Failed to present queue: %d\n", res);
            break;
        }
        
        // Print FPS statistics
        print_fps(&appState);
    }

    cleanup_resources(&appState, &window);
    destroy_window(&window, &display);
    
    return 0;
}