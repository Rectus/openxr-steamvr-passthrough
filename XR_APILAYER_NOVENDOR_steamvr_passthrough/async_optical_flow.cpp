
#include "pch.h"
#include "async_optical_flow.h"
#include "mathutil.h"
#include "vulkan_util.h"


AsyncOpticalFlow::~AsyncOpticalFlow()
{
	DeinitStereoSession();
	DeinitTemporalSession();
}

bool AsyncOpticalFlow::CheckOpticalFlowSupport(VkPhysicalDevice physDevice)
{
	VkPhysicalDeviceOpticalFlowFeaturesNV ofFeatures = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_OPTICAL_FLOW_FEATURES_NV };

	VkPhysicalDeviceFeatures2 physFeatures{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
	physFeatures.pNext = &ofFeatures;
	vkGetPhysicalDeviceFeatures2(physDevice, &physFeatures);

	if (!ofFeatures.opticalFlow)
	{
		g_logger->warn("NV Optical flow feature not supported!");
		return false;
	}

	VkPhysicalDeviceOpticalFlowPropertiesNV ofProps = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_OPTICAL_FLOW_PROPERTIES_NV };
	VkPhysicalDeviceProperties2 deviceProps = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
	deviceProps.pNext = &ofProps;
	vkGetPhysicalDeviceProperties2(physDevice, &deviceProps);

	g_logger->info("Optical flow features:");
	g_logger->info(" supportedOutputGridSizes {}", (uint32_t)ofProps.supportedOutputGridSizes);
	g_logger->info(" supportedHintGridSizes {}", (uint32_t)ofProps.supportedHintGridSizes);
	g_logger->info(" hintSupported {}", (uint32_t)ofProps.hintSupported);
	g_logger->info(" costSupported {}", (uint32_t)ofProps.costSupported);
	g_logger->info(" bidirectionalFlowSupported {}", (uint32_t)ofProps.bidirectionalFlowSupported);
	g_logger->info(" globalFlowSupported {}", (uint32_t)ofProps.globalFlowSupported);
	g_logger->info(" minWidth {}", (uint32_t)ofProps.minWidth);
	g_logger->info(" minHeight {}", (uint32_t)ofProps.minHeight);
	g_logger->info(" maxWidth {}", (uint32_t)ofProps.maxWidth);
	g_logger->info(" maxHeight {}", (uint32_t)ofProps.maxHeight);
	g_logger->info(" maxNumRegionsOfInterest {}", (uint32_t)ofProps.maxNumRegionsOfInterest);
	

	VkFlags requiredGridSizes = VK_OPTICAL_FLOW_GRID_SIZE_4X4_BIT_NV | VK_OPTICAL_FLOW_GRID_SIZE_2X2_BIT_NV | VK_OPTICAL_FLOW_GRID_SIZE_1X1_BIT_NV;

	if ((ofProps.supportedOutputGridSizes & requiredGridSizes) != requiredGridSizes)
	{
		g_logger->warn("NV Optical flow required grid sizes not supported!");
		return false;
	}

	if (!ofProps.costSupported)
	{
		g_logger->warn("NV Optical flow cost not supported!");
		return false;
	}


	bool bFoundSupportedFormat = false;

	VkOpticalFlowImageFormatInfoNV ofFormatInfo = { VK_STRUCTURE_TYPE_OPTICAL_FLOW_IMAGE_FORMAT_INFO_NV };
	ofFormatInfo.usage = VK_OPTICAL_FLOW_USAGE_INPUT_BIT_NV;

	uint32_t count = 0;
	vkGetPhysicalDeviceOpticalFlowImageFormatsNV(physDevice, &ofFormatInfo, &count, NULL);

	std::vector<VkOpticalFlowImageFormatPropertiesNV> imgFormats(count);

	for (uint32_t i = 0; i < count; i++)
	{
		imgFormats[i].sType = VK_STRUCTURE_TYPE_OPTICAL_FLOW_IMAGE_FORMAT_PROPERTIES_NV;
	}
	vkGetPhysicalDeviceOpticalFlowImageFormatsNV(physDevice, &ofFormatInfo, &count, imgFormats.data());


	for (uint32_t i = 0; i < count; i++)
	{
		if (imgFormats[i].format != VK_FORMAT_B8G8R8A8_UNORM)
		{
			continue;
		}

		VkFormatProperties3 formatProperties3 = { VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_3 };
		VkFormatProperties2 formatProperties2 = { VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2, &formatProperties3 };
		vkGetPhysicalDeviceFormatProperties2(physDevice, imgFormats[i].format, &formatProperties2);
		if (!(formatProperties3.optimalTilingFeatures & VK_FORMAT_FEATURE_2_OPTICAL_FLOW_IMAGE_BIT_NV))
		{
			g_logger->warn("Optical flow: Image format optimal tiling unsupported!");
			return false;
		}

		VkPhysicalDeviceImageFormatInfo2 imageFormatInfo2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2, &ofFormatInfo };
		imageFormatInfo2.format = imgFormats[i].format;
		imageFormatInfo2.type = VK_IMAGE_TYPE_2D;
		imageFormatInfo2.tiling = VK_IMAGE_TILING_OPTIMAL;
		imageFormatInfo2.usage = VK_IMAGE_USAGE_STORAGE_BIT;

		VkImageFormatProperties2 imageFormatProperties2 = { VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2 };
		if (vkGetPhysicalDeviceImageFormatProperties2(physDevice, &imageFormatInfo2, &imageFormatProperties2) != VK_SUCCESS)
		{
			g_logger->warn("Optical flow: Image format creation parameters unsupported!");
			return false;
		}

		bFoundSupportedFormat = true;
		break;
	}

	if (!bFoundSupportedFormat)
	{
		g_logger->warn("Optical flow: No supported input image format found!");
		return false;
	}

	bFoundSupportedFormat = false;

	ofFormatInfo.usage = VK_OPTICAL_FLOW_USAGE_OUTPUT_BIT_NV;
	count = 0;
	vkGetPhysicalDeviceOpticalFlowImageFormatsNV(physDevice, &ofFormatInfo, &count, NULL);
	imgFormats.resize(count);

	for (uint32_t i = 0; i < count; i++)
	{
		imgFormats[i].sType = VK_STRUCTURE_TYPE_OPTICAL_FLOW_IMAGE_FORMAT_PROPERTIES_NV;
	}
	vkGetPhysicalDeviceOpticalFlowImageFormatsNV(physDevice, &ofFormatInfo, &count, imgFormats.data());

	for (uint32_t i = 0; i < count; i++)
	{
		if (imgFormats[i].format == VK_FORMAT_R16G16_SFIXED5_NV)
		{
			bFoundSupportedFormat = true;
			break;
		}
	}

	if (!bFoundSupportedFormat)
	{
		g_logger->warn("Optical flow: No supported output image format found!");
		return false;
	}

	bFoundSupportedFormat = false;


	ofFormatInfo.usage = VK_OPTICAL_FLOW_USAGE_COST_BIT_NV;
	count = 0;
	vkGetPhysicalDeviceOpticalFlowImageFormatsNV(physDevice, &ofFormatInfo, &count, NULL);
	imgFormats.resize(count);

	for (uint32_t i = 0; i < count; i++)
	{
		imgFormats[i].sType = VK_STRUCTURE_TYPE_OPTICAL_FLOW_IMAGE_FORMAT_PROPERTIES_NV;
	}
	vkGetPhysicalDeviceOpticalFlowImageFormatsNV(physDevice, &ofFormatInfo, &count, imgFormats.data());

	for (uint32_t i = 0; i < count; i++)
	{
		if (imgFormats[i].format == VK_FORMAT_R8_UINT)
		{
			bFoundSupportedFormat = true;
			break;
		}
	}

	if (!bFoundSupportedFormat)
	{
		g_logger->warn("Optical flow: No supported cost image format found!");
		return false;
	}

    return true;
}

bool AsyncOpticalFlow::InitOpticalFlow(VkDevice device, uint32_t queueFamilyIndex)
{
	if (device == VK_NULL_HANDLE)
	{
		return false;
	}

	m_device = device;
	m_queueFamilyIndex = queueFamilyIndex;

	vkGetDeviceQueue(m_device, m_queueFamilyIndex, 0, &m_queue);

	VkCommandPoolCreateInfo poolCreateInfo{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
	poolCreateInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
	poolCreateInfo.queueFamilyIndex = m_queueFamilyIndex;

	if (vkCreateCommandPool(m_device, &poolCreateInfo, nullptr, &m_commandPool) != VK_SUCCESS)
	{
		g_logger->error("Optical flow: vkCreateCommandPool failure!");
		return false;
	}

	VkCommandBufferAllocateInfo allocInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
	allocInfo.commandPool = m_commandPool;
	allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	allocInfo.commandBufferCount = 1;

	if (vkAllocateCommandBuffers(m_device, &allocInfo, &m_commandBuffer) != VK_SUCCESS)
	{
		g_logger->error("Optical flow: vkAllocateCommandBuffers failure!");
		return false;
	}

	return true;
}

void AsyncOpticalFlow::DeinitInitOpticalFlow()
{
	if (m_device == VK_NULL_HANDLE)
	{
		return;
	}

	DeinitStereoSession();
	DeinitTemporalSession();

	if (m_commandBuffer != VK_NULL_HANDLE)
	{
		vkFreeCommandBuffers(m_device, m_commandPool, 1, &m_commandBuffer);
	}

	if (m_commandPool != VK_NULL_HANDLE)
	{
		vkDestroyCommandPool(m_device, m_commandPool, nullptr);
	}

	m_commandPool = VK_NULL_HANDLE;
	m_commandBuffer = VK_NULL_HANDLE;
	m_device = VK_NULL_HANDLE;
}



bool AsyncOpticalFlow::BeginCommandBuffer(std::vector<VkImageMemoryBarrier2>& inBarriers)
{
	VkCommandBufferBeginInfo beginInfo{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
	beginInfo.flags = 0;
	vkBeginCommandBuffer(m_commandBuffer, &beginInfo);

	TransitionImageMemoryBarriers(m_commandBuffer, inBarriers);


	return true;
}

void AsyncOpticalFlow::SubmitCommandBuffer(VkSemaphore timeline, uint64_t timelineWaitValue, std::vector<VkImageMemoryBarrier2>& outBarriers)
{

	TransitionImageMemoryBarriers(m_commandBuffer, outBarriers);

	vkEndCommandBuffer(m_commandBuffer);

	VkSemaphoreSubmitInfo semaphoreWaitInfo = { VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO };
	semaphoreWaitInfo.semaphore = timeline;
	semaphoreWaitInfo.value = timelineWaitValue;
	semaphoreWaitInfo.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;

	VkSemaphoreSubmitInfo semaphoreSignalInfo = { VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO };
	semaphoreSignalInfo.semaphore = timeline;
	semaphoreSignalInfo.value = timelineWaitValue + 1;
	semaphoreSignalInfo.stageMask = VK_PIPELINE_STAGE_2_OPTICAL_FLOW_BIT_NV;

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
}





bool AsyncOpticalFlow::InitStereoSession(VkExtent2D textureSize)
{
	if (m_device == VK_NULL_HANDLE)
	{
		return false;
	}

	DeinitStereoSession();


	VkOpticalFlowSessionCreateInfoNV sessionCreateInfo = { VK_STRUCTURE_TYPE_OPTICAL_FLOW_SESSION_CREATE_INFO_NV };
	sessionCreateInfo.width = textureSize.width;
	sessionCreateInfo.height = textureSize.height;
	sessionCreateInfo.imageFormat = VK_FORMAT_B8G8R8A8_UNORM;
	sessionCreateInfo.flowVectorFormat = VK_FORMAT_R16G16_SFIXED5_NV;
	sessionCreateInfo.costFormat = VK_FORMAT_R8_UINT;
	sessionCreateInfo.outputGridSize = VK_OPTICAL_FLOW_GRID_SIZE_1X1_BIT_NV;
	sessionCreateInfo.performanceLevel = VK_OPTICAL_FLOW_PERFORMANCE_LEVEL_SLOW_NV;
	sessionCreateInfo.flags = VK_OPTICAL_FLOW_SESSION_CREATE_ENABLE_COST_BIT_NV | VK_OPTICAL_FLOW_SESSION_CREATE_BOTH_DIRECTIONS_BIT_NV;

	VkResult result = vkCreateOpticalFlowSessionNV(m_device, &sessionCreateInfo, nullptr, &m_stereoSession);

	if (result != VK_SUCCESS)
	{
		g_logger->error("Optical flow: Failed to create session: {}", (int32_t)result);
		return false;
	}

	return true;
}

void AsyncOpticalFlow::DeinitStereoSession()
{
	if (m_device == VK_NULL_HANDLE)
	{
		return;
	}

	if (m_stereoSession != VK_NULL_HANDLE)
	{
		vkDestroyOpticalFlowSessionNV(m_device, m_stereoSession, nullptr);
	}


	m_stereoSession = VK_NULL_HANDLE;
}

bool AsyncOpticalFlow::ComputeStereoOpticalFlow(VulkanStereoTexture& input, VulkanStereoTexture& output, VulkanStereoTexture& cost)
{
	if (m_stereoSession == VK_NULL_HANDLE)
	{
		return false;
	}

	VkResult result = vkBindOpticalFlowSessionImageNV(m_device, m_stereoSession, VK_OPTICAL_FLOW_SESSION_BINDING_POINT_REFERENCE_NV, input.RightView, VK_IMAGE_LAYOUT_GENERAL);

	if (result != VK_SUCCESS)
	{
		g_logger->error("Optical flow: Failed to bind right input texture: {}", (int32_t)result);
		return false;
	}

	result = vkBindOpticalFlowSessionImageNV(m_device, m_stereoSession, VK_OPTICAL_FLOW_SESSION_BINDING_POINT_INPUT_NV, input.LeftView, VK_IMAGE_LAYOUT_GENERAL);

	if (result != VK_SUCCESS)
	{
		g_logger->error("Optical flow: Failed to bind left input texture: {}", (int32_t)result);
		return false;
	}

	result = vkBindOpticalFlowSessionImageNV(m_device, m_stereoSession, VK_OPTICAL_FLOW_SESSION_BINDING_POINT_FLOW_VECTOR_NV, output.LeftView, VK_IMAGE_LAYOUT_GENERAL);

	if (result != VK_SUCCESS)
	{
		g_logger->error("Optical flow: Failed to bind left output texture: {}", (int32_t)result);
		return false;
	}

	result = vkBindOpticalFlowSessionImageNV(m_device, m_stereoSession, VK_OPTICAL_FLOW_SESSION_BINDING_POINT_BACKWARD_FLOW_VECTOR_NV, output.RightView, VK_IMAGE_LAYOUT_GENERAL);

	if (result != VK_SUCCESS)
	{
		g_logger->error("Optical flow: Failed to bind right output texture: {}", (int32_t)result);
		return false;
	}

	result = vkBindOpticalFlowSessionImageNV(m_device, m_stereoSession, VK_OPTICAL_FLOW_SESSION_BINDING_POINT_COST_NV, cost.LeftView, VK_IMAGE_LAYOUT_GENERAL);

	if (result != VK_SUCCESS)
	{
		g_logger->error("Optical flow: Failed to bind left cost texture: {}", (int32_t)result);
		return false;
	}

	result = vkBindOpticalFlowSessionImageNV(m_device, m_stereoSession, VK_OPTICAL_FLOW_SESSION_BINDING_POINT_BACKWARD_COST_NV, cost.RightView, VK_IMAGE_LAYOUT_GENERAL);

	if (result != VK_SUCCESS)
	{
		g_logger->error("Optical flow: Failed to bind right cost texture: {}", (int32_t)result);
		return false;
	}


	VkOpticalFlowExecuteInfoNV execInfo = { VK_STRUCTURE_TYPE_OPTICAL_FLOW_EXECUTE_INFO_NV };
	execInfo.flags = VK_OPTICAL_FLOW_EXECUTE_DISABLE_TEMPORAL_HINTS_BIT_NV;

	AddVulkanDebugMarker(m_commandBuffer, "Stereo optical flow");
	vkCmdOpticalFlowExecuteNV(m_commandBuffer, m_stereoSession, &execInfo);

	return true;
}





bool AsyncOpticalFlow::InitTemporalSession(VkExtent2D textureSize)
{
	if (m_device == VK_NULL_HANDLE)
	{
		return false;
	}

	DeinitTemporalSession();

	VkOpticalFlowSessionCreateInfoNV sessionCreateInfo = { VK_STRUCTURE_TYPE_OPTICAL_FLOW_SESSION_CREATE_INFO_NV };
	sessionCreateInfo.width = textureSize.width;
	sessionCreateInfo.height = textureSize.height;
	sessionCreateInfo.imageFormat = VK_FORMAT_B8G8R8A8_UNORM;
	sessionCreateInfo.flowVectorFormat = VK_FORMAT_R16G16_SFIXED5_NV;
	sessionCreateInfo.costFormat = VK_FORMAT_R8_UINT;
	sessionCreateInfo.outputGridSize = VK_OPTICAL_FLOW_GRID_SIZE_1X1_BIT_NV;
	sessionCreateInfo.performanceLevel = VK_OPTICAL_FLOW_PERFORMANCE_LEVEL_SLOW_NV;
	sessionCreateInfo.flags = VK_OPTICAL_FLOW_SESSION_CREATE_ENABLE_COST_BIT_NV | VK_OPTICAL_FLOW_SESSION_CREATE_BOTH_DIRECTIONS_BIT_NV;
	
	VkResult result = vkCreateOpticalFlowSessionNV(m_device, &sessionCreateInfo, nullptr, &m_temporalSessionLeft);

	if (result != VK_SUCCESS)
	{
		g_logger->error("Optical flow: Failed to create session: {}", (int32_t)result);
		return false;
	}

	result = vkCreateOpticalFlowSessionNV(m_device, &sessionCreateInfo, nullptr, &m_temporalSessionRight);

	if (result != VK_SUCCESS)
	{
		g_logger->error("Optical flow: Failed to create session: {}", (int32_t)result);
		return false;
	}

	return true;
}

void AsyncOpticalFlow::DeinitTemporalSession()
{
	if (m_device == VK_NULL_HANDLE)
	{
		return;
	}

	if (m_temporalSessionLeft != VK_NULL_HANDLE)
	{
		vkDestroyOpticalFlowSessionNV(m_device, m_temporalSessionLeft, nullptr);
	}

	if (m_temporalSessionRight != VK_NULL_HANDLE)
	{
		vkDestroyOpticalFlowSessionNV(m_device, m_temporalSessionRight, nullptr);
	}

	m_temporalSessionLeft = VK_NULL_HANDLE;
	m_temporalSessionRight = VK_NULL_HANDLE;
}

bool AsyncOpticalFlow::ComputeTemporalOpticalFlow(VulkanStereoTexture& currentInput, VulkanStereoTexture& prevInput, VulkanStereoTexture& output, VulkanStereoTexture& reverseOutput, VulkanStereoTexture& cost, VulkanStereoTexture& reverseCost, bool bTemporalDiscontinuity)
{
	if (m_temporalSessionRight == VK_NULL_HANDLE)
	{
		return false;
	}

	VkResult result = vkBindOpticalFlowSessionImageNV(m_device, m_temporalSessionLeft, VK_OPTICAL_FLOW_SESSION_BINDING_POINT_REFERENCE_NV, currentInput.LeftView, VK_IMAGE_LAYOUT_GENERAL);

	if (result != VK_SUCCESS)
	{
		g_logger->error("Optical flow: Failed to bind input texture: {}", (int32_t)result);
		return false;
	}

	result = vkBindOpticalFlowSessionImageNV(m_device, m_temporalSessionLeft, VK_OPTICAL_FLOW_SESSION_BINDING_POINT_INPUT_NV, prevInput.LeftView, VK_IMAGE_LAYOUT_GENERAL);

	if (result != VK_SUCCESS)
	{
		g_logger->error("Optical flow: Failed to bind previous input texture: {}", (int32_t)result);
		return false;
	}

	result = vkBindOpticalFlowSessionImageNV(m_device, m_temporalSessionLeft, VK_OPTICAL_FLOW_SESSION_BINDING_POINT_FLOW_VECTOR_NV, output.LeftView, VK_IMAGE_LAYOUT_GENERAL);

	if (result != VK_SUCCESS)
	{
		g_logger->error("Optical flow: Failed to bind output texture: {}", (int32_t)result);
		return false;
	}

	result = vkBindOpticalFlowSessionImageNV(m_device, m_temporalSessionLeft, VK_OPTICAL_FLOW_SESSION_BINDING_POINT_BACKWARD_FLOW_VECTOR_NV, reverseOutput.LeftView, VK_IMAGE_LAYOUT_GENERAL);

	if (result != VK_SUCCESS)
	{
		g_logger->error("Optical flow: Failed to bind output texture: {}", (int32_t)result);
		return false;
	}

	result = vkBindOpticalFlowSessionImageNV(m_device, m_temporalSessionLeft, VK_OPTICAL_FLOW_SESSION_BINDING_POINT_COST_NV, cost.LeftView, VK_IMAGE_LAYOUT_GENERAL);

	if (result != VK_SUCCESS)
	{
		g_logger->error("Optical flow: Failed to bind cost texture: {}", (int32_t)result);
		return false;
	}

	result = vkBindOpticalFlowSessionImageNV(m_device, m_temporalSessionLeft, VK_OPTICAL_FLOW_SESSION_BINDING_POINT_BACKWARD_COST_NV, reverseCost.LeftView, VK_IMAGE_LAYOUT_GENERAL);

	if (result != VK_SUCCESS)
	{
		g_logger->error("Optical flow: Failed to bind cost texture: {}", (int32_t)result);
		return false;
	}

	result = vkBindOpticalFlowSessionImageNV(m_device, m_temporalSessionRight, VK_OPTICAL_FLOW_SESSION_BINDING_POINT_REFERENCE_NV, currentInput.RightView, VK_IMAGE_LAYOUT_GENERAL);

	if (result != VK_SUCCESS)
	{
		g_logger->error("Optical flow: Failed to bind input texture: {}", (int32_t)result);
		return false;
	}

	result = vkBindOpticalFlowSessionImageNV(m_device, m_temporalSessionRight, VK_OPTICAL_FLOW_SESSION_BINDING_POINT_INPUT_NV, prevInput.RightView, VK_IMAGE_LAYOUT_GENERAL);

	if (result != VK_SUCCESS)
	{
		g_logger->error("Optical flow: Failed to bind previous input texture: {}", (int32_t)result);
		return false;
	}

	result = vkBindOpticalFlowSessionImageNV(m_device, m_temporalSessionRight, VK_OPTICAL_FLOW_SESSION_BINDING_POINT_FLOW_VECTOR_NV, output.RightView, VK_IMAGE_LAYOUT_GENERAL);

	if (result != VK_SUCCESS)
	{
		g_logger->error("Optical flow: Failed to bind output texture: {}", (int32_t)result);
		return false;
	}

	result = vkBindOpticalFlowSessionImageNV(m_device, m_temporalSessionRight, VK_OPTICAL_FLOW_SESSION_BINDING_POINT_BACKWARD_FLOW_VECTOR_NV, reverseOutput.RightView, VK_IMAGE_LAYOUT_GENERAL);

	if (result != VK_SUCCESS)
	{
		g_logger->error("Optical flow: Failed to bind output texture: {}", (int32_t)result);
		return false;
	}

	result = vkBindOpticalFlowSessionImageNV(m_device, m_temporalSessionRight, VK_OPTICAL_FLOW_SESSION_BINDING_POINT_COST_NV, cost.RightView, VK_IMAGE_LAYOUT_GENERAL);

	if (result != VK_SUCCESS)
	{
		g_logger->error("Optical flow: Failed to bind cost texture: {}", (int32_t)result);
		return false;
	}

	result = vkBindOpticalFlowSessionImageNV(m_device, m_temporalSessionRight, VK_OPTICAL_FLOW_SESSION_BINDING_POINT_BACKWARD_COST_NV, reverseCost.RightView, VK_IMAGE_LAYOUT_GENERAL);

	if (result != VK_SUCCESS)
	{
		g_logger->error("Optical flow: Failed to bind cost texture: {}", (int32_t)result);
		return false;
	}


	VkOpticalFlowExecuteInfoNV execInfo = { VK_STRUCTURE_TYPE_OPTICAL_FLOW_EXECUTE_INFO_NV };
	execInfo.flags = bTemporalDiscontinuity ? VK_OPTICAL_FLOW_EXECUTE_DISABLE_TEMPORAL_HINTS_BIT_NV : 0;

	AddVulkanDebugMarker(m_commandBuffer, "Temporal optical flow");
	vkCmdOpticalFlowExecuteNV(m_commandBuffer, m_temporalSessionLeft, &execInfo);
	vkCmdOpticalFlowExecuteNV(m_commandBuffer, m_temporalSessionRight, &execInfo);


	return true;
}



