
#ifndef _COMMON_VS_INCLUDED
#define _COMMON_VS_INCLUDED

cbuffer vsViewConstantBuffer : register(b0)
{
    float4x4 g_worldToHMDProjection;
    float4x4 g_HMDProjectionToWorld;
    float4x4 g_prevHMDFrame_WorldToHMDProjection;
    float4x4 g_prevCameraFrame_WorldToHMDProjection;
    float4 g_depthUVBounds;
    float3 g_projectionOriginWorld;
    float g_projectionDistance;
    float g_floorHeightOffset;
    float g_cameraBlendWeight;
    int g_cameraViewIndex;
};

cbuffer vsPassConstantBuffer : register(b1)
{
    float4x4 g_worldToCameraFrameProjectionUVNormLeft;
	float4x4 g_worldToCameraFrameProjectionUVNormRight;
	float4x4 g_depthFrameProjectionToWorldLeft;
	float4x4 g_depthFrameProjectionToWorldRight;
    
    uint2 g_depthTextureSize;
    float g_depthDownscaleFactor;
    float g_cutoutFactor;
    float g_cutoutOffset;
    float g_cutoutFilterWidth;
    int g_depthFilterWidth;
    float g_depthFilterConfidenceCutout;
    bool g_bFindDiscontinuities;
    bool g_bUseDepthTemporalFilter;
    float g_depthFoldStrength;
	float g_depthFoldTreshold;
    float g_occlusionSampleOffsetFactor;
    int g_occlusionSampleOffsetBorderShift;
    bool g_bUseMotionVectors;
    float g_motionVectorTimeFactor;
};

#endif //_COMMON_VS_INCLUDED
