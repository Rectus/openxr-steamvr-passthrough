
#include "pch.h"
#include "async_renderer.h"
#include "mathutil.h"
#include "renderdoc_app.h"
#include "pathutil.h"
#include "perfutil.h"
#include "renderutil.h"
#include "vulkan_util.h"
#include "volk.h"

#include "passthrough_renderer.h"

#include "shaders\vulkan_disparity_guided_edge_enhance.comp.spv.h"
#include "shaders\vulkan_disparity_fill_holes.comp.spv.h"
#include "shaders\vulkan_disparity_joint_bilateral.comp.spv.h"
#include "shaders\vulkan_disparity_to_depth_reprojection.comp.spv.h"
#include "shaders\vulkan_depth_bilateral.comp.spv.h"
#include "shaders\vulkan_depth_history_reprojection.comp.spv.h"
#include "shaders\vulkan_depth_map_fill.comp.spv.h"
#include "shaders\vulkan_frame_rectify.comp.spv.h"
#include "shaders\vulkan_motion_vectors_to_disparity.comp.spv.h"



#define RENDERDOC_DLL_PATH_REG_KEY L"SOFTWARE\\Classes\\RenderDoc.RDCCapture.1\\DefaultIcon\\"

struct alignas(16) CSReprojectionConstantBuffer
{
	XrMatrix4x4f CameraToHMDViewLeft;
	XrMatrix4x4f CameraToHMDViewRight;
	XrMatrix4x4f HMDViewToProjectionNDCLeft;
	XrMatrix4x4f HMDViewToProjectionNDCRight;
	XrMatrix4x4f HMDPrevProjectionToProjectionNDCLeft;
	XrMatrix4x4f HMDPrevProjectionToProjectionNDCRight;
	XrMatrix4x4f CameraProjectionUVNormToHMDProjectionUVNormLeft;
	XrMatrix4x4f CameraProjectionUVNormToHMDProjectionUVNormRight;
	XrMatrix4x4f DisparityToDepth;
	float TemporalReprojectionBlendFactor;
	float TemporalReprojectionMaxBlendDistance;
	int TemporalReprojectionDecayBuffer;
	VkBool32 bCameraIPDGreaterThanHMD;
};

struct alignas(16) CSAsyncPushConstantBuffer
{
	VkBool32 bHasInputConfidence;
	VkBool32 bDoCrossEye;
	VkBool32 bUseDepthHistory;
	uint32_t DispBilateralDisparityCutoff;
	float DispBilateralJointInfluence;
	int32_t EdgeEnhanceDisparityTreshold;
	float EdgeEnhanceLumaTreshold;
	float EdgeEnhanceChromaTreshold;
};

#define MAX_DISP_FILTER_DIST 10
#define MAX_DEPTH_FILTER_DIST 5
#define DISP_COLOR_WEIGHT_CLAMP 48
#define DEPTH_DIST_STEPS 16
#define DEPTH_DIST_MAX 3.0f


// Using the default sparse 16 byte aligned arrays for a bit of performance over packing them.
struct  CSFilterKernels
{
	float DispLumaWeights[DISP_COLOR_WEIGHT_CLAMP][4];
	float DispChromaWeights[DISP_COLOR_WEIGHT_CLAMP][4];
	float DispSpaceWeights[MAX_DISP_FILTER_DIST][MAX_DISP_FILTER_DIST][4];
	float DepthSpaceWeights[MAX_DEPTH_FILTER_DIST][MAX_DEPTH_FILTER_DIST][4];
	float DepthDistWeights[DEPTH_DIST_STEPS][4];
};



static RENDERDOC_API_1_7_0* g_renderDocAPI = nullptr;


inline VkFormat CameraFrameFormatToVulkan(const ECameraFrameFormat in)
{
	switch (in)
	{
	case FrameFormat_RGBX32:
		return VK_FORMAT_R8G8B8A8_UNORM;
	case FrameFormat_RGB24:
		return VK_FORMAT_R8G8B8_UNORM;
	case FrameFormat_YUYV16:
		//return VK_FORMAT_G8B8G8R8_422_UNORM;
		return VK_FORMAT_R8G8B8A8_UNORM;
	case FrameFormat_NV12:
	case FrameFormat_NV12_2:
		//return VK_FORMAT_G8_B8R8_2PLANE_420_UNORM;
		return VK_FORMAT_R8_UNORM;
	case FrameFormat_BAYER16BG:
	case FrameFormat_MJPEG:
	case FrameFormat_RAW10:
	default:
		return VK_FORMAT_UNDEFINED;
	}
}



AsyncRenderer::~AsyncRenderer()
{
	std::unique_lock destructLock(m_accessMutex);

	if (!m_device || !m_queue)
	{
		return;
	}

	if (!vkQueueWaitIdle(m_queue))
	{
		return;
	}

	m_opticalFlow.DeinitInitOpticalFlow();
	m_frameDecoder.Deinit();

	DestroyTexture(m_sharedDistortionTexture);
	DestroyTexture(m_dispconfTexture);
	DestroyTexture(m_rawCameraTexture);
	DestroyTexture(m_intermediateDispConfTexture);
	DestroyTexture(m_crossDepthTexture);
	DestroyTexture(m_depthHistoryTexture);
	DestroyTexture(m_rectifiedCameraTexture[0]);
	DestroyTexture(m_rectifiedCameraTexture[1]);
	for (int i = 0; i < NUM_BUFFERED_FRAMES; i++)
	{
		DestroyTexture(m_decodedCameraTexture[i]);
		DestroyTexture(m_sharedCameraTexture[i]);
		DestroyTexture(m_outputDepthTexture[i]);
		DestroyTexture(m_sharedMotionVectorTexture[i]);
	}

	if (m_pipelineEdgeEnhance != VK_NULL_HANDLE)
	{
		vkDestroyPipeline(m_device, m_pipelineEdgeEnhance, nullptr);
		m_pipelineEdgeEnhance = VK_NULL_HANDLE;
	}
	if (m_pipelineFillHoles != VK_NULL_HANDLE)
	{
		vkDestroyPipeline(m_device, m_pipelineFillHoles, nullptr);
		m_pipelineFillHoles = VK_NULL_HANDLE;
	}
	if (m_pipelineJointBilateral != VK_NULL_HANDLE)
	{
		vkDestroyPipeline(m_device, m_pipelineJointBilateral, nullptr);
		m_pipelineJointBilateral = VK_NULL_HANDLE;
	}
	if (m_pipelineDepthReprojection != VK_NULL_HANDLE)
	{
		vkDestroyPipeline(m_device, m_pipelineDepthReprojection, nullptr);
		m_pipelineDepthReprojection = VK_NULL_HANDLE;
	}
	if (m_pipelineHistoryReprojection != VK_NULL_HANDLE)
	{
		vkDestroyPipeline(m_device, m_pipelineHistoryReprojection, nullptr);
		m_pipelineHistoryReprojection = VK_NULL_HANDLE;
	}
	if (m_pipelineDepthMapFill != VK_NULL_HANDLE)
	{
		vkDestroyPipeline(m_device, m_pipelineDepthMapFill, nullptr);
		m_pipelineDepthMapFill = VK_NULL_HANDLE;
	}
	if (m_pipelineFrameRectify != VK_NULL_HANDLE)
	{
		vkDestroyPipeline(m_device, m_pipelineFrameRectify, nullptr);
		m_pipelineFrameRectify = VK_NULL_HANDLE;
	}
	if (m_pipelineMotionVectorsToDisparity != VK_NULL_HANDLE)
	{
		vkDestroyPipeline(m_device, m_pipelineMotionVectorsToDisparity, nullptr);
		m_pipelineMotionVectorsToDisparity = VK_NULL_HANDLE;
	}

	for (std::function<void()> deleteFunc : m_deletionQueue)
	{
		deleteFunc();
	}

	vkDestroyDevice(m_device, nullptr);
}





bool AsyncRenderer::InitRenderer()
{
	std::unique_lock initLock(m_accessMutex);

	Config_Main& mainConfig = m_configManager->GetConfig_Main();

	if (mainConfig.EnableRenderDocDebugging)
	{
		HMODULE module = nullptr;

		if (mainConfig.AutostartRenderDocInstance)
		{
			HKEY key;
			if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, RENDERDOC_DLL_PATH_REG_KEY, 0, KEY_READ, &key) == ERROR_SUCCESS)
			{
				WCHAR path[256] = { 0 };
				DWORD pathSize = 255;

				LSTATUS ret = RegGetValueW(key, NULL, NULL, RRF_RT_REG_SZ, NULL, &path, &pathSize);
				if (ret == ERROR_SUCCESS)
				{
					std::filesystem::path dirPath(ToUTF8String(path));
					dirPath.replace_filename("renderdoc.dll");

					module = LoadLibraryW(ToWideString(dirPath.string()).data());
					if (module)
					{
						g_logger->info("Starting RenderDoc instance...");
					}
				}
				RegCloseKey(key);
			}
		}
		else
		{
			module = GetModuleHandleA("renderdoc.dll");
		}

		if (module)
		{
			pRENDERDOC_GetAPI RENDERDOC_GetAPI = (pRENDERDOC_GetAPI)GetProcAddress(module, "RENDERDOC_GetAPI");
			int result = RENDERDOC_GetAPI(eRENDERDOC_API_Version_1_7_0, (void**)&g_renderDocAPI);
			if (result == 1)
			{
				g_logger->info("RenderDoc API enabled for async renderer");
			}
			else
			{
				g_logger->warn("Failed to initalize RenderDoc API: {}", result);
			}
		}
	}
	VkApplicationInfo appInfo{ VK_STRUCTURE_TYPE_APPLICATION_INFO };
	appInfo.apiVersion = VK_API_VERSION_1_3; // Using Vulkan 1.3 instead of 1.4 for better application support.

	std::vector<const char*> validationLayers;
	if (mainConfig.EnableAsyncVulkanValidation)
	{
		validationLayers.push_back("VK_LAYER_KHRONOS_validation");
	}

	std::vector<const char*> instanceExtensions;
	instanceExtensions.push_back(VK_KHR_EXTERNAL_MEMORY_CAPABILITIES_EXTENSION_NAME);
	if (g_renderDocAPI)
	{
		instanceExtensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
	}

	VkInstanceCreateInfo createInfo{ VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
	createInfo.pApplicationInfo = &appInfo;
	createInfo.enabledLayerCount = (uint32_t)validationLayers.size();
	createInfo.ppEnabledLayerNames = validationLayers.data();
	createInfo.enabledExtensionCount = (uint32_t)instanceExtensions.size();
	createInfo.ppEnabledExtensionNames = instanceExtensions.data();

	if (vkCreateInstance(&createInfo, nullptr, &m_instance) != VK_SUCCESS)
	{
		g_logger->error("vkCreateInstance failure!");
		return false;
	}

	volkLoadInstance(m_instance);

	uint32_t deviceCount = 0;
	vkEnumeratePhysicalDevices(m_instance, &deviceCount, nullptr);

	std::vector<VkPhysicalDevice> devices(deviceCount);
	vkEnumeratePhysicalDevices(m_instance, &deviceCount, devices.data());

	if (deviceCount < 1)
	{
		g_logger->error("Failed to enumerate Vulkan devices!");
		return false;
	}

	bool bFoundPhysDevice = false;

	uint64_t gpuLUID = m_inlineRenderer.lock()->GetRenderDeviceLUID();

	for (uint32_t i = 0; i < deviceCount; i++)
	{
		VkPhysicalDeviceProperties2 deviceProps = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
		VkPhysicalDeviceIDProperties deviceIDProps = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES };
		deviceProps.pNext = &deviceIDProps;
		vkGetPhysicalDeviceProperties2(devices[i], &deviceProps);

		if (gpuLUID == *reinterpret_cast<uint64_t*>(deviceIDProps.deviceLUID))
		{
			m_physDevice = devices[i];
			bFoundPhysDevice = true;
			break;
		}
	}

	if (!bFoundPhysDevice)
	{
		g_logger->error("No matching Vulkan physical device found for LUID {}!", gpuLUID);
		return false;
	}


	vkGetPhysicalDeviceMemoryProperties(m_physDevice, &m_memProps);

#if 0
	for (uint32_t i = 0; i < m_memProps.memoryTypeCount; i++)
	{
		VkMemoryHeap& heap = m_memProps.memoryHeaps[m_memProps.memoryTypes[i].heapIndex];


		g_logger->info("Memory {}:", i);
		g_logger->info("\tHeap {}: {} MB, Flags: 0x{:x}", m_memProps.memoryTypes[i].heapIndex, heap.size / (1024 * 1024), heap.flags);
		g_logger->info("\tFlags 0x{:x}", static_cast<uint32_t>(m_memProps.memoryTypes[i].propertyFlags));
		if(m_memProps.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)
		{
			g_logger->info("\tDEVICE_LOCAL");
		}
		if (m_memProps.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)
		{
			g_logger->info("\tHOST_VISIBLE");
		}
		if (m_memProps.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)
		{
			g_logger->info("\tHOST_COHERENT");
		}
	}
#endif



	std::vector<const char*> deviceExtensions;
	deviceExtensions.push_back(VK_KHR_EXTERNAL_MEMORY_WIN32_EXTENSION_NAME);

	bool bHostCopyExtensionFound = false;
	bool bExternalMemWin32Found = false;
	bool bNVOpticalFlowFound = false;
	{


		uint32_t numExtensions = 0;
		vkEnumerateDeviceExtensionProperties(m_physDevice, nullptr, &numExtensions, nullptr);
		std::vector<VkExtensionProperties> extensions(numExtensions);
		vkEnumerateDeviceExtensionProperties(m_physDevice, nullptr, &numExtensions, extensions.data());

		for (uint32_t i = 0; i < numExtensions; i++)
		{
			if (strncmp(extensions[i].extensionName, VK_EXT_HOST_IMAGE_COPY_EXTENSION_NAME, VK_MAX_EXTENSION_NAME_SIZE - 1) == 0)
			{
				bHostCopyExtensionFound = true;
				deviceExtensions.push_back(VK_EXT_HOST_IMAGE_COPY_EXTENSION_NAME);
			}
			if (strncmp(extensions[i].extensionName, VK_KHR_EXTERNAL_MEMORY_WIN32_EXTENSION_NAME, VK_MAX_EXTENSION_NAME_SIZE - 1) == 0)
			{
				bExternalMemWin32Found = true;
			}
			if (strncmp(extensions[i].extensionName, VK_NV_OPTICAL_FLOW_EXTENSION_NAME, VK_MAX_EXTENSION_NAME_SIZE - 1) == 0)
			{
				bNVOpticalFlowFound = true;
			}
		}

		if (!bExternalMemWin32Found)
		{
			g_logger->error("Required Vulkan extension VK_KHR_external_memory_win32 not found!");
			return false;
		}
	}

	VkPhysicalDeviceVulkan12Features enabledVK12Features = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
	enabledVK12Features.timelineSemaphore = true;
	VkPhysicalDeviceOpticalFlowFeaturesNV enabledOpticalFlowFeatures = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_OPTICAL_FLOW_FEATURES_NV };
	VkPhysicalDeviceSynchronization2Features enabledSyncFeatures = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES };
	enabledSyncFeatures.synchronization2 = true;
	VkPhysicalDeviceSamplerYcbcrConversionFeatures enabledConversionFeatures{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SAMPLER_YCBCR_CONVERSION_FEATURES };
	VkPhysicalDeviceHostImageCopyFeaturesEXT enabledHostCopyFeatures{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_HOST_IMAGE_COPY_FEATURES };

	enabledHostCopyFeatures.pNext = &enabledConversionFeatures;
	enabledConversionFeatures.pNext = &enabledSyncFeatures;
	enabledSyncFeatures.pNext = &enabledOpticalFlowFeatures;
	enabledOpticalFlowFeatures.pNext = &enabledVK12Features;
	{
		VkPhysicalDeviceVulkan12Features vk12Features = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
		VkPhysicalDeviceSynchronization2Features syncFeatures{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES };
		VkPhysicalDeviceSamplerYcbcrConversionFeatures conversionFeatures{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SAMPLER_YCBCR_CONVERSION_FEATURES };
		VkPhysicalDeviceHostImageCopyFeaturesEXT hostCopyFeatures{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_HOST_IMAGE_COPY_FEATURES };
		hostCopyFeatures.pNext = &conversionFeatures;
		conversionFeatures.pNext = &syncFeatures;
		syncFeatures.pNext = &vk12Features;
		VkPhysicalDeviceFeatures2 physFeatures{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
		physFeatures.pNext = &hostCopyFeatures;

		vkGetPhysicalDeviceFeatures2(m_physDevice, &physFeatures);

		if (bHostCopyExtensionFound && hostCopyFeatures.hostImageCopy)
		{
			g_logger->info("Vulkan host image copy support found");
			enabledHostCopyFeatures.hostImageCopy = true;
			m_bHostImageCopyEnabled = true;
		}
		if (conversionFeatures.samplerYcbcrConversion)
		{
			enabledConversionFeatures.samplerYcbcrConversion = true;
			m_bSamplerYcbcrConversionEnabled = true;
		}

		if (!syncFeatures.synchronization2)
		{
			g_logger->error("Vulkan synchronization2 support not found!");
			return false;
		}

		if (!vk12Features.timelineSemaphore)
		{
			g_logger->error("Vulkan timeline semaphore support not found!");
			return false;
		}
	}

	if (bNVOpticalFlowFound)
	{
		m_bOpticalFlowEnabled = m_opticalFlow.CheckOpticalFlowSupport(m_physDevice);

		if (m_bOpticalFlowEnabled)
		{
			g_logger->info("VK_NV_optical_flow enabled");
			deviceExtensions.push_back(VK_NV_OPTICAL_FLOW_EXTENSION_NAME);
			enabledOpticalFlowFeatures.opticalFlow = true;
		}
	}





	uint32_t familyPropsCount = 0;

	vkGetPhysicalDeviceQueueFamilyProperties(m_physDevice, &familyPropsCount, nullptr);

	std::vector<VkQueueFamilyProperties> familyProps;
	familyProps.resize(familyPropsCount);

	vkGetPhysicalDeviceQueueFamilyProperties(m_physDevice, &familyPropsCount, familyProps.data());

	bool bFoundQueue = false;

	for (uint32_t i = 0; i < familyPropsCount; i++)
	{
		// Prioritize queues without graphics
		if ((familyProps[i].queueFlags & VK_QUEUE_TRANSFER_BIT) &&
			(familyProps[i].queueFlags & VK_QUEUE_COMPUTE_BIT) &&
			(familyProps[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) == 0 &&
			familyProps[i].queueCount >= 2)
		{
			bFoundQueue = true;
			m_queueFamilyIndex = i;
			break;
		}
		else if (!bFoundQueue &&
			(familyProps[i].queueFlags & VK_QUEUE_TRANSFER_BIT) &&
			(familyProps[i].queueFlags & VK_QUEUE_COMPUTE_BIT) &&
			familyProps[i].queueCount >= 2)
		{
			bFoundQueue = true;
			m_queueFamilyIndex = i;
		}
	}

	if (!bFoundQueue)
	{
		g_logger->error("No valid Vulkan device queues found!");
		return false;
	}

	float queuePriorities[2] = { 0.1f, 0.11f };

	std::vector<VkDeviceQueueCreateInfo> queueInfos;
	VkDeviceQueueCreateInfo queueEntry = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
	queueEntry.queueCount = 2;
	queueEntry.queueFamilyIndex = m_queueFamilyIndex;
	queueEntry.pQueuePriorities = queuePriorities;
	queueInfos.push_back(queueEntry);


	float ofQueuePriority = 0.1f;

	if (m_bOpticalFlowEnabled)
	{
		bool bFoundOFQueue = false;

		for (uint32_t i = 0; i < familyPropsCount; i++)
		{
			if (familyProps[i].queueFlags & VK_QUEUE_OPTICAL_FLOW_BIT_NV)
			{
				m_opticalFlowQueueFamilyIndex = i;

				

				bFoundOFQueue = true;
				break;
			}
		}

		if (!bFoundOFQueue)
		{
			g_logger->error("No valid queue for optical flow found!");
			return false;
		}
		VkDeviceQueueCreateInfo ofQueueEntry = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
		ofQueueEntry.queueCount = 1;
		ofQueueEntry.queueFamilyIndex = m_opticalFlowQueueFamilyIndex;
		ofQueueEntry.pQueuePriorities = &ofQueuePriority;
		queueInfos.push_back(ofQueueEntry);
	}


	


	

	VkDeviceCreateInfo deviceInfo = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
	deviceInfo.pNext = &enabledHostCopyFeatures;
	deviceInfo.queueCreateInfoCount = (uint32_t)queueInfos.size();
	deviceInfo.pQueueCreateInfos = queueInfos.data();
	deviceInfo.enabledExtensionCount = (uint32_t)deviceExtensions.size();
	deviceInfo.ppEnabledExtensionNames = deviceExtensions.data();

	if (vkCreateDevice(m_physDevice, &deviceInfo, nullptr, &m_device) != VK_SUCCESS)
	{
		g_logger->error("vkCreateDevice failure!");
		return false;
	}
	
	vkGetDeviceQueue(m_device, m_queueFamilyIndex, 0, &m_queue);


	VkCommandPoolCreateInfo poolCreateInfo{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
	poolCreateInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
	poolCreateInfo.queueFamilyIndex = m_queueFamilyIndex;

	if (vkCreateCommandPool(m_device, &poolCreateInfo, nullptr, &m_commandPool) != VK_SUCCESS)
	{
		g_logger->error("vkCreateCommandPool failure!");
		return false;
	}
	m_deletionQueue.push_back([=]() { vkDestroyCommandPool(m_device, m_commandPool, nullptr); });

	VkCommandBufferAllocateInfo allocInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
	allocInfo.commandPool = m_commandPool;
	allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	allocInfo.commandBufferCount = 2;

	VkCommandBuffer buffers[2] = {};

	if (vkAllocateCommandBuffers(m_device, &allocInfo, buffers) != VK_SUCCESS)
	{
		g_logger->error("vkAllocateCommandBuffers failure!");
		return false;
	}
	m_commandBufferPrepare = buffers[0];
	m_commandBuffer = buffers[1];
	m_deletionQueue.push_back([=]() { vkFreeCommandBuffers(m_device, m_commandPool, 1, &m_commandBufferPrepare); });
	m_deletionQueue.push_back([=]() { vkFreeCommandBuffers(m_device, m_commandPool, 1, &m_commandBuffer); });



#define CREATE_SHADER(device, byteCode, shaderModule, deletionQueue) \
shaderModule = CreateShaderModule(device, byteCode, ARRAYSIZE(byteCode) * sizeof(byteCode[0])); \
if (shaderModule == nullptr){ \
	g_logger->error("Failed to create" #shaderModule); \
	return false; } \
SetVulkanDebugName(device, shaderModule, VK_OBJECT_TYPE_SHADER_MODULE, #shaderModule); \
deletionQueue.push_back([=]() { vkDestroyShaderModule(device, shaderModule, nullptr); });


	CREATE_SHADER(m_device, g_DisparityEdgeEnhanceCS, m_disparityEdgeEnhanceCS, m_deletionQueue);
	CREATE_SHADER(m_device, g_DisparityFillHolesCS, m_disparityFillHolesCS, m_deletionQueue);
	CREATE_SHADER(m_device, g_DisparityJointBilateralCS, m_disparityJointBilateralCS, m_deletionQueue);
	CREATE_SHADER(m_device, g_DisparityToDepthReprojectionCS, m_disparityToDepthReprojectionCS, m_deletionQueue);
	CREATE_SHADER(m_device, g_DepthBilateralCS, m_depthBilateralCS, m_deletionQueue);
	CREATE_SHADER(m_device, g_DepthHistoryReprojectionCS, m_depthHistoryReprojectionCS, m_deletionQueue);
	CREATE_SHADER(m_device, g_DepthMapFillCS, m_DepthMapFillCS, m_deletionQueue);
	CREATE_SHADER(m_device, g_FrameRectifyCS, m_frameRectifyCS, m_deletionQueue);
	CREATE_SHADER(m_device, g_MotionVectorsToDisparityCS, m_motionVectorsToDisparityCS, m_deletionQueue);




	if (!CreateBuffer(m_reprojectionConstantBuffer, m_reprojectionConstantBufferMem, sizeof(CSReprojectionConstantBuffer), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &m_deletionQueue))
	{
		g_logger->error("m_reprojectionConstantBuffer creation failure!");
		return false;
	}

	if (vkMapMemory(m_device, m_reprojectionConstantBufferMem, 0, sizeof(CSReprojectionConstantBuffer), 0, reinterpret_cast<void**>(&m_reprojectionConstantBufferMappedMem)) != VK_SUCCESS)
	{
		g_logger->error("Failed to map UBO memory!");
		return false;
	}

	if (!CreateBuffer(m_filterKernelBuffer, m_filterKernelBufferMem, sizeof(CSFilterKernels), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &m_deletionQueue))
	{
		g_logger->error("m_filterKernelBuffer creation failure!");
		return false;
	}
	

	VkSamplerCreateInfo samplerInfo{ VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
	samplerInfo.magFilter = VK_FILTER_LINEAR;
	samplerInfo.minFilter = VK_FILTER_LINEAR;
	samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;

	if (vkCreateSampler(m_device, &samplerInfo, nullptr, &m_samplerBilinear) != VK_SUCCESS)
	{
		g_logger->error("vkCreateSampler failure!");
		return false;
	}
	m_deletionQueue.push_back([=]() { vkDestroySampler(m_device, m_samplerBilinear, nullptr); });

	samplerInfo.magFilter = VK_FILTER_NEAREST;
	samplerInfo.minFilter = VK_FILTER_NEAREST;

	if (vkCreateSampler(m_device, &samplerInfo, nullptr, &m_samplerNearest) != VK_SUCCESS)
	{
		g_logger->error("vkCreateSampler failure!");
		return false;
	}
	m_deletionQueue.push_back([=]() { vkDestroySampler(m_device, m_samplerNearest, nullptr); });


	VkDescriptorPoolSize poolSizes[3] =
	{
		{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2},
		{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 6},
		{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 7}
	};

	VkDescriptorPoolCreateInfo poolInfo{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
	poolInfo.poolSizeCount = 3;
	poolInfo.pPoolSizes = poolSizes;
	poolInfo.maxSets = 1;

	if (vkCreateDescriptorPool(m_device, &poolInfo, nullptr, &m_descriptorPool) != VK_SUCCESS)
	{
		g_logger->error("vkCreateDescriptorPool failure!");
		return false;
	}
	m_deletionQueue.push_back([=]() { vkDestroyDescriptorPool(m_device, m_descriptorPool, nullptr); });

	VkDescriptorSetLayoutBinding layoutBindings[16] =
	{
		{0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
		{1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
		{2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
		{3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
		{4, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
		{5, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
		{6, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
		{7, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
		{8, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
		{9, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
		{10, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
		{11, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
		{12, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
		{13, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
		{14, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
		{15, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr}
	};


	VkDescriptorSetLayoutCreateInfo layoutInfo{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
	layoutInfo.bindingCount = 16;
	layoutInfo.pBindings = layoutBindings;

	if (vkCreateDescriptorSetLayout(m_device, &layoutInfo, nullptr, &m_descriptorLayout) != VK_SUCCESS)
	{
		g_logger->error("vkCreateDescriptorSetLayout failure!");
		return false;
	}
	m_deletionQueue.push_back([=]() { vkDestroyDescriptorSetLayout(m_device, m_descriptorLayout, nullptr); });


	VkDescriptorSetAllocateInfo descAllocInfo{};
	descAllocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
	descAllocInfo.descriptorPool = m_descriptorPool;
	descAllocInfo.descriptorSetCount = 1;
	descAllocInfo.pSetLayouts = &m_descriptorLayout;

	if (vkAllocateDescriptorSets(m_device, &descAllocInfo, &m_descriptorSet) != VK_SUCCESS)
	{
		g_logger->error("vkAllocateDescriptorSets failure!");
		return false;
	}


	VkPushConstantRange pushRange{};
	pushRange.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
	pushRange.offset = 0;
	pushRange.size = sizeof(CSAsyncPushConstantBuffer);

	VkPipelineLayoutCreateInfo pipelineLayoutInfo{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
	pipelineLayoutInfo.pushConstantRangeCount = 1;
	pipelineLayoutInfo.pPushConstantRanges = &pushRange;
	pipelineLayoutInfo.setLayoutCount = 1;
	pipelineLayoutInfo.pSetLayouts = &m_descriptorLayout;

	if (vkCreatePipelineLayout(m_device, &pipelineLayoutInfo, nullptr, &m_pipelineLayout) != VK_SUCCESS)
	{
		g_logger->error("vkCreatePipelineLayout failure!");
		return false;
	}
	m_deletionQueue.push_back([=]() { vkDestroyPipelineLayout(m_device, m_pipelineLayout, nullptr); });


	VkSemaphoreTypeCreateInfoKHR semTypeInfo = { VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO_KHR };
	semTypeInfo.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE_KHR;
	semTypeInfo.initialValue = m_timelineValue;

	VkSemaphoreCreateInfo semaphoreInfo = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
	semaphoreInfo.pNext = &semTypeInfo;

	if (vkCreateSemaphore(m_device, &semaphoreInfo, nullptr, &m_timeline) != VK_SUCCESS)
	{
		g_logger->error("vkCreateSemaphore failure!");
		return false;
	}
	m_deletionQueue.push_back([=]() { vkDestroySemaphore(m_device, m_timeline, nullptr); });

	


	if (!m_frameDecoder.Init(m_device, m_physDevice, m_queueFamilyIndex, 1, g_renderDocAPI != nullptr))
	{
		g_logger->error("Failed to init async frame decoder!");
		return false;
	}

	g_logger->info("Asynchronous depth renderer initialized");

	return true;
}

bool AsyncRenderer::CreatePipeline()
{
	if (m_pipelineEdgeEnhance != VK_NULL_HANDLE)
	{
		vkDestroyPipeline(m_device, m_pipelineEdgeEnhance, nullptr);
		m_pipelineEdgeEnhance = VK_NULL_HANDLE;
	}
	if (m_pipelineFillHoles != VK_NULL_HANDLE)
	{
		vkDestroyPipeline(m_device, m_pipelineFillHoles, nullptr);
		m_pipelineFillHoles = VK_NULL_HANDLE;
	}
	if (m_pipelineJointBilateral != VK_NULL_HANDLE)
	{
		vkDestroyPipeline(m_device, m_pipelineJointBilateral, nullptr);
		m_pipelineJointBilateral = VK_NULL_HANDLE;
	}
	if (m_pipelineDepthBilateral != VK_NULL_HANDLE)
	{
		vkDestroyPipeline(m_device, m_pipelineDepthBilateral, nullptr);
		m_pipelineDepthBilateral = VK_NULL_HANDLE;
	}
	if (m_pipelineDepthReprojection != VK_NULL_HANDLE)
	{
		vkDestroyPipeline(m_device, m_pipelineDepthReprojection, nullptr);
		m_pipelineDepthReprojection = VK_NULL_HANDLE;
	}
	if (m_pipelineHistoryReprojection != VK_NULL_HANDLE)
	{
		vkDestroyPipeline(m_device, m_pipelineHistoryReprojection, nullptr);
		m_pipelineHistoryReprojection = VK_NULL_HANDLE;
	}
	if (m_pipelineDepthMapFill != VK_NULL_HANDLE)
	{
		vkDestroyPipeline(m_device, m_pipelineDepthMapFill, nullptr);
		m_pipelineDepthMapFill = VK_NULL_HANDLE;
	}
	if (m_pipelineFrameRectify != VK_NULL_HANDLE)
	{
		vkDestroyPipeline(m_device, m_pipelineFrameRectify, nullptr);
		m_pipelineFrameRectify = VK_NULL_HANDLE;
	}


	std::vector<VkSpecializationMapEntry> entries;

	VkSpecializationMapEntry entry{};
	uint32_t offset = 0;

	std::vector<size_t> entrySizes{
		sizeof(int32_t),  // g_minDisparity
		sizeof(int32_t),  // g_maxDisparity
		sizeof(float),    // g_minZ
		sizeof(VkBool32), // g_bRightEyeInputDisparityInverted
		sizeof(VkBool32), // g_bRightEyeOutputDisparityInverted
		sizeof(VkBool32), // g_bUseInputConfidence
		sizeof(VkBool32), // g_bUseHistoryMotionVectors
		sizeof(int32_t),  // g_disparityBilateralDistance
		sizeof(int32_t)   // g_depthBilateralDistance
	};

	for (uint32_t entryID = 0; entryID < entrySizes.size(); entryID++)
	{
		entry.constantID = entryID;
		entry.offset = offset;
		entry.size = entrySizes[entryID];
		entries.push_back(entry);
		offset += (uint32_t)entry.size;
	}

	VkSpecializationInfo specInfo{};
	specInfo.mapEntryCount = (uint32_t)entries.size();
	specInfo.pMapEntries = entries.data();
	specInfo.dataSize = sizeof(m_specConstants);
	specInfo.pData = &m_specConstants;


	std::vector<VkShaderModule*> pipelineShaders{ 
		&m_disparityEdgeEnhanceCS, 
		&m_disparityFillHolesCS, 
		&m_disparityJointBilateralCS,
		&m_depthBilateralCS,
		&m_disparityToDepthReprojectionCS, 
		&m_depthHistoryReprojectionCS, 
		&m_DepthMapFillCS, 
		&m_frameRectifyCS, 
		&m_motionVectorsToDisparityCS };

	std::vector<VkComputePipelineCreateInfo> pipelineInfos{};

	// Use the same pipeline layout for every shader.
	for (VkShaderModule* shaderModule : pipelineShaders)
	{
		VkComputePipelineCreateInfo pipelineInfo { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO };
		pipelineInfo.flags = 0;
		pipelineInfo.layout = m_pipelineLayout;

		pipelineInfo.stage.sType = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO };
		pipelineInfo.stage.module = *shaderModule;
		pipelineInfo.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
		pipelineInfo.stage.pName = "main";
		pipelineInfo.stage.pSpecializationInfo = &specInfo;

		pipelineInfos.push_back(pipelineInfo);
	}
	

	std::vector<VkPipeline> pipelines{};
	pipelines.resize(pipelineInfos.size());

	if (vkCreateComputePipelines(m_device, VK_NULL_HANDLE, (uint32_t)pipelineInfos.size(), pipelineInfos.data(), nullptr, pipelines.data()) != VK_SUCCESS)
	{
		g_logger->error("vkCreateComputePipelines failure!");
		return false;
	}

	m_pipelineEdgeEnhance = pipelines[0];
	m_pipelineFillHoles = pipelines[1];
	m_pipelineJointBilateral = pipelines[2];
	m_pipelineDepthBilateral = pipelines[3];
	m_pipelineDepthReprojection = pipelines[4];
	m_pipelineHistoryReprojection = pipelines[5];
	m_pipelineDepthMapFill = pipelines[6];
	m_pipelineFrameRectify = pipelines[7];
	m_pipelineMotionVectorsToDisparity = pipelines[8];

	return true;
}


bool AsyncRenderer::CreateBuffer(VkBuffer& buffer, VkDeviceMemory& bufferMem, VkDeviceSize bufferSize, VkBufferUsageFlags usageFlags, VkMemoryPropertyFlags memFlags, std::deque<std::function<void()>>* deletionQueue)
{
	VkBufferCreateInfo bufferInfo{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
	bufferInfo.usage = usageFlags;
	bufferInfo.size = bufferSize;
	bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

	vkCreateBuffer(m_device, &bufferInfo, nullptr, &buffer);

	VkMemoryRequirements memReq{};
	vkGetBufferMemoryRequirements(m_device, buffer, &memReq);

	for (uint32_t i = 0; i < m_memProps.memoryTypeCount; i++)
	{
		if ((memReq.memoryTypeBits & (1 << i))
			&& (m_memProps.memoryTypes[i].propertyFlags & memFlags))
		{
			VkMemoryAllocateInfo allocInfo{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
			allocInfo.allocationSize = memReq.size;
			allocInfo.memoryTypeIndex = i;
			if (vkAllocateMemory(m_device, &allocInfo, nullptr, &bufferMem) != VK_SUCCESS)
			{
				vkDestroyBuffer(m_device, buffer, nullptr);
				return false;
			}

			break;
		}
	}

	if (!bufferMem)
	{
		vkDestroyBuffer(m_device, buffer, nullptr);
		return false;
	}

	if (deletionQueue)
	{
		deletionQueue->push_back([=]() { vkDestroyBuffer(m_device, buffer, nullptr); });
		deletionQueue->push_back([=]() { vkFreeMemory(m_device, bufferMem, nullptr); });
	}

	vkBindBufferMemory(m_device, buffer, bufferMem, 0);
	m_bIsInitialized = true;
	return true;
}

bool AsyncRenderer::CreateTexture(VulkanTexture& texture, VkExtent3D extent, VkFormat format, VkImageUsageFlags usageFlags)
{
	DestroyTexture(texture);

	texture.Extent = extent;
	texture.Layout = VK_IMAGE_LAYOUT_UNDEFINED;

	VkImageCreateInfo imageInfo{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
	imageInfo.imageType = extent.depth > 1 ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
	imageInfo.extent.width = extent.width;
	imageInfo.extent.height = extent.height;
	imageInfo.extent.depth = extent.depth;
	imageInfo.mipLevels = 1;
	imageInfo.arrayLayers = 1;
	imageInfo.format = format;
	imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
	imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	imageInfo.usage = usageFlags;
	imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
	imageInfo.flags = 0;

	if (vkCreateImage(m_device, &imageInfo, nullptr, &texture.Image) != VK_SUCCESS)
	{
		g_logger->error("vkCreateImage failure!");
		return false;
	}

	VkMemoryRequirements memReq{};
	vkGetImageMemoryRequirements(m_device, texture.Image, &memReq);

	VkMemoryAllocateInfo allocInfo{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
	allocInfo.allocationSize = memReq.size;

	bool bFoundMemoryType = false;
	for (uint32_t i = 0; i < m_memProps.memoryTypeCount; i++)
	{
		if ((memReq.memoryTypeBits & (1 << i)) && 
			(m_memProps.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
		{
			allocInfo.memoryTypeIndex = i;
			bFoundMemoryType = true;
			break;
		}
	}

	if (!bFoundMemoryType)
	{
		g_logger->error("Failed to find suitable memory type for image!");
		return false;
	}

	if (vkAllocateMemory(m_device, &allocInfo, nullptr, &texture.Memory) != VK_SUCCESS)
	{
		g_logger->error("vkAllocateMemory failure!");
		return false;
	}

	if (vkBindImageMemory(m_device, texture.Image, texture.Memory, 0) != VK_SUCCESS)
	{
		g_logger->error("vkBindImageMemory failure!");
		return false;
	}

	VkImageViewCreateInfo viewInfo{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
	viewInfo.image = texture.Image;
	viewInfo.viewType = extent.depth > 1 ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D;
	viewInfo.format = format;
	viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	viewInfo.subresourceRange.baseMipLevel = 0;
	viewInfo.subresourceRange.levelCount = 1;
	viewInfo.subresourceRange.baseArrayLayer = 0;
	viewInfo.subresourceRange.layerCount = 1;

	if (vkCreateImageView(m_device, &viewInfo, nullptr, &texture.View) != VK_SUCCESS)
	{
		g_logger->error("vkCreateImageView failure!");
		return false;
	}

	// Create staging buffer if the texture will be updated from the CPU.
	if (usageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT && 
		(usageFlags & VK_IMAGE_USAGE_HOST_TRANSFER_BIT) == 0)
	{
		if (!CreateBuffer(texture.StagingBuffer, texture.StagingBufferMemory, memReq.size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, nullptr))
		{
			g_logger->error("Staging buffer creation failure!");
			return false;
		}

		if (vkMapMemory(m_device, texture.StagingBufferMemory, 0, VK_WHOLE_SIZE, 0, reinterpret_cast<void**>(&texture.MappedMemory)) != VK_SUCCESS)
		{
			g_logger->error("Failed to map staging buffer!");
			return false;
		}
	}

	if (usageFlags & VK_IMAGE_USAGE_HOST_TRANSFER_BIT)
	{
		VkHostImageLayoutTransitionInfo info{ VK_STRUCTURE_TYPE_HOST_IMAGE_LAYOUT_TRANSITION_INFO };
		info.image = texture.Image;
		info.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		info.newLayout = VK_IMAGE_LAYOUT_GENERAL;
		info.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		info.subresourceRange.baseMipLevel =  0;
		info.subresourceRange.levelCount = 1;
		info.subresourceRange.baseArrayLayer = 0;
		info.subresourceRange.layerCount = 1;

		if (vkTransitionImageLayoutEXT(m_device, 1, &info) != VK_SUCCESS)
		{
			g_logger->error("vkTransitionImageLayout failed!");
			return false;
		}

		texture.Layout = VK_IMAGE_LAYOUT_GENERAL;
	}

	texture.bIsValid = true;
	texture.Format = format;
	texture.CurrentQueueFamily = m_queueFamilyIndex;
	return true;
}


bool AsyncRenderer::CreateStereoTexture(VulkanStereoTexture& texture, VkExtent2D extent, VkFormat format, VkFormat arrayViewFormat, VkImageUsageFlags usageFlags)
{
	DestroyTexture(texture);

	texture.Extent = { extent.width, extent.height, 1 };
	texture.Layout = VK_IMAGE_LAYOUT_UNDEFINED;

	VkImageCreateInfo imageInfo{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
	imageInfo.imageType = VK_IMAGE_TYPE_2D;
	imageInfo.extent.width = extent.width;
	imageInfo.extent.height = extent.height;
	imageInfo.extent.depth = 1;
	imageInfo.mipLevels = 1;
	imageInfo.arrayLayers = 2;
	imageInfo.format = format;
	imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
	imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	imageInfo.usage = usageFlags;
	imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
	imageInfo.flags = VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;

	if (vkCreateImage(m_device, &imageInfo, nullptr, &texture.Image) != VK_SUCCESS)
	{
		g_logger->error("vkCreateImage failure!");
		return false;
	}

	VkMemoryRequirements memReq{};
	vkGetImageMemoryRequirements(m_device, texture.Image, &memReq);

	VkMemoryAllocateInfo allocInfo{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
	allocInfo.allocationSize = memReq.size;

	bool bFoundMemoryType = false;
	for (uint32_t i = 0; i < m_memProps.memoryTypeCount; i++)
	{
		if ((memReq.memoryTypeBits & (1 << i)) &&
			(m_memProps.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
		{
			allocInfo.memoryTypeIndex = i;
			bFoundMemoryType = true;
			break;
		}
	}

	if (!bFoundMemoryType)
	{
		g_logger->error("Failed to find suitable memory type for image!");
		return false;
	}

	if (vkAllocateMemory(m_device, &allocInfo, nullptr, &texture.Memory) != VK_SUCCESS)
	{
		g_logger->error("vkAllocateMemory failure!");
		return false;
	}

	if (vkBindImageMemory(m_device, texture.Image, texture.Memory, 0) != VK_SUCCESS)
	{
		g_logger->error("vkBindImageMemory failure!");
		return false;
	}

	VkImageViewCreateInfo viewInfo{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
	viewInfo.image = texture.Image;
	viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
	viewInfo.format = arrayViewFormat;
	viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	viewInfo.subresourceRange.baseMipLevel = 0;
	viewInfo.subresourceRange.levelCount = 1;
	viewInfo.subresourceRange.baseArrayLayer = 0;
	viewInfo.subresourceRange.layerCount = 2;

	if (vkCreateImageView(m_device, &viewInfo, nullptr, &texture.View) != VK_SUCCESS)
	{
		g_logger->error("vkCreateImageView failure!");
		return false;
	}

	viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
	viewInfo.subresourceRange.baseArrayLayer = 0;
	viewInfo.subresourceRange.layerCount = 1;
	viewInfo.format = format;

	if (vkCreateImageView(m_device, &viewInfo, nullptr, &texture.LeftView) != VK_SUCCESS)
	{
		g_logger->error("vkCreateImageView failure!");
		return false;
	}

	viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
	viewInfo.subresourceRange.baseArrayLayer = 1;
	viewInfo.subresourceRange.layerCount = 1;
	viewInfo.format = format;

	if (vkCreateImageView(m_device, &viewInfo, nullptr, &texture.RightView) != VK_SUCCESS)
	{
		g_logger->error("vkCreateImageView failure!");
		return false;
	}

	texture.bIsValid = true;
	texture.Format = format;
	texture.CurrentQueueFamily = m_queueFamilyIndex;
	return true;
}


bool AsyncRenderer::CreateSharedTexture(VulkanTexture& texture, VkExtent3D extent, VkFormat format, VkImageUsageFlags usageFlags)
{
	texture.Extent = extent;
	texture.Layout = VK_IMAGE_LAYOUT_UNDEFINED;

	VkExternalMemoryImageCreateInfo  extInfo = { VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO };
	extInfo.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_KMT_BIT;

	VkImageCreateInfo imageInfo{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
	imageInfo.pNext = &extInfo;
	imageInfo.imageType = extent.depth > 1 ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
	imageInfo.extent.width = extent.width;
	imageInfo.extent.height = extent.height;
	imageInfo.extent.depth = extent.depth;
	imageInfo.mipLevels = 1;
	imageInfo.arrayLayers = 1;
	imageInfo.format = format;
	imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
	imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	imageInfo.usage = usageFlags;
	imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
	imageInfo.flags = 0;

	if (vkCreateImage(m_device, &imageInfo, nullptr, &texture.Image) != VK_SUCCESS)
	{
		g_logger->error("Async shared texture: vkCreateImage failure!");
		return false;
	}

	VkImageMemoryRequirementsInfo2 reqInfo{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2 };
	reqInfo.image = texture.Image;

	VkMemoryDedicatedRequirements dedReq{ VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS };

	VkMemoryRequirements2 memReq{ VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2 };
	memReq.pNext = &dedReq;
	vkGetImageMemoryRequirements2(m_device, &reqInfo, &memReq);

	VkMemoryWin32HandlePropertiesKHR handleProps{ VK_STRUCTURE_TYPE_MEMORY_WIN32_HANDLE_PROPERTIES_KHR };

	VkResult res2 = vkGetMemoryWin32HandlePropertiesKHR(m_device, VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_KMT_BIT, texture.SharedHandle, &handleProps);
	if (res2 != VK_SUCCESS)
	{
		g_logger->error("vkGetMemoryWin32HandlePropertiesKHR failure: {}", (int32_t)res2);
		return false;
	}

	VkMemoryDedicatedAllocateInfo dedicatedInfo{ VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO };
	dedicatedInfo.image = texture.Image;

	VkImportMemoryWin32HandleInfoKHR handleInfo{ VK_STRUCTURE_TYPE_IMPORT_MEMORY_WIN32_HANDLE_INFO_KHR };
	handleInfo.pNext = dedReq.prefersDedicatedAllocation ? &dedicatedInfo : nullptr;
	handleInfo.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_KMT_BIT;
	handleInfo.handle = texture.SharedHandle;

	VkMemoryAllocateInfo allocInfo{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
	allocInfo.allocationSize = memReq.memoryRequirements.size;
	allocInfo.pNext = &handleInfo;

	bool bFoundMemoryType = false;
	for (uint32_t i = 0; i < m_memProps.memoryTypeCount; i++)
	{
		if ((memReq.memoryRequirements.memoryTypeBits & (1 << i)) &&
			(m_memProps.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
		{
			allocInfo.memoryTypeIndex = i;
			bFoundMemoryType = true;
			break;
		}
	}

	if (!bFoundMemoryType)
	{
		g_logger->error("Async shared texture: Failed to find suitable memory type for image!");
		return false;
	}

	VkResult res = vkAllocateMemory(m_device, &allocInfo, nullptr, &texture.Memory);
	if (res != VK_SUCCESS)
	{
		g_logger->error("Async shared texture: vkAllocateMemory failure! {}", (int32_t)res);

		return false;
	}

	if (vkBindImageMemory(m_device, texture.Image, texture.Memory, 0) != VK_SUCCESS)
	{
		g_logger->error("Async shared texture: vkBindImageMemory failure!");
		return false;
	}

	VkImageViewCreateInfo viewInfo{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
	viewInfo.image = texture.Image;
	viewInfo.viewType = extent.depth > 1 ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D;
	viewInfo.format = format;
	viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	viewInfo.subresourceRange.baseMipLevel = 0;
	viewInfo.subresourceRange.levelCount = 1;
	viewInfo.subresourceRange.baseArrayLayer = 0;
	viewInfo.subresourceRange.layerCount = 1;

	if (vkCreateImageView(m_device, &viewInfo, nullptr, &texture.View) != VK_SUCCESS)
	{
		g_logger->error("Async shared texture: vkCreateImageView failure!");
		return false;
	}

	texture.bIsValid = true;
	texture.Format = format;
	texture.CurrentQueueFamily = m_queueFamilyIndex;
	return true;
}

void AsyncRenderer::DestroyTexture(VulkanTexture& texture)
{
	texture.bIsValid = false;

	if (texture.SharedHandle != INVALID_HANDLE_VALUE)
	{
		texture.SharedHandle = INVALID_HANDLE_VALUE;
	}
	
	texture.nativeTexture = nullptr;



	if (texture.Framebuffer != VK_NULL_HANDLE)
	{
		vkDestroyFramebuffer(m_device, texture.Framebuffer, nullptr);
		texture.Framebuffer = VK_NULL_HANDLE;
	}
	if (texture.View != VK_NULL_HANDLE)
	{
		vkDestroyImageView(m_device, texture.View, nullptr);
		texture.View = VK_NULL_HANDLE;
	}
	if (texture.Memory != VK_NULL_HANDLE)
	{
		vkFreeMemory(m_device, texture.Memory, nullptr);
		texture.Memory = VK_NULL_HANDLE;
	}
	if (texture.Image != VK_NULL_HANDLE)
	{
		vkDestroyImage(m_device, texture.Image, nullptr);
		texture.Image = VK_NULL_HANDLE;
	}

	if (texture.StagingBufferMemory != VK_NULL_HANDLE)
	{
		vkFreeMemory(m_device, texture.StagingBufferMemory, nullptr);
		texture.MappedMemory = nullptr;
		texture.StagingBufferMemory = VK_NULL_HANDLE;
	}
	if (texture.StagingBuffer != VK_NULL_HANDLE)
	{
		vkDestroyBuffer(m_device, texture.StagingBuffer, nullptr);
		texture.StagingBuffer = VK_NULL_HANDLE;
	}
}

void AsyncRenderer::DestroyTexture(VulkanStereoTexture& texture)
{
	texture.bIsValid = false;

	if (texture.LeftView != VK_NULL_HANDLE)
	{
		vkDestroyImageView(m_device, texture.LeftView, nullptr);
		texture.LeftView = VK_NULL_HANDLE;
	}
	if (texture.RightView != VK_NULL_HANDLE)
	{
		vkDestroyImageView(m_device, texture.RightView, nullptr);
		texture.RightView = VK_NULL_HANDLE;
	}

	DestroyTexture(dynamic_cast<VulkanTexture&>(texture));
}


void AsyncRenderer::QueueCopyUVDistortionParamters(UVDistortionParameters& distParams)
{
	m_tempDisortionParams = &distParams;
}

bool AsyncRenderer::SetupUVDistortionTexture(UVDistortionParameters& distParams)
{
	DestroyTexture(m_sharedDistortionTexture);

	if (!m_inlineRenderer.lock()->CreateSharedUVUndistortionTexture(&m_sharedDistortionTexture.SharedHandle, &m_sharedDistortionTexture.nativeTexture, distParams.UVDistortionMapSize, VK_FORMAT_R16G16_SNORM))
	{
		g_logger->error("Failed to create shared UV undistortion texture!");
		return false;
	}
	
	VkImageUsageFlags usageFlags = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;

	if (!CreateSharedTexture(m_sharedDistortionTexture, { distParams.UVDistortionMapSize.width, distParams.UVDistortionMapSize.height, 1 }, VK_FORMAT_R16G16_SNORM, usageFlags))
	{
		g_logger->error("Failed to create m_sharedDistortionTexture!");
		return false;
	}

	// Create staging buffer.
	{
		VkMemoryRequirements memReq{};
		vkGetImageMemoryRequirements(m_device, m_sharedDistortionTexture.Image, &memReq);

		if (!CreateBuffer(m_sharedDistortionTexture.StagingBuffer, m_sharedDistortionTexture.StagingBufferMemory, memReq.size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, nullptr))
		{
			g_logger->error("Staging buffer creation failure!");
			return false;
		}

		if (vkMapMemory(m_device, m_sharedDistortionTexture.StagingBufferMemory, 0, VK_WHOLE_SIZE, 0, reinterpret_cast<void**>(&m_sharedDistortionTexture.MappedMemory)) != VK_SUCCESS)
		{
			g_logger->error("Failed to map staging buffer!");
			return false;
		}
	}

	return true;
}


bool AsyncRenderer::CopyAndDecodeCameraFrame(std::shared_ptr<CameraFrame> frame)
{
	std::shared_lock acessLock(m_accessMutex);
	if (!m_bIsInitialized || !frame->bHasValidCPUFrame || !frame->bCPUFrameIsRaw || frame->RawCPUFrameFormat == FrameFormat_Unknown || frame->RawCPUFrameSize.width == 0 || frame->RawCPUFrameSize.height == 0 || frame->RawCPUFrameDataBytes < 1)
	{ 
		return false; 
	}

	m_cameraTextureIndex = (m_cameraTextureIndex + 1) % NUM_BUFFERED_FRAMES;
	VulkanTexture& decodedTexture = m_decodedCameraTexture[m_cameraTextureIndex];
	VulkanTexture& sharedTexture = m_sharedCameraTexture[m_cameraTextureIndex];

	VkFormat rawFormat = CameraFrameFormatToVulkan(frame->RawCPUFrameFormat);

	VkExtent2D rawExtent;
	if (frame->RawCPUFrameFormat == FrameFormat_YUYV16)
	{ 
		rawExtent = { (uint32_t)frame->RawCPUFrameSize.width / 2, (uint32_t)frame->RawCPUFrameSize.height };
	}
	else if (frame->RawCPUFrameFormat == FrameFormat_NV12 || frame->RawCPUFrameFormat == FrameFormat_NV12_2)
	{
		rawExtent = { (uint32_t)frame->RawCPUFrameSize.width, (uint32_t)frame->RawCPUFrameSize.height * 3 / 2 };
	}
	else
	{
		rawExtent = frame->RawCPUFrameSize;
	}

	if (!m_rawCameraTexture.bIsValid || m_rawCameraTexture.Extent.width != rawExtent.width || m_rawCameraTexture.Extent.height != rawExtent.height || m_rawCameraTexture.Format != rawFormat)
	{
		DestroyTexture(m_rawCameraTexture);

		VkImageUsageFlags usageFlags = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT;
		if (m_bHostImageCopyEnabled) { usageFlags |= VK_IMAGE_USAGE_HOST_TRANSFER_BIT; }

		if (!CreateTexture(m_rawCameraTexture, { rawExtent.width, rawExtent.height, 1 }, rawFormat, usageFlags))
		{
			g_logger->error("Failed to create m_rawCameraTexture!");
			return false;
		}
	}

	if (!sharedTexture.bIsValid || sharedTexture.Extent.width != frame->FrameSize.width || sharedTexture.Extent.height != frame->FrameSize.height)
	{
		DestroyTexture(decodedTexture);
		DestroyTexture(sharedTexture);

		// SRGB encoding, but needs to be UNORM to support storage
		if (!CreateTexture(decodedTexture, { frame->FrameSize.width, frame->FrameSize.height, 1 }, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT))
		{
			g_logger->error("Failed to create m_decodedCameraTexture!");
			return false;
		}


		if (!m_inlineRenderer.lock()->CreateSharedCameraTexture(&sharedTexture.SharedHandle, &sharedTexture.nativeTexture, frame->FrameSize, VK_FORMAT_R8G8B8A8_SRGB))
		{
			g_logger->error("Failed to create shared camera texture {}!", m_cameraTextureIndex);
			return false;
		}

		if (!CreateSharedTexture(sharedTexture, { frame->FrameSize.width, frame->FrameSize.height, 1 }, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT))
		{
			g_logger->error("Failed to create m_sharedCameraTexture!");
			return false;
		}
	}

	if (m_tempDisortionParams != nullptr)
	{
		if (!SetupUVDistortionTexture(*m_tempDisortionParams))
		{
			return false;
		}

		m_frameDecoder.QueueCopyUVDistortionParamters(m_tempDisortionParams, &m_sharedDistortionTexture);

		m_tempDisortionParams = nullptr;
	}

	if (!m_frameDecoder.CopyAndDecodeCameraFrame(frame, m_rawCameraTexture, decodedTexture, sharedTexture))
	{
		return false;
	}

	frame->GPUFrameSharedTexture = sharedTexture.nativeTexture;
	frame->GPUFrameTextureIndex = m_cameraTextureIndex;

	return true;
}




bool AsyncRenderer::BeginRender(std::shared_ptr<DepthFrame> depthFrame, const Config_Stereo& stereoConf)
{
	std::shared_lock accessLock(m_accessMutex);
	int textureIndex = depthFrame->DepthTextureIndex;

	if (!m_bIsInitialized || !depthFrame.get() || !depthFrame->bIsValid)
	{
		return false;
	}

	bool bUseOpticalFlowStereo = stereoConf.StereoEstimationMode == StereoEstimation_OpticalFlow &&  m_bOpticalFlowEnabled;
	bool bUseOpticalFlowTemporal = stereoConf.StereoDisparityTemporalFiltering_UseOFMotionVectors && m_bOpticalFlowEnabled;

	bool bDoPreprocessDisparity =  stereoConf.StereoFilteringEdgeEnhance_Enable || stereoConf.StereoFillHoles || stereoConf.StereoFilteringBilateral_Enable;

	VkBool32 bInvertRightInput = depthFrame->bRightEyeDisparityInverted && !bUseOpticalFlowStereo;
	VkBool32 bInvertRightOutput = depthFrame->bRightEyeDisparityInverted && !stereoConf.StereoFilteringBilateral_Enable && !bUseOpticalFlowStereo;

	VkExtent2D rectifiedFrameSize = depthFrame->InputDisparityTextureSize;
	rectifiedFrameSize.width /= 2;

	if (depthFrame->MinDisparity != m_specConstants.minDisparity ||
		depthFrame->MaxDisparity != m_specConstants.maxDisparity ||
		stereoConf.StereoFilteringWLS_Enable != (m_specConstants.bUseInputConfidence != 0) ||
		stereoConf.StereoFilteringBilateral_Distance != m_specConstants.disparityBilateralDistance || 
		stereoConf.StereoFilteringPostBilateral_Distance != m_specConstants.depthBilateralDistance ||
		m_specConstants.bRightEyeInputDisparityInverted != bInvertRightInput || 
		m_specConstants.bRightEyeOutputDisparityInverted != bInvertRightOutput ||
		bUseOpticalFlowTemporal != (bool)m_specConstants.bUseHistoryMotionVectors)
	{
		m_specConstants.minDisparity = depthFrame->MinDisparity;
		m_specConstants.maxDisparity = depthFrame->MaxDisparity;
		m_specConstants.minZ = 0.05f;
		m_specConstants.bRightEyeInputDisparityInverted = bInvertRightInput;
		m_specConstants.bRightEyeOutputDisparityInverted = bInvertRightOutput;
		m_specConstants.bUseInputConfidence = stereoConf.StereoFilteringWLS_Enable;
		m_specConstants.disparityBilateralDistance = stereoConf.StereoFilteringBilateral_Distance;
		m_specConstants.depthBilateralDistance = stereoConf.StereoFilteringPostBilateral_Distance;
		m_specConstants.bUseHistoryMotionVectors = bUseOpticalFlowTemporal;

		if (!CreatePipeline())
		{
			return false;
		}
	}

	{
		m_rectifiedCameraTextureIndex = m_rectifiedCameraTextureIndex == 0 ? 1 : 0;

		if (!m_rectifiedCameraTexture[0].bIsValid ||
			m_rectifiedCameraTexture[0].Extent.width != rectifiedFrameSize.width ||
			m_rectifiedCameraTexture[0].Extent.height != rectifiedFrameSize.height)
		{
			DestroyTexture(m_rectifiedCameraTexture[0]);
			DestroyTexture(m_rectifiedCameraTexture[1]);

			// Setting the format fed to shaders as RGBA8 instead of BGRA8 since GLSL doesn't have BGRA support.
			if (!CreateStereoTexture(m_rectifiedCameraTexture[0], { rectifiedFrameSize.width, rectifiedFrameSize.height }, VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_STORAGE_BIT))
			{
				g_logger->error("Failed to create m_rectifiedCameraTexture0!");
				return false;
			}

			if (!CreateStereoTexture(m_rectifiedCameraTexture[1], { rectifiedFrameSize.width, rectifiedFrameSize.height }, VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_STORAGE_BIT))
			{
				g_logger->error("Failed to create m_rectifiedCameraTexture1!");
				return false;
			}
		}
	}


	if (bUseOpticalFlowStereo || bUseOpticalFlowTemporal)
	{
		if (!m_opticalFlow.IsInitalized())
		{
			if (m_opticalFlow.InitOpticalFlow(m_device, m_opticalFlowQueueFamilyIndex))
			{
				return false;
			}
		}
	}


	if (bUseOpticalFlowStereo)
	{
		if (!m_opticalFlow.IsStereoSessionInitalized() ||
			!m_stereoMotionVectorTexture.bIsValid ||
			m_stereoMotionVectorTexture.Extent.width != rectifiedFrameSize.width ||
			m_stereoMotionVectorTexture.Extent.height != rectifiedFrameSize.height)
		{

			DestroyTexture(m_stereoMotionVectorTexture);
			DestroyTexture(m_stereoMotionVectorCostTexture);

			if (!m_opticalFlow.InitStereoSession(rectifiedFrameSize))
			{
				return false;
			}

			if (!CreateStereoTexture(m_stereoMotionVectorTexture, { rectifiedFrameSize.width, rectifiedFrameSize.height }, VK_FORMAT_R16G16_SFIXED5_NV, VK_FORMAT_R16G16_SINT, VK_IMAGE_USAGE_SAMPLED_BIT))
			{
				g_logger->error("Failed to create m_stereoMotionVectorTexture!");
				return false;
			}

			if (!CreateStereoTexture(m_stereoMotionVectorCostTexture, { rectifiedFrameSize.width, rectifiedFrameSize.height }, VK_FORMAT_R8_UINT, VK_FORMAT_R8_UINT, VK_IMAGE_USAGE_SAMPLED_BIT))
			{
				g_logger->error("Failed to create m_stereoMotionVectorCostTexture!");
				return false;
			}
		}
	}
	else if (m_opticalFlow.IsStereoSessionInitalized())
	{
		m_opticalFlow.DeinitStereoSession();
	}

	if (bUseOpticalFlowTemporal)
	{
		if (!m_opticalFlow.IsTemporalSessionInitalized() || 
			!m_cameraTemporalMotionVectors.bIsValid ||
			m_cameraTemporalMotionVectors.Extent.width != rectifiedFrameSize.width ||
			m_cameraTemporalMotionVectors.Extent.height != rectifiedFrameSize.height)
		{
			DestroyTexture(m_cameraTemporalMotionVectors);
			DestroyTexture(m_cameraTemporalReverseMotionVectors);
			DestroyTexture(m_cameraTemporalCost);
			DestroyTexture(m_cameraTemporalReverseCost);

			if (!m_opticalFlow.InitTemporalSession(rectifiedFrameSize))
			{
				return false;
			}

			

			if (!CreateStereoTexture(m_cameraTemporalMotionVectors, { rectifiedFrameSize.width, rectifiedFrameSize.height }, VK_FORMAT_R16G16_SFIXED5_NV, VK_FORMAT_R16G16_SINT, VK_IMAGE_USAGE_SAMPLED_BIT))
			{
				g_logger->error("Failed to create m_cameraTemporalMotionVectors!");
				return false;
			}

			if (!CreateStereoTexture(m_cameraTemporalReverseMotionVectors, { rectifiedFrameSize.width, rectifiedFrameSize.height }, VK_FORMAT_R16G16_SFIXED5_NV, VK_FORMAT_R16G16_SINT, VK_IMAGE_USAGE_SAMPLED_BIT))
			{
				g_logger->error("Failed to create m_cameraTemporalReverseMotionVectors!");
				return false;
			}

			if (!CreateStereoTexture(m_cameraTemporalCost, { rectifiedFrameSize.width, rectifiedFrameSize.height }, VK_FORMAT_R8_UINT, VK_FORMAT_R8_UINT, VK_IMAGE_USAGE_SAMPLED_BIT))
			{
				g_logger->error("Failed to create m_cameraTemporalCost!");
				return false;
			}

			if (!CreateStereoTexture(m_cameraTemporalReverseCost, { rectifiedFrameSize.width, rectifiedFrameSize.height }, VK_FORMAT_R8_UINT, VK_FORMAT_R8_UINT, VK_IMAGE_USAGE_SAMPLED_BIT))
			{
				g_logger->error("Failed to create m_cameraTemporalReverseCost!");
				return false;
			}
		}


		if (!m_sharedMotionVectorTexture[textureIndex].bIsValid ||
			m_sharedMotionVectorTexture[textureIndex].Extent.width != depthFrame->OutputDepthTextureSize.width ||
			m_sharedMotionVectorTexture[textureIndex].Extent.height != depthFrame->OutputDepthTextureSize.height)
		{
			DestroyTexture(m_sharedMotionVectorTexture[textureIndex]);

			if (!m_inlineRenderer.lock()->CreateSharedMotionVectorTexture(&m_sharedMotionVectorTexture[textureIndex].SharedHandle, &m_sharedMotionVectorTexture[textureIndex].nativeTexture, depthFrame->OutputDepthTextureSize, VK_FORMAT_R16G16_SNORM))
			{
				g_logger->error("Failed to create shared motion vector texture {}!", textureIndex);
				return false;
			}

			if (!CreateSharedTexture(m_sharedMotionVectorTexture[textureIndex], { depthFrame->OutputDepthTextureSize.width, depthFrame->OutputDepthTextureSize.height, 1 }, VK_FORMAT_R16G16_SNORM, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT))
			{
				g_logger->error("Failed to create m_sharedMotionVectorTexture {}!", textureIndex);
				return false;
			}
		}

		depthFrame->OutputMotionVectorNativeTexture = m_sharedMotionVectorTexture[textureIndex].nativeTexture;

	}
	else
	{
		depthFrame->OutputMotionVectorNativeTexture = nullptr;

		if (m_opticalFlow.IsTemporalSessionInitalized())
		{
			m_opticalFlow.DeinitTemporalSession();
		}
	}



	if (!m_dispconfTexture.bIsValid ||
		m_dispconfTexture.Extent.width != depthFrame->InputDisparityTextureSize.width ||
		m_dispconfTexture.Extent.height != depthFrame->InputDisparityTextureSize.height)
	{
		VkExtent3D extent = { depthFrame->InputDisparityTextureSize.width, depthFrame->InputDisparityTextureSize.height, 1 };
		VkImageUsageFlags usageFlags = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT;
		if (m_bHostImageCopyEnabled) { usageFlags |= VK_IMAGE_USAGE_HOST_TRANSFER_BIT; }

		if (!CreateTexture(m_dispconfTexture, extent, VK_FORMAT_R16G16_SINT, usageFlags))
		{
			g_logger->error("Failed to create m_disparityTexture!");
			return false;
		}
	}

	VkExtent3D outputExtent = { depthFrame->OutputDepthTextureSize.width, depthFrame->OutputDepthTextureSize.height, 1 };

	if (stereoConf.StereoFilteringBilateral_Enable &&
		(!m_intermediateDispConfTexture.bIsValid ||
			m_intermediateDispConfTexture.Extent.width != depthFrame->OutputDepthTextureSize.width ||
			m_intermediateDispConfTexture.Extent.height != depthFrame->OutputDepthTextureSize.height))
	{
		if (!CreateTexture(m_intermediateDispConfTexture, outputExtent, VK_FORMAT_R16G16_SINT, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT))
		{
			g_logger->error("Failed to create m_intermediateDispConfTexture!");
			return false;
		}
	}

	if (!m_outputDepthTexture[textureIndex].bIsValid ||
		m_outputDepthTexture[textureIndex].Extent.width != depthFrame->OutputDepthTextureSize.width ||
		m_outputDepthTexture[textureIndex].Extent.height != depthFrame->OutputDepthTextureSize.height)
	{
		DestroyTexture(m_outputDepthTexture[textureIndex]);

		if (!m_inlineRenderer.lock()->CreateSharedDepthMap(&m_outputDepthTexture[textureIndex].SharedHandle, &m_outputDepthTexture[textureIndex].nativeTexture, depthFrame->OutputDepthTextureSize, VK_FORMAT_R32_UINT))
		{
			g_logger->error("Failed to create shared depth map {}!", textureIndex);
			return false;
		}

		if (!CreateSharedTexture(m_outputDepthTexture[textureIndex], outputExtent, VK_FORMAT_R32_UINT, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT))
		{
			g_logger->error("Failed to create m_outputDepthTexture {}!", textureIndex);
			return false;
		}
	}

	depthFrame->OutputDepthMapNativeTexture = m_outputDepthTexture[textureIndex].nativeTexture;


	if (stereoConf.StereoCutoutEnabled && 
		(!m_crossDepthTexture.bIsValid ||
		m_crossDepthTexture.Extent.width != depthFrame->OutputDepthTextureSize.width ||
		m_crossDepthTexture.Extent.height != depthFrame->OutputDepthTextureSize.height))
	{
		if (!CreateTexture(m_crossDepthTexture, outputExtent, VK_FORMAT_R32_UINT, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT))
		{
			g_logger->error("Failed to create m_testCrossDepthTexture!");
			return false;
		}
	}

	if (stereoConf.StereoUseDisparityTemporalFiltering &&
		(!m_depthHistoryTexture.bIsValid ||
			m_depthHistoryTexture.Extent.width != depthFrame->OutputDepthTextureSize.width ||
			m_depthHistoryTexture.Extent.height != depthFrame->OutputDepthTextureSize.height))
	{
		if (!CreateTexture(m_depthHistoryTexture, outputExtent, VK_FORMAT_R32_UINT, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT))
		{
			g_logger->error("Failed to create m_depthHistoryTexture!");
			return false;
		}
	}

	VkCommandBufferBeginInfo beginInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
	beginInfo.flags = 0;

	vkBeginCommandBuffer(m_commandBuffer, &beginInfo);

	BeginVulkanDebugRegion(m_commandBuffer, "Render Asynchronous Depth", 0.9f, 0.9f, 0.0f, 1.0f);

	return true;
}


void AsyncRenderer::CopyDisparityToGPU(std::vector<uint8_t>& buffer)
{
	std::shared_lock accessLock(m_accessMutex);
	if (m_dispconfTexture.StagingBuffer == VK_NULL_HANDLE)
	{
		CopyHostImageToGPU(m_device, m_dispconfTexture, buffer.data());
	}
	else
	{
		memcpy(m_dispconfTexture.MappedMemory, buffer.data(), buffer.size());
		AddVulkanDebugMarker(m_commandBuffer, "Copy disparity to GPU");
		CopyTextureToGPU(m_commandBuffer, m_dispconfTexture, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, TextureAccess_Read);
	}
}


void AsyncRenderer::Render(std::shared_ptr<DepthFrame> depthFrame, const Config_Main& mainConfig, const Config_Stereo& stereoConf, uint32_t cameraFrameIndex)
{
	std::shared_lock accessLock(m_accessMutex);
	int textureIndex = depthFrame->DepthTextureIndex;

	bool bTemporalFilteringValid = true;

	// Invalidate history older than 1 sconds
	if (m_previousDepthFrame.bIsValid && GetPerfTimeDiffSeconds(m_previousDepthFrame.FrameExposureTimestamp, GetCurrentTimeSytemTicks()) > 1.0)
	{
		m_previousDepthFrame.bIsValid = false;
		bTemporalFilteringValid = false;
	}

	bool bUseOpticalFlowStereo = stereoConf.StereoEstimationMode == StereoEstimation_OpticalFlow && m_bOpticalFlowEnabled;
	bool bUseOpticalFlowTemporal = stereoConf.StereoDisparityTemporalFiltering_UseOFMotionVectors && m_bOpticalFlowEnabled && bTemporalFilteringValid;

	{
		VkDescriptorBufferInfo reprojBufferInfo{};
		reprojBufferInfo.buffer = m_reprojectionConstantBuffer;
		reprojBufferInfo.offset = 0;
		reprojBufferInfo.range = VK_WHOLE_SIZE;

		VkDescriptorBufferInfo filterBufferInfo{};
		filterBufferInfo.buffer = m_filterKernelBuffer;
		filterBufferInfo.offset = 0;
		filterBufferInfo.range = VK_WHOLE_SIZE;


		std::vector<VkWriteDescriptorSet> descriptorWrite;

		VkWriteDescriptorSet desc{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
		desc.dstSet = m_descriptorSet;

		desc.dstBinding = 0;
		desc.dstArrayElement = 0;
		desc.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
		desc.descriptorCount = 1;
		desc.pBufferInfo = &reprojBufferInfo;
		descriptorWrite.push_back(desc);

		desc.dstBinding = 1;
		desc.dstArrayElement = 0;
		desc.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
		desc.descriptorCount = 1;
		desc.pBufferInfo = &filterBufferInfo;
		descriptorWrite.push_back(desc);

		desc.dstBinding = 2;
		desc.dstArrayElement = 0;
		desc.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		desc.descriptorCount = 1;
		desc.pImageInfo = GetVulkanTextureDescriptorInfo(m_decodedCameraTexture[cameraFrameIndex], m_samplerBilinear);
		descriptorWrite.push_back(desc);

		desc.dstBinding = 3;
		desc.dstArrayElement = 0;
		desc.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		desc.descriptorCount = 1;
		desc.pImageInfo = GetVulkanTextureDescriptorInfo(m_sharedDistortionTexture, m_samplerBilinear);
		descriptorWrite.push_back(desc);

		desc.dstBinding = 4;
		desc.dstArrayElement = 0;
		desc.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
		desc.descriptorCount = 1;
		desc.pImageInfo = GetVulkanTextureDescriptorInfo(m_dispconfTexture);
		descriptorWrite.push_back(desc);

		desc.dstBinding = 5;
		desc.dstArrayElement = 0;
		desc.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
		desc.descriptorCount = 1;
		desc.pImageInfo = stereoConf.StereoFilteringBilateral_Enable ? GetVulkanTextureDescriptorInfo(m_intermediateDispConfTexture) : GetVulkanTextureDescriptorInfo(m_dispconfTexture);
		descriptorWrite.push_back(desc);

		if (stereoConf.StereoCutoutEnabled)
		{
			desc.dstBinding = 6;
			desc.dstArrayElement = 0;
			desc.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
			desc.descriptorCount = 1;
			desc.pImageInfo = GetVulkanTextureDescriptorInfo(m_crossDepthTexture);
			descriptorWrite.push_back(desc);
		}

		desc.dstBinding = 7;
		desc.dstArrayElement = 0;
		desc.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
		desc.descriptorCount = 1;
		desc.pImageInfo = GetVulkanTextureDescriptorInfo(m_outputDepthTexture[textureIndex]);
		descriptorWrite.push_back(desc);

		if (bUseOpticalFlowStereo || bUseOpticalFlowTemporal || stereoConf.StereoFilteringEdgeEnhance_Enable)
		{
			desc.dstBinding = 10;
			desc.dstArrayElement = 0;
			desc.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
			desc.descriptorCount = 1;
			desc.pImageInfo = GetVulkanTextureDescriptorInfo(m_rectifiedCameraTexture[m_rectifiedCameraTextureIndex]);
			descriptorWrite.push_back(desc);
		}

		if (stereoConf.StereoUseDisparityTemporalFiltering && bTemporalFilteringValid)
		{
			desc.dstBinding = 8;
			desc.dstArrayElement = 0;
			desc.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
			desc.descriptorCount = 1;
			desc.pImageInfo = GetVulkanTextureDescriptorInfo(m_depthHistoryTexture);
			descriptorWrite.push_back(desc);

			desc.dstBinding = 9;
			desc.dstArrayElement = 0;
			desc.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
			desc.descriptorCount = 1;
			desc.pImageInfo = GetVulkanTextureDescriptorInfo(m_outputDepthTexture[m_depthHistoryIndex]);
			descriptorWrite.push_back(desc);
		}
		if (bUseOpticalFlowTemporal && stereoConf.StereoUseDisparityTemporalFiltering && bTemporalFilteringValid)
		{
			desc.dstBinding = 11;
			desc.dstArrayElement = 0;
			desc.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			desc.descriptorCount = 1;
			desc.pImageInfo = GetVulkanTextureDescriptorInfo(m_cameraTemporalReverseMotionVectors, m_samplerNearest);
			descriptorWrite.push_back(desc);

			desc.dstBinding = 12;
			desc.dstArrayElement = 0;
			desc.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			desc.descriptorCount = 1;
			desc.pImageInfo = GetVulkanTextureDescriptorInfo(m_cameraTemporalReverseCost, m_samplerNearest);
			descriptorWrite.push_back(desc);

			desc.dstBinding = 15;
			desc.dstArrayElement = 0;
			desc.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
			desc.descriptorCount = 1;
			desc.pImageInfo = GetVulkanTextureDescriptorInfo(m_sharedMotionVectorTexture[textureIndex]);
			descriptorWrite.push_back(desc);
		}

		if (bUseOpticalFlowStereo)
		{
			desc.dstBinding = 13;
			desc.dstArrayElement = 0;
			desc.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			desc.descriptorCount = 1;
			desc.pImageInfo = GetVulkanTextureDescriptorInfo(m_stereoMotionVectorTexture, m_samplerNearest);
			descriptorWrite.push_back(desc);

			desc.dstBinding = 14;
			desc.dstArrayElement = 0;
			desc.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			desc.descriptorCount = 1;
			desc.pImageInfo = GetVulkanTextureDescriptorInfo(m_stereoMotionVectorCostTexture, m_samplerNearest);
			descriptorWrite.push_back(desc);
		}


		vkUpdateDescriptorSets(m_device, (uint32_t)descriptorWrite.size(), descriptorWrite.data(), 0, nullptr);

		vkCmdBindDescriptorSets(m_commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, m_pipelineLayout, 0, 1, &m_descriptorSet, 0, nullptr);
	}

	m_reprojectionConstantBufferMappedMem->CameraToHMDViewLeft = depthFrame->CameraToHMDViewLeft;
	m_reprojectionConstantBufferMappedMem->CameraToHMDViewRight = depthFrame->CameraToHMDViewRight;
	m_reprojectionConstantBufferMappedMem->HMDViewToProjectionNDCLeft = depthFrame->HMDViewToProjectionNDCLeft;
	m_reprojectionConstantBufferMappedMem->HMDViewToProjectionNDCRight = depthFrame->HMDViewToProjectionNDCRight;
	m_reprojectionConstantBufferMappedMem->CameraProjectionUVNormToHMDProjectionUVNormLeft = depthFrame->CameraProjectionUVNormToHMDProjectionUVNormLeft;
	m_reprojectionConstantBufferMappedMem->CameraProjectionUVNormToHMDProjectionUVNormRight = depthFrame->CameraProjectionUVNormToHMDProjectionUVNormRight;
	m_reprojectionConstantBufferMappedMem->DisparityToDepth = depthFrame->DisparityToDepth;
	m_reprojectionConstantBufferMappedMem->TemporalReprojectionBlendFactor = stereoConf.StereoDisparityTemporalFilteringStrength;
	m_reprojectionConstantBufferMappedMem->TemporalReprojectionMaxBlendDistance = stereoConf.StereoDisparityTemporalFilteringMaxBlendDistance;
	m_reprojectionConstantBufferMappedMem->TemporalReprojectionDecayBuffer = stereoConf.StereoDisparityTemporalFilteringDecayBuffer;
	m_reprojectionConstantBufferMappedMem->bCameraIPDGreaterThanHMD = depthFrame->bCameraIPDGreaterThanHMD;

	if (stereoConf.StereoUseDisparityTemporalFiltering && bTemporalFilteringValid)
	{
		XrMatrix4x4f inv;

		XrMatrix4x4f_Invert(&inv, &depthFrame->HMDProjectionNDCToWorldLeft);
		XrMatrix4x4f_Multiply(&m_reprojectionConstantBufferMappedMem->HMDPrevProjectionToProjectionNDCLeft, &inv, &m_previousDepthFrame.HMDProjectionNDCToWorldLeft);

		XrMatrix4x4f_Invert(&inv, &depthFrame->HMDProjectionNDCToWorldRight);
		XrMatrix4x4f_Multiply(&m_reprojectionConstantBufferMappedMem->HMDPrevProjectionToProjectionNDCRight, &inv, &m_previousDepthFrame.HMDProjectionNDCToWorldRight);
	}

	CSAsyncPushConstantBuffer constants = {};
	constants.bHasInputConfidence = bUseOpticalFlowStereo || stereoConf.StereoFilteringWLS_Enable;
	constants.bDoCrossEye = false;
	constants.bUseDepthHistory = stereoConf.StereoUseDisparityTemporalFiltering && bTemporalFilteringValid;
	constants.DispBilateralDisparityCutoff = (uint32_t)(stereoConf.StereoFilteringBilateral_DispCutoff *
		(depthFrame->MaxDisparity - depthFrame->MinDisparity));
	constants.DispBilateralJointInfluence = stereoConf.StereoFilteringBilateral_JointInfluence;
	constants.EdgeEnhanceDisparityTreshold = (int32_t)(stereoConf.StereoFilteringEdgeEnhance_DisparityTreshold *
		(depthFrame->MaxDisparity - depthFrame->MinDisparity));
	constants.EdgeEnhanceLumaTreshold = stereoConf.StereoFilteringEdgeEnhance_LumaTreshold;
	constants.EdgeEnhanceChromaTreshold = stereoConf.StereoFilteringEdgeEnhance_ChromaTreshold;

	vkCmdPushConstants(m_commandBuffer, m_pipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(CSAsyncPushConstantBuffer), &constants);

	if ((stereoConf.StereoFilteringBilateral_Enable || stereoConf.StereoFilteringPostBilateral_Enable) &&
		(m_bilateralDistance != stereoConf.StereoFilteringBilateral_Distance ||
			m_bilateralSigmaSpace != stereoConf.StereoFilteringBilateral_SigmaSpace ||
			m_bilateralSigmaLuma != stereoConf.StereoFilteringBilateral_SigmaLuma || 
			m_bilateralSigmaChroma != stereoConf.StereoFilteringBilateral_SigmaChroma ||
			m_depthBilateralDistance != stereoConf.StereoFilteringPostBilateral_Distance ||
			m_depthBilateralSigmaSpace != stereoConf.StereoFilteringPostBilateral_SigmaSpace ||
			m_depthBilateralSigmaDepth != stereoConf.StereoFilteringPostBilateral_SigmaDepth))
	{
		m_bilateralDistance = stereoConf.StereoFilteringBilateral_Distance;
		m_bilateralSigmaSpace = stereoConf.StereoFilteringBilateral_SigmaSpace;
		m_bilateralSigmaLuma = stereoConf.StereoFilteringBilateral_SigmaLuma;
		m_bilateralSigmaChroma = stereoConf.StereoFilteringBilateral_SigmaChroma;
		m_depthBilateralDistance = stereoConf.StereoFilteringPostBilateral_Distance;
		m_depthBilateralSigmaSpace = stereoConf.StereoFilteringPostBilateral_SigmaSpace;
		m_depthBilateralSigmaDepth = stereoConf.StereoFilteringPostBilateral_SigmaDepth;

		ComputeFilterKernels();
	}


	if (bUseOpticalFlowStereo || bUseOpticalFlowTemporal)
	{
		int prevRectifiedIndex = (m_rectifiedCameraTextureIndex == 0) ? 1 : 0;

		VkCommandBufferBeginInfo beginInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
		beginInfo.flags = 0;

		vkBeginCommandBuffer(m_commandBufferPrepare, &beginInfo);

		BeginVulkanDebugRegion(m_commandBufferPrepare, "Prepare Optical Flow", 0.0f, 0.7f, 0.7f, 1.0f);

		std::vector<VkImageMemoryBarrier2> inOFBarriers;

		{
			std::vector<VkImageMemoryBarrier2> computeBarriers;


			if (m_rectifiedCameraTexture[m_rectifiedCameraTextureIndex].Layout == VK_IMAGE_LAYOUT_UNDEFINED)
			{
				AddImageMemoryBarrierCompute(computeBarriers, m_rectifiedCameraTexture[m_rectifiedCameraTextureIndex], VK_IMAGE_LAYOUT_GENERAL, TextureAccess_None, 2);
			}

			AddBarrierQueueFamilyTransfer_ComputeToOpticalFlow(computeBarriers, inOFBarriers, m_opticalFlowQueueFamilyIndex, TextureAccess_Read, m_rectifiedCameraTexture[m_rectifiedCameraTextureIndex]);


			if (bUseOpticalFlowStereo)
			{
				if (m_stereoMotionVectorTexture.Layout == VK_IMAGE_LAYOUT_UNDEFINED)
				{
					AddImageMemoryBarrierCompute(computeBarriers, m_stereoMotionVectorTexture, VK_IMAGE_LAYOUT_GENERAL, TextureAccess_None, 2);
					AddImageMemoryBarrierCompute(computeBarriers, m_stereoMotionVectorCostTexture, VK_IMAGE_LAYOUT_GENERAL, TextureAccess_None, 2);
				}

				AddBarrierQueueFamilyTransfer_ComputeToOpticalFlow(computeBarriers, inOFBarriers, m_opticalFlowQueueFamilyIndex, TextureAccess_Write, m_stereoMotionVectorTexture);
				AddBarrierQueueFamilyTransfer_ComputeToOpticalFlow(computeBarriers, inOFBarriers, m_opticalFlowQueueFamilyIndex, TextureAccess_Write, m_stereoMotionVectorCostTexture);
			}

			if (bUseOpticalFlowTemporal)
			{
				AddBarrierQueueFamilyTransfer_ComputeToOpticalFlow(computeBarriers, inOFBarriers, m_opticalFlowQueueFamilyIndex, TextureAccess_Read, m_rectifiedCameraTexture[prevRectifiedIndex]);

				AddBarrierQueueFamilyTransfer_ComputeToOpticalFlow(computeBarriers, inOFBarriers, m_opticalFlowQueueFamilyIndex, TextureAccess_Write, m_cameraTemporalMotionVectors);
				AddBarrierQueueFamilyTransfer_ComputeToOpticalFlow(computeBarriers, inOFBarriers, m_opticalFlowQueueFamilyIndex, TextureAccess_Write, m_cameraTemporalReverseMotionVectors);
				AddBarrierQueueFamilyTransfer_ComputeToOpticalFlow(computeBarriers, inOFBarriers, m_opticalFlowQueueFamilyIndex, TextureAccess_Write, m_cameraTemporalCost);
				AddBarrierQueueFamilyTransfer_ComputeToOpticalFlow(computeBarriers, inOFBarriers, m_opticalFlowQueueFamilyIndex, TextureAccess_Write, m_cameraTemporalReverseCost);
			}

			TransitionImageMemoryBarriers(m_commandBufferPrepare, computeBarriers);
		}

		vkCmdBindDescriptorSets(m_commandBufferPrepare, VK_PIPELINE_BIND_POINT_COMPUTE, m_pipelineLayout, 0, 1, &m_descriptorSet, 0, nullptr);

		int groupCountX = DivRoundUp(depthFrame->InputDisparityTextureSize.width, 16);
		int groupCountY = DivRoundUp(depthFrame->InputDisparityTextureSize.height, 16);

		AddVulkanDebugMarker(m_commandBufferPrepare, "Rectify frame");
		vkCmdBindPipeline(m_commandBufferPrepare, VK_PIPELINE_BIND_POINT_COMPUTE, m_pipelineFrameRectify);
		vkCmdDispatch(m_commandBufferPrepare, groupCountX, groupCountY, 1);

		EndVulkanDebugRegion(m_commandBufferPrepare);
		vkEndCommandBuffer(m_commandBufferPrepare);

		VkSemaphoreSubmitInfo semaphoreWaitInfo = { VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO };
		semaphoreWaitInfo.semaphore = m_timeline;
		semaphoreWaitInfo.value = m_timelineValue;
		semaphoreWaitInfo.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;

		m_timelineValue++;

		VkSemaphoreSubmitInfo semaphoreSignalInfo = { VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO };
		semaphoreSignalInfo.semaphore = m_timeline;
		semaphoreSignalInfo.value = m_timelineValue;
		semaphoreSignalInfo.stageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;


		VkCommandBufferSubmitInfo cmdInfo = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO };
		cmdInfo.commandBuffer = m_commandBufferPrepare;

		VkSubmitInfo2 submitInfo{ VK_STRUCTURE_TYPE_SUBMIT_INFO_2 };
		submitInfo.waitSemaphoreInfoCount = 1;
		submitInfo.pWaitSemaphoreInfos = &semaphoreWaitInfo;
		submitInfo.signalSemaphoreInfoCount = 1;
		submitInfo.pSignalSemaphoreInfos = &semaphoreSignalInfo;
		submitInfo.commandBufferInfoCount = 1;
		submitInfo.pCommandBufferInfos = &cmdInfo;

		vkQueueSubmit2(m_queue, 1, &submitInfo, VK_NULL_HANDLE);



		m_opticalFlow.BeginCommandBuffer(inOFBarriers);

		if (bUseOpticalFlowStereo)
		{
			m_opticalFlow.ComputeStereoOpticalFlow(m_rectifiedCameraTexture[m_rectifiedCameraTextureIndex], m_stereoMotionVectorTexture, m_stereoMotionVectorCostTexture);
		}

		if (bUseOpticalFlowTemporal)
		{
			m_opticalFlow.ComputeTemporalOpticalFlow(m_rectifiedCameraTexture[m_rectifiedCameraTextureIndex], m_rectifiedCameraTexture[prevRectifiedIndex], m_cameraTemporalMotionVectors, m_cameraTemporalReverseMotionVectors, m_cameraTemporalCost, m_cameraTemporalReverseCost, m_previousTemporalFilteringPerformed);
		}


		std::vector<VkImageMemoryBarrier2> outOFBarriers;

		{
			std::vector<VkImageMemoryBarrier2> computeBarriers;

			AddBarrierQueueFamilyTransfer_OpticalFlowToCompute(computeBarriers, outOFBarriers, m_queueFamilyIndex, TextureAccess_Read | TextureAccess_Write, m_rectifiedCameraTexture[m_rectifiedCameraTextureIndex]);

			if (bUseOpticalFlowStereo)
			{
				AddBarrierQueueFamilyTransfer_OpticalFlowToCompute(computeBarriers, outOFBarriers, m_queueFamilyIndex, TextureAccess_Read, m_stereoMotionVectorTexture);
				AddBarrierQueueFamilyTransfer_OpticalFlowToCompute(computeBarriers, outOFBarriers, m_queueFamilyIndex, TextureAccess_Read, m_stereoMotionVectorCostTexture);

				AddImageMemoryBarrierCompute(computeBarriers, m_dispconfTexture, VK_IMAGE_LAYOUT_GENERAL, TextureAccess_Write);
			}

			if (bUseOpticalFlowTemporal)
			{
				AddBarrierQueueFamilyTransfer_OpticalFlowToCompute(computeBarriers, outOFBarriers, m_queueFamilyIndex, TextureAccess_Read, m_rectifiedCameraTexture[prevRectifiedIndex]);

				AddBarrierQueueFamilyTransfer_OpticalFlowToCompute(computeBarriers, outOFBarriers, m_queueFamilyIndex, TextureAccess_Read, m_cameraTemporalMotionVectors);
				AddBarrierQueueFamilyTransfer_OpticalFlowToCompute(computeBarriers, outOFBarriers, m_queueFamilyIndex, TextureAccess_Read, m_cameraTemporalReverseMotionVectors);
				AddBarrierQueueFamilyTransfer_OpticalFlowToCompute(computeBarriers, outOFBarriers, m_queueFamilyIndex, TextureAccess_Read, m_cameraTemporalCost);
				AddBarrierQueueFamilyTransfer_OpticalFlowToCompute(computeBarriers, outOFBarriers, m_queueFamilyIndex, TextureAccess_Read, m_cameraTemporalReverseCost);
			}

			TransitionImageMemoryBarriers(m_commandBuffer, computeBarriers);
		}

		m_opticalFlow.SubmitCommandBuffer(m_timeline, m_timelineValue, outOFBarriers);
		m_timelineValue++;


		if (bUseOpticalFlowStereo)
		{
			AddVulkanDebugMarker(m_commandBuffer, "Motion vectors to disparity");
			groupCountX = DivRoundUp(m_rectifiedCameraTexture->Extent.width, 16);
			groupCountY = DivRoundUp(m_rectifiedCameraTexture->Extent.height, 16);

			vkCmdBindPipeline(m_commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, m_pipelineMotionVectorsToDisparity);
			vkCmdDispatch(m_commandBuffer, groupCountX, groupCountY, 2);
		}
	}






	{
		std::vector<VkImageMemoryBarrier2> barriers;

		if (bUseOpticalFlowStereo)
		{
			AddImageMemoryBarrierCompute(barriers, m_dispconfTexture, VK_IMAGE_LAYOUT_GENERAL, TextureAccess_Read | TextureAccess_Write);
		}
		else
		{
			AddImageMemoryBarrierCompute(barriers, m_dispconfTexture, VK_IMAGE_LAYOUT_GENERAL, TextureAccess_Write);
		}

		if (!bUseOpticalFlowStereo && !bUseOpticalFlowTemporal)
		{
			AddImageMemoryBarrierCompute(barriers, m_rectifiedCameraTexture[m_rectifiedCameraTextureIndex], VK_IMAGE_LAYOUT_GENERAL, TextureAccess_Write, 2);
		}

		if (stereoConf.StereoFilteringBilateral_Enable)
		{
			AddImageMemoryBarrierCompute(barriers, m_intermediateDispConfTexture, VK_IMAGE_LAYOUT_GENERAL, TextureAccess_Write);
		}

		if (stereoConf.StereoCutoutEnabled)
		{
			AddImageMemoryBarrierCompute(barriers, m_crossDepthTexture, VK_IMAGE_LAYOUT_GENERAL, TextureAccess_Write);
		}

		if (stereoConf.StereoUseDisparityTemporalFiltering)
		{
			AddImageMemoryBarrierCompute(barriers, m_depthHistoryTexture, VK_IMAGE_LAYOUT_GENERAL, TextureAccess_Write);
		}

		if (bUseOpticalFlowTemporal && stereoConf.StereoUseDisparityTemporalFiltering)
		{
			AddImageMemoryBarrierCompute(barriers, m_sharedMotionVectorTexture[textureIndex], VK_IMAGE_LAYOUT_GENERAL, TextureAccess_Write);
		}

		AddImageMemoryBarrierCompute(barriers, m_outputDepthTexture[textureIndex], VK_IMAGE_LAYOUT_GENERAL, TextureAccess_Write);

		TransitionImageMemoryBarriers(m_commandBuffer, barriers);

		VkImageSubresourceRange clearRange{};
		clearRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		clearRange.baseMipLevel = 0;
		clearRange.levelCount = 1;
		clearRange.baseArrayLayer = 0;
		clearRange.layerCount = 1;

		VkClearColorValue clearColorInt{ 0, 0, 0, 0 };
		clearColorInt.uint32[0] = 0;

		vkCmdClearColorImage(m_commandBuffer, m_outputDepthTexture[textureIndex].Image, m_outputDepthTexture[textureIndex].Layout, &clearColorInt, 1, &clearRange);

		if (stereoConf.StereoCutoutEnabled)
		{
			vkCmdClearColorImage(m_commandBuffer, m_crossDepthTexture.Image, m_crossDepthTexture.Layout, &clearColorInt, 1, &clearRange);
		}

		if (stereoConf.StereoUseDisparityTemporalFiltering)
		{
			vkCmdClearColorImage(m_commandBuffer, m_depthHistoryTexture.Image, m_depthHistoryTexture.Layout, &clearColorInt, 1, &clearRange);
		}

		if (bUseOpticalFlowTemporal && stereoConf.StereoUseDisparityTemporalFiltering)
		{
			vkCmdClearColorImage(m_commandBuffer, m_sharedMotionVectorTexture[textureIndex].Image, m_sharedMotionVectorTexture[textureIndex].Layout, &clearColorInt, 1, &clearRange);
		}
	}






	// No optical flow, rectify frame in main command buffer
	if (!bUseOpticalFlowStereo && !bUseOpticalFlowTemporal)
	{
		int groupCountX = DivRoundUp(depthFrame->InputDisparityTextureSize.width, 16);
		int groupCountY = DivRoundUp(depthFrame->InputDisparityTextureSize.height, 16);

		AddVulkanDebugMarker(m_commandBuffer, "Rectify frame");

		vkCmdBindPipeline(m_commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, m_pipelineFrameRectify);
		vkCmdDispatch(m_commandBuffer, groupCountX, groupCountY, 1);

		TransitionSingleImageMemoryBarrierCompute(m_commandBuffer, m_rectifiedCameraTexture[m_rectifiedCameraTextureIndex], VK_IMAGE_LAYOUT_GENERAL, TextureAccess_Read, 2);
	}


	BeginVulkanDebugRegion(m_commandBuffer, "Disparity", 0.0f, 0.9f, 0.0f, 1.0f);

	if (stereoConf.StereoFilteringEdgeEnhance_Enable)
	{
		int searchDist = stereoConf.StereoFilteringEdgeEnhance_SearchDistance;
		int groupCountX = DivRoundUp(depthFrame->InputDisparityTextureSize.width / 2 - searchDist * 2, 16);
		int groupCountY = DivRoundUp(depthFrame->InputDisparityTextureSize.height, 16);

		AddVulkanDebugMarker(m_commandBuffer, "Edge enhancement");

		vkCmdBindPipeline(m_commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, m_pipelineEdgeEnhance);
		vkCmdDispatch(m_commandBuffer, groupCountX, groupCountY, 2);

		TransitionSingleImageMemoryBarrierCompute(m_commandBuffer, m_dispconfTexture, VK_IMAGE_LAYOUT_GENERAL, TextureAccess_Read | TextureAccess_Write);
	}

	if (stereoConf.StereoFillHoles)
	{
		int searchDist = 16;
		int groupCountX = DivRoundUp(depthFrame->InputDisparityTextureSize.width / 2 - searchDist * 2, 16);
		int groupCountY = DivRoundUp(depthFrame->InputDisparityTextureSize.height, 16);

		AddVulkanDebugMarker(m_commandBuffer, "Hole filling");

		vkCmdBindPipeline(m_commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, m_pipelineFillHoles);

		for (int i = 0; i < stereoConf.StereoFillHolesIterations; i++)
		{
			vkCmdDispatch(m_commandBuffer, groupCountX, groupCountY, 2);
			TransitionSingleImageMemoryBarrierCompute(m_commandBuffer, m_dispconfTexture, VK_IMAGE_LAYOUT_GENERAL, TextureAccess_Read | TextureAccess_Write);
		}
	}

	if (stereoConf.StereoFilteringBilateral_Enable)
	{
		int groupCountX = DivRoundUp(depthFrame->OutputDepthTextureSize.width, 16);
		int groupCountY = DivRoundUp(depthFrame->OutputDepthTextureSize.height, 16);

		AddVulkanDebugMarker(m_commandBuffer, "Displacement joint bilateral filter");

		vkCmdBindPipeline(m_commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, m_pipelineJointBilateral);	
		vkCmdDispatch(m_commandBuffer, groupCountX, groupCountY, 1);

		TransitionSingleImageMemoryBarrierCompute(m_commandBuffer, m_intermediateDispConfTexture, VK_IMAGE_LAYOUT_GENERAL, TextureAccess_Read);
	}

	EndVulkanDebugRegion(m_commandBuffer);

	BeginVulkanDebugRegion(m_commandBuffer, "Depth", 0.9f, 0.0f, 0.9f, 1.0f);

	{
		AddVulkanDebugMarker(m_commandBuffer, "Disparity to depth reprojection");

		int groupCountX = DivRoundUp(depthFrame->OutputDepthTextureSize.width / 2, 16);
		int groupCountY = DivRoundUp(depthFrame->OutputDepthTextureSize.height, 16);

		vkCmdBindPipeline(m_commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, m_pipelineDepthReprojection);
		vkCmdDispatch(m_commandBuffer, groupCountX, groupCountY, 2);

		std::vector<VkImageMemoryBarrier2> barriers;

		if (stereoConf.StereoCutoutEnabled || (stereoConf.StereoUseDisparityTemporalFiltering && bTemporalFilteringValid))
		{
			if (stereoConf.StereoCutoutEnabled)
			{
				AddVulkanDebugMarker(m_commandBuffer, "Cross disparity to depth reprojection");

				constants.bDoCrossEye = stereoConf.StereoCutoutEnabled;

				vkCmdPushConstants(m_commandBuffer, m_pipelineLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(CSAsyncPushConstantBuffer), &constants);
				vkCmdDispatch(m_commandBuffer, groupCountX, groupCountY, 2);
			}

			if (stereoConf.StereoUseDisparityTemporalFiltering && bTemporalFilteringValid)
			{
				AddVulkanDebugMarker(m_commandBuffer, "History reprojection");

				int histGroupCountX = DivRoundUp(depthFrame->OutputDepthTextureSize.width / 2, 16);
				int histGroupCountY = DivRoundUp(depthFrame->OutputDepthTextureSize.height, 16);

				vkCmdBindPipeline(m_commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, m_pipelineHistoryReprojection);
				vkCmdDispatch(m_commandBuffer, histGroupCountX, histGroupCountY, 2);

				AddImageMemoryBarrierCompute(barriers, m_depthHistoryTexture, VK_IMAGE_LAYOUT_GENERAL, TextureAccess_Read);

				if (bUseOpticalFlowTemporal)
				{
					AddImageMemoryBarrierCompute(barriers, m_sharedMotionVectorTexture[textureIndex], VK_IMAGE_LAYOUT_GENERAL, TextureAccess_Read | TextureAccess_External);
				}
			}

			if (stereoConf.StereoCutoutEnabled)
			{
				AddImageMemoryBarrierCompute(barriers, m_crossDepthTexture, VK_IMAGE_LAYOUT_GENERAL, TextureAccess_Read);
			}
		}

		AddImageMemoryBarrierCompute(barriers, m_outputDepthTexture[textureIndex], VK_IMAGE_LAYOUT_GENERAL, TextureAccess_Read | TextureAccess_Write);

		TransitionImageMemoryBarriers(m_commandBuffer, barriers);

		AddVulkanDebugMarker(m_commandBuffer, "Depth map fill");

		int fillGroupCountX = DivRoundUp(depthFrame->OutputDepthTextureSize.width / 2, 16);
		int fillGroupCountY = DivRoundUp(depthFrame->OutputDepthTextureSize.height, 16);

		vkCmdBindPipeline(m_commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, m_pipelineDepthMapFill);
		vkCmdDispatch(m_commandBuffer, fillGroupCountX, fillGroupCountY, 2);
		

		if (stereoConf.StereoFilteringPostBilateral_Enable)
		{
			AddVulkanDebugMarker(m_commandBuffer, "Post depth bilateral filter");

			TransitionSingleImageMemoryBarrierCompute(m_commandBuffer, m_outputDepthTexture[textureIndex], VK_IMAGE_LAYOUT_GENERAL, TextureAccess_Read | TextureAccess_Write);

			vkCmdBindPipeline(m_commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, m_pipelineDepthBilateral);
			vkCmdDispatch(m_commandBuffer, groupCountX, groupCountY, 2);
		}

		TransitionSingleImageMemoryBarrierCompute(m_commandBuffer, m_outputDepthTexture[textureIndex], VK_IMAGE_LAYOUT_GENERAL, TextureAccess_Read | TextureAccess_External);
	}


	m_previousDepthFrame = *depthFrame.get();
	m_previousDepthFrame.OutputDepthMapNativeTexture = nullptr;
	m_depthHistoryIndex = textureIndex;
	
	EndVulkanDebugRegion(m_commandBuffer);
	EndVulkanDebugRegion(m_commandBuffer);

	// Add a RenderDoc frame end marker to allow captures from the UI.
	if (g_renderDocAPI && m_configManager->GetConfig_Main().InsertAsyncRendererRenderDocMarkers)
	{
		AddVulkanDebugMarker(m_commandBuffer, "vr-marker,frame_end,type,application");
	}

	vkEndCommandBuffer(m_commandBuffer);


	VkSemaphoreSubmitInfo semaphoreWaitInfo = { VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO };
	semaphoreWaitInfo.semaphore = m_timeline;
	semaphoreWaitInfo.value = m_timelineValue;
	semaphoreWaitInfo.stageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;

	m_timelineValue++;

	VkSemaphoreSubmitInfo semaphoreSignalInfo = { VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO };
	semaphoreSignalInfo.semaphore = m_timeline;
	semaphoreSignalInfo.value = m_timelineValue;
	semaphoreSignalInfo.stageMask = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;

	VkCommandBufferSubmitInfo cmdInfo = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO };
	cmdInfo.commandBuffer = m_commandBuffer;

	VkSubmitInfo2 submitInfo{ VK_STRUCTURE_TYPE_SUBMIT_INFO_2 };
	submitInfo.waitSemaphoreInfoCount = 1;
	submitInfo.pWaitSemaphoreInfos = &semaphoreWaitInfo;
	submitInfo.signalSemaphoreInfoCount = 1;
	submitInfo.pSignalSemaphoreInfos = &semaphoreSignalInfo;
	submitInfo.commandBufferInfoCount = 1;
	submitInfo.pCommandBufferInfos = &cmdInfo;


	vkQueueSubmit2(m_queue, 1, &submitInfo, VK_NULL_HANDLE);

	VkSemaphoreWaitInfo waitInfo = { VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO };
	waitInfo.semaphoreCount = 1;
	waitInfo.pSemaphores = &m_timeline;
	waitInfo.pValues = &m_timelineValue;

	VkResult res = vkWaitSemaphores(m_device, &waitInfo, 1000 * 1000 * 100);
	if (res == VK_TIMEOUT)
	{
		g_logger->warn("vkWaitSemaphores timeout!");
	}
	if (res != VK_SUCCESS)
	{
		g_logger->error("vkWaitSemaphores failure: {}", (int32_t)res);
	}


	m_previousTemporalFilteringPerformed = stereoConf.StereoUseDisparityTemporalFiltering && bTemporalFilteringValid;
}


void AsyncRenderer::ComputeFilterKernels()
{
	CSFilterKernels* bufferMemory;
	vkMapMemory(m_device, m_filterKernelBufferMem, 0, sizeof(CSFilterKernels), 0, reinterpret_cast<void**>(&bufferMemory));	

	{
		float gaussLumaCoeff = -0.5f / (m_bilateralSigmaLuma * m_bilateralSigmaLuma);
		float gaussChromaCoeff = -0.5f / (m_bilateralSigmaChroma * m_bilateralSigmaChroma);

		for (int i = 0; i < DISP_COLOR_WEIGHT_CLAMP; i++)
		{
			float factor = float(i) / 256.0f;
			bufferMemory->DispLumaWeights[i][0] = exp(factor * factor * gaussLumaCoeff);
			bufferMemory->DispChromaWeights[i][0] = exp(factor * factor * gaussChromaCoeff);
		}


		int radius = min(m_bilateralDistance, MAX_DISP_FILTER_DIST);

		float gaussSpaceCoeff = -0.5f / (m_bilateralSigmaSpace * m_bilateralSigmaSpace);

		for (int y = 0; y < radius; y++)
		{
			for (int x = 0; x < radius; x++)
			{
				float r2 = (float)(x * x + y * y);
				bufferMemory->DispSpaceWeights[x][y][0] = exp(r2 * gaussSpaceCoeff);
			}
		}
	}

	{
		float gaussDepthCoeff = -0.5f / (m_depthBilateralSigmaDepth * m_depthBilateralSigmaDepth);

		for (int i = 0; i < DEPTH_DIST_STEPS; i++)
		{
			float factor = float(i) / float(DEPTH_DIST_STEPS);
			bufferMemory->DepthDistWeights[i][0] = exp(factor * factor * gaussDepthCoeff);
		}


		int radius = min(m_bilateralDistance, MAX_DEPTH_FILTER_DIST);

		float gaussSpaceCoeff = -0.5f / (m_depthBilateralSigmaSpace * m_depthBilateralSigmaSpace);

		for (int y = 0; y < radius; y++)
		{
			for (int x = 0; x < radius; x++)
			{
				float r2 = (float)(x * x + y * y);
				bufferMemory->DepthSpaceWeights[x][y][0] = exp(r2 * gaussSpaceCoeff);
			}
		}
	}

	vkUnmapMemory(m_device, m_filterKernelBufferMem);
}
