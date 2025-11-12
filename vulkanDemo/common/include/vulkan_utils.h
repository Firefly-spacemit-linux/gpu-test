#ifndef VULKAN_UTILS_H
#define VULKAN_UTILS_H

#include <vulkan/vulkan.h>
// Wayland and EGL headers
#include <wayland-client.h>
#include <wayland-egl.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>

// Structure to hold application state
typedef struct {
    VkInstance instance;
    VkSurfaceKHR surface;
    VkPhysicalDevice physicalDevice;
    VkDevice device;
    VkQueue graphicsQueue;
    VkSwapchainKHR swapChain;
    VkFormat swapChainImageFormat;
    VkExtent2D swapChainExtent;
    VkRenderPass renderPass;
    VkPipelineLayout pipelineLayout;
    VkPipeline graphicsPipeline;
    VkCommandPool commandPool;
    
    // Arrays for dynamic resources
    VkImage* swapChainImages;
    VkImageView* swapChainImageViews;
    VkFramebuffer* swapChainFramebuffers;
    uint32_t swapChainImageCount;
    
    // Depth buffering resources
    VkImage depthImage;
    VkDeviceMemory depthImageMemory;
    VkImageView depthImageView;
    
    // Vertex buffer resources
    VkBuffer vertexBuffer;
    VkDeviceMemory vertexBufferMemory;
    
    // Synchronization objects
    VkSemaphore imageAvailableSemaphore;
    VkSemaphore renderFinishedSemaphore;
    VkFence inFlightFence;
    
    // Shader modules
    VkShaderModule vertShaderModule;
    VkShaderModule fragShaderModule;
    
    // Timing and FPS tracking
    double startTime;
    double lastFpsTime;
    uint32_t frameCount;
    int benchmarkInterval; // seconds between FPS reports
} VulkanAppState;

// // Wayland and EGL structures
// struct Display {
//     struct wl_display *display;
//     struct wl_registry *registry;
//     struct wl_compositor *compositor;
//     struct xdg_wm_base *wm_base;
//     struct wl_seat *seat;
//     EGLDisplay egl_display;
//     EGLContext egl_context;
//     EGLConfig egl_config;
//     struct Window *window;
// };

// struct geometry {
//     int width, height;
// };

// struct Window {
//     struct Display *display;
//     struct geometry geometry;
//     struct wl_surface *surface;
//     struct xdg_surface *xdg_surface;
//     struct xdg_toplevel *xdg_toplevel;
//     struct wl_egl_window *egl_window;
//     EGLSurface egl_surface;
//     bool wait_for_configure;
//     bool running;
// };


// Function prototypes
char* read_file(const char* path, size_t* out_size);
// void cleanup_resources(VulkanAppState* appState, struct Window* window);
void print_fps(VulkanAppState* appState);

#endif // VULKAN_UTILS_H