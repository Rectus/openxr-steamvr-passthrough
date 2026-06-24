
#pragma once

#include "layer_structs.h"
#include "config_manager.h"
#include "async_frame_decoder.h"
#include "async_optical_flow.h"

class IPassthroughRenderer;
struct CSReprojectionConstantBuffer;

namespace
{
	struct alignas(4) AsyncSpecializationConstants
	{
		int32_t minDisparity;
		int32_t maxDisparity;
		float minZ;
		VkBool32 bRightEyeInputDisparityInverted;
		VkBool32 bRightEyeOutputDisparityInverted;
		VkBool32 bUseInputConfidence;
		VkBool32 bUseHistoryMotionVectors;
		int32_t disparityBilateralDistance;
		int32_t depthBilateralDistance;
	};
}

#define NUM_BUFFERED_FRAMES 5


class AsyncRenderer
{
public:
	AsyncRenderer(std::shared_ptr<ConfigManager> configManager, std::shared_ptr<IPassthroughRenderer> baseRenderer)
		: m_configManager(configManager)
		, m_inlineRenderer(baseRenderer)
		, m_frameDecoder(configManager)
		, m_opticalFlow()
		, m_bIsInitialized(false)
	{}
	~AsyncRenderer();
	bool InitRenderer();
	bool IsOpticalFlowEnabled() const { return m_bOpticalFlowEnabled; }
	bool CreatePipeline();
	void QueueCopyUVDistortionParamters(UVDistortionParameters& distParams);
	bool CopyAndDecodeCameraFrame(std::shared_ptr<CameraFrame> frame);
	bool BeginRender(std::shared_ptr<DepthFrame> depthFrame, const Config_Stereo& stereoConf);
	void CopyDisparityToGPU(std::vector<uint8_t>& buffer);
	void Render(std::shared_ptr<DepthFrame> depthFrame, const Config_Main& mainConfig, const Config_Stereo& stereoConf, uint32_t cameraFrameIndex);

private:

	bool CreateBuffer(VkBuffer& buffer, VkDeviceMemory& bufferMem, VkDeviceSize bufferSize, VkBufferUsageFlags usageFlags, VkMemoryPropertyFlags memFlags, std::deque<std::function<void()>>* deletionQueue);
	bool CreateTexture(VulkanTexture& texture, VkExtent3D extent, VkFormat format, VkImageUsageFlags usageFlags);
	bool CreateStereoTexture(VulkanStereoTexture& texture, VkExtent2D extent, VkFormat format, VkFormat arrayViewFormat, VkImageUsageFlags usageFlags);
	bool CreateSharedTexture(VulkanTexture& texture, VkExtent3D extent, VkFormat format, VkImageUsageFlags usageFlags);
	void DestroyTexture(VulkanTexture& texture);
	void DestroyTexture(VulkanStereoTexture& texture);
	void ComputeFilterKernels();
	bool SetupUVDistortionTexture(UVDistortionParameters& distParams);

	AsyncFrameDecoder m_frameDecoder;
	AsyncOpticalFlow m_opticalFlow;
	std::shared_mutex m_accessMutex;

	std::shared_ptr<ConfigManager> m_configManager;
	std::weak_ptr<IPassthroughRenderer> m_inlineRenderer;

	std::deque<std::function<void()>> m_deletionQueue;
	VkInstance m_instance = VK_NULL_HANDLE;
	VkPhysicalDevice m_physDevice = VK_NULL_HANDLE;
	VkPhysicalDeviceMemoryProperties m_memProps{};
	VkDevice m_device = VK_NULL_HANDLE;
	uint32_t m_queueFamilyIndex = 0;
	uint32_t m_queueIndex = 0;
	VkQueue m_queue = VK_NULL_HANDLE;
	uint32_t m_opticalFlowQueueFamilyIndex = 0;
	VkCommandPool m_commandPool = VK_NULL_HANDLE;
	VkCommandBuffer m_commandBufferPrepare = VK_NULL_HANDLE;
	VkCommandBuffer m_commandBuffer = VK_NULL_HANDLE;
	bool m_bHostImageCopyEnabled = false;
	bool m_bSamplerYcbcrConversionEnabled = false;
	bool m_bOpticalFlowEnabled = false;
	bool m_previousTemporalFilteringPerformed = false;
	std::atomic_bool m_bIsInitialized = false;

	VkSemaphore m_timeline = VK_NULL_HANDLE;
	uint64_t m_timelineValue = 0;

	VkShaderModule m_disparityEdgeEnhanceCS = VK_NULL_HANDLE;
	VkShaderModule m_disparityFillHolesCS = VK_NULL_HANDLE;
	VkShaderModule m_disparityJointBilateralCS = VK_NULL_HANDLE;
	VkShaderModule m_disparityToDepthReprojectionCS = VK_NULL_HANDLE;
	VkShaderModule m_depthBilateralCS = VK_NULL_HANDLE;
	VkShaderModule m_depthHistoryReprojectionCS = VK_NULL_HANDLE;
	VkShaderModule m_DepthMapFillCS = VK_NULL_HANDLE;
	VkShaderModule m_frameRectifyCS = VK_NULL_HANDLE;
	VkShaderModule m_motionVectorsToDisparityCS = VK_NULL_HANDLE;

	VkPipelineLayout m_pipelineLayout = VK_NULL_HANDLE;
	VkPipeline m_pipelineEdgeEnhance = VK_NULL_HANDLE;
	VkPipeline m_pipelineFillHoles = VK_NULL_HANDLE;
	VkPipeline m_pipelineJointBilateral = VK_NULL_HANDLE;
	VkPipeline m_pipelineDepthBilateral = VK_NULL_HANDLE;
	VkPipeline m_pipelineDepthReprojection = VK_NULL_HANDLE;
	VkPipeline m_pipelineHistoryReprojection = VK_NULL_HANDLE;
	VkPipeline m_pipelineDepthMapFill = VK_NULL_HANDLE;
	VkPipeline m_pipelineFrameRectify = VK_NULL_HANDLE;
	VkPipeline m_pipelineMotionVectorsToDisparity = VK_NULL_HANDLE;

	VkDescriptorPool m_descriptorPool = VK_NULL_HANDLE;
	VkDescriptorSet m_descriptorSet = VK_NULL_HANDLE;
	VkDescriptorSetLayout m_descriptorLayout = VK_NULL_HANDLE;

	VkSampler m_samplerBilinear = VK_NULL_HANDLE;
	VkSampler m_samplerNearest = VK_NULL_HANDLE;

	VulkanTexture m_rawCameraTexture = {};
	VulkanTexture m_decodedCameraTexture[NUM_BUFFERED_FRAMES] = {};
	VulkanStereoTexture m_rectifiedCameraTexture[2] = {};
	int m_rectifiedCameraTextureIndex = -1;
	VulkanTexture m_sharedCameraTexture[NUM_BUFFERED_FRAMES] = {};
	int m_cameraTextureIndex = -1;

	VulkanStereoTexture m_cameraTemporalMotionVectors = {};
	VulkanStereoTexture m_cameraTemporalReverseMotionVectors = {};
	VulkanStereoTexture m_cameraTemporalCost = {};
	VulkanStereoTexture m_cameraTemporalReverseCost = {};

	VulkanStereoTexture m_stereoMotionVectorTexture = {};
	VulkanStereoTexture m_stereoMotionVectorCostTexture = {};

	VulkanTexture m_sharedMotionVectorTexture[NUM_BUFFERED_FRAMES] = {};

	VulkanTexture m_dispconfTexture = {};
	VulkanTexture m_intermediateDispConfTexture = {};
	VulkanTexture m_outputDepthTexture[NUM_BUFFERED_FRAMES] = {};
	VulkanTexture m_crossDepthTexture = {};
	VulkanTexture m_depthHistoryTexture = {};
	int m_depthHistoryIndex = 0;

	VulkanTexture* m_tempDistortionTexture = nullptr;
	UVDistortionParameters* m_tempDisortionParams = nullptr;
	VulkanTexture m_sharedDistortionTexture;

	VkBuffer m_reprojectionConstantBuffer = VK_NULL_HANDLE;
	VkBuffer m_filterKernelBuffer = VK_NULL_HANDLE;
	VkDeviceMemory m_reprojectionConstantBufferMem = VK_NULL_HANDLE;
	VkDeviceMemory m_filterKernelBufferMem = VK_NULL_HANDLE;
	CSReprojectionConstantBuffer* m_reprojectionConstantBufferMappedMem = nullptr;

	uint32_t m_bilateralDistance = 0;
	float m_bilateralSigmaSpace = 0.0f;
	float m_bilateralSigmaLuma = 0.0f;
	float m_bilateralSigmaChroma = 0.0f;

	uint32_t m_depthBilateralDistance = 0;
	float m_depthBilateralSigmaSpace = 0.0f;
	float m_depthBilateralSigmaDepth = 0.0f;

	AsyncSpecializationConstants m_specConstants{};

	DepthFrame m_previousDepthFrame{};
};

