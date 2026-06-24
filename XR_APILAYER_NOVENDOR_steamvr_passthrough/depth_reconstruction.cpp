
#include "pch.h"
#include "depth_reconstruction.h"

#include "mathutil.h"
#include "perfutil.h"
#include "passthrough_system.h"

#include <opencv2/imgcodecs.hpp>


DepthReconstruction::DepthReconstruction(std::shared_ptr<ConfigManager> configManager, std::shared_ptr<HMDRenderParams> hmdRenderParams, std::shared_ptr<ICameraManager> cameraManager, std::shared_ptr<AsyncRenderer> asyncRenderer, bool bProcessFrames)
    : m_depthFrameQueue(5)
    , m_asyncRenderer(asyncRenderer)
    , m_configManager(configManager)
    , m_hmdRenderParams(hmdRenderParams)
    , m_cameraManager(cameraManager)
    , m_distortionParams()
{
    Config_Stereo& stereoConfig = m_configManager->GetConfig_Stereo();

    m_bCPUEstimation = (stereoConfig.StereoEstimationMode == StereoEstimation_SGBM) || !m_asyncRenderer->IsOpticalFlowEnabled();
    m_maxDisparity = stereoConfig.StereoMaxDisparity;
    m_downscaleFactor = stereoConfig.StereoDownscaleFactor;

    m_fovScale = m_configManager->GetConfig_Main().FieldOfViewScale;
    m_bUseColor = stereoConfig.StereoUseColor;
    m_bDisparityBothEyes = stereoConfig.StereoDisparityBothEyes;

    m_bUseMulticore = stereoConfig.StereoUseMulticore;
    cv::setNumThreads(m_bUseMulticore ? -1 : 0);

    InitReconstruction();

    if (bProcessFrames)
    {
        m_bRunThread = true;
        m_thread = std::thread(&DepthReconstruction::RunThread, this);
    }
}

DepthReconstruction::~DepthReconstruction()
{
    if (m_thread.joinable())
    {
        m_bRunThread = false;
        m_thread.join();
    }
}

FramePtr<DepthFrame> DepthReconstruction::GetDepthFrame()
{
    return m_depthFrameQueue.AcquireRead();
}

void DepthReconstruction::ReleaseDepthFrame(std::shared_ptr<DepthFrame> frame)
{
    m_depthFrameQueue.ReleaseRead(frame);
}

void DepthReconstruction::CalculateCameraProjection(std::shared_ptr<CameraFrame>& cameraFrame, FrameRenderParameters& renderParams)
{
    std::shared_lock readLock(m_distortionParams.ReadWriteMutex);

    XrMatrix4x4f ndcToUVNorm, worldToCameraView, worldToRectView, worldToNDCProj;

    XrMatrix4x4f_CreateScale(&ndcToUVNorm, 0.5f, 0.5f, 1.0f);
    ndcToUVNorm.m[12] = 0.5f;
    ndcToUVNorm.m[13] = 0.5f;


    XrMatrix4x4f_Invert(&worldToCameraView, &cameraFrame->CameraLeft.ViewToWorld);
    XrMatrix4x4f_Multiply(&worldToRectView, &m_distortionParams.RectifiedRotationLeft, &worldToCameraView);
    XrMatrix4x4f_Multiply(&worldToNDCProj, &m_distortionParams.CameraProjectionNDCLeft, &worldToRectView);
    XrMatrix4x4f_Multiply(&renderParams.CameraLeft.WorldToProjectionUVNorm, &ndcToUVNorm, &worldToNDCProj);

    if (m_frameLayout == EStereoFrameLayout::FrameLayout_Mono)
    {
        renderParams.CameraRight.WorldToProjectionUVNorm = renderParams.CameraLeft.WorldToProjectionUVNorm;
    }
    else
    {
        XrMatrix4x4f_Invert(&worldToCameraView, &cameraFrame->CameraRight.ViewToWorld);
        XrMatrix4x4f_Multiply(&worldToRectView, &m_distortionParams.RectifiedRotationRight, &worldToCameraView);
        XrMatrix4x4f_Multiply(&worldToNDCProj, &m_distortionParams.CameraProjectionNDCRight, &worldToRectView);
        XrMatrix4x4f_Multiply(&renderParams.CameraRight.WorldToProjectionUVNorm, & ndcToUVNorm, &worldToNDCProj);
    }
}

void DepthReconstruction::InitReconstruction()
{
    m_frameLayout = m_cameraManager->GetFrameLayout();
    m_cameraIPD = m_cameraManager->GetCameraIPD();

    m_cameraManager->GetDistortedTextureSize(m_cameraTextureWidth, m_cameraTextureHeight);
    m_cameraManager->GetDistortedFrameSize(m_cameraFrameWidth, m_cameraFrameHeight);

    m_cvImageHeight = m_cameraFrameHeight / m_downscaleFactor;
    m_cvImageWidth = m_cameraFrameWidth / m_downscaleFactor;

    m_cameraManager->GetIntrinsics(RenderEye_Left, m_cameraFocalLength[0], m_cameraCenter[0]);
    m_cameraManager->GetIntrinsics(RenderEye_Right, m_cameraFocalLength[1], m_cameraCenter[1]);

    ECameraDistortionCoefficients distCoeffs = { 0 };
    m_cameraManager->GetDistortionCoefficients(distCoeffs);

    m_intrinsicsLeft = cv::Mat::zeros(cv::Size(3, 3), CV_64F);
    m_intrinsicsRight = cv::Mat::zeros(cv::Size(3, 3), CV_64F);

    m_intrinsicsLeft.at<double>(0, 0) = m_cameraFocalLength[0].x;
    m_intrinsicsLeft.at<double>(0, 2) = m_cameraCenter[0].x;
    m_intrinsicsLeft.at<double>(1, 1) = m_cameraFocalLength[0].y;
    m_intrinsicsLeft.at<double>(1, 2) = m_cameraCenter[0].y;
    m_intrinsicsLeft.at<double>(2, 2) = 1.0;

    m_intrinsicsRight.at<double>(0, 0) = m_cameraFocalLength[1].x;
    m_intrinsicsRight.at<double>(0, 2) = m_cameraCenter[1].x;
    m_intrinsicsRight.at<double>(1, 1) = m_cameraFocalLength[1].y;
    m_intrinsicsRight.at<double>(1, 2) = m_cameraCenter[1].y;
    m_intrinsicsRight.at<double>(2, 2) = 1.0;

    m_distortionParamsLeft = cv::Mat(4, 1, CV_64F);
    m_distortionParamsRight = cv::Mat(4, 1, CV_64F);

    m_distortionParamsLeft.at<double>(0, 0) = distCoeffs.v[0];
    m_distortionParamsLeft.at<double>(1, 0) = distCoeffs.v[1];
    m_distortionParamsLeft.at<double>(2, 0) = distCoeffs.v[2];
    m_distortionParamsLeft.at<double>(3, 0) = distCoeffs.v[3];

    m_distortionParamsRight.at<double>(0, 0) = distCoeffs.v[8];
    m_distortionParamsRight.at<double>(1, 0) = distCoeffs.v[9];
    m_distortionParamsRight.at<double>(2, 0) = distCoeffs.v[10];
    m_distortionParamsRight.at<double>(3, 0) = distCoeffs.v[11];


    XrMatrix4x4f leftToRightMatrix = ChangeBasisToFromOpenCV(m_cameraManager->GetLeftToRightCameraTransform());
    
    double leftToRightTranslation[3] = { leftToRightMatrix.m[3], leftToRightMatrix.m[7], leftToRightMatrix.m[11] };

    double leftToRightRotation[9] = {
        leftToRightMatrix.m[0], leftToRightMatrix.m[1], leftToRightMatrix.m[2],
        leftToRightMatrix.m[4], leftToRightMatrix.m[5], leftToRightMatrix.m[6],
        leftToRightMatrix.m[8], leftToRightMatrix.m[9], leftToRightMatrix.m[10] };

    cv::Mat R(cv::Size(3, 3), CV_64F, leftToRightRotation);
    cv::Mat T(3, 1, CV_64F, leftToRightTranslation);
    cv::Mat R1, R2, R3, P1, P2, Q;

    cv::Size textureSize(m_cameraFrameWidth, m_cameraFrameHeight);

    if (m_cameraManager->IsUsingFisheyeModel())
    {
        if (m_frameLayout != FrameLayout_Mono)
        {
            cv::fisheye::stereoRectify(m_intrinsicsLeft, m_distortionParamsLeft, m_intrinsicsRight, m_distortionParamsRight, textureSize, R, T, R1, R2, P1, P2, Q, cv::CALIB_ZERO_DISPARITY, textureSize, 0.0, m_fovScale);
        }
        else
        {
            P1 = m_intrinsicsLeft.clone();
            P2 = m_intrinsicsRight.clone();
            Q = cv::Mat::eye(4, 4, CV_64F);
        }

        cv::fisheye::initUndistortRectifyMap(m_intrinsicsLeft, m_distortionParamsLeft, R1, P1, textureSize, CV_32FC1, m_leftMap1, m_leftMap2);
        cv::fisheye::initUndistortRectifyMap(m_intrinsicsRight, m_distortionParamsRight, R2, P2, textureSize, CV_32FC1, m_rightMap1, m_rightMap2);
    }
    else 
    {
        if (m_frameLayout != FrameLayout_Mono)
        {
            cv::stereoRectify(m_intrinsicsLeft, m_distortionParamsLeft, m_intrinsicsRight, m_distortionParamsRight, textureSize, R, T, R1, R2, P1, P2, Q, cv::CALIB_ZERO_DISPARITY, 1.0, textureSize);
        }
        else
        {
            P1 = m_intrinsicsLeft.clone();
            P2 = m_intrinsicsRight.clone();
            Q = cv::Mat::eye(4, 4, CV_64F);
        }

        P1.at<double>(0, 0) /= m_fovScale;
        P1.at<double>(1, 1) /= m_fovScale;

        P2.at<double>(0, 0) /= m_fovScale;
        P2.at<double>(1, 1) /= m_fovScale;

        cv::initUndistortRectifyMap(m_intrinsicsLeft, m_distortionParamsLeft, R1, P1, textureSize, CV_32FC1, m_leftMap1, m_leftMap2);
        cv::initUndistortRectifyMap(m_intrinsicsRight, m_distortionParamsRight, R2, P2, textureSize, CV_32FC1, m_rightMap1, m_rightMap2);
    }

    m_fishEyeProjectionLeft = CVMatToXrMatrix(P1);
    m_fishEyeProjectionRight = CVMatToXrMatrix(P2);

    m_rectifiedRotationLeft = CVMatToXrMatrix(R1);
    m_rectifiedRotationRight = CVMatToXrMatrix(R2);

    XrMatrix4x4f XR_Q = CVMatToXrMatrix(Q);
    XrMatrix4x4f_Transpose(&m_disparityToDepth, &XR_Q);
    
    CreateDistortionMap();

    {
        XrMatrix4x4f rectifiedRotationInv;
        XrMatrix4x4f cameraViewToHMD = m_cameraManager->GetCameraViewToHMDTransform(RenderEye_Left);

        XrMatrix4x4f_Transpose(&rectifiedRotationInv, &m_rectifiedRotationLeft);
        XrMatrix4x4f_Multiply(&m_cameraRectViewToHMDViewLeft, &cameraViewToHMD, &rectifiedRotationInv);

        if (m_frameLayout == EStereoFrameLayout::FrameLayout_Mono)
        {
            m_cameraRectViewToHMDViewRight = m_cameraRectViewToHMDViewLeft;
        }
        else
        {
           cameraViewToHMD = m_cameraManager->GetCameraViewToHMDTransform(RenderEye_Right);

           XrMatrix4x4f_Transpose(&rectifiedRotationInv, &m_rectifiedRotationRight);
           XrMatrix4x4f_Multiply(&m_cameraRectViewToHMDViewRight, &cameraViewToHMD, &rectifiedRotationInv);
        }
    }

    int frameFormat = m_bUseColor ? CV_8UC3 : CV_8U;

    int disparityWidth = m_bDisparityBothEyes ? m_cvImageWidth + m_maxDisparity * 2 : m_cvImageWidth + m_maxDisparity;

    m_inputFrameLeft = cv::Mat(m_cameraFrameHeight, m_cameraFrameWidth, frameFormat);
    m_inputFrameRight = cv::Mat(m_cameraFrameHeight, m_cameraFrameWidth, frameFormat);
    m_rectifiedFrameLeft = cv::Mat(m_cvImageHeight, m_cvImageWidth, frameFormat);
    m_rectifiedFrameRight = cv::Mat(m_cvImageHeight, m_cvImageWidth, frameFormat);
    m_scaledExtFrameLeft = cv::Mat(m_cvImageHeight, disparityWidth, frameFormat);
    m_scaledExtFrameRight = cv::Mat(m_cvImageHeight, disparityWidth, frameFormat);
    

    m_rawDisparityLeft = cv::Mat(m_cvImageHeight, disparityWidth, CV_16S);
    m_rawDisparityRight = cv::Mat(m_cvImageHeight, disparityWidth, CV_16S);
    m_filteredDisparityLeft = cv::Mat(m_cvImageHeight, disparityWidth, CV_16S);
    m_bilateralDisparityLeft = cv::Mat(m_cvImageHeight, disparityWidth, CV_16S);
    m_filteredDisparityRight = cv::Mat(m_cvImageHeight, disparityWidth, CV_16S);
    m_bilateralDisparityRight = cv::Mat(m_cvImageHeight, disparityWidth, CV_16S);
}


void DepthReconstruction::CreateDistortionMap()
{
    std::unique_lock writeLock(m_distortionParams.ReadWriteMutex);

    if (!m_distortionParams.UVDistortionMap.get())
    {
        m_distortionParams.UVDistortionMap = std::make_shared<std::vector<int16_t>>();
    }

    XrMatrix4x4f frameProjectionLeft, frameProjectionRight;

    {
        XrMatrix4x4f_Transpose(&frameProjectionLeft, &m_fishEyeProjectionLeft);
        XrMatrix4x4f_Transpose(&frameProjectionRight, &m_fishEyeProjectionRight);

        frameProjectionLeft.m[0] = -frameProjectionLeft.m[0] / (float)m_cameraFrameWidth;
        frameProjectionLeft.m[5] = frameProjectionLeft.m[5] / (float)m_cameraFrameHeight;
        frameProjectionLeft.m[8] = 1.0f - frameProjectionLeft.m[8] / (float)m_cameraFrameWidth;
        frameProjectionLeft.m[9] = -frameProjectionLeft.m[9] / (float)m_cameraFrameHeight;
        frameProjectionLeft.m[10] = 0.0f;
        frameProjectionLeft.m[11] = -1.0f;
        frameProjectionLeft.m[12] = 0.0f;
        frameProjectionLeft.m[13] = 0.0f;
        frameProjectionLeft.m[14] = NEAR_PROJECTION_DISTANCE;
        frameProjectionLeft.m[15] = 0.0f;

        frameProjectionRight.m[0] = -frameProjectionRight.m[0] / (float)m_cameraFrameWidth;
        frameProjectionRight.m[5] = frameProjectionRight.m[5] / (float)m_cameraFrameHeight;
        frameProjectionRight.m[8] = frameProjectionRight.m[8] / (float)m_cameraFrameWidth - 1.0f;
        frameProjectionRight.m[9] = -frameProjectionRight.m[9] / (float)m_cameraFrameHeight;
        frameProjectionRight.m[10] = 0.0f;
        frameProjectionRight.m[11] = -1.0f;
        frameProjectionRight.m[12] = 0.0f;
        frameProjectionRight.m[13] = 0.0f;
        frameProjectionRight.m[14] = NEAR_PROJECTION_DISTANCE;
        frameProjectionRight.m[15] = 0.0f;

        m_distortionParams.CameraProjectionUVNormLeft = frameProjectionLeft;
        m_distortionParams.CameraProjectionUVNormRight = frameProjectionRight;
    }

    {
        XrMatrix4x4f_Transpose(&frameProjectionLeft, &m_fishEyeProjectionLeft);
        XrMatrix4x4f_Transpose(&frameProjectionRight, &m_fishEyeProjectionRight);

        // Adjust camera space projection matrix to project to clip space.
        frameProjectionLeft.m[0] = 2.0f * frameProjectionLeft.m[0] / (float)m_cameraFrameWidth;
        frameProjectionLeft.m[5] = -2.0f * frameProjectionLeft.m[5] / (float)m_cameraFrameHeight;
        frameProjectionLeft.m[8] = (1.0f - 2.0f * frameProjectionLeft.m[8] / (float)m_cameraFrameWidth);
        frameProjectionLeft.m[9] = (1.0f - 2.0f * frameProjectionLeft.m[9] / (float)m_cameraFrameHeight);
        frameProjectionLeft.m[10] = 0.0f;
        frameProjectionLeft.m[11] = -1.0f;
        frameProjectionLeft.m[12] = 0.0f;
        frameProjectionLeft.m[13] = 0.0f;
        frameProjectionLeft.m[14] = -NEAR_PROJECTION_DISTANCE;
        frameProjectionLeft.m[15] = 0.0f;

        frameProjectionRight.m[0] = 2.0f * frameProjectionRight.m[0] / (float)m_cameraFrameWidth;
        frameProjectionRight.m[5] = -2.0f * frameProjectionRight.m[5] / (float)m_cameraFrameHeight;
        frameProjectionRight.m[8] = (1.0f - 2.0f * frameProjectionRight.m[8] / (float)m_cameraFrameWidth);
        frameProjectionRight.m[9] = (1.0f - 2.0f * frameProjectionRight.m[9] / (float)m_cameraFrameHeight);
        frameProjectionRight.m[10] = 0.0f;
        frameProjectionRight.m[11] = -1.0f;
        frameProjectionRight.m[12] = 0.0f;
        frameProjectionRight.m[13] = 0.0f;
        frameProjectionRight.m[14] = -NEAR_PROJECTION_DISTANCE;
        frameProjectionRight.m[15] = 0.0f;
    }

    m_distortionParams.CameraProjectionNDCLeft = frameProjectionLeft;
    m_distortionParams.CameraProjectionNDCRight = frameProjectionRight;
    m_distortionParams.RectifiedRotationLeft = ChangeBasisToFromOpenCV(m_rectifiedRotationLeft);
    m_distortionParams.RectifiedRotationRight = ChangeBasisToFromOpenCV(m_rectifiedRotationRight);

    m_distortionParams.FovScale = m_fovScale;

    m_distortionParams.UVDistortionMapSize = { m_cameraTextureWidth, m_cameraTextureHeight };

    std::vector<int16_t>& distMap = *m_distortionParams.UVDistortionMap.get();

    distMap.resize(m_cameraTextureHeight * m_cameraTextureWidth * 2);
    
    if (m_frameLayout == FrameLayout_StereoHorizontal)
    {
        float widthFactor = 32767.0f / (2.0f * m_cameraFrameWidth);
        float heightFactor = 32767.0f / (m_cameraFrameHeight);

        for (uint32_t y = 0; y < m_cameraTextureHeight; y++)
        {
            int rowStart = y * m_cameraTextureWidth * 2;

            for (uint32_t x = 0; x < m_cameraFrameWidth * 2; x += 2)
            {
                distMap[rowStart + x] = (int16_t)((m_leftMap1.at<float>(y, x / 2) - (x / 2.0f)) * widthFactor);
                distMap[rowStart + x + 1] = (int16_t)((m_leftMap2.at<float>(y, x / 2) - y) * heightFactor);
            }

            rowStart = y * m_cameraTextureWidth * 2 + m_cameraFrameWidth * 2;

            for (uint32_t x = 0; x < m_cameraFrameWidth * 2; x += 2)
            {
                distMap[rowStart + x] = (int16_t)((m_rightMap1.at<float>(y, x / 2) - (x / 2.0f)) * widthFactor);
                distMap[rowStart + x + 1] = (int16_t)((m_rightMap2.at<float>(y, x / 2) - y) * heightFactor);
            }
        }
    }
    else if (m_frameLayout == FrameLayout_StereoVertical)
    {
        float widthFactor = 32767.0f / (m_cameraFrameWidth);
        float heightFactor = 32767.0f / (2.0f * m_cameraFrameHeight);

        for (uint32_t y = 0; y < m_cameraFrameHeight; y++)
        {
            int rowStart = y * m_cameraTextureWidth * 2;

            for (uint32_t x = 0; x < m_cameraFrameWidth * 2; x += 2)
            {
                distMap[rowStart + x] = (int16_t)((m_rightMap1.at<float>(y, x / 2) - (x / 2.0f)) * widthFactor);
                distMap[rowStart + x + 1] = (int16_t)((m_rightMap2.at<float>(y, x / 2) - y) * heightFactor);
                
            }

            rowStart = m_cameraFrameHeight * m_cameraTextureWidth * 2 + y * m_cameraTextureWidth * 2;

            for (uint32_t x = 0; x < m_cameraFrameWidth * 2; x += 2)
            {
                distMap[rowStart + x] = (int16_t)((m_leftMap1.at<float>(y, x / 2) - (x / 2.0f)) * widthFactor);
                distMap[rowStart + x + 1] = (int16_t)((m_leftMap2.at<float>(y, x / 2) - y) * heightFactor);
            }
        }
    }
    else
    {
        float widthFactor = 32767.0f / (m_cameraFrameWidth);
        float heightFactor = 32767.0f / (m_cameraFrameHeight);

        for (uint32_t y = 0; y < m_cameraTextureHeight; y++)
        {
            int rowStart = y * m_cameraTextureWidth * 2;

            for (uint32_t x = 0; x < m_cameraFrameWidth * 2; x += 2)
            {
                distMap[rowStart + x] = (int16_t)((m_leftMap1.at<float>(y, x / 2) - (x / 2.0f)) * widthFactor);
                distMap[rowStart + x + 1] = (int16_t)((m_leftMap2.at<float>(y, x / 2) - y) * heightFactor);
            }
        }
    }

    m_asyncRenderer->QueueCopyUVDistortionParamters(m_distortionParams);
}





void DepthReconstruction::RunThread()
{
    std::this_thread::sleep_for(std::chrono::microseconds(100));

    while (m_bRunThread)
    {
        std::this_thread::yield();

        m_reconstructionTimer.StartPerfTimer();

        // Make local copies for consistency
        Config_Main mainConfig = m_configManager->GetConfig_Main();
        Config_Stereo stereoConfig = m_configManager->GetConfig_Stereo();
        Config_Camera cameraConfig = m_configManager->GetConfig_Camera();

        bool bCPUEstimation = (stereoConfig.StereoEstimationMode == StereoEstimation_SGBM) || !m_asyncRenderer->IsOpticalFlowEnabled();

        if (m_bCPUEstimation != bCPUEstimation ||
            m_maxDisparity != stereoConfig.StereoMaxDisparity ||
            m_downscaleFactor != stereoConfig.StereoDownscaleFactor ||
            m_fovScale != mainConfig.FieldOfViewScale ||
            m_bUseColor != stereoConfig.StereoUseColor ||
            m_bDisparityBothEyes != stereoConfig.StereoDisparityBothEyes)
        {
            m_bCPUEstimation = bCPUEstimation;
            m_maxDisparity = stereoConfig.StereoMaxDisparity;
            m_downscaleFactor = stereoConfig.StereoDownscaleFactor;
            m_fovScale = mainConfig.FieldOfViewScale;
            m_bUseColor = stereoConfig.StereoUseColor;
            m_bDisparityBothEyes = stereoConfig.StereoDisparityBothEyes;

            InitReconstruction();
        }

        if (m_bUseMulticore != stereoConfig.StereoUseMulticore)
        {
            m_bUseMulticore = stereoConfig.StereoUseMulticore;
            cv::setNumThreads(m_bUseMulticore ? -1 : 0);
        }

        FramePtr<CameraFrame> cameraFrame = m_cameraManager->AcquireCameraFrame();

        if (mainConfig.ProjectionMode != Projection_StereoReconstruction || mainConfig.DebugStereoReconstructionFreeze || !cameraFrame.HasFrame() || !m_hmdRenderParams->IsValid())
        {
            std::this_thread::sleep_for(std::chrono::microseconds(1000));
            continue;
        }

        if (!cameraFrame->bHasValidCPUFrame ||
            !cameraFrame->bHasValidGPUFrame ||
            cameraFrame->FrameLayout == FrameLayout_Mono ||
            cameraFrame->FrameSequence == m_lastFrameSequence ||
            cameraFrame->FrameSequence % (stereoConfig.StereoFrameSkip + 1) != 0)
        {
            std::this_thread::sleep_for(std::chrono::microseconds(100));
            continue;
        };
   

        cv::Mat* outputMatrixLeft = nullptr;
        cv::Mat* outputMatrixRight = nullptr;
        cv::Mat* outputConfMatrixLeft = nullptr;
        cv::Mat* outputConfMatrixRight = nullptr;

        if(m_bCPUEstimation)
        {
            if (!DecodeFrame(cameraFrame, stereoConfig))
            {
                continue;
            }

            EstimateStereoCPU(stereoConfig, &outputMatrixLeft, &outputMatrixRight, &outputConfMatrixLeft, &outputConfMatrixRight);
        }

        
        FramePtr<DepthFrame> depthFrame = m_depthFrameQueue.AcquireWrite();

        if (!depthFrame.HasFrame())
        {
            g_logger->warn("Depth reconstruction frame underrun!");
            std::this_thread::sleep_for(std::chrono::microseconds(100));
            continue;
        }

        if (depthFrame->DepthTextureIndex < 0)
        {
            depthFrame->DepthTextureIndex = m_depthFrameIndex++;
        }

        XrMatrix4x4f rectifiedRotationInvLeft;
        XrMatrix4x4f_Transpose(&rectifiedRotationInvLeft, &m_rectifiedRotationLeft);
        XrMatrix4x4f_Multiply(&depthFrame->DisparityViewToWorldLeft, &cameraFrame->CameraLeft.ViewToWorld, &rectifiedRotationInvLeft);

        if (m_bDisparityBothEyes)
        {
            XrMatrix4x4f rectifiedRotationInvRight;
            XrMatrix4x4f_Transpose(&rectifiedRotationInvRight, &m_rectifiedRotationRight);
            XrMatrix4x4f_Multiply(&depthFrame->DisparityViewToWorldRight, &cameraFrame->CameraRight.ViewToWorld, &rectifiedRotationInvRight);
        }
        else
        {
            depthFrame->DisparityViewToWorldRight = depthFrame->DisparityViewToWorldLeft;
        }

        depthFrame->CameraToHMDViewLeft = m_cameraRectViewToHMDViewLeft;
        depthFrame->CameraToHMDViewRight = m_cameraRectViewToHMDViewRight;

        XrMatrix4x4f hmdProjectionToHMDHeadView, hmdProjectionCameraToHmdView, cameraProjectionToView, cameraViewToProjection;

        XrMatrix4x4f hmdViewToProjectionNDC = m_hmdRenderParams->GetHMDViewToProjectionNDCMatrix(RenderEye_Left);
        XrMatrix4x4f hmdViewToProjectionNorm = m_hmdRenderParams->GetHMDViewToProjectionInfNormMatrix(RenderEye_Left);
        XrMatrix4x4f hmdHeadViewToHMDView = m_hmdRenderParams->GetHMDHeadToViewMatrix(RenderEye_Left);
        XrMatrix4x4f cameraViewToHMD = m_cameraManager->GetCameraViewToHMDTransform(RenderEye_Left);

        XrMatrix4x4f_Multiply(&depthFrame->HMDViewToProjectionNDCLeft, &hmdViewToProjectionNDC, &hmdHeadViewToHMDView);

        XrMatrix4x4f_Invert(&hmdProjectionToHMDHeadView, &depthFrame->HMDViewToProjectionNDCLeft);
        XrMatrix4x4f_Multiply(&depthFrame->HMDProjectionNDCToWorldLeft, &cameraFrame->HeadToWorld, &hmdProjectionToHMDHeadView);

        XrMatrix4x4f_Multiply(&cameraViewToProjection, &m_distortionParams.CameraProjectionUVNormLeft, &m_distortionParams.RectifiedRotationLeft);
        XrMatrix4x4f_Invert(&cameraProjectionToView, &cameraViewToProjection);
        XrMatrix4x4f_Multiply(&hmdProjectionCameraToHmdView, &m_cameraRectViewToHMDViewLeft, &cameraProjectionToView);
        XrMatrix4x4f_Multiply(&depthFrame->CameraProjectionUVNormToHMDProjectionUVNormLeft, &hmdViewToProjectionNorm, &hmdProjectionCameraToHmdView);



        hmdViewToProjectionNDC = m_hmdRenderParams->GetHMDViewToProjectionNDCMatrix(RenderEye_Right);
        hmdViewToProjectionNorm = m_hmdRenderParams->GetHMDViewToProjectionInfNormMatrix(RenderEye_Right);
        hmdHeadViewToHMDView = m_hmdRenderParams->GetHMDHeadToViewMatrix(RenderEye_Right);
        cameraViewToHMD = m_cameraManager->GetCameraViewToHMDTransform(RenderEye_Right);

        XrMatrix4x4f_Multiply(&depthFrame->HMDViewToProjectionNDCRight, &hmdViewToProjectionNDC, &hmdHeadViewToHMDView);

        XrMatrix4x4f_Invert(&hmdProjectionToHMDHeadView, &depthFrame->HMDViewToProjectionNDCRight);
        XrMatrix4x4f_Multiply(&depthFrame->HMDProjectionNDCToWorldRight, &cameraFrame->HeadToWorld, &hmdProjectionToHMDHeadView);
            
        XrMatrix4x4f_Multiply(&cameraViewToProjection, &m_distortionParams.CameraProjectionUVNormRight, &m_distortionParams.RectifiedRotationRight);
        XrMatrix4x4f_Invert(&cameraProjectionToView, &cameraViewToProjection);
        XrMatrix4x4f_Multiply(&hmdProjectionCameraToHmdView, &m_cameraRectViewToHMDViewRight, &cameraProjectionToView);
        XrMatrix4x4f_Multiply(&depthFrame->CameraProjectionUVNormToHMDProjectionUVNormRight, &hmdViewToProjectionNorm, &hmdProjectionCameraToHmdView);


 
        int outputScale = stereoConfig.StereoFilteringBilateral_Enable ? stereoConfig.StereoFilteringBilateral_OutputScale : 1;


        // Precompute disparity-to-depth scaling factors for the shader inputs.
        depthFrame->DisparityToDepth = m_disparityToDepth;
        depthFrame->DisparityToDepth.m[0] *= (float)m_cvImageWidth;
        depthFrame->DisparityToDepth.m[5] *= -(float)m_cvImageHeight;
        depthFrame->DisparityToDepth.m[12] /= (float)m_downscaleFactor;
        depthFrame->DisparityToDepth.m[13] /= -(float)m_downscaleFactor;
        depthFrame->DisparityToDepth.m[14] /= -(float)m_downscaleFactor;
        // Convert z to int16 range with 4 bit fixed decimal: 65536 / 2 / 16 = 2048
        depthFrame->DisparityToDepth.m[11] *= 2048.0f;

        depthFrame->InputDisparityTextureSize = { m_cvImageWidth * 2, m_cvImageHeight };
        depthFrame->OutputDepthTextureSize =
            { m_cvImageWidth * 2 * outputScale, m_cvImageHeight * outputScale };
        depthFrame->CameraFrameTextureSize = { m_cameraFrameWidth * 2, m_cameraFrameHeight };
        depthFrame->DisparityDownscaleFactor = (float)m_downscaleFactor / outputScale;
        depthFrame->FrameSequence = (depthFrame->FrameSequence + 1) % 16;

        depthFrame->FrameExposureTimestamp = cameraFrame->FrameExposureTimestamp;

        depthFrame->PreviousFrameDeltaTSeconds = m_bHasPrevFrameTimestamp ?
            (float)GetPerfTimeDiffSeconds(m_prevFrameTimestamp, depthFrame->FrameExposureTimestamp) : 0;

        m_bHasPrevFrameTimestamp = true;
        m_prevFrameTimestamp = depthFrame->FrameExposureTimestamp;        

        depthFrame->MinDisparity = stereoConfig.StereoMinDisparity * 16;
        depthFrame->MaxDisparity = m_maxDisparity * 16;
        depthFrame->bRightEyeDisparityInverted = m_bDisparityBothEyes;
        depthFrame->bIsValid = true;
        depthFrame->bCameraIPDGreaterThanHMD = m_cameraIPD > m_hmdRenderParams->GetHMDIPD();
        

        m_reconstructionTimer.EndPerfTimer();
        



        m_renderTimer.StartPerfTimer();


        if (!m_asyncRenderer->BeginRender(depthFrame.GetSharedPointer(), stereoConfig))
        {
            std::this_thread::sleep_for(std::chrono::microseconds(1000));
            continue;
        }


        // Write disparity and confidence to texture
        if (m_bCPUEstimation)
        {
            int numDisparities = m_maxDisparity - stereoConfig.StereoMinDisparity;

            cv::Rect copySrcRegion = cv::Rect(numDisparities, 0, m_cvImageWidth, m_cvImageHeight);

            m_outputDisparityBuffer.resize(m_cvImageHeight * 2 * m_cvImageWidth * 4);

            m_outputDispConf = cv::Mat(m_cvImageHeight, m_cvImageWidth * 2, CV_16SC2, m_outputDisparityBuffer.data());

            m_outputDispConfLeft = m_outputDispConf(cv::Rect(0, 0, m_cvImageWidth, m_cvImageHeight));
            m_outputDispConfRight = m_outputDispConf(cv::Rect(m_cvImageWidth, 0, m_cvImageWidth, m_cvImageHeight));

            m_outputChannelsLeft[0] = (*outputMatrixLeft)(copySrcRegion);
            m_outputChannelsLeft[1].resize(m_cvImageHeight * m_cvImageWidth * 2);

            m_outputChannelsRight[0] = (*outputMatrixRight)(copySrcRegion);
            m_outputChannelsRight[1].resize(m_cvImageHeight * m_cvImageWidth * 2);

            // Copy confidence
            if (stereoConfig.StereoFilteringWLS_Enable)
            {
                float confFactor = stereoConfig.StereoFilteringWLS_Enable ? 32767.0f / 255.0f : 32767.0f;

                if ((uint32_t)outputConfMatrixLeft->size().width >= m_cvImageWidth + numDisparities)
                {
                    (*outputConfMatrixLeft)(copySrcRegion).convertTo(m_outputChannelsLeft[1], CV_16S, confFactor);

                    if (!m_bDisparityBothEyes)
                    {
                        (*outputConfMatrixLeft)(copySrcRegion).convertTo(m_outputChannelsRight[1], CV_16S, confFactor);
                    }
                }
                else
                {
                    m_outputChannelsLeft[1] = cv::Mat::zeros(m_cvImageHeight, m_cvImageWidth, CV_16S);

                    if (!m_bDisparityBothEyes)
                    {
                        m_outputChannelsRight[1] = cv::Mat::zeros(m_cvImageHeight, m_cvImageWidth, CV_16S);
                    }
                }

                if (m_bDisparityBothEyes)
                {
                    if ((uint32_t)(*outputConfMatrixRight).size().width >= m_cvImageWidth + numDisparities)
                    {
                        (*outputConfMatrixRight)(copySrcRegion).convertTo(m_outputChannelsRight[1], CV_16S, confFactor);
                    }
                    else
                    {
                        m_outputChannelsRight[1] = cv::Mat::zeros(m_cvImageHeight, m_cvImageWidth, CV_16S);
                    }
                }
            }
            else
            {
                m_outputChannelsLeft[1] = cv::Mat::zeros(m_cvImageHeight, m_cvImageWidth, CV_16S);
                m_outputChannelsRight[1] = cv::Mat::zeros(m_cvImageHeight, m_cvImageWidth, CV_16S);
            }

            cv::merge(m_outputChannelsLeft, 2, m_outputDispConfLeft);
            cv::merge(m_outputChannelsRight, 2, m_outputDispConfRight);

            m_asyncRenderer->CopyDisparityToGPU(m_outputDisparityBuffer);
        }

        m_asyncRenderer->Render(depthFrame.GetSharedPointer(), mainConfig, stereoConfig, cameraFrame->GPUFrameTextureIndex);

        depthFrame.CommitWrite();
        

        if (m_bCPUEstimation && mainConfig.DebugTexture != DebugTexture_None)
        {
            WriteCPUDebugTextures(mainConfig, stereoConfig, outputMatrixLeft, outputMatrixRight);
        }
        
        m_renderTimer.EndPerfTimer();
    }
}





bool DepthReconstruction::DecodeFrame(FramePtr<CameraFrame>& cameraFrame, Config_Stereo& stereoConfig)
{
    cv::Rect frameROILeft, frameROIRight;

    if (m_frameLayout == FrameLayout_StereoHorizontal)
    {
        frameROILeft = cv::Rect(0, 0, m_cameraFrameWidth, m_cameraFrameHeight);
        frameROIRight = cv::Rect(m_cameraFrameWidth, 0, m_cameraFrameWidth, m_cameraFrameHeight);
    }
    else if (m_frameLayout == FrameLayout_StereoVertical)
    {
        frameROILeft = cv::Rect(0, m_cameraFrameHeight, m_cameraFrameWidth, m_cameraFrameHeight);
        frameROIRight = cv::Rect(0, 0, m_cameraFrameWidth, m_cameraFrameHeight);
    }

    int frameMinMemSize = m_cameraTextureHeight * m_cameraTextureWidth * 4;

    if (cameraFrame->bCPUFrameIsRaw)
    {
        switch (cameraFrame->RawCPUFrameFormat)
        {
        case FrameFormat_RGB24:
            frameMinMemSize = cameraFrame->RawCPUFrameSize.width * cameraFrame->RawCPUFrameSize.height * 3;
            break;

        case FrameFormat_RAW10:
        case FrameFormat_YUYV16:
        case FrameFormat_BAYER16BG:
            frameMinMemSize = cameraFrame->RawCPUFrameSize.width * cameraFrame->RawCPUFrameSize.height * 2;
            break;

        case FrameFormat_NV12:
        case FrameFormat_NV12_2:
            frameMinMemSize = cameraFrame->RawCPUFrameSize.width * cameraFrame->RawCPUFrameSize.height * 12 / 8;
            break;

        case FrameFormat_MJPEG:
            frameMinMemSize = 1;
            break;

        case FrameFormat_RGBX32:
        default:
            frameMinMemSize = cameraFrame->RawCPUFrameSize.width * cameraFrame->RawCPUFrameSize.height * 4;
        }
    }

    if (cameraFrame->CPUFrameBuffer->size() < frameMinMemSize)
    {
        std::this_thread::sleep_for(std::chrono::microseconds(100));
        return false;
    }

    m_lastFrameSequence = cameraFrame->FrameSequence;

    //viewToWorldLeft = cameraFrame->CameraLeft.ViewToWorld;
    //viewToWorldRight = cameraFrame->CameraRight.ViewToWorld;
    //frameTimestamp = cameraFrame->FrameExposureTimestamp;

    if (cameraFrame->bCPUFrameIsRaw)
    {
        switch (cameraFrame->RawCPUFrameFormat)
        {
        case FrameFormat_RGBX32:
        {
            m_inputFrame = cv::Mat(cameraFrame->RawCPUFrameSize.height, cameraFrame->RawCPUFrameSize.width, CV_8UC4, cameraFrame->CPUFrameBuffer->data());

            if (m_bUseColor)
            {
                cv::cvtColor(m_inputFrame(frameROILeft), m_inputFrameLeft, cv::COLOR_RGBA2RGB);
                cv::cvtColor(m_inputFrame(frameROIRight), m_inputFrameRight, cv::COLOR_RGBA2RGB);
            }
            else
            {
                cv::cvtColor(m_inputFrame(frameROILeft), m_inputFrameLeft, cv::COLOR_RGBA2GRAY);
                cv::cvtColor(m_inputFrame(frameROIRight), m_inputFrameRight, cv::COLOR_RGBA2GRAY);
            }
            break;
        }
        case FrameFormat_RGB24:
        {
            m_inputFrame = cv::Mat(cameraFrame->RawCPUFrameSize.height, cameraFrame->RawCPUFrameSize.width, CV_8UC3, cameraFrame->CPUFrameBuffer->data());

            if (m_bUseColor)
            {
                m_inputFrame(frameROILeft).copyTo(m_inputFrameLeft);
                m_inputFrame(frameROIRight).copyTo(m_inputFrameRight);
            }
            else
            {
                cv::cvtColor(m_inputFrame(frameROILeft), m_inputFrameLeft, cv::COLOR_RGB2GRAY);
                cv::cvtColor(m_inputFrame(frameROIRight), m_inputFrameRight, cv::COLOR_RGB2GRAY);
            }
            break;
        }
        case FrameFormat_YUYV16:
        {
            m_inputFrame = cv::Mat(cameraFrame->RawCPUFrameSize.height, cameraFrame->RawCPUFrameSize.width, CV_8UC2, cameraFrame->CPUFrameBuffer->data());

            if (m_bUseColor)
            {
                // Note: Does not properly convert limited to full color range.

                cv::cvtColor(m_inputFrame(frameROILeft), m_inputFrameLeft, cv::COLOR_YUV2RGB_YUY2);
                cv::cvtColor(m_inputFrame(frameROIRight), m_inputFrameRight, cv::COLOR_YUV2RGB_YUY2);
            }
            else
            {
                // Convert to full range if the rectification is filtered for higher resolution in gradients.
                if (stereoConfig.StereoRectificationFiltering)
                {
                    m_inputFrameRawIntermediate = cv::Mat(m_cameraTextureHeight, m_cameraTextureWidth, CV_8U);
                    cv::cvtColor(m_inputFrame, m_inputFrameRawIntermediate, cv::COLOR_YUV2GRAY_YUY2);

                    m_inputFrameRawIntermediate(frameROILeft).convertTo(m_inputFrameLeft, CV_8U, 256.0 / 219.0, -(16.0 / 219.0));
                    m_inputFrameRawIntermediate(frameROIRight).convertTo(m_inputFrameRight, CV_8U, 256.0 / 219.0, -(16.0 / 219.0));
                }
                else
                {
                    cv::cvtColor(m_inputFrame(frameROILeft), m_inputFrameLeft, cv::COLOR_YUV2GRAY_YUY2);
                    cv::cvtColor(m_inputFrame(frameROIRight), m_inputFrameRight, cv::COLOR_YUV2GRAY_YUY2);
                }
            }
            break;
        }
        case FrameFormat_NV12:
        {
            m_inputFrame = cv::Mat(cameraFrame->RawCPUFrameSize.height, cameraFrame->RawCPUFrameSize.width, CV_8UC1, cameraFrame->CPUFrameBuffer->data());

            m_inputFrameRawIntermediate = cv::Mat(m_cameraTextureHeight, m_cameraTextureWidth, CV_8UC3);

            cv::cvtColor(m_inputFrame, m_inputFrameRawIntermediate, cv::COLOR_YUV2RGB_NV12);

            if (m_bUseColor)
            {
                m_inputFrameRawIntermediate(frameROILeft).copyTo(m_inputFrameLeft);
                m_inputFrameRawIntermediate(frameROIRight).copyTo(m_inputFrameRight);
            }
            else
            {
                cv::cvtColor(m_inputFrameRawIntermediate(frameROILeft), m_inputFrameLeft, cv::COLOR_RGB2GRAY);
                cv::cvtColor(m_inputFrameRawIntermediate(frameROIRight), m_inputFrameRight, cv::COLOR_RGB2GRAY);
            }
            break;
        }
        case FrameFormat_BAYER16BG:
        {
            m_inputFrame = cv::Mat(cameraFrame->RawCPUFrameSize.height, cameraFrame->RawCPUFrameSize.width, CV_16UC1, cameraFrame->CPUFrameBuffer->data());

            if (m_bUseColor)
            {
                cv::cvtColor(m_inputFrame(frameROILeft), m_inputFrameLeft, cv::COLOR_BayerBG2RGB);
                cv::cvtColor(m_inputFrame(frameROIRight), m_inputFrameRight, cv::COLOR_BayerBG2RGB);
            }
            else
            {
                cv::cvtColor(m_inputFrame(frameROILeft), m_inputFrameLeft, cv::COLOR_BayerBG2GRAY);
                cv::cvtColor(m_inputFrame(frameROIRight), m_inputFrameRight, cv::COLOR_BayerBG2GRAY);
            }
            break;
        }
        case FrameFormat_MJPEG:
        {
            m_inputFrame = cv::imdecode(*cameraFrame->CPUFrameBuffer.get(), cv::IMREAD_COLOR, &m_rawInputFrame);

            if (m_inputFrame.empty())
            {
                g_logger->warn("Falied to decode MJPEG camera frame!");
                std::this_thread::sleep_for(std::chrono::microseconds(100));

                return false;

            }

            if (m_bUseColor)
            {
                cv::cvtColor(m_inputFrame(frameROILeft), m_inputFrameLeft, cv::COLOR_BGR2RGB);
                cv::cvtColor(m_inputFrame(frameROIRight), m_inputFrameRight, cv::COLOR_BGR2RGB);
            }
            else
            {
                cv::cvtColor(m_inputFrame(frameROILeft), m_inputFrameLeft, cv::COLOR_BGR2GRAY);
                cv::cvtColor(m_inputFrame(frameROIRight), m_inputFrameRight, cv::COLOR_BGR2GRAY);
            }
            break;
        }

        case FrameFormat_RAW10: // TODO
        case FrameFormat_NV12_2: // TODO
        default:
        {
            std::this_thread::sleep_for(std::chrono::microseconds(100));
            return false;
        }
        }
    }
    else
    {
        m_inputFrame = cv::Mat(m_cameraTextureHeight, m_cameraTextureWidth, CV_8UC4, cameraFrame->CPUFrameBuffer->data());

        if (m_bUseColor)
        {
            cv::cvtColor(m_inputFrame(frameROILeft), m_inputFrameLeft, cv::COLOR_RGBA2RGB);
            cv::cvtColor(m_inputFrame(frameROIRight), m_inputFrameRight, cv::COLOR_RGBA2RGB);
        }
        else if (stereoConfig.StereoUseBWInputAlpha)
        {
            // Uses B&W image in alpha channel of distorted frames, unsure if all headsets support this.
            m_inputAlphaLeft = m_inputFrame(frameROILeft);
            m_inputAlphaRight = m_inputFrame(frameROIRight);
            int fromTo[2] = { 3, 0 };
            cv::mixChannels(&m_inputAlphaLeft, 1, &m_inputFrameLeft, 1, fromTo, 1);
            cv::mixChannels(&m_inputAlphaRight, 1, &m_inputFrameRight, 1, fromTo, 1);
        }
        else
        {
            cv::cvtColor(m_inputFrame(frameROILeft), m_inputFrameLeft, cv::COLOR_RGBA2GRAY);
            cv::cvtColor(m_inputFrame(frameROIRight), m_inputFrameRight, cv::COLOR_RGBA2GRAY);
        }
    }

    return true;
}





void DepthReconstruction::EstimateStereoCPU(Config_Stereo& stereoConfig, cv::Mat** outputMatrixLeft, cv::Mat** outputMatrixRight, cv::Mat** outputConfMatrixLeft, cv::Mat** outputConfMatrixRight)
{
    {
        int filter = stereoConfig.StereoRectificationFiltering ? CV_INTER_LINEAR : CV_INTER_NN;

        cv::remap(m_inputFrameLeft, m_rectifiedFrameLeft, m_leftMap1, m_leftMap2, filter, cv::BORDER_CONSTANT);
        cv::remap(m_inputFrameRight, m_rectifiedFrameRight, m_rightMap1, m_rightMap2, filter, cv::BORDER_CONSTANT);


        int minDisparity = stereoConfig.StereoMinDisparity;
        int numDisparities = m_maxDisparity - stereoConfig.StereoMinDisparity;

        m_scaledFrameLeft = m_scaledExtFrameLeft(cv::Rect(numDisparities, 0, m_cvImageWidth, m_cvImageHeight));
        m_scaledFrameRight = m_scaledExtFrameRight(cv::Rect(numDisparities, 0, m_cvImageWidth, m_cvImageHeight));

        int resizeFilter = m_downscaleFactor > 2 ? CV_INTER_AREA : CV_INTER_LINEAR;

        cv::resize(m_rectifiedFrameLeft, m_scaledFrameLeft, cv::Size(m_cvImageWidth, m_cvImageHeight), 0.0, 0.0, resizeFilter);
        cv::resize(m_rectifiedFrameRight, m_scaledFrameRight, cv::Size(m_cvImageWidth, m_cvImageHeight), 0.0, 0.0, resizeFilter);

        int filterMultiplier = stereoConfig.StereoBlockSize * stereoConfig.StereoBlockSize;
        int speckleRange = stereoConfig.StereoSGBM_SpeckleWindowSize > 0 ? stereoConfig.StereoSGBM_SpeckleRange : 0;

        m_stereoLeftMatcher = cv::StereoSGBM::create(minDisparity, numDisparities, stereoConfig.StereoBlockSize,
            stereoConfig.StereoSGBM_P1 * filterMultiplier, stereoConfig.StereoSGBM_P2 * filterMultiplier, stereoConfig.StereoSGBM_DispMaxDiff,
            stereoConfig.StereoSGBM_PreFilterCap, stereoConfig.StereoSGBM_UniquenessRatio,
            stereoConfig.StereoSGBM_SpeckleWindowSize, speckleRange,
            (int)stereoConfig.StereoSGBM_Mode);

        m_stereoLeftMatcher->compute(m_scaledExtFrameLeft, m_scaledExtFrameRight, m_rawDisparityLeft);

        


        if (m_bDisparityBothEyes)
        {
            m_stereoRightMatcher = cv::StereoSGBM::create(-m_maxDisparity, numDisparities, stereoConfig.StereoBlockSize,
                stereoConfig.StereoSGBM_P1 * filterMultiplier, stereoConfig.StereoSGBM_P2 * filterMultiplier, stereoConfig.StereoSGBM_DispMaxDiff,
                stereoConfig.StereoSGBM_PreFilterCap, stereoConfig.StereoSGBM_UniquenessRatio,
                stereoConfig.StereoSGBM_SpeckleWindowSize, speckleRange,
                (int)stereoConfig.StereoSGBM_Mode);

            m_stereoRightMatcher->compute(m_scaledExtFrameRight, m_scaledExtFrameLeft, m_rawDisparityRight);

            *outputMatrixLeft = &m_rawDisparityLeft;
            *outputMatrixRight = &m_rawDisparityRight;

            *outputConfMatrixLeft = &m_confidenceLeft;
            *outputConfMatrixRight = &m_confidenceRight;
        }
        else
        {
            *outputMatrixLeft = &m_rawDisparityLeft;
            *outputMatrixRight = &m_rawDisparityLeft;

            *outputConfMatrixLeft = &m_confidenceLeft;
            *outputConfMatrixRight = &m_confidenceLeft;
        }


        if (stereoConfig.StereoFilteringWLS_Enable)
        {
            cv::Rect leftROI = cv::Rect(0, 0, m_cvImageWidth + numDisparities, m_cvImageHeight);

            if (!m_bDisparityBothEyes)
            {
                m_stereoRightMatcher = cv::ximgproc::createRightMatcher(m_stereoLeftMatcher);

                m_stereoRightMatcher->compute(m_scaledExtFrameRight, m_scaledExtFrameLeft, m_rawDisparityRight);

                leftROI = cv::Rect();
            }

            m_wlsFilterLeft = cv::ximgproc::createDisparityWLSFilter(m_stereoLeftMatcher);

            m_wlsFilterLeft->setLambda(stereoConfig.StereoFilteringWLS_Lambda);
            m_wlsFilterLeft->setSigmaColor(stereoConfig.StereoFilteringWLS_Sigma);
            m_wlsFilterLeft->setDepthDiscontinuityRadius((int)ceil(stereoConfig.StereoFilteringWLS_ConfidenceRadius * stereoConfig.StereoBlockSize));

            m_wlsFilterLeft->filter(m_rawDisparityLeft, m_scaledExtFrameLeft, m_filteredDisparityLeft, m_rawDisparityRight, leftROI, m_scaledExtFrameRight);


            if (m_bDisparityBothEyes)
            {
                m_wlsFilterRight = cv::ximgproc::createDisparityWLSFilter(m_stereoRightMatcher);

                m_wlsFilterRight->setLambda(stereoConfig.StereoFilteringWLS_Lambda);
                m_wlsFilterRight->setSigmaColor(stereoConfig.StereoFilteringWLS_Sigma);
                m_wlsFilterRight->setDepthDiscontinuityRadius((int)ceil(stereoConfig.StereoFilteringWLS_ConfidenceRadius * stereoConfig.StereoBlockSize));
                cv::Rect filterROI = cv::Rect(0, 0, m_cvImageWidth + numDisparities, m_cvImageHeight);

                m_wlsFilterRight->filter(m_rawDisparityRight, m_scaledExtFrameRight, m_filteredDisparityRight, m_rawDisparityLeft, filterROI, m_scaledExtFrameLeft);

                m_confidenceLeft = m_wlsFilterLeft->getConfidenceMap();
                m_confidenceRight = m_wlsFilterRight->getConfidenceMap();

                *outputMatrixLeft = &m_filteredDisparityLeft;
                *outputMatrixRight = &m_filteredDisparityRight;
            }
            else
            {
                m_confidenceLeft = m_wlsFilterLeft->getConfidenceMap();
                m_confidenceRight = m_wlsFilterLeft->getConfidenceMap();

                *outputMatrixLeft = &m_filteredDisparityLeft;
                *outputMatrixRight = &m_filteredDisparityLeft;
            }
        }
    }
}





void DepthReconstruction::WriteCPUDebugTextures(Config_Main& mainConfig, Config_Stereo& stereoConfig, cv::Mat* outputMatrixLeft, cv::Mat* outputMatrixRight)
{
    DebugTexture& texture = m_configManager->GetDebugTexture();
    std::lock_guard<std::mutex> writelock(texture.RWMutex);

    if (mainConfig.DebugTexture == DebugTexture_Disparity)
    {
        if (texture.CurrentTexture != DebugTexture_Disparity)
        {
            texture.Texture = std::vector<uint8_t>();
            texture.Texture.resize(m_cvImageWidth * 2 * m_cvImageHeight * sizeof(uint16_t));
        }
        cv::Mat debugTextureMat(m_cvImageHeight, m_cvImageWidth * 2, CV_16S, texture.Texture.data());

        cv::Mat left = debugTextureMat(cv::Rect(0, 0, m_cvImageWidth, m_cvImageHeight));
        cv::Mat right = debugTextureMat(cv::Rect(m_cvImageWidth, 0, m_cvImageWidth, m_cvImageHeight));

        int numDisparities = m_maxDisparity - stereoConfig.StereoMinDisparity;

        (*outputMatrixLeft)(cv::Rect(numDisparities, 0, m_cvImageWidth, m_cvImageHeight)).convertTo(left, CV_16S);

        cv::Mat rightFlip;
        (*outputMatrixRight)(cv::Rect(numDisparities, 0, m_cvImageWidth, m_cvImageHeight)).copyTo(rightFlip);

        rightFlip.convertTo(right, CV_16S);

        debugTextureMat *= 8;

        if (texture.TextureSize.width != m_cvImageWidth || texture.TextureSize.height != m_cvImageHeight)
        {
            texture.bDimensionsUpdated = true;
        }

        texture.TextureSize.width = m_cvImageWidth * 2;
        texture.TextureSize.height = m_cvImageHeight;
        texture.PixelSize = sizeof(uint16_t);
        texture.Format = DebugTextureFormat_R16S;
        texture.CurrentTexture = DebugTexture_Disparity;

    }
    else if (mainConfig.DebugTexture == DebugTexture_Confidence)
    {
        if (texture.CurrentTexture != DebugTexture_Confidence)
        {
            texture.Texture = std::vector<uint8_t>();
            texture.Texture.resize(m_cvImageWidth * 2 * m_cvImageHeight * sizeof(uint16_t));
        }
        cv::Mat debugTextureMat(m_cvImageHeight, m_cvImageWidth * 2, CV_8U, texture.Texture.data());

        cv::Mat left = debugTextureMat(cv::Rect(0, 0, m_cvImageWidth, m_cvImageHeight));
        cv::Mat right = debugTextureMat(cv::Rect(m_cvImageWidth, 0, m_cvImageWidth, m_cvImageHeight));

        if (stereoConfig.StereoFilteringWLS_Enable)
        {
            m_confidenceLeft = m_wlsFilterLeft->getConfidenceMap();
            if (m_bDisparityBothEyes)
            {
                m_confidenceRight = m_wlsFilterRight->getConfidenceMap();
            }
            else
            {
                m_confidenceRight = m_wlsFilterLeft->getConfidenceMap();
            }
        }

        int numDisparities = m_maxDisparity - stereoConfig.StereoMinDisparity;

        if ((uint32_t)m_confidenceLeft.size().width >= m_cvImageWidth + numDisparities)
        {
            m_confidenceLeft(cv::Rect(numDisparities, 0, m_cvImageWidth, m_cvImageHeight)).convertTo(left, CV_8U);
        }
        if ((uint32_t)m_confidenceRight.size().width >= m_cvImageWidth + numDisparities)
        {
            m_confidenceRight(cv::Rect(numDisparities, 0, m_cvImageWidth, m_cvImageHeight)).convertTo(right, CV_8U);
        }

        if (texture.TextureSize.width != m_cvImageWidth || texture.TextureSize.height != m_cvImageHeight)
        {
            texture.bDimensionsUpdated = true;
        }

        texture.TextureSize.width = m_cvImageWidth * 2;
        texture.TextureSize.height = m_cvImageHeight;
        texture.PixelSize = sizeof(uint8_t);
        texture.Format = DebugTextureFormat_R8;
        texture.CurrentTexture = DebugTexture_Confidence;
    }
}
