
#version 450

#ifndef VULKAN // To make the VS GLSL extension shut up
#extension GL_KHR_vulkan_glsl: enable
#endif

#define SEARCH_DIST 16

layout(constant_id = 0) const int g_minDisparity = 0;
layout(constant_id = 1) const int g_maxDisparity = 96 * 16;
layout(constant_id = 2) const float g_minZ = 0.05;
layout(constant_id = 3) const bool g_bRightEyeInputDisparityInverted = false;
layout(constant_id = 4) const bool g_bRightEyeOutputDisparityInverted = false;
layout(constant_id = 5) const bool g_bUseInputConfidence = true;
layout(constant_id = 6) const bool g_bUseHistoryMotionVectors = false;
layout(constant_id = 7) const int g_disparityBilateralDistance = 5;
layout(constant_id = 8) const int g_depthBilateralDistance = 2;

layout(push_constant, std140 ) uniform csConstantBuffer
{
    bool bHasInputConfidence;
    bool bDoCrossEye;
    bool bUseDepthHistory;
    uint DispBilateralDisparityCutoff;
    float DispBilateralJointInfluence;
    int EdgeEnhanceDisparityTreshold;
    float EdgeEnhanceLumaTreshold;
    float EdgeEnhanceChromaTreshold;

} g_push;


layout( binding = 4, rg16i ) uniform iimage2D g_dispconf;

 

layout( local_size_x = 16, local_size_y = 16, local_size_z = 1 ) in;

void main()
{
    ivec2 inSize = imageSize(g_dispconf);
    int frameWidth = inSize.x / 2;
    int frameSide = int(gl_WorkGroupID.z);

    // Offset to not run near edges.
    ivec2 framePos = ivec2(gl_GlobalInvocationID.xy) + ivec2(SEARCH_DIST, 0);
    ivec2 dispPos = framePos + ivec2(frameWidth * frameSide, 0);

    // Don't process outside image boundary.
    if(dispPos.x >= inSize.x || dispPos.y >= inSize.y)
    {
        return;
    }

    int invFactor = (g_bRightEyeInputDisparityInverted && frameSide == 1) ? -1 : 1;

    ivec2 dispConf = imageLoad(g_dispconf, dispPos).xy;
    int disparity = dispConf.x * invFactor;
    int confidence = dispConf.y;

    
    if(confidence >= -1 && disparity > g_minDisparity && disparity < g_maxDisparity)
    {
        return;
    }
       

    // Attempt to find valid pixels on left and right side, and pick the one in the background.
    // If only one side is found, keep the pixel in mind for subsequent iterations.
    // Using confidence -2 and below to indicate unreliable pixels for multiple iterations.
    
    int minDisp = g_maxDisparity;
    bool bFoundLeft = false;
    bool bFoundRight = false;

    for(int x = 1; x <= SEARCH_DIST; x++)
    {
        if(!bFoundLeft)
        {
            ivec2 dispConfLeft = imageLoad(g_dispconf, dispPos + ivec2(-x, 0)).xy;
            int disparityLeft = dispConfLeft.x * invFactor;
            int confidenceLeft = dispConfLeft.y;

            if(disparityLeft > g_minDisparity && disparityLeft < g_maxDisparity)
            {
                minDisp = min(disparityLeft, minDisp);

                if(confidenceLeft >= -1)
                {
                    bFoundLeft = true;
                }
            }
        }

        if(!bFoundRight)
        {
            ivec2 dispConfRight = imageLoad(g_dispconf, dispPos + ivec2(x, 0)).xy;
            int disparityRight = dispConfRight.x * invFactor;
            int confidenceRight = dispConfRight.y;

            if(disparityRight > g_minDisparity && disparityRight < g_maxDisparity)
            {
                minDisp = min(disparityRight, minDisp);

                if(confidenceRight >= -1)
                {
                    bFoundRight = true;
                }
            }
        }

        if(bFoundLeft && bFoundRight)
        {
            imageStore(g_dispconf, dispPos, ivec4(minDisp * invFactor, -1, 0, 0));
            return;
        }
    }

    if(minDisp < g_maxDisparity)
    {
        imageStore(g_dispconf, dispPos, ivec4(minDisp * invFactor, -3, 0, 0));
    }
}
