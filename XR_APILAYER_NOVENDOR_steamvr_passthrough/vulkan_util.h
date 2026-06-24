
#pragma once


inline VkShaderModule CreateShaderModule(VkDevice device, const uint32_t* bytecode, size_t codeSize)
{
	VkShaderModuleCreateInfo createInfo{ VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
	createInfo.codeSize = codeSize;
	createInfo.pCode = bytecode;

	VkShaderModule module;

	if (vkCreateShaderModule(device, &createInfo, nullptr, &module) != VK_SUCCESS)
	{
		g_logger->error("vkCreateShaderModule failure!");
		return nullptr;
	}

	return module;
}

inline void AddImageMemoryBarrierCompute(std::vector<VkImageMemoryBarrier2>& barriers, VulkanTexture& texture, VkImageLayout newLayout, ETextureAccessFlags dstAccessFlags, int numLayers = 1)
{
	bool bSrcRead = (texture.AccessFlags | TextureAccess_Read) != 0;
	bool bSrcWrite = (texture.AccessFlags | TextureAccess_Write) != 0;

	bool bDstRead = (dstAccessFlags | TextureAccess_Read) != 0;
	bool bDstWrite = (dstAccessFlags | TextureAccess_Write) != 0;
	bool bDstExternal = (dstAccessFlags | TextureAccess_External) != 0;

	VkImageLayout oldLayout = texture.Layout;

	VkImageMemoryBarrier2 barrier = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
	barrier.oldLayout = oldLayout;
	barrier.newLayout = newLayout;
	barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.image = texture.Image;
	barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	barrier.subresourceRange.baseMipLevel = 0;
	barrier.subresourceRange.levelCount = 1;
	barrier.subresourceRange.baseArrayLayer = 0;
	barrier.subresourceRange.layerCount = numLayers;

	if (oldLayout == VK_IMAGE_LAYOUT_UNDEFINED && newLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL)
	{
		barrier.srcAccessMask = 0;
		barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
		barrier.srcStageMask = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
		barrier.dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
	}
	else if (oldLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL && newLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
	{
		barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
		barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
		barrier.srcStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
		barrier.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
	}
	else if (oldLayout == VK_IMAGE_LAYOUT_UNDEFINED && newLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
	{
		barrier.srcAccessMask = 0;
		barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
		barrier.srcStageMask = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
		barrier.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
	}
	else if (oldLayout == VK_IMAGE_LAYOUT_UNDEFINED && newLayout == VK_IMAGE_LAYOUT_GENERAL)
	{
		barrier.srcAccessMask = 0;
		barrier.dstAccessMask = (bDstRead ? VK_ACCESS_SHADER_READ_BIT : 0) | (bDstWrite ? VK_ACCESS_SHADER_WRITE_BIT : 0);
		barrier.srcStageMask = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
		barrier.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
	}
	else if (oldLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL && newLayout == VK_IMAGE_LAYOUT_GENERAL)
	{
		barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
		barrier.dstAccessMask = (bDstRead ? VK_ACCESS_SHADER_READ_BIT : 0) | (bDstWrite ? VK_ACCESS_SHADER_WRITE_BIT : 0);
		barrier.srcStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
		barrier.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
	}
	else if (oldLayout == VK_IMAGE_LAYOUT_GENERAL && newLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL)
	{
		barrier.srcAccessMask = (bSrcRead ? VK_ACCESS_SHADER_READ_BIT : 0) | (bSrcWrite ? VK_ACCESS_SHADER_WRITE_BIT : 0);
		barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
		barrier.srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
		barrier.dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
	}
	else if (oldLayout == VK_IMAGE_LAYOUT_GENERAL && newLayout == VK_IMAGE_LAYOUT_GENERAL)
	{
		barrier.srcAccessMask = (bSrcRead ? VK_ACCESS_SHADER_READ_BIT : 0) | (bSrcWrite ? VK_ACCESS_SHADER_WRITE_BIT : 0);
		barrier.dstAccessMask = (bDstRead ? VK_ACCESS_SHADER_READ_BIT : 0) | (bDstWrite ? VK_ACCESS_SHADER_WRITE_BIT : 0);
		barrier.srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
		barrier.dstStageMask = bDstExternal ? VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT : VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
	}
	else if (oldLayout == VK_IMAGE_LAYOUT_GENERAL && newLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
	{
		barrier.srcAccessMask = (bSrcRead ? VK_ACCESS_SHADER_READ_BIT : 0) | (bSrcWrite ? VK_ACCESS_SHADER_WRITE_BIT : 0);
		barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
		barrier.srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
		barrier.dstStageMask = bDstExternal ? VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT : VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
	}
	else if (oldLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL && newLayout == VK_IMAGE_LAYOUT_GENERAL)
	{
		barrier.srcAccessMask = 0;
		barrier.dstAccessMask = (bDstRead ? VK_ACCESS_SHADER_READ_BIT : 0) | (bDstWrite ? VK_ACCESS_SHADER_WRITE_BIT : 0);
		barrier.srcStageMask = VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT;
		barrier.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
	}
	else
	{
		g_logger->error("Unknown layout transition!");
	}

	barriers.push_back(barrier);

	texture.Layout = newLayout;
	texture.AccessFlags = dstAccessFlags;
}

inline void AddBarrierQueueFamilyTransfer_ComputeToOpticalFlow(std::vector<VkImageMemoryBarrier2>& computeBarriers, std::vector<VkImageMemoryBarrier2>& ofBarriers, uint32_t ofQueuefamily, ETextureAccessFlags dstAccessFlags, VulkanStereoTexture& texture)
{
	bool bSrcRead = (texture.AccessFlags | TextureAccess_Read) != 0;
	bool bSrcWrite = (texture.AccessFlags | TextureAccess_Write) != 0;

	bool bDstRead = (dstAccessFlags | TextureAccess_Read) != 0;
	bool bDstWrite = (dstAccessFlags | TextureAccess_Write) != 0;

	VkImageMemoryBarrier2 barrier = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
	barrier.oldLayout = texture.Layout;
	barrier.newLayout = texture.Layout;
	
	barrier.image = texture.Image;
	barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	barrier.subresourceRange.baseMipLevel = 0;
	barrier.subresourceRange.levelCount = 1;
	barrier.subresourceRange.baseArrayLayer = 0;
	barrier.subresourceRange.layerCount = 2;
	
	barrier.srcQueueFamilyIndex = texture.CurrentQueueFamily;
	barrier.dstQueueFamilyIndex = ofQueuefamily;

	barrier.srcAccessMask = (bSrcRead ? VK_ACCESS_SHADER_READ_BIT : 0) | (bSrcWrite ? VK_ACCESS_SHADER_WRITE_BIT : 0);
	barrier.dstAccessMask = (bDstRead ? VK_ACCESS_2_OPTICAL_FLOW_READ_BIT_NV : 0) | (bDstWrite ? VK_ACCESS_2_OPTICAL_FLOW_WRITE_BIT_NV : 0);

	barrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
	barrier.dstStageMask = VK_PIPELINE_STAGE_2_OPTICAL_FLOW_BIT_NV;

	computeBarriers.push_back(barrier);
	ofBarriers.push_back(barrier);

	texture.AccessFlags = dstAccessFlags;
	texture.CurrentQueueFamily = ofQueuefamily;
}

inline void AddBarrierQueueFamilyTransfer_OpticalFlowToCompute(std::vector<VkImageMemoryBarrier2>& computeBarriers, std::vector<VkImageMemoryBarrier2>& ofBarriers, uint32_t computeQueuefamily,  ETextureAccessFlags dstAccessFlags, VulkanStereoTexture& texture)
{
	bool bSrcRead = (texture.AccessFlags | TextureAccess_Read) != 0;
	bool bSrcWrite = (texture.AccessFlags | TextureAccess_Write) != 0;

	bool bDstRead = (dstAccessFlags | TextureAccess_Read) != 0;
	bool bDstWrite = (dstAccessFlags | TextureAccess_Write) != 0;

	VkImageMemoryBarrier2 barrier = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
	barrier.oldLayout = texture.Layout;
	barrier.newLayout = texture.Layout;

	barrier.image = texture.Image;
	barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	barrier.subresourceRange.baseMipLevel = 0;
	barrier.subresourceRange.levelCount = 1;
	barrier.subresourceRange.baseArrayLayer = 0;
	barrier.subresourceRange.layerCount = 2;

	barrier.srcQueueFamilyIndex = texture.CurrentQueueFamily;
	barrier.dstQueueFamilyIndex = computeQueuefamily;

	barrier.srcAccessMask = (bSrcRead ? VK_ACCESS_2_OPTICAL_FLOW_READ_BIT_NV : 0) | (bSrcWrite ? VK_ACCESS_2_OPTICAL_FLOW_WRITE_BIT_NV : 0);
	barrier.dstAccessMask = (bDstRead ? VK_ACCESS_SHADER_READ_BIT : 0) | (bDstWrite ? VK_ACCESS_SHADER_WRITE_BIT : 0);

	barrier.srcStageMask = VK_PIPELINE_STAGE_2_OPTICAL_FLOW_BIT_NV;
	barrier.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;

	computeBarriers.push_back(barrier);
	ofBarriers.push_back(barrier);

	texture.AccessFlags = dstAccessFlags;
	texture.CurrentQueueFamily = computeQueuefamily;
}

inline void AddBarrierQueueFamilyTransfer_ComputeToExternal(std::vector<VkImageMemoryBarrier2>& computeBarriers, ETextureAccessFlags dstAccessFlags, VulkanTexture& texture)
{
	bool bSrcRead = (texture.AccessFlags | TextureAccess_Read) != 0;
	bool bSrcWrite = (texture.AccessFlags | TextureAccess_Write) != 0;

	bool bDstRead = (dstAccessFlags | TextureAccess_Read) != 0;
	bool bDstWrite = (dstAccessFlags | TextureAccess_Write) != 0;

	VkImageMemoryBarrier2 barrier = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
	barrier.oldLayout = texture.Layout;
	barrier.newLayout = texture.Layout;

	barrier.image = texture.Image;
	barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	barrier.subresourceRange.baseMipLevel = 0;
	barrier.subresourceRange.levelCount = 1;
	barrier.subresourceRange.baseArrayLayer = 0;
	barrier.subresourceRange.layerCount = 1;

	barrier.srcQueueFamilyIndex = texture.CurrentQueueFamily;
	barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_EXTERNAL;

	barrier.srcAccessMask = 0;
	barrier.dstAccessMask = 0;

	barrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
	barrier.dstStageMask = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;

	computeBarriers.push_back(barrier);

	texture.AccessFlags = dstAccessFlags;
	texture.CurrentQueueFamily = VK_QUEUE_FAMILY_EXTERNAL;
}

inline void AddBarrierQueueFamilyTransfer_ExternalToCompute(std::vector<VkImageMemoryBarrier2>& computeBarriers, uint32_t computeQueuefamily, ETextureAccessFlags dstAccessFlags, VulkanTexture& texture)
{
	bool bSrcRead = (texture.AccessFlags | TextureAccess_Read) != 0;
	bool bSrcWrite = (texture.AccessFlags | TextureAccess_Write) != 0;

	bool bDstRead = (dstAccessFlags | TextureAccess_Read) != 0;
	bool bDstWrite = (dstAccessFlags | TextureAccess_Write) != 0;

	VkImageMemoryBarrier2 barrier = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2 };
	barrier.oldLayout = texture.Layout;
	barrier.newLayout = texture.Layout;

	barrier.image = texture.Image;
	barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	barrier.subresourceRange.baseMipLevel = 0;
	barrier.subresourceRange.levelCount = 1;
	barrier.subresourceRange.baseArrayLayer = 0;
	barrier.subresourceRange.layerCount = 1;

	barrier.srcQueueFamilyIndex = texture.CurrentQueueFamily;
	barrier.dstQueueFamilyIndex = computeQueuefamily;

	barrier.srcAccessMask = 0;
	barrier.dstAccessMask = 0;

	barrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
	barrier.dstStageMask = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;

	computeBarriers.push_back(barrier);

	texture.AccessFlags = dstAccessFlags;
	texture.CurrentQueueFamily = computeQueuefamily;
}

inline void TransitionImageMemoryBarriers(VkCommandBuffer commandBuffer, std::vector<VkImageMemoryBarrier2>& barriers)
{
	if (barriers.size() > 0)
	{
		VkDependencyInfo depInfo = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
		depInfo.imageMemoryBarrierCount = (uint32_t)barriers.size();
		depInfo.pImageMemoryBarriers = barriers.data();

		vkCmdPipelineBarrier2(commandBuffer, &depInfo);
	}
}

inline void TransitionSingleImageMemoryBarrierCompute(VkCommandBuffer commandBuffer, VulkanTexture& texture, VkImageLayout newLayout, ETextureAccessFlags dstAccessFlags, int numLayers = 1)
{
	std::vector<VkImageMemoryBarrier2> barriers;

	AddImageMemoryBarrierCompute(barriers, texture, newLayout, dstAccessFlags, numLayers);

	VkDependencyInfo depInfo = { VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
	depInfo.imageMemoryBarrierCount = 1;
	depInfo.pImageMemoryBarriers = barriers.data();

	vkCmdPipelineBarrier2(commandBuffer, &depInfo);
}

inline VkDescriptorImageInfo* GetVulkanTextureDescriptorInfo(VulkanTexture& texture, VkSampler sampler = VK_NULL_HANDLE)
{
	texture.DescriptorInfo.imageLayout = (texture.Layout == VK_IMAGE_LAYOUT_UNDEFINED) ? VK_IMAGE_LAYOUT_GENERAL : texture.Layout;
	texture.DescriptorInfo.imageView = texture.View;
	texture.DescriptorInfo.sampler = sampler;

	return &texture.DescriptorInfo;
}

inline VkDescriptorImageInfo* GetVulkanStereoTextureDescriptorInfo(VulkanStereoTexture& texture, VkSampler sampler = VK_NULL_HANDLE)
{
	texture.StereoDescriptorInfo[0].imageLayout = (texture.Layout == VK_IMAGE_LAYOUT_UNDEFINED) ? VK_IMAGE_LAYOUT_GENERAL : texture.Layout;
	texture.StereoDescriptorInfo[0].imageView = texture.LeftView;
	texture.StereoDescriptorInfo[0].sampler = sampler;


	texture.StereoDescriptorInfo[1].imageLayout = (texture.Layout == VK_IMAGE_LAYOUT_UNDEFINED) ? VK_IMAGE_LAYOUT_GENERAL : texture.Layout;
	texture.StereoDescriptorInfo[1].imageView = texture.RightView;
	texture.StereoDescriptorInfo[1].sampler = sampler;

	return texture.StereoDescriptorInfo;
}

inline void CopyTextureToGPU(VkCommandBuffer commandBuffer, VulkanTexture& texture, VkImageLayout newLayout, ETextureAccessFlags dstAccessFlags)
{
	TransitionSingleImageMemoryBarrierCompute(commandBuffer, texture, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, TextureAccess_Write);

	VkBufferImageCopy region{};
	region.bufferOffset = 0;
	region.bufferRowLength = 0;
	region.bufferImageHeight = 0;
	region.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
	region.imageOffset = { 0, 0, 0 };
	region.imageExtent = { texture.Extent.width, texture.Extent.height, 1 };

	vkCmdCopyBufferToImage(commandBuffer, texture.StagingBuffer, texture.Image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

	TransitionSingleImageMemoryBarrierCompute(commandBuffer, texture, newLayout, dstAccessFlags);
}

inline void CopyHostImageToGPU(VkDevice device, VulkanTexture& texture, void* buffer)
{
	VkMemoryToImageCopy region{ VK_STRUCTURE_TYPE_MEMORY_TO_IMAGE_COPY };
	region.pHostPointer = buffer;
	region.memoryRowLength = 0;
	region.memoryImageHeight = 0;
	region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	region.imageSubresource.baseArrayLayer = 0;
	region.imageSubresource.layerCount = 1;
	region.imageSubresource.mipLevel = 0;
	region.imageOffset = { 0, 0, 0 };
	region.imageExtent = { texture.Extent.width, texture.Extent.height, 1 };

	VkCopyMemoryToImageInfo copyInfo{ VK_STRUCTURE_TYPE_COPY_MEMORY_TO_IMAGE_INFO };
	copyInfo.flags = 0;
	copyInfo.dstImage = texture.Image;
	copyInfo.dstImageLayout = VK_IMAGE_LAYOUT_GENERAL;
	copyInfo.regionCount = 1;
	copyInfo.pRegions = &region;

	VkResult res = vkCopyMemoryToImageEXT(device, &copyInfo);
	if (res != VK_SUCCESS)
	{
		g_logger->error("vkCopyMemoryToImage failure: {}", (int32_t)res);
	}
}




inline void SetVulkanDebugName(const VkDevice device, const void* object, const VkObjectType type, const char* name)
{
	if (!vkSetDebugUtilsObjectNameEXT)
	{
		return;
	}
	VkDebugUtilsObjectNameInfoEXT nameInfo{ VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT };
	nameInfo.objectType = type;
	nameInfo.objectHandle = reinterpret_cast<uint64_t>(object);
	nameInfo.pObjectName = name;

	vkSetDebugUtilsObjectNameEXT(device, &nameInfo);
}

inline void BeginVulkanDebugRegion(const VkCommandBuffer commandBuffer, const char* labelName, const float r = 0.0f, const float g = 0.0f, const float b = 0.0f, const float a = 0.0f)
{
	if (!vkCmdBeginDebugUtilsLabelEXT)
	{
		return;
	}
	VkDebugUtilsLabelEXT label = { VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT };
	label.pLabelName = labelName;
	label.color[0] = r;
	label.color[1] = g;
	label.color[2] = b;
	label.color[3] = a;
	vkCmdBeginDebugUtilsLabelEXT(commandBuffer, &label);
}

inline void EndVulkanDebugRegion(const VkCommandBuffer commandBuffer)
{
	if (!vkCmdEndDebugUtilsLabelEXT)
	{
		return;
	}
	vkCmdEndDebugUtilsLabelEXT(commandBuffer);
}

inline void AddVulkanDebugMarker(const VkCommandBuffer commandBuffer, const char* labelName, const float r = 0.0f, const float g = 0.0f, const float b = 0.0f, const float a = 0.0f)
{
	if (!vkCmdInsertDebugUtilsLabelEXT)
	{
		return;
	}
	VkDebugUtilsLabelEXT label{ VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT };
	label.pLabelName = labelName;
	label.color[0] = r;
	label.color[1] = g;
	label.color[2] = b;
	label.color[3] = a;
	vkCmdInsertDebugUtilsLabelEXT(commandBuffer, &label);
}

