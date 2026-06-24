
#pragma once

#include "layer_structs.h"
#include "async_renderer.h"
#include "passthrough_renderer.h"
#include "depth_reconstruction.h"
#include "camera_manager.h"
#include "config_manager.h"
#include "openvr_manager.h"
#include "menu_handler.h"
#include "menu_ipc_client.h"
#include "hmd_render_params.h"


class PassthroughSystem
{
public:
	PassthroughSystem(HMODULE dllModule, std::shared_ptr<ConfigManager> configManager, std::shared_ptr<HMDRenderParams> hmdRenderParams, bool bIsInitialConfig);
	~PassthroughSystem();

	void SetExtensions(ExtensionData& data);
	bool SetupRenderer(const XrInstance instance, const XrSessionCreateInfo* createInfo, const XrSession* session);
	bool SetupProcessingPipeline();
	void ShutdownRenderer();
	EPassthroughCameraState GetCameraState() const;
	bool IsDepthSupportedByRenderer() const { return m_bDepthSupportedByRenderer; }
	ERenderAPI GetLayerRenderAPI() const { return m_renderAPI; };
	ERenderAPI GetAppRenderAPI() const { return m_appRenderAPI; };
	void GetTestPattern(DebugTexture& texture);
	ClientData& GetMenuClientData();
	void DispatchMenuClientData();
	void InitRenderTarget(const ERenderEye eye, void* rendertarget, const uint32_t imageIndex, const XrSwapchainCreateInfo& swapchainInfo, const XrSwapchain swapchain);
	void InitDepthBuffer(const ERenderEye eye, void* depthBuffer, const uint32_t imageIndex, const XrSwapchainCreateInfo& swapchainInfo, const XrSwapchain swapchain);
	void OnPreRenderFrame(const XrFrameEndInfo* frameEndInfo);
	bool RenderPassthroughOnAppLayer(const XrFrameEndInfo* frameEndInfo, const uint32_t layerNum, FrameRenderParameters& renderParams);
	void OnPostRenderFrame(bool bDidRender, bool bInhibitIdle);

private:
	bool RenderPassthrough2D(const XrFrameEndInfo* frameEndInfo, const uint32_t layerNum, FrameRenderParameters& renderParams, Config_Main& mainConf);
	bool RenderPassthroughWithDepth(const XrFrameEndInfo* frameEndInfo, const uint32_t layerNum, FrameRenderParameters& renderParams, Config_Main& mainConf);
	void CalculateFrameProjection(std::shared_ptr<CameraFrame> cameraFrame, std::shared_ptr<DepthFrame> depthFrame, const XrCompositionLayerProjection& layer, FrameRenderParameters& renderParams);
	void CalculateHMDProjectionForEye(const ERenderEye eye, const XrCompositionLayerProjection& layer, FrameRenderParameters& renderParams);
	XrMatrix4x4f GetHMDWorldToViewMatrix(const ERenderEye eye, const XrCompositionLayerProjection& layer, const XrReferenceSpaceCreateInfo& refSpaceInfo);
	void UpdateRenderModels(const uint64_t cameraFrameTimestamp);

	HMODULE m_dllModule;

	std::shared_ptr<ConfigManager> m_configManager;
	std::shared_ptr<IPassthroughRenderer> m_inlineRenderer;
	std::shared_ptr<AsyncRenderer> m_asyncRenderer;
	std::shared_ptr<ICameraManager> m_cameraManager;
	std::shared_ptr<ICameraManager> m_augmentedCameraManager;
	std::shared_ptr<MenuHandler> m_menuHandler;
	std::shared_ptr<MenuIPCClient> m_menuIPCClient;
	std::shared_ptr<OpenVRManager> m_openVRManager;
	std::shared_ptr<DepthReconstruction> m_depthReconstruction;
	std::shared_ptr<DepthReconstruction> m_augmentedDepthReconstruction;
	std::shared_ptr<HMDRenderParams> m_hmdRenderParams;

	PerfTimer m_frameToRenderTime{ 20 };
	PerfTimer m_frameToPhotonTime{ 20 };
	PerfTimer m_depthToRenderTime{ 20 };
	PerfTimer m_depthToPhotonTime{ 20 };
	PerfTimer m_passthroughRenderTime{ 20 };
	PerfTimer m_lastRenderTime{};

	bool m_bIsPaused = false;
	bool m_bIsInitialConfig = false;
	bool m_bCamerasInitialized = false;
	bool m_bDepthSupportedByRenderer = false;
	ExtensionData m_extensionData{};

	ECameraProvider m_cameraProvider = CameraProvider_None;
	EProjectionMode m_projectionMode = Projection_RoomView2D;
	ERenderAPI m_renderAPI = RenderAPI_Direct3D11;
	ERenderAPI m_appRenderAPI = RenderAPI_Direct3D11;

	std::deque<std::shared_ptr<CameraFrame>> m_heldCameraFrames;
	std::deque<std::shared_ptr<DepthFrame>> m_heldDepthFrames;
	std::shared_ptr<std::vector<RenderModel>> m_renderModels;
	UVDistortionParameters m_dummyDistParams{};

	ProjectedViewNDC m_currentCameraFrame_HMDEyeLeft{};
	ProjectedViewNDC m_currentCameraFrame_HMDEyeRight{};
	ProjectedViewUVNorm m_currentCameraFrame_CameraLeft{};
	ProjectedViewUVNorm m_currentCameraFrame_CameraRight{};
	ProjectedViewNDC m_lastCameraFrame_HMDEyeLeft{};
	ProjectedViewNDC m_lastCameraFrame_HMDEyeRight{};
	ProjectedViewNDC m_lastHMDFrame_HMDEyeLeft{};
	ProjectedViewNDC m_lastHMDFrame_HMDEyeRight{};

	uint32_t m_lastFrameSequence = 0;
};

