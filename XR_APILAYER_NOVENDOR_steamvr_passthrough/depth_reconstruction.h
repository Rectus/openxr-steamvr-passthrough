#pragma once

#include "layer_structs.h"
#include "config_manager.h"
#include "camera_manager.h"
#include "async_renderer.h"
#include "hmd_render_params.h"
#include "perfutil.h"

#include <opencv2/imgproc/types_c.h>
#include <opencv2/calib3d.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/ximgproc.hpp>


class PassthroughSystem;


class DepthReconstruction
{
public:
	DepthReconstruction(std::shared_ptr<ConfigManager> configManager, std::shared_ptr<HMDRenderParams> hmdRenderParams, std::shared_ptr<ICameraManager> cameraManager, std::shared_ptr<AsyncRenderer> asyncRenderer, bool bProcessFrames);
	~DepthReconstruction();

	FramePtr<DepthFrame> GetDepthFrame();
	void ReleaseDepthFrame(std::shared_ptr<DepthFrame> frame);

	UVDistortionParameters& GetDistortionParameters()
	{
		return m_distortionParams;
	}
	float GetReconstructionPerfTime() { return m_reconstructionTimer.GetAverageTimeMS(); }
	float GetRenderPerfTime() { return m_renderTimer.GetAverageTimeMS(); }
	void CalculateCameraProjection(std::shared_ptr<CameraFrame>& cameraFrame, FrameRenderParameters& renderParams);

private:
	void InitReconstruction();
	void CreateDistortionMap();

	void RunThread();
	void EstimateStereoCPU(Config_Stereo& stereoConfig, cv::Mat** outputMatrixLeft, cv::Mat** outputMatrixRight, cv::Mat** outputConfMatrixLeft, cv::Mat** outputConfMatrixRight);
	bool DecodeFrame(FramePtr<CameraFrame>& cameraFrame, Config_Stereo& stereoConfig);
	void WriteCPUDebugTextures(Config_Main& mainConfig, Config_Stereo& stereoConfig, cv::Mat* outputMatrixLeft, cv::Mat* outputMatrixRight);
	

	std::thread m_thread;
	std::atomic_bool m_bRunThread = false;
	std::mutex m_serveMutex;

	std::shared_ptr<ConfigManager> m_configManager;
	std::shared_ptr<ICameraManager> m_cameraManager;
	std::shared_ptr<AsyncRenderer> m_asyncRenderer;
	std::shared_ptr<HMDRenderParams> m_hmdRenderParams;

	FrameQueue<DepthFrame> m_depthFrameQueue;
	int m_depthFrameIndex = 0;
	UVDistortionParameters m_distortionParams;

	XrVector2f m_cameraCenter[2];
	XrVector2f m_cameraFocalLength[2];
	uint32_t m_cameraTextureWidth;
	uint32_t m_cameraTextureHeight;
	uint32_t m_cameraFrameWidth;
	uint32_t m_cameraFrameHeight;
	uint32_t m_cvImageWidth;
	uint32_t m_cvImageHeight;
	EStereoFrameLayout m_frameLayout;

	uint32_t m_lastFrameSequence;
	uint32_t m_downscaleFactor;
	float m_fovScale;
	int m_maxDisparity;
	bool m_bCPUEstimation;
	bool m_bUseMulticore;
	bool m_bUseColor;
	bool m_bDisparityBothEyes;
	float m_cameraIPD;

	uint64_t m_prevFrameTimestamp = 0;
	bool m_bHasPrevFrameTimestamp = false;

	cv::Mat m_intrinsicsLeft;
	cv::Mat m_intrinsicsRight;
	cv::Mat m_distortionParamsLeft;
	cv::Mat m_distortionParamsRight;

	cv::Mat m_leftMap1;
	cv::Mat m_leftMap2;
	cv::Mat m_rightMap1;
	cv::Mat m_rightMap2;

	XrMatrix4x4f m_disparityToDepth;

	XrMatrix4x4f m_rectifiedRotationLeft;
	XrMatrix4x4f m_rectifiedRotationRight;

	XrMatrix4x4f m_fishEyeProjectionLeft;
	XrMatrix4x4f m_fishEyeProjectionRight;

	XrMatrix4x4f m_cameraRectViewToHMDViewLeft;
	XrMatrix4x4f m_cameraRectViewToHMDViewRight;
	
	cv::Ptr<cv::StereoMatcher> m_stereoLeftMatcher;
	cv::Ptr<cv::StereoMatcher> m_stereoRightMatcher;

	cv::Ptr<cv::ximgproc::DisparityWLSFilter> m_wlsFilterLeft;
	cv::Ptr<cv::ximgproc::DisparityWLSFilter> m_wlsFilterRight;

	cv::Mat m_rawInputFrame;
	cv::Mat m_inputFrame;
	cv::Mat m_inputFrameRawIntermediate;
	cv::Mat m_inputFrameLeft;
	cv::Mat m_inputFrameRight;
	cv::Mat m_inputAlphaLeft;
	cv::Mat m_inputAlphaRight;

	cv::Mat m_rectifiedFrameLeft;
	cv::Mat m_rectifiedFrameRight;
	cv::Mat m_scaledFrameLeft;
	cv::Mat m_scaledFrameRight;

	cv::Mat m_scaledExtFrameLeft;
	cv::Mat m_scaledExtFrameRight;

	cv::Mat m_rawDisparityLeft;
	cv::Mat m_rawDisparityRight;
	cv::Mat m_filteredDisparityLeft;
	cv::Mat m_filteredDisparityRight;

	cv::Mat m_confidenceLeft;
	cv::Mat m_confidenceRight;
	cv::Mat m_bilateralDisparityLeft;
	cv::Mat m_bilateralDisparityRight;

	cv::Mat m_outputDispConf;
	cv::Mat m_outputDispConfLeft;
	cv::Mat m_outputDispConfRight;
	cv::Mat m_outputChannelsLeft[2];
	cv::Mat m_outputChannelsRight[2];

	cv::Mat m_outputCameraFrame;
	cv::Mat m_outputCameraFrameLeft;
	cv::Mat m_outputCameraFrameRight;

	std::vector<uint8_t> m_outputDisparityBuffer;
	std::vector<uint8_t> m_outputCameraFrameBuffer;

	PerfTimer m_reconstructionTimer{ 20 };
	PerfTimer m_renderTimer{ 20 };

	cv::Mat m_colorRectifyInput;
	cv::Mat m_colorRectifyLeft;
	cv::Mat m_colorRectifyRight;
	cv::Mat m_colorRectifiedLeft;
	cv::Mat m_colorRectifiedRight;
	cv::Mat m_colorRectifiedOutput;

	cv::Mat m_maskMat;
};

