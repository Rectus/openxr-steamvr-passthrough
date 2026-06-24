#pragma once

#include "layer_structs.h"
#include "config_manager.h"

class AsyncOpticalFlow
{
public:
	AsyncOpticalFlow() {}
	~AsyncOpticalFlow();

	bool CheckOpticalFlowSupport(VkPhysicalDevice physDevice);

	bool IsInitalized() const { return m_device != VK_NULL_HANDLE; }
	bool InitOpticalFlow(VkDevice device, uint32_t queueFamilyIndex);
	void DeinitInitOpticalFlow();

	bool BeginCommandBuffer(std::vector<VkImageMemoryBarrier2>& inBarriers);
	void SubmitCommandBuffer(VkSemaphore timeline, uint64_t timelineWaitValue, std::vector<VkImageMemoryBarrier2>& inBarriers);

	bool InitStereoSession(VkExtent2D textureSize);
	void DeinitStereoSession();
	bool ComputeStereoOpticalFlow(VulkanStereoTexture& input, VulkanStereoTexture& output, VulkanStereoTexture& cost);
	bool IsStereoSessionInitalized() const { return m_stereoSession != VK_NULL_HANDLE; }

	bool InitTemporalSession(VkExtent2D textureSize);
	void DeinitTemporalSession();
	bool ComputeTemporalOpticalFlow(VulkanStereoTexture& currentInput, VulkanStereoTexture& prevInput, VulkanStereoTexture& output, VulkanStereoTexture& reverseOutput, VulkanStereoTexture& cost, VulkanStereoTexture& reverseCost, bool bTemporalDiscontinuity);
	bool IsTemporalSessionInitalized() const { return m_temporalSessionRight != VK_NULL_HANDLE; }

private:

	VkDevice m_device = VK_NULL_HANDLE;
	uint32_t m_queueFamilyIndex = 0;
	VkQueue m_queue = VK_NULL_HANDLE;
	VkCommandPool m_commandPool = VK_NULL_HANDLE;
	VkCommandBuffer m_commandBuffer = VK_NULL_HANDLE;

	VkOpticalFlowSessionNV m_stereoSession = VK_NULL_HANDLE;

	VkOpticalFlowSessionNV m_temporalSessionLeft = VK_NULL_HANDLE;
	VkOpticalFlowSessionNV m_temporalSessionRight = VK_NULL_HANDLE;

};

