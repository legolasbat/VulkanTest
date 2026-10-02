#include "application.h"
#include "utils.h"

#include <SDL3/SDL.h>
#define VOLK_IMPLEMENTATION
#include <volk/volk.h>

#define VMA_IMPLEMENTATION
#include <vma/vk_mem_alloc.h>

#include <iostream>

void Application::showError(const std::string &errorMessage) const {
  SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Error", errorMessage.c_str(),
                           window);
}

bool Application::initialize() {
  SDL_InitSubSystem(SDL_INIT_VIDEO);

  window = SDL_CreateWindow("Vulkan Test", width, height,
                            SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE);
  if (!window) {
    showError("Error creating window");
    return false;
  }

  if (!initializeVulkan()) {
    return false;
  }

  return true;
}

void Application::shutdown() {
  // Wait in case resources are in use
  vkDeviceWaitIdle(device);

  // Cleanup frame/sync object
  if (timelineSemaphore) {
    vkDestroySemaphore(device, timelineSemaphore, nullptr);
  }
  for (FrameResources &res : frameResources) {
    vkDestroySemaphore(device, res.imageAcquiredSemaphore, nullptr);
    vkDestroyCommandPool(device, res.commandPool,
                         nullptr); // Destroys buffers implicitly
  }

  // Cleanup pipeline
  if (pipelineLayout) {
    vkDestroyPipelineLayout(device, pipelineLayout, nullptr);
  }
  if (pipeline) {
    vkDestroyPipeline(device, pipeline, nullptr);
  }

  // Cleanup shaders
  if (vertShader) {
    vkDestroyShaderModule(device, vertShader, nullptr);
  }
  if (fragShader) {
    vkDestroyShaderModule(device, fragShader, nullptr);
  }

  // Cleanup swapchain
  destroySwapchain();

  // VMA
  if (vmaAllocator) {
    vmaDestroyAllocator(vmaAllocator);
  }

  // Cleanup Vulkan
  if (surface) {
    vkDestroySurfaceKHR(vulkanInstance, surface, nullptr);
  }

  if (device) {
    vkDestroyDevice(device, nullptr);
  }

  if (vulkanInstance) {
    vkDestroyInstance(vulkanInstance, nullptr);
  }
  volkFinalize();

  // Cleanup SDL
  if (window) {
    SDL_DestroyWindow(window);
  }
  SDL_Quit();
}

void Application::run() {
  running = true;

  while (running) {

    SDL_Event event{0};
    // Event handling
    while (SDL_PollEvent(&event)) {
      if (event.type == SDL_EVENT_QUIT) {
        running = false;
        break;
      } else if (event.type == SDL_EVENT_WINDOW_RESIZED) {
        width = event.window.data1;
        height = event.window.data2;
      }
    }

    render();
  }
}

bool Application::initializeVulkan() {
  if (!createVulkanInstance()) {
    showError("Couldn't create a vulkan instance");
    return false;
  }

  if (!createSurface()) {
    showError("Couldn't create window surface");
    return false;
  }

  if (physicalDevice = findPhysicalDevice(); !physicalDevice) {
    showError("Unable to find an appropriate physical device");
    return false;
  }

  if (!findGraphicsQueue()) {
    showError("Unable to find a compatible graphics queue");
    return false;
  }

  if (!createDevice(physicalDevice)) {
    showError("Couldn't create the logical GPU device");
    return false;
  }

  if (!initializeVMA()) {
    showError("Unable to create Vulkan Memory Allocator");
    return false;
  }

  if (!createSwapchain(width, height)) {
    showError("Unable to create swapchain");
    return false;
  }

  if (!createShaders()) {
    showError("Error creating shader modules");
    return false;
  }

  if (pipeline = createGraphicsPipeline(); !pipeline) {
    showError("Unable to initialize the graphics pipeline");
    return false;
  }

  if (!createSyncResources()) {
    showError("Couldn't create sync related resources");
    return false;
  }

  if (!createCommandBuffers()) {
    showError("Couldn't create command buffer objects");
    return false;
  }

  return true;
}

bool Application::createVulkanInstance() {
  // Initialize Volk and load Vk function pointers
  if (volkInitialize() != VK_SUCCESS) {
    showError("Error initializing Volk");
    return false;
  }

  // Create the vulkan application instance
  VkApplicationInfo appInfo{
      .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
      .pApplicationName = "My First Triangle",
      .apiVersion = VulkanVersion,
  };

  // Get extensions
  uint32_t instExtCount = 0;
  const char *const *extensions =
      SDL_Vulkan_GetInstanceExtensions(&instExtCount);

  // Set layers
  std::vector<const char *> requestedLayers{"VK_LAYER_KHRONOS_validation"};

  VkInstanceCreateInfo instCreateInfo{
      .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
      .pApplicationInfo = &appInfo,
      .enabledLayerCount = static_cast<uint32_t>(requestedLayers.size()),
      .ppEnabledLayerNames = requestedLayers.data(),
      .enabledExtensionCount = instExtCount,
      .ppEnabledExtensionNames = extensions,
  };

  if (vkCreateInstance(&instCreateInfo, nullptr, &vulkanInstance) !=
      VK_SUCCESS) {
    return false;
  }

  volkLoadInstance(vulkanInstance);
  return true;
}

bool Application::createSurface() {
  if (!SDL_Vulkan_CreateSurface(window, vulkanInstance, nullptr, &surface)) {
    return false;
  }
  return true;
}

VkPhysicalDevice Application::findPhysicalDevice() {
  // Enumerate all physical devices
  uint32_t physDeviceCount = 0;
  vkEnumeratePhysicalDevices(vulkanInstance, &physDeviceCount, nullptr);
  std::vector<VkPhysicalDevice> physicalDevices(physDeviceCount);
  vkEnumeratePhysicalDevices(vulkanInstance, &physDeviceCount,
                             physicalDevices.data());

  // Choose a device
  VkPhysicalDevice physicalDevice = nullptr;
  if (physDeviceCount) {
    // Default to first GPU
    physicalDevice = physicalDevices[0];
    // Iterate to find a dedicated GPU
    for (auto &pDev : physicalDevices) {
      VkPhysicalDeviceProperties props{};
      vkGetPhysicalDeviceProperties(pDev, &props);
      if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
        physicalDevice = pDev;
        break;
      }
    }
  }

  // Ensure the desired swapchain format is supported
  uint32_t formatCount = 0;
  vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, surface, &formatCount,
                                       nullptr);
  std::vector<VkSurfaceFormatKHR> surfaceFormats(formatCount);
  vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, surface, &formatCount,
                                       surfaceFormats.data());

  bool formatSupported = false;
  for (const VkSurfaceFormatKHR &surfFormat : surfaceFormats) {
    if (surfFormat.format == swapchainFormat) {
      formatSupported = true;
      break;
    }
  }
  if (!formatSupported) {
    showError("Requested swapchain format is not supported by the surface");
    return nullptr;
  }

  return physicalDevice;
}

bool Application::findGraphicsQueue() {
  // Get all queue families
  uint32_t queueFamCount = 0;
  vkGetPhysicalDeviceQueueFamilyProperties2(physicalDevice, &queueFamCount,
                                            nullptr);
  std::vector<VkQueueFamilyProperties2> queueFamProps(
      queueFamCount, {.sType = VK_STRUCTURE_TYPE_QUEUE_FAMILY_PROPERTIES_2});
  vkGetPhysicalDeviceQueueFamilyProperties2(physicalDevice, &queueFamCount,
                                            queueFamProps.data());

  for (int currentFamIdx = 0; currentFamIdx < queueFamCount; currentFamIdx++) {
    // Ensure it has presentation support
    VkBool32 hasPresentSupport = VK_FALSE;
    vkGetPhysicalDeviceSurfaceSupportKHR(physicalDevice, currentFamIdx, surface,
                                         &hasPresentSupport);

    const auto &props = queueFamProps[currentFamIdx];
    // Ensure it is a GRAPHICS queue with presentation support
    if ((props.queueFamilyProperties.queueFlags & VK_QUEUE_GRAPHICS_BIT) &&
        hasPresentSupport) {
      gfxQueueFamIdx = currentFamIdx;
      return true;
    }
  }
  return false;
}

bool Application::createDevice(VkPhysicalDevice physicalDevice) {
  // Query supported features
  VkPhysicalDeviceVulkan14Features supportedFeatures14{
      .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES,
      .pNext = nullptr};
  VkPhysicalDeviceVulkan13Features supportedFeatures13{
      .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
      .pNext = &supportedFeatures14};
  VkPhysicalDeviceVulkan12Features supportedFeatures12{
      .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
      .pNext = &supportedFeatures13};
  VkPhysicalDeviceFeatures2 supportedFeatures{
      .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
      .pNext = &supportedFeatures12};
  vkGetPhysicalDeviceFeatures2(physicalDevice, &supportedFeatures);

  // Check if what we need is supported
  if (!supportedFeatures13.dynamicRendering ||
      !supportedFeatures13.synchronization2 ||
      !supportedFeatures12.timelineSemaphore) {
    showError("Physical device doesn't meet the feature requirements");
    return false;
  }

  // Produce a separate features struct chain for device creation
  VkPhysicalDeviceVulkan14Features features14{
      .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES,
      .pNext = nullptr,
  };
  VkPhysicalDeviceVulkan13Features features13{
      .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
      .pNext = &features14,
      .synchronization2 = VK_TRUE,
      .dynamicRendering = VK_TRUE,
  };
  VkPhysicalDeviceVulkan12Features features12{
      .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
      .pNext = &features13,
      .timelineSemaphore = VK_TRUE,
  };
  VkPhysicalDeviceFeatures2 features{
      .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
      .pNext = &features12,
  };

  // Request the queues we will be using
  float queuePriority = 1.0f;
  std::vector<uint32_t> queueFamilies{gfxQueueFamIdx};
  VkDeviceQueueCreateInfo gfxQueueInfo{
      .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
      .queueFamilyIndex = gfxQueueFamIdx,
      .queueCount = 1,
      .pQueuePriorities = &queuePriority,
  };

  // Device specific extensions
  const std::vector<const char *> deviceExtensions{
      VK_KHR_SWAPCHAIN_EXTENSION_NAME};

  // Create device info
  VkDeviceCreateInfo devCreateInfo{
      .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
      .pNext = &features,
      .queueCreateInfoCount = 1,
      .pQueueCreateInfos = &gfxQueueInfo,
      .enabledExtensionCount = static_cast<uint32_t>(deviceExtensions.size()),
      .ppEnabledExtensionNames = deviceExtensions.data(),
      .pEnabledFeatures = nullptr,
  };

  if (vkCreateDevice(physicalDevice, &devCreateInfo, nullptr, &device) !=
      VK_SUCCESS) {
    return false;
  }

  // Get the VkQueue object
  vkGetDeviceQueue(device, gfxQueueFamIdx, 0, &gfxQueue);
  if (!gfxQueue) {
    showError("Couldn't get the graphics queue");
    return false;
  }
  return true;
}

bool Application::initializeVMA() {
  VmaVulkanFunctions vmaFuncInfo{};
  VmaAllocatorCreateInfo vmaAllocInfo{
      .flags = VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT,
      .physicalDevice = physicalDevice,
      .device = device,
      .pVulkanFunctions = &vmaFuncInfo,
      .instance = vulkanInstance,
      .vulkanApiVersion = VulkanVersion,
  };

  vmaImportVulkanFunctionsFromVolk(&vmaAllocInfo, &vmaFuncInfo);

  if (vmaCreateAllocator(&vmaAllocInfo, &vmaAllocator) != VK_SUCCESS) {
    return false;
  }
  return true;
}

bool Application::createSwapchain(uint32_t width, uint32_t height) {
  // Store swapchain size
  swapchainWidth = width;
  swapchainHeight = height;

  // Get capabilities of surface
  VkSurfaceCapabilitiesKHR surfaceCaps{};
  if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physicalDevice, surface,
                                                &surfaceCaps) != VK_SUCCESS) {
    showError("Couldn't get the surface capabilities");
    return false;
  }

  // Get number of images
  uint32_t requestedImageCount = std::max(2u, surfaceCaps.minImageCount);
  if (surfaceCaps.maxImageCount > 0) { // If it's zero there is no limit
    requestedImageCount =
        std::min(requestedImageCount, surfaceCaps.maxImageCount);
  }

  VkSwapchainCreateInfoKHR swapchainCreateInfo{
      .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
      .surface = surface,
      .minImageCount = requestedImageCount,
      .imageFormat = swapchainFormat,
      .imageColorSpace = VK_COLORSPACE_SRGB_NONLINEAR_KHR,
      .imageExtent{.width = swapchainWidth, .height = swapchainHeight},
      .imageArrayLayers = 1,
      .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
      .preTransform = surfaceCaps.currentTransform,
      .compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
      .presentMode = VK_PRESENT_MODE_FIFO_KHR,
  };

  if (vkCreateSwapchainKHR(device, &swapchainCreateInfo, nullptr, &swapchain) !=
      VK_SUCCESS) {
    showError("Error creating swapchain");
    return false;
  }

  // Get swapchain images
  uint32_t imageCount = 0;
  vkGetSwapchainImagesKHR(device, swapchain, &imageCount, nullptr);
  swapchainImages.resize(imageCount);
  vkGetSwapchainImagesKHR(device, swapchain, &imageCount,
                          swapchainImages.data());
  swapchainImageViews.resize(imageCount);

  // Create swapchain image views
  for (size_t i = 0; i < swapchainImages.size(); i++) {
    VkImageViewCreateInfo imgViewInfo{
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = swapchainImages[i],
        .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format = swapchainFormat,
        .subresourceRange{.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                          .baseMipLevel = 0,
                          .levelCount = 1,
                          .baseArrayLayer = 0,
                          .layerCount = 1},
    };
    if (vkCreateImageView(device, &imgViewInfo, nullptr,
                          &swapchainImageViews[i]) != VK_SUCCESS) {
      showError("Error creating swapchain image view");
      return false;
    }
  }

  // Semaphores used to signal render completion
  renderCompleteSemaphores.resize(swapchainImages.size());
  for (VkSemaphore &semaphore : renderCompleteSemaphores) {
    VkSemaphoreCreateInfo semaphoreInfo{
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
    };
    if (vkCreateSemaphore(device, &semaphoreInfo, nullptr, &semaphore) !=
        VK_SUCCESS) {
      showError("Error creating the render-complete semaphore");
      return false;
    }
  }

  // Create depth image
  VkImageCreateInfo depthCreateInfo{
      .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
      .imageType = VK_IMAGE_TYPE_2D,
      .format = depthFormat,
      .extent{.width = swapchainWidth, .height = swapchainHeight, .depth = 1},
      .mipLevels = 1,
      .arrayLayers = 1,
      .samples = VK_SAMPLE_COUNT_1_BIT,
      .tiling = VK_IMAGE_TILING_OPTIMAL,
      .usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
      .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
  };

  // Allocate memory for depth image using VMA
  VmaAllocationCreateInfo allocInfo{
      .flags = VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT,
      .usage = VMA_MEMORY_USAGE_AUTO,
  };
  if (vmaCreateImage(vmaAllocator, &depthCreateInfo, &allocInfo, &depthImage,
                     &depthImageAllocation, nullptr) != VK_SUCCESS) {
    showError("Error allocating depth image");
    return false;
  }

  // Create depth image view
  VkImageViewCreateInfo depthImgViewInfo{
      .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
      .image = depthImage,
      .viewType = VK_IMAGE_VIEW_TYPE_2D,
      .format = depthFormat,
      .subresourceRange{.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT,
                        .levelCount = 1,
                        .layerCount = 1},
  };
  if (vkCreateImageView(device, &depthImgViewInfo, nullptr, &depthImageView) !=
      VK_SUCCESS) {
    showError("Error creating depth image view");
    return false;
  }

  return true;
}

void Application::destroySwapchain() {
  // Destroy Image Views
  for (VkImageView swapchainImgView : swapchainImageViews) {
    vkDestroyImageView(device, swapchainImgView, nullptr);
  }
  swapchainImageViews.clear();

  // Destroy semaphores
  for (VkSemaphore &semaphore : renderCompleteSemaphores) {
    vkDestroySemaphore(device, semaphore, nullptr);
  }
  renderCompleteSemaphores.clear();

  // Destroy swapchain
  if (swapchain) {
    vkDestroySwapchainKHR(device, swapchain, nullptr);
    swapchain = nullptr;
  }

  // Destroy depth Image View
  if (depthImageView) {
    vkDestroyImageView(device, depthImageView, nullptr);
    vmaDestroyImage(vmaAllocator, depthImage, depthImageAllocation);
    depthImageView = nullptr;
  }
}

bool Application::createShaders() {
  // Create shader modules that graphics pipeline needs
  if (vertShader = createShaderModule("shader.vert", shaderc_vertex_shader);
      !vertShader) {
    return false;
  }
  if (fragShader = createShaderModule("shader.frag", shaderc_fragment_shader);
      !fragShader) {
    return false;
  }
  return true;
}

VkShaderModule Application::createShaderModule(const std::string &fileName,
                                               shaderc_shader_kind kind) const {
  // Read shader file from disk
  const std::string shaderPath = RESOURCES_PATH + fileName;
  const std::string src = readTextFile(shaderPath);
  if (src.empty()) {
    showError("Specified shader file doesn't exist: " + shaderPath);
    return nullptr;
  }

  // Compile shader to SPIR-V
  std::cout << "Compiling shader: " << shaderPath << std::endl;
  shaderc::Compiler compiler;
  shaderc::CompileOptions opts;
  opts.SetTargetEnvironment(shaderc_target_env_vulkan,
                            shaderc_env_version_vulkan_1_4);
  opts.SetTargetSpirv(shaderc_spirv_version_1_6);
  opts.SetOptimizationLevel(shaderc_optimization_level_performance);
  shaderc::CompilationResult result =
      compiler.CompileGlslToSpv(src, kind, fileName.c_str(), opts);

  if (result.GetCompilationStatus() != shaderc_compilation_status_success) {
    std::cerr << "Shader Compilation Error: " << result.GetErrorMessage()
              << std::endl;
    return nullptr;
  }

  // Pass SPIR-V to Vulkan and create shader module
  const size_t shaderSize =
      (result.cend() - result.cbegin()) * sizeof(uint32_t);
  VkShaderModuleCreateInfo moduleCreateInfo{
      .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
      .codeSize = shaderSize,
      .pCode = result.cbegin(),
  };

  VkShaderModule shaderModule = nullptr;
  if (vkCreateShaderModule(device, &moduleCreateInfo, nullptr, &shaderModule) !=
      VK_SUCCESS) {
    showError("Error creating shader module");
    return nullptr;
  }

  return shaderModule;
}

VkPipeline Application::createGraphicsPipeline() {
  // Define pipeline layout
  VkPipelineLayoutCreateInfo pipelineLayoutInfo{
      .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
      .setLayoutCount = 0,
      .pushConstantRangeCount = 0,
  };
  // Create pipeline layout
  if (vkCreatePipelineLayout(device, &pipelineLayoutInfo, nullptr,
                             &pipelineLayout) != VK_SUCCESS) {
    showError("Unable to create the pipeline layout");
    return nullptr;
  }

  // Configure shader stages struct
  const char *entryPoint = "main";
  std::vector<VkPipelineShaderStageCreateInfo> shaderStages{
      {
          .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
          .stage = VK_SHADER_STAGE_VERTEX_BIT,
          .module = vertShader,
          .pName = entryPoint,
      },
      {
          .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
          .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
          .module = fragShader,
          .pName = entryPoint,
      }};

  // Vertex pulling
  VkPipelineVertexInputStateCreateInfo vertInputInfo{
      .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
  };

  // Input assembly
  VkPipelineInputAssemblyStateCreateInfo inputAssemblyInfo{
      .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
      .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
  };

  // Depth/stencil configuration
  VkPipelineDepthStencilStateCreateInfo depthStencilInfo{
      .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
      .depthTestEnable = VK_TRUE,
      .depthWriteEnable = VK_TRUE,
      .depthCompareOp = VK_COMPARE_OP_LESS,
      .stencilTestEnable = VK_FALSE,
  };

  // Viewport input, nullptr because it will be dynamic
  VkPipelineViewportStateCreateInfo viewportInfo{
      .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
      .viewportCount = 1,
      .pViewports = nullptr,
      .scissorCount = 1,
      .pScissors = nullptr,
  };

  // Rasterizer settings
  VkPipelineRasterizationStateCreateInfo rasterInfo{
      .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
      .polygonMode = VK_POLYGON_MODE_FILL,
      .cullMode = VK_CULL_MODE_BACK_BIT,
      .frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE,
      .lineWidth = 1.0f,
  };

  // No multisampling
  VkPipelineMultisampleStateCreateInfo multisampleInfo{
      .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
      .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT,
  };

  // Alpha-blending
  VkPipelineColorBlendAttachmentState attachState{
      .blendEnable = VK_FALSE,
      .colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT,
  };
  VkPipelineColorBlendStateCreateInfo blendInfo{
      .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
      .attachmentCount = 1,
      .pAttachments = &attachState,
  };

  // Enable dynamic state
  std::vector<VkDynamicState> dynamicState{VK_DYNAMIC_STATE_VIEWPORT,
                                           VK_DYNAMIC_STATE_SCISSOR};
  VkPipelineDynamicStateCreateInfo dynamicStateInfo{
      .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
      .dynamicStateCount = static_cast<uint32_t>(dynamicState.size()),
      .pDynamicStates = dynamicState.data(),
  };

  // Structure required for dynamic rendering
  VkPipelineRenderingCreateInfo renderInfo{
      .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
      .colorAttachmentCount = 1,
      .pColorAttachmentFormats = &swapchainFormat,
      .depthAttachmentFormat = depthFormat,
  };

  // Create graphics pipeline
  VkGraphicsPipelineCreateInfo pipelineInfo{
      .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
      .pNext = &renderInfo,
      .stageCount = static_cast<uint32_t>(shaderStages.size()),
      .pStages = shaderStages.data(),
      .pVertexInputState = &vertInputInfo,
      .pInputAssemblyState = &inputAssemblyInfo,
      .pViewportState = &viewportInfo,
      .pRasterizationState = &rasterInfo,
      .pMultisampleState = &multisampleInfo,
      .pDepthStencilState = &depthStencilInfo,
      .pColorBlendState = &blendInfo,
      .pDynamicState = &dynamicStateInfo,
      .layout = pipelineLayout,
      .renderPass = VK_NULL_HANDLE,
  };
  if (vkCreateGraphicsPipelines(device, nullptr, 1, &pipelineInfo, nullptr,
                                &pipeline) != VK_SUCCESS) {
    showError("Error creating the pipeline");
    return nullptr;
  }
  return pipeline;
}

bool Application::createSyncResources() {
  // Create timeline semaphore
  VkSemaphoreTypeCreateInfo semaphoreTypeInfo{
      .sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO,
      .semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE,
      .initialValue = MaxFramesInFlight,
  };
  VkSemaphoreCreateInfo semaphoreInfo{
      .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
      .pNext = &semaphoreTypeInfo,
  };
  if (vkCreateSemaphore(device, &semaphoreInfo, nullptr, &timelineSemaphore) !=
      VK_SUCCESS) {
    showError("Unable to create timeline semaphore");
    return false;
  }

  // Per-frame image-acquire semaphores
  for (FrameResources &res : frameResources) {
    // Create binary semaphores
    VkSemaphoreCreateInfo semaphoreInfo{
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    if (vkCreateSemaphore(device, &semaphoreInfo, nullptr,
                          &res.imageAcquiredSemaphore) != VK_SUCCESS) {
      showError("Error creating per-frame image-acquire semaphore");
      return false;
    }
  }

  return true;
}

bool Application::createCommandBuffers() {
  for (FrameResources &res : frameResources) {
    // Create command pool for each frame
    VkCommandPoolCreateInfo poolInfo{
        .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .queueFamilyIndex = gfxQueueFamIdx,
    };
    if (vkCreateCommandPool(device, &poolInfo, nullptr, &res.commandPool) !=
        VK_SUCCESS) {
      showError("Unable to create command buffer pool");
      return false;
    }

    // Create command buffer
    VkCommandBufferAllocateInfo cmdAllocInfo{
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = res.commandPool,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = 1,
    };
    if (vkAllocateCommandBuffers(device, &cmdAllocInfo, &res.commandBuffer) !=
        VK_SUCCESS) {
      showError("Unable to allocate command buffer");
      return false;
    }
  }
  return true;
}

void Application::render() {
  // First check if swapchain is valid
  if (requireSwapchainRecreate) {
    vkDeviceWaitIdle(device);
    destroySwapchain();
    createSwapchain(width, height);
    requireSwapchainRecreate = false;
  }

  const uint32_t frameResIndex = frameIndex++ % MaxFramesInFlight;
  const uint64_t signalValue = nextSignalValue++;
  const uint64_t waitValue = signalValue - MaxFramesInFlight;

  VkSemaphoreWaitInfo waitInfo{
      .sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO,
      .semaphoreCount = 1,
      .pSemaphores = &timelineSemaphore,
      .pValues = &waitValue,
  };
  vkWaitSemaphores(device, &waitInfo, UINT64_MAX);

  // Record commands
  FrameResources &res = frameResources[frameResIndex];
  vkResetCommandPool(device, res.commandPool, 0);

  // Get resources for this frame
  VkSemaphore imageAcquireSemaphore =
      frameResources[frameResIndex].imageAcquiredSemaphore;

  uint32_t imageIndex = 0;
  VkResult acquireResult =
      vkAcquireNextImageKHR(device, swapchain, UINT64_MAX,
                            imageAcquireSemaphore, VK_NULL_HANDLE, &imageIndex);

  // Handle resize and out-of-date images, may need swapchain recreate
  if (acquireResult == VK_ERROR_OUT_OF_DATE_KHR) {
    // The image cannot be used, we cannot render this frame
    requireSwapchainRecreate = true;
    return;
  } else if (acquireResult == VK_SUBOPTIMAL_KHR) {
    // We can render this frame, recreate next frame
    requireSwapchainRecreate = true;
  }

  // Begin recording commands
  VkCommandBufferBeginInfo cmdBeginInfo{
      .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
      .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
  };
  vkBeginCommandBuffer(res.commandBuffer, &cmdBeginInfo);

  // Transition the color and depth images
  std::vector<VkImageMemoryBarrier2> layoutBarriers{
      {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
       .srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
       .srcAccessMask = 0,
       .dstStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
       .dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
       .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
       .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
       .image = swapchainImages[imageIndex],
       .subresourceRange{
           .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
           .baseMipLevel = 0,
           .levelCount = 1,
           .baseArrayLayer = 0,
           .layerCount = 1,
       }},
      {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
       .srcStageMask = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT,
       .srcAccessMask = 0,
       .dstStageMask = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                       VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
       .dstAccessMask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
       .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
       .newLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
       .image = depthImage,
       .subresourceRange{
           .aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT,
           .baseMipLevel = 0,
           .levelCount = 1,
           .baseArrayLayer = 0,
           .layerCount = 1,
       }}};
  VkDependencyInfo depInfo{
      .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
      .imageMemoryBarrierCount = static_cast<uint32_t>(layoutBarriers.size()),
      .pImageMemoryBarriers = layoutBarriers.data(),
  };
  vkCmdPipelineBarrier2(res.commandBuffer, &depInfo);

  // Setup attachments (color and depth) and begin rendering (dynamic)
  VkRenderingAttachmentInfo colorAttachInfo{
      .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
      .imageView = swapchainImageViews[imageIndex],
      .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,   // Clear the image
      .storeOp = VK_ATTACHMENT_STORE_OP_STORE, // Keep data for presentation
      .clearValue{.color{0.01f, 0.01f, 0.01f, 1}},
  };
  VkRenderingAttachmentInfo depthAttachInfo{
      .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
      .imageView = depthImageView,
      .imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
      .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,       // Clear the depth data
      .storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE, // Don't care after rendering
      .clearValue{.depthStencil{1.0f, 0}},
  };
  VkRenderingInfo renderingInfo{
      .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
      .renderArea{.offset{.x = 0, .y = 0},
                  .extent{.width = swapchainWidth, .height = swapchainHeight}},
      .layerCount = 1,
      .colorAttachmentCount = 1,
      .pColorAttachments = &colorAttachInfo,
      .pDepthAttachment = &depthAttachInfo,
  };

  // Begin dynamic rendering
  vkCmdBeginRendering(res.commandBuffer, &renderingInfo);
  {
    // Set viewport and scissor state
    VkViewport viewport{
        .x = 0,
        .y = 0,
        .width = static_cast<float>(swapchainWidth),
        .height = static_cast<float>(swapchainHeight),
    };
    vkCmdSetViewport(res.commandBuffer, 0, 1, &viewport);

    VkRect2D scissor{
        .offset{.x = 0, .y = 0},
        .extent{.width = swapchainWidth, .height = swapchainHeight},
    };
    vkCmdSetScissor(res.commandBuffer, 0, 1, &scissor);

    // Draw triangle
    vkCmdBindPipeline(res.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                      pipeline);
    vkCmdDraw(res.commandBuffer, 3, 1, 0, 0);
  }
  // End dynamic rendering
  vkCmdEndRendering(res.commandBuffer);

  // Transition image from color attachment to presentation so we can show it
  VkImageMemoryBarrier2 presentLayoutBarrier{
      .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
      .srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
      .srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
      .dstStageMask =
          VK_PIPELINE_STAGE_2_NONE, // cache is flushed, layout is transitioned
      .dstAccessMask = 0,
      .oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      .newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
      .image = swapchainImages[imageIndex],
      .subresourceRange{
          .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
          .baseMipLevel = 0,
          .levelCount = 1,
          .baseArrayLayer = 0,
          .layerCount = 1,
      },
  };
  VkDependencyInfo presentDepInfo{
      .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
      .imageMemoryBarrierCount = 1,
      .pImageMemoryBarriers = &presentLayoutBarrier,
  };
  vkCmdPipelineBarrier2(res.commandBuffer, &presentDepInfo);

  vkEndCommandBuffer(res.commandBuffer);

  // Ensure swapchain image is actually available to start color output
  VkSemaphoreSubmitInfo imageAcquireWaitInfo{
      .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
      .semaphore = imageAcquireSemaphore,
      .stageMask =
          VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, // Wait before
                                                           // drawing to image
  };
  // Signal that image can be presented
  std::vector<VkSemaphoreSubmitInfo> semaphoreSignals{
      {
          // Render work completion signal
          .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
          .semaphore = renderCompleteSemaphores[imageIndex],
          .stageMask = VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT,
      },
      {
          // Entire frame is completed (timeline)
          .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
          .semaphore = timelineSemaphore,
          .value = signalValue,
          .stageMask = VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT,
      }};

  // Create submit info
  VkCommandBufferSubmitInfo cmdSubmitInfo{
      .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO,
      .commandBuffer = res.commandBuffer,
  };
  VkSubmitInfo2 submitInfo{
      .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2,
      .waitSemaphoreInfoCount = 1,
      .pWaitSemaphoreInfos = &imageAcquireWaitInfo, // Ensure image is ready
      .commandBufferInfoCount = 1,
      .pCommandBufferInfos = &cmdSubmitInfo,
      .signalSemaphoreInfoCount =
          static_cast<uint32_t>(semaphoreSignals.size()),
      .pSignalSemaphoreInfos = semaphoreSignals.data(),
  };
  vkQueueSubmit2(gfxQueue, 1, &submitInfo, VK_NULL_HANDLE);

  // Present image
  VkPresentInfoKHR presentInfo{
      .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
      .waitSemaphoreCount = 1,
      .pWaitSemaphores =
          &renderCompleteSemaphores[imageIndex], // Render work completed
                                                 // semaphore
      .swapchainCount = 1,
      .pSwapchains = &swapchain,
      .pImageIndices = &imageIndex,
      .pResults = nullptr,
  };
  vkQueuePresentKHR(gfxQueue, &presentInfo);
}
