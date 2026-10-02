#pragma once

#define VK_NO_PROTOTYPES
#include <SDL3/SDL_vulkan.h>
#include <shaderc/shaderc.hpp>

#include <vulkan/vulkan.h>

#include <array>
#include <string>
#include <vector>

struct VmaAllocator_T;
typedef struct VmaAllocator_T *VmaAllocator;
struct VmaAllocation_T;
typedef struct VmaAllocation_T *VmaAllocation;

struct FrameResources {
  VkCommandPool commandPool = nullptr;
  VkCommandBuffer commandBuffer = nullptr;
  VkSemaphore imageAcquiredSemaphore = nullptr;
};

class Application {
  constexpr static uint32_t VulkanVersion{VK_API_VERSION_1_4};
  constexpr static VkFormat swapchainFormat{VK_FORMAT_B8G8R8A8_SRGB};
  constexpr static VkFormat depthFormat{VK_FORMAT_D32_SFLOAT};
  constexpr static uint32_t MaxFramesInFlight{2};

  SDL_Window *window = nullptr;
  uint32_t width = 1280;
  uint32_t height = 720;
  bool running = false;
  uint64_t frameIndex = 0;
  uint64_t nextSignalValue = MaxFramesInFlight + 1;

  // Vulkan core
  VkInstance vulkanInstance = nullptr;
  VkSurfaceKHR surface = nullptr;
  VkPhysicalDevice physicalDevice = nullptr;
  VkDevice device = nullptr;
  VmaAllocator vmaAllocator = nullptr;

  // Queue
  uint32_t gfxQueueFamIdx = UINT32_MAX;
  VkQueue gfxQueue = nullptr;

  // Swapchain
  uint32_t swapchainWidth = 0;
  uint32_t swapchainHeight = 0;
  VkSwapchainKHR swapchain = nullptr;
  std::vector<VkImage> swapchainImages;
  std::vector<VkImageView> swapchainImageViews;
  std::vector<VkSemaphore> renderCompleteSemaphores;
  bool requireSwapchainRecreate = false;

  VkImage depthImage = nullptr;
  VkImageView depthImageView = nullptr;
  VmaAllocation depthImageAllocation = nullptr;

  // Shaders
  VkShaderModule vertShader = nullptr;
  VkShaderModule fragShader = nullptr;

  // Pipeline
  VkPipeline pipeline = nullptr;
  VkPipelineLayout pipelineLayout = nullptr;

  // Frame and synchronization resources
  VkSemaphore timelineSemaphore = nullptr;
  std::array<FrameResources, MaxFramesInFlight> frameResources;

  void showError(const std::string &errorMessage) const;

  bool initializeVulkan();
  bool createVulkanInstance();
  bool createSurface();
  VkPhysicalDevice findPhysicalDevice();
  bool findGraphicsQueue();
  bool createDevice(VkPhysicalDevice physicalDevice);
  bool initializeVMA();
  bool createSwapchain(uint32_t width, uint32_t height);
  void destroySwapchain();
  bool createShaders();
  VkShaderModule createShaderModule(const std::string &fileName,
                                    shaderc_shader_kind kind) const;
  VkPipeline createGraphicsPipeline();
  bool createSyncResources();
  bool createCommandBuffers();

  void render();

public:
  bool initialize();
  void shutdown();
  void run();
};
