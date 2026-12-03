#pragma once

#define VK_NO_PROTOTYPES
#include <SDL3/SDL_vulkan.h>

#include <vulkan/vulkan.h>

#include <shaderc/shaderc.hpp>
#include <vma/vk_mem_alloc.h>

#include <array>
#include <filesystem>
#include <string>
#include <vector>

#include "nodeworld.h"

struct SDL_Window;
struct tg3_model;
struct VmaAllocator_T;
typedef struct VmaAllocator_T *VmaAllocator;
struct VmaAllocation_T;
typedef struct VmaAllocation_T *VmaAllocation;

struct Vertex {
  glm::vec3 position = glm::vec3(0.0f);
  glm::vec3 color = glm::vec3(1.0f);
  glm::vec3 normal = glm::vec3(0.0f);
  glm::vec2 uv = glm::vec2(0.0f);
};

enum class ImageUsage { unknown, srgb, nonColor };

struct Image {
  int width = 0;
  int height = 0;
  int channels = 0;
  ImageUsage usage = ImageUsage::unknown;
  unsigned char *data = nullptr;
  uint32_t gpuImageId = 0;
  std::string sourcePath;
};

struct SubMesh {
  size_t vertexStart = 0;
  size_t vertexCount = 0;
  size_t indexStart = 0;
  size_t indexCount = 0;
  uint32_t materialId = 0;
};

struct Mesh {
  std::string name;
  std::vector<SubMesh> subMeshes;
};

struct GPUBuffer {
  VkBuffer vkBuffer = nullptr;
  uint64_t deviceAddress = 0;
  VmaAllocation allocation = nullptr;
};

struct GPUImage {
  VkImage image = nullptr;
  VkImageView imageView = nullptr;
  VmaAllocation allocation = nullptr;
};

struct FrameConstants {
  uint64_t vertexBufferAddress = 0;
  uint64_t materialBufferAddress = 0;
  uint64_t renderItemsAddress = 0;
  uint64_t lightsBufferAddress = 0;
  glm::vec3 camPosition;
  uint32_t numDirLights = 0;
  uint32_t numPointLights = 0;
  uint32_t numSpotLights = 0;
};

struct Texture {
  std::string name;
  uint32_t imageId = 0;
  uint32_t samplerId = 0;
};

struct Material {
  glm::vec4 baseColor = glm::vec4(1, 1, 1, 1);
  float roughness;
  uint32_t baseColorTextureIndex = 0;
  uint32_t metallicRoughnessTextureIndex = 0;
};

struct RenderItem {
  glm::mat4 wvp;
  glm::mat4 worldMatrix;
  uint32_t materialIndex = 0;
};

struct FrameResources {
  VkCommandPool commandPool = nullptr;
  VkCommandBuffer commandBuffer = nullptr;
  VkSemaphore imageAcquiredSemaphore = nullptr;
  VkDescriptorSet descSet = nullptr;
  GPUBuffer indirectDrawBuffer;
  GPUBuffer renderItemBuffer;
  VkDrawIndexedIndirectCommand *indirectDrawPtr = nullptr;
  RenderItem *renderItemPtr = nullptr;
  GPUBuffer lightsBuffer;
};

enum class CameraType { orbit, firstPerson };

struct Camera {
  CameraType type = CameraType::firstPerson;
  float fovY = 65.0f;
  float nearPlane = 0.01f;
  float farPlane = 1000.0f;
  glm::vec3 forward = glm::vec3(0, 0, -1);
  glm::vec3 right = glm::vec3(1, 0, 0);
  glm::vec3 up = glm::vec3(0, 1, 0);
  float distance = 3;
  float yaw = 0;
  float pitch = 0;
};

enum class LightType : uint32_t { directional, point, spot };

struct Light {
  LightType type = LightType::point;
  glm::vec3 position = glm::vec3(0.0f);
  glm::vec3 color = glm::vec3(1.0f);
  glm::vec3 direction = glm::vec3(0, 0, -1);
  float intensity = 1.0f;
  float intensityFactor = 1.0f;
  float range = 30.0f;
  float innerConeAngle = 0;
  float outerConeAngle = glm::quarter_pi<float>();
};

class Application {
  constexpr static uint32_t VulkanVersion{VK_API_VERSION_1_4};
  constexpr static VkFormat swapchainFormat{VK_FORMAT_B8G8R8A8_SRGB};
  constexpr static VkFormat depthFormat{VK_FORMAT_D32_SFLOAT};
  constexpr static uint32_t MaxFramesInFlight{2};
  constexpr static size_t MaxTextures = 1024;
  constexpr static size_t MaxLights = 32;

  SDL_Window *m_window = nullptr;
  uint32_t m_width = 1280;
  uint32_t m_height = 720;
  bool m_running = false;
  uint64_t m_frameIndex = 0;
  uint64_t m_nextSignalValue = MaxFramesInFlight + 1;
  double m_globalTime = 0;

  // Vulkan core
  VkInstance m_vulkanInstance = nullptr;
  VkSurfaceKHR m_surface = nullptr;
  VkPhysicalDevice m_physicalDevice = nullptr;
  VkDevice m_device = nullptr;
  VmaAllocator m_vmaAllocator = nullptr;

  // Queue
  uint32_t m_gfxQueueFamIdx = UINT32_MAX;
  VkQueue m_gfxQueue = nullptr;
  VkCommandPool m_commandPool = nullptr;

  // Swapchain
  uint32_t m_swapchainWidth = 0;
  uint32_t m_swapchainHeight = 0;
  VkSwapchainKHR m_swapchain = nullptr;
  std::vector<VkImage> m_swapchainImages;
  std::vector<VkImageView> m_swapchainImageViews;
  std::vector<VkSemaphore> m_renderCompleteSemaphores;
  bool m_requireSwapchainRecreate = false;

  VkImage m_depthImage = nullptr;
  VkImageView m_depthImageView = nullptr;
  VmaAllocation m_depthImageAllocation = nullptr;

  // Shaders
  VkShaderModule m_vertShader = nullptr;
  VkShaderModule m_fragShader = nullptr;

  // Pipeline
  VkPipeline m_pipeline = nullptr;
  VkPipelineLayout m_pipelineLayout = nullptr;

  // Frame and synchronization resources
  VkSemaphore m_timelineSemaphore = nullptr;
  std::array<FrameResources, MaxFramesInFlight> m_frameResources;

  // CPU resources
  std::vector<Vertex> m_vertices;
  std::vector<uint32_t> m_indices;
  std::vector<Mesh> m_meshes;
  size_t m_vertOffset = 0;
  size_t m_idxOffset = 0;

  // GPU resources
  uint32_t m_whitePixelImageId = 0;
  uint32_t m_vertexBufferId = 0;
  uint32_t m_indexBufferId = 0;
  uint32_t m_matBufferId = 0;
  std::vector<GPUImage> m_images;
  std::vector<VkSampler> m_samplers;
  std::vector<Texture> m_textures;
  std::vector<Material> m_materials;
  std::vector<GPUBuffer> m_buffers;

  // World nodes and scene data
  NodeWorld m_nodeWorld;
  uint32_t m_rootNodeId = 0;
  uint32_t m_lastRootNodeId = 0;
  std::vector<std::pair<Node *, glm::mat4>> m_nodeRenderStack;

  // Descriptors
  VkDescriptorSetLayout m_globalDSLayout = nullptr;
  VkDescriptorSet m_globalDescSet = nullptr;
  VkDescriptorPool m_descPool = nullptr;

  // Camera
  uint32_t m_cameraNodeId = 0;
  Camera m_camera;
  glm::vec3 m_forwardMoveDir;
  bool m_flyMode = false;

  // Mouse
  float m_mouseSensitivity = 0.3f;

  // Lights
  std::vector<Light> m_lights;
  std::vector<Light> m_lightsSorted;
  uint32_t m_numDirLights = 0;
  uint32_t m_numPointLights = 0;
  uint32_t m_numSpotLights = 0;

  // View and Projection matrices
  glm::mat4 m_matView;
  glm::mat4 m_matProj;
  glm::mat4 m_viewProjMatrix;

  // Gameplay related
  uint32_t m_flashlightId = 0;
  uint32_t m_redLightId = 0;
  uint32_t m_blueLightId = 0;

  void showError(const std::string &errorMessage) const;

  // Vulkan Init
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
  bool createDescriptorSets();
  VkPipeline createGraphicsPipeline();
  bool createSyncResources();
  bool createCommandBuffers();
  bool createIndirectDrawBuffers();
  bool createResourceBuffers();

  // RENDER
  void render();
  void updateProjectionMatrix();
  void updateViewMatrix();

  // Transient Command Buffer
  VkCommandBuffer startTransientCommandBuffer();
  void submitTransientCommandBuffer(VkCommandBuffer commandBuffer);

  // Image
  GPUBuffer createImage(VkCommandBuffer commandBuffer, const Image &image);

  GPUBuffer createBuffer(VkBufferUsageFlags usage, size_t byteSize,
                         bool mappable, VmaMemoryUsage memoryUsage);
  void mapCopyBufferData(const GPUBuffer &buffer, size_t bufferOffset,
                         void *data, size_t byteSize);

  // GLTF
  void loadGltf(const std::string &filepath);

  void loadImages(const tg3_model &model, std::vector<Image> &images,
                  const std::filesystem::path &imageDir);
  void uploadImages(const std::vector<Image> &images);
  std::vector<uint32_t> loadSamplers(const tg3_model &model);
  std::vector<uint32_t> loadTextures(const tg3_model &model,
                                     const std::vector<uint32_t> &imageIds,
                                     const std::vector<uint32_t> &samplerIds);
  std::vector<uint32_t> loadMaterials(const tg3_model &model,
                                      const std::vector<uint32_t> &samplerIds,
                                      std::vector<Image> &images);
  std::vector<uint32_t> loadMeshes(const tg3_model &model,
                                   const std::vector<uint32_t> &materialIds);
  std::vector<uint32_t> loadLights(const tg3_model &model);

  uint32_t nextGPUImage();

  uint32_t importNode(NodeWorld &nodeWorld, const tg3_model &model,
                      int32_t nodeIndex, uint32_t parentId,
                      uint32_t prevSiblingId, std::vector<uint32_t> &meshIds,
                      std::vector<uint32_t> &lightIds);
  void onNodeImported(const Node &node, uint32_t nodeId);

  uint32_t addBuffer(const GPUBuffer &buffer);
  void updateTextureDescriptors() const;

  void update();

public:
  bool initialize();
  void shutdown();
  void run();
  bool loadData();
};
