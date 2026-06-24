
#pragma once

#include "shared_structs.h"
#include "mesh.h"

#define NEAR_PROJECTION_DISTANCE 0.05f


enum ETextureAccessFlags : uint32_t
{
	TextureAccess_None = 0,
	TextureAccess_Read = 1,
	TextureAccess_Write = 2,
	TextureAccess_External = 4,
};

constexpr ETextureAccessFlags operator|(ETextureAccessFlags a, ETextureAccessFlags b)
{
	return static_cast<ETextureAccessFlags>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b));
}

struct ExtensionData
{
	bool bAndroidPassthroughStateExtensionEnabled = false;
	bool bInverseAlphaExtensionEnabled = false;
	bool bFBPassthroughExtensionEnabled = false;
	bool bVarjoDepthExtensionEnabled = false;
	bool bVarjoCompositionExtensionEnabled = false;
	bool bVulkan2ExtensionEnabled = false;
};

struct RenderModel
{
	RenderModel()
		: deviceId(0)
		, meshToWorldTransform()
	{
	}

	RenderModel(uint32_t id, std::string name, Mesh<VertexFormatBasic> inMesh)
		: deviceId(id)
		, modelName(name)
		, mesh(inMesh)
		, meshToWorldTransform()
	{
	}

	uint32_t deviceId;
	std::string modelName;
	Mesh<VertexFormatBasic> mesh;
	XrMatrix4x4f meshToWorldTransform;
};


struct ProjectedViewNDC
{
	XrMatrix4x4f WorldToProjectionNDC{};
	XrMatrix4x4f ViewToWorld{};
};

struct ProjectedViewUVNorm
{
	XrMatrix4x4f WorldToProjectionUVNorm{};
	XrMatrix4x4f ViewToWorld{};
};

struct CameraFrame
{
	ProjectedViewUVNorm CameraLeft{};
	ProjectedViewUVNorm CameraRight{};
	XrMatrix4x4f HeadToWorld{};
	VkExtent2D FrameSize{ 0, 0 };
	uint32_t FrameSequence = 0;
	uint64_t FrameExposureTimestamp = 0;
	EStereoFrameLayout FrameLayout = FrameLayout_Mono;

	bool bHasValidGPUFrame = false;
	void* GPUFrameSharedTexture = nullptr;
	int GPUFrameTextureIndex = -1;
	bool bIsGPUColorsPreadjusted = false;
	bool bIsGPURectifiedFrame = false;

	bool bHasValidCPUFrame = false;
	std::shared_ptr<std::vector<uint8_t>> CPUFrameBuffer{};
	
	bool bCPUFrameIsRaw = false;
	ECameraFrameFormat RawCPUFrameFormat = FrameFormat_Unknown;
	int32_t RawCPUFrameDataBytes = 0;
	VkExtent2D RawCPUFrameSize{ 0, 0 };
};

struct DepthFrame
{
	void* OutputDepthMapNativeTexture = nullptr;
	void* OutputMotionVectorNativeTexture = nullptr;
	int DepthTextureIndex = -1;
	XrMatrix4x4f DisparityViewToWorldLeft{};
	XrMatrix4x4f DisparityViewToWorldRight{};
	XrMatrix4x4f DisparityToDepth{};
	XrMatrix4x4f CameraToHMDViewLeft{};
	XrMatrix4x4f CameraToHMDViewRight{};
	XrMatrix4x4f HMDViewToProjectionNDCLeft{};
	XrMatrix4x4f HMDViewToProjectionNDCRight{};
	XrMatrix4x4f HMDProjectionNDCToWorldLeft{};
	XrMatrix4x4f HMDProjectionNDCToWorldRight{};
	// These only apply positional reprojection, not temporal.
	XrMatrix4x4f CameraProjectionUVNormToHMDProjectionUVNormLeft{};
	XrMatrix4x4f CameraProjectionUVNormToHMDProjectionUVNormRight{};
	VkExtent2D InputDisparityTextureSize{ 0, 0 };
	VkExtent2D OutputDepthTextureSize{ 0, 0 };
	VkExtent2D CameraFrameTextureSize{ 0, 0 };
	uint32_t FrameSequence = 0;
	uint64_t FrameExposureTimestamp = 0;
	float PreviousFrameDeltaTSeconds = 0;
	float DisparityDownscaleFactor = 0.0f;
	int32_t MinDisparity = 0;
	int32_t MaxDisparity = 0;
	bool bRightEyeDisparityInverted = false;
	bool bIsValid = false;
	bool bCameraIPDGreaterThanHMD = true;
};

struct FBPassthroughLayerInstance
{
	// Only the type 0 (reconstruction) XrPassthroughLayerPurposeFB is supported.
	XrPassthroughLayerFB Handle;
	bool LayerStarted;
	bool DepthEnabled;
	float Opacity;
	bool ColorAdjustmentEnabled;
	float Brightness;
	float Contrast;
	float Saturation;
};

struct FrameRenderParameters
{
	ECameraProvider CameraProvider = CameraProvider_None;
	EProjectionMode ProjectionMode = Projection_RoomView2D;
	EPassthroughBlendMode BlendMode = Opaque;
	uint64_t DisplayTime = 0;
	XrReferenceSpaceCreateInfo ReferenceSpace{};
	float ProjectionDistance = 10.0f;

	int LeftFrameIndex = -1;
	int RightFrameIndex = -1;
	int LeftDepthIndex = -1;
	int RightDepthIndex = -1;

	

	// Current view to be rendered
	ProjectedViewNDC HMDEyeLeft{};
	ProjectedViewNDC HMDEyeRight{};
	ProjectedViewUVNorm CameraLeft{};
	ProjectedViewUVNorm CameraRight{};

	// Relative to the previous rendered frame
	ProjectedViewNDC PrevHMDFrame_HMDEyeLeft{};
	ProjectedViewNDC PrevHMDFrame_HMDEyeRight{};

	// Relative to the last written history buffer
	ProjectedViewNDC ColorHistory_HMDEyeLeft{};
	ProjectedViewNDC ColorHistory_HMDEyeRight{};

	bool bIsFirstRenderOfCameraFrame = true;
	bool bMirrorRender = false;
	bool bInvertLayerAlpha = false;

	bool bHasReversedDepth = false;
	bool bReadApplicationDepth = false;
	bool bEnableDepthBlending = false;
	bool bEnableDepthRange = false;
	float DepthRangeMin = 0.0f;
	float DepthRangeMax = std::numeric_limits<float>::infinity();

	bool bForceColorSettings = false;
	float ForcedBrightness = 0.0f;
	float ForcedContrast = 0.0f;
	float ForcedSaturation = 0.0f;

	float RenderOpacity = 1.0f;

	bool bUseFBPassthrough = false; 
	FBPassthroughLayerInstance* FBLayer = nullptr;
	bool bVarjoDepthEnabled = false;

	std::shared_ptr<std::vector<RenderModel>> RenderModels;
};

struct UVDistortionParameters
{
	std::shared_mutex ReadWriteMutex{};
	void* GPUDistortionMap = nullptr;
	std::shared_ptr<std::vector<int16_t>> UVDistortionMap{};
	VkExtent2D UVDistortionMapSize{ 0, 0 };
	XrMatrix4x4f CameraProjectionNDCLeft{};
	XrMatrix4x4f CameraProjectionNDCRight{};
	XrMatrix4x4f CameraProjectionUVNormLeft{};
	XrMatrix4x4f CameraProjectionUVNormRight{};
	XrMatrix4x4f RectifiedRotationLeft{};
	XrMatrix4x4f RectifiedRotationRight{};
	float FovScale = -1.0f;
};

struct FBPassthroughInstance
{
	bool InstanceCreated = false;
	XrPassthroughFB InstanceHandle = XR_NULL_HANDLE;
	bool PassthroughStarted = false;
	std::vector<FBPassthroughLayerInstance>Layers;
	XrPassthroughLayerFB LastLayerHandle = XR_NULL_HANDLE;
};

struct VulkanTexture
{
	VkImage Image = VK_NULL_HANDLE;
	VkDeviceMemory 	Memory = VK_NULL_HANDLE;
	VkImageView View = VK_NULL_HANDLE;
	VkFramebuffer Framebuffer = VK_NULL_HANDLE;
	VkBuffer StagingBuffer = VK_NULL_HANDLE;
	VkDeviceMemory 	StagingBufferMemory = VK_NULL_HANDLE;
	uint8_t* MappedMemory = nullptr;

	HANDLE SharedHandle = INVALID_HANDLE_VALUE;
	void* nativeTexture = NULL;

	VkExtent3D Extent = { 0, 0, 0 };
	bool bIsValid = false;
	VkImageLayout Layout = VK_IMAGE_LAYOUT_UNDEFINED;
	ETextureAccessFlags AccessFlags = TextureAccess_None;
	uint32_t CurrentQueueFamily = 0;
	VkFormat Format = VK_FORMAT_UNDEFINED;
	VkDescriptorImageInfo DescriptorInfo{};
};

struct VulkanStereoTexture : VulkanTexture
{	
	VkImageView LeftView = VK_NULL_HANDLE;
	VkImageView RightView = VK_NULL_HANDLE;
	VkDescriptorImageInfo StereoDescriptorInfo[2]{};
};