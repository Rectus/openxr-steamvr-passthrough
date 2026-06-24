

#version 450
//#extension GL_EXT_scalar_block_layout : enable

#ifndef VULKAN // To make the VS GLSL extension shut up
#extension GL_KHR_vulkan_glsl: enable
#endif

#define SINT_16_MAX 0x7fff
#define SINT_16_MIN -0x8000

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

#define MAX_DISP_FILTER_DIST 10
#define MAX_DEPTH_FILTER_DIST 5
#define DISP_COLOR_WEIGHT_CLAMP 48
#define DEPTH_DIST_STEPS 16
#define DEPTH_DIST_MAX 3.0

// Using the default sparse 16 byte aligned arrays for a bit of performance over packing them.
layout( binding = 1, std140 ) uniform FilterKernels
{
    float DispLumaWeights[DISP_COLOR_WEIGHT_CLAMP];
    float DispChromaWeights[DISP_COLOR_WEIGHT_CLAMP];
    float DispSpaceWeights[MAX_DISP_FILTER_DIST][MAX_DISP_FILTER_DIST]; // One quadrant of the symmetric filter values.
    float DepthSpaceWeights[MAX_DEPTH_FILTER_DIST][MAX_DEPTH_FILTER_DIST];
    float DepthDistWeights[DEPTH_DIST_STEPS];

} g_kernels;

layout( binding = 2 ) uniform sampler2D g_cameraFrame;
layout( binding = 3 ) uniform sampler2D g_uvUndistortion;
layout( binding = 4, rg16i ) uniform readonly iimage2D g_dispconf;
layout( binding = 5, rg16i ) uniform iimage2D g_outputDisparity;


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



int ReadDisparity(in ivec2 pos)
{
    int disparity = imageLoad(g_dispconf, pos).x;
    
    if(g_bRightEyeInputDisparityInverted && pos.x >= imageSize(g_dispconf).x / 2)
    {
        disparity *= -1;
    }

    // Interpret invalid pixels as being far away to avoid filtering issues
    if(disparity >= g_maxDisparity)
    {
        disparity = g_minDisparity;
    }
    return disparity;
}

int ReadDisparityConfidence(out int confidence, in ivec2 pos)
{
    ivec2 dispconf = imageLoad(g_dispconf, pos).xy;
    int disparity = dispconf.x;
    confidence = dispconf.y;
    
    if(g_bRightEyeInputDisparityInverted && pos.x >= imageSize(g_dispconf).x / 2)
    {
        disparity *= -1;
    }

    // Interpret invalid pixels as being far away to avoid filtering issues
    if(disparity >= g_maxDisparity)
    {
        disparity = g_minDisparity;
    }

    // Set valid pixels that have not been filled in to confident if no input confidence.
    if(!g_bUseInputConfidence && confidence == 0)
    {
        confidence = (disparity > g_minDisparity) ? SINT_16_MAX : 0;
    }

    return disparity;
}


void CalculatePixel(inout float dispSum, inout float totalWeight,inout bool bDiscontinuityFound, inout bool bCenterIsBackground, inout float confSum, inout int maxConf, in ivec2 centerPos, in ivec2 offset, in int centerDisp, in vec3 centerYCbCr, in bool bCenterValid, in int centerConf, in vec2 uvPos, in vec2 pixelUVSize)
{
    int confidence;
    int sampleDisp = ReadDisparityConfidence(confidence, centerPos + offset);

    // Discard samples that are invalid, or from hole filling when we have better data
    if (sampleDisp <= g_minDisparity || (bCenterValid && confidence < 0))
    {
        return;
    }
    
    // Disparity distance weight. Ignore small changes, but discard on discontinuities.
    bool bInDiscontinuity = bCenterValid && abs(centerDisp - sampleDisp) > g_push.DispBilateralDisparityCutoff;

    if (bInDiscontinuity)
    {
        bDiscontinuityFound = true;

        // If the center pixel is on the background side of a discontinuity
        if (sampleDisp > centerDisp + g_push.DispBilateralDisparityCutoff) 
        { 
            bCenterIsBackground = true; 
        }
        return;
    }
    
    vec2 samplePos = uvPos + pixelUVSize * offset;
    samplePos += texture(g_uvUndistortion, samplePos).xy;
    vec3 color = RGBToYCbCr(SRGBToLinear(texture(g_cameraFrame, samplePos).rgb));
    //float luma = color.r * 0.2126 + color.g * 0.7152 + color.b * 0.0722;

    float confWeight = confidence > 0 ? 1.0 : 0.5;

    // Weight of color distance
    float lumaWeight = g_kernels.DispLumaWeights[min(int(abs(centerYCbCr.x - color.x) * 255.0), DISP_COLOR_WEIGHT_CLAMP - 1)];
    float chromaWeight = g_kernels.DispChromaWeights[min(int(length((centerYCbCr.yz - color.yz) * 255.0)), DISP_COLOR_WEIGHT_CLAMP - 1)];


    // Weight of sample distance from center
    float spaceWeight = g_kernels.DispSpaceWeights[abs(offset.y)][abs(offset.x)];

    float weight = spaceWeight * confWeight * mix(1.0, lumaWeight * chromaWeight, g_push.DispBilateralJointInfluence);

    dispSum += sampleDisp * weight;
    totalWeight += weight;
    confSum += max(confidence * weight, 0);
    maxConf = max(confidence, maxConf);
}



layout( local_size_x = 16, local_size_y = 16, local_size_z = 1 ) in;

void main()
{
    vec2 inSize = imageSize(g_dispconf);
    ivec2 inSizeInt = ivec2(inSize);
    
    vec2 outSize = imageSize(g_outputDisparity);
    ivec2 outSizeInt = ivec2(outSize);
    
    vec2 pixelUVSize = vec2(1.0 / inSize.x, 1.0 / inSize.y);

    ivec2 outPos = ivec2(gl_GlobalInvocationID.xy);
    ivec2 inPos = (outPos * inSizeInt) / outSizeInt;
    vec2 uvPos = (vec2(outPos) + vec2(0.5, 0.5)) / outSize; // Sample pixel nearest to center of output disparity pixel.
    vec2 centerUVPos = (vec2(inPos) + vec2(0.5, 0.5)) / inSize; // Use the center of the input pixel for the bilateral samples.

    // Do nothing if outside of output bounds
    if(outPos.x >= outSizeInt.x || outPos.y >= outSizeInt.y)
    {
        return;
    }

    int pixelConfidence;
    int pixelDisparity = ReadDisparityConfidence(pixelConfidence, inPos);
    
    bool bPixelValid = pixelDisparity > g_minDisparity;
    
    pixelDisparity = max(pixelDisparity, g_minDisparity);

    bool bSubPixelDiscontinuity = false;

    // Sample nearest neighbor pixels to detect discontinuities on the output pixel when upscaling.
    if(bPixelValid && outSizeInt.x > inSizeInt.x)
    {
        vec2 pos = uvPos * inSize;
        ivec2 offset = ivec2(round(mod(pos, 1.0)) * vec2(2.0) - vec2(1.0));
        int neighborH = ReadDisparity(inPos + ivec2(offset.x, 0));
        int neighborV = ReadDisparity(inPos + ivec2(0, offset.y));

        if(neighborH > g_minDisparity && neighborV > g_minDisparity &&
            abs(neighborH - pixelDisparity) > g_push.DispBilateralDisparityCutoff && 
            abs(neighborV - pixelDisparity) > g_push.DispBilateralDisparityCutoff)
        {
            pixelDisparity = min(neighborH, neighborV);
            pixelConfidence = 0;
            bSubPixelDiscontinuity = true;
        }
    }

    vec2 samplePos = uvPos;
    samplePos += texture(g_uvUndistortion, samplePos).xy;
    vec3 centerYCbCr = RGBToYCbCr(SRGBToLinear(texture(g_cameraFrame, samplePos).rgb));

    
    int radius = int(g_disparityBilateralDistance);

    float dispSum = 0;
    float totalWeight = 0;
    float confSum = 0;
    int maxConf = 0;

    bool bDiscontinuityFound = bSubPixelDiscontinuity;
    bool bIsBackgroundPixel = false;

    for (int y = 0; y < min(inSizeInt.y - inPos.y, radius); y++)
    {        
        int xStart = y == 0 ? 1 : 0;

        // Limit distance to circle
        int xEnd = min(int(sqrt(radius * radius - y * y)), min(inSizeInt.x - inPos.x, radius));

        for (int x = xStart; x < xEnd; x++)
        {
            //Sample all 4 circle quadrants. 
            CalculatePixel(dispSum, totalWeight, bDiscontinuityFound, bIsBackgroundPixel, confSum, maxConf, inPos, ivec2(x, y), pixelDisparity, centerYCbCr, bPixelValid, pixelConfidence, centerUVPos, pixelUVSize);
            CalculatePixel(dispSum, totalWeight, bDiscontinuityFound, bIsBackgroundPixel, confSum, maxConf, inPos, ivec2(x, -y), pixelDisparity, centerYCbCr, bPixelValid, pixelConfidence, centerUVPos, pixelUVSize);
            CalculatePixel(dispSum, totalWeight, bDiscontinuityFound, bIsBackgroundPixel, confSum, maxConf, inPos, ivec2(-x, y), pixelDisparity, centerYCbCr, bPixelValid, pixelConfidence, centerUVPos, pixelUVSize);
            CalculatePixel(dispSum, totalWeight, bDiscontinuityFound, bIsBackgroundPixel, confSum, maxConf, inPos, ivec2(-x, -y), pixelDisparity, centerYCbCr, bPixelValid, pixelConfidence, centerUVPos, pixelUVSize);   
        }
    }

    if(bPixelValid && (!bSubPixelDiscontinuity || totalWeight <= 0.0))
    {
        dispSum += pixelDisparity * g_kernels.DispSpaceWeights[0][0];
        totalWeight += g_kernels.DispSpaceWeights[0][0];
        confSum += pixelConfidence * g_kernels.DispSpaceWeights[0][0];
        maxConf = max(maxConf, pixelConfidence);
    }

    int disparity = totalWeight > 0.0 ? int(dispSum / totalWeight) : g_minDisparity;

    int confidence = bDiscontinuityFound ? (totalWeight > 0.0 ? int(confSum / totalWeight) : 0) : max(maxConf, g_disparityBilateralDistance * 1024);

    if(bIsBackgroundPixel)
    {
        confidence = 0;   
    }
    else if(!bPixelValid)
    {
        confidence /= 8;
    }

    imageStore(g_outputDisparity, outPos, ivec4(disparity, confidence, 0, 0));
}
