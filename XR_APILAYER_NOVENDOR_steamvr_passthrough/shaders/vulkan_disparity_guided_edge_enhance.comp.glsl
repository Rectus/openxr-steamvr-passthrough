
#version 450

#ifndef VULKAN // To make the VS GLSL extension shut up
#extension GL_KHR_vulkan_glsl: enable
#endif

#define SEARCH_DIST 8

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
layout( binding = 10, rgba8 ) uniform image2DArray g_rectifiedFrame;


vec3 SRGBToLinear(in vec3 sRGB)
{
    vec3 linearRGB;

    linearRGB.r = sRGB.r <= 0.04045 ? sRGB.r / 12.92 : pow((sRGB.r + 0.055) / 1.055, 2.4);
    linearRGB.g = sRGB.g <= 0.04045 ? sRGB.g / 12.92 : pow((sRGB.g + 0.055) / 1.055, 2.4);
    linearRGB.b = sRGB.b <= 0.04045 ? sRGB.b / 12.92 : pow((sRGB.b + 0.055) / 1.055, 2.4);

    return linearRGB;
}

vec3 RGBToYCbCr(in vec3 inRGB)
{
    // Using BT.709 YCrCb factors.
    mat3x3 conversion = mat3x3(
        0.2126,  0.7152, 0.0722,
	    -0.2126/1.8556 , -0.7152/1.8556, 0.5,
	    0.5, -0.7152/1.5748, -0.0722/1.5748
    );

    return inRGB * conversion + vec3(0, 0.5, 0.5);
}
 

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
    int confidence = g_push.bHasInputConfidence ? dispConf.y : 0x7fff;


    if(confidence < 0 || disparity <= g_minDisparity || disparity >= g_maxDisparity)
    {
        return;
    }

    vec3 pixelColor = RGBToYCbCr(SRGBToLinear(imageLoad(g_rectifiedFrame, ivec3(framePos, frameSide)).bgr));

    int prevDispLeft = disparity;
    int prevDispRight = disparity;
    int foundDisp = disparity;


    // Searches foreground pixels left and right for discontinuities. If found, and the pixel color matches the background, the pixel is moved to the background.
    for(int x = 1; x <= SEARCH_DIST; x++)
    {
        int dispLeft = imageLoad(g_dispconf, dispPos + ivec2(-x, 0)).x * invFactor;
        // TODO: Check if reading confidence here helps

        vec3 colorLeft = RGBToYCbCr(SRGBToLinear(imageLoad(g_rectifiedFrame, ivec3(framePos.x - x, framePos.y, frameSide)).bgr));
        float lumaDeltaLeft = abs(colorLeft.x - pixelColor.x);
        float chromaDeltaLeft = length(colorLeft.yz - pixelColor.yz);
                

        if((prevDispLeft - dispLeft) > g_push.EdgeEnhanceDisparityTreshold)
        {
            if(lumaDeltaLeft < g_push.EdgeEnhanceLumaTreshold && 
                chromaDeltaLeft < g_push.EdgeEnhanceChromaTreshold)
            {
                foundDisp = dispLeft;
                confidence = min(confidence, 0);
            }

            break;
        }
        prevDispLeft = dispLeft;


        int dispRight = imageLoad(g_dispconf, dispPos + ivec2(x, 0)).x * invFactor;

        vec3 colorRight = RGBToYCbCr(SRGBToLinear(imageLoad(g_rectifiedFrame, ivec3(framePos.x + x, framePos.y, frameSide)).bgr));
        float lumaDeltaRight = abs(colorRight.x - pixelColor.x);
        float chromaDeltaRight = length(colorRight.yz - pixelColor.yz);

        if((prevDispRight - dispRight) > g_push.EdgeEnhanceDisparityTreshold)
        {
            if(lumaDeltaRight < g_push.EdgeEnhanceLumaTreshold && 
                chromaDeltaRight < g_push.EdgeEnhanceChromaTreshold)
            {
                foundDisp = dispRight;
                confidence = min(confidence, 0);
            }

            break;
        }
        prevDispRight = dispRight;
    }

    if(foundDisp > g_minDisparity && foundDisp < g_maxDisparity)
    {
        disparity = foundDisp; // Fill in the background disparity.
    }
    else
    {
        confidence = -2; // No background disparity found, mark as replacable for hole filling shader.
    }

    imageStore(g_dispconf, dispPos, ivec4(disparity * invFactor, confidence, 0, 0));
}
