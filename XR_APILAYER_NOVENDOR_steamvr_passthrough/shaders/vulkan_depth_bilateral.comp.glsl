

#version 450
//#extension GL_EXT_scalar_block_layout : enable

#ifndef VULKAN // To make the VS GLSL extension shut up
#extension GL_KHR_vulkan_glsl: enable
#endif

#define SINT_16_MAX 0x7fff
#define SINT_16_MIN -0x8000


#define PACKED_DEPTH_BITS 0xffff0000
#define PACKED_DEPTH_METADATA_BITS 0x0000ffff
#define PACKED_CONFIDENCE_BITS 0x0000000f
#define PACKED_OCCLUSION_BITS 0x000000f0
#define PACKED_OFFSET_BITS 0x0000ff00

#define DEPTH_PACK(x) (uint(x * float(0xffff)) << 16)
#define DEPTH_UNPACK(x) (float(x >> 16) / float(0xffff))
#define DEPTH_UNPACK_UINT(x) (x >> 16)

#define CONFIDENCE_PACK(x) (min(uint((x) * float(0xf)), 0xfu))
#define CONFIDENCE_UNPACK(x) (float(uint((x) & 0xfu)) / float(0xf))

#define PACKED_OCCLUSION 0x00000010
#define PACKED_CROSS_OCCLUSION 0x00000020
#define PACKED_DISCONTINUITY_FOREGROUND 0x00000040
#define PACKED_DISCONTINUITY_BACKGROUND 0x00000080
#define PACKED_OFFSET_X 0x00007f00
#define PACKED_OFFSET_X_SIGN 0x00008000


layout(constant_id = 0) const int g_minDisparity = 0;
layout(constant_id = 1) const int g_maxDisparity = 96 * 16;
layout(constant_id = 2) const float g_minZ = 0.05;
layout(constant_id = 3) const bool g_bRightEyeInputDisparityInverted = false;
layout(constant_id = 4) const bool g_bRightEyeOutputDisparityInverted = false;
layout(constant_id = 5) const bool g_bUseInputConfidence = true;
layout(constant_id = 6) const bool g_bUseHistoryMotionVectors = false;
layout(constant_id = 7) const int g_disparityBilateralDistance = 5;
layout(constant_id = 8) const int g_depthBilateralDistance = 2;


layout( binding = 0, std140 ) uniform csReprojConstantBuffer
{
	mat4x4 CameraToHMDViewLeft;
	mat4x4 CameraToHMDViewRight;
	mat4x4 HMDViewToProjectionNDCLeft;
	mat4x4 HMDViewToProjectionNDCRight;
	mat4x4 HMDPrevProjectionToProjectionNDCLeft;
	mat4x4 HMDPrevProjectionToProjectionNDCRight;
	mat4x4 CameraProjectionUVNormToHMDProjectionUVNormLeft;
	mat4x4 CameraProjectionUVNormToHMDProjectionUVNormRight;
    mat4x4 DisparityToDepth;
	float TemporalReprojectionBlendFactor;
	float TemporalReprojectionMaxBlendDistance;
    int TemporalReprojectionDecayBuffer;
    bool bCameraIPDGreaterThanHMD;

} g_ubo;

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


layout( binding = 7, r32ui ) uniform volatile uimage2D g_outputDepth;



void CalculatePixel(inout float depthSum, inout float totalWeight, inout float confidenceSum, inout float offsetSum, inout float backgroundSum, inout float foregroundSum, inout float occlusionSum, inout float crossOcclusionSum,  in ivec2 centerPos, in ivec2 offset, in uint centerDepth, in vec2 uvPos, in vec2 pixelUVSize)
{
    uint depth = imageLoad(g_outputDepth, centerPos + offset).x;
    bool bDepthValid = ((depth & PACKED_DEPTH_BITS) != 0);
    float confidence = CONFIDENCE_UNPACK(depth);

    float centerConf = CONFIDENCE_UNPACK(centerDepth);

    if (!bDepthValid)
    {
        return;
    }
    
    float confWeight = clamp(1.0 - abs(centerConf - confidence), 0.0, 1.0);

    // Weight of sample distance from center
    float spaceWeight = g_kernels.DepthSpaceWeights[abs(offset.y)][abs(offset.x)];


    float depthDist = abs((g_minZ / DEPTH_UNPACK(depth)) - (g_minZ / DEPTH_UNPACK(centerDepth)));
    float depthDistSteps = min((DEPTH_DIST_STEPS - 1.0) * depthDist / DEPTH_DIST_MAX, DEPTH_DIST_STEPS - 1.0);
    uint depthIdx = clamp(uint(depthDistSteps), 1u, DEPTH_DIST_STEPS - 2);

    float depthWeight = mix(g_kernels.DepthDistWeights[depthIdx], g_kernels.DepthDistWeights[depthIdx + 1], fract(depthDistSteps));


    float weight = spaceWeight * depthWeight * mix(1.0, confWeight, g_push.DispBilateralJointInfluence);

    float offsetDirection = (depth & PACKED_OFFSET_X_SIGN) != 0 ? -1.0 : 1.0;
    float pixelOffsetX = ((depth & PACKED_OFFSET_X) >> 8) * offsetDirection; 

    float background = (depth & PACKED_DISCONTINUITY_BACKGROUND) != 0 ? 1.0 : 0.0;
    float foreground = (depth & PACKED_DISCONTINUITY_FOREGROUND) != 0 ? 1.0 : 0.0;
    float occlusion = (depth & PACKED_OCCLUSION) != 0 ? 1.0 : 0.0;
    float crossOcclusion = (depth & PACKED_CROSS_OCCLUSION) != 0 ? 1.0 : 0.0;

    depthSum += DEPTH_UNPACK(depth) * weight;
    offsetSum += pixelOffsetX * weight;
    backgroundSum += background * weight;
    foregroundSum += foreground * weight;
    occlusionSum += occlusion * weight;
    crossOcclusionSum += crossOcclusion * weight;
    totalWeight += weight;
    confidenceSum += float(depth & 0xf) * weight;
}



layout( local_size_x = 16, local_size_y = 16, local_size_z = 1 ) in;

void main()
{
    vec2 inSize = imageSize(g_outputDepth);
    ivec2 inSizeInt = ivec2(inSize);
    
    vec2 pixelUVSize = vec2(1.0 / inSize.x, 1.0 / inSize.y);

    ivec2 inPos = ivec2(gl_GlobalInvocationID.xy + ivec2(gl_WorkGroupID.z * inSize.x / 2, 0));

    vec2 uvPos = (vec2(inPos) + vec2(0.5, 0.5)) / inSize;

    bool bIsLeftSide = gl_WorkGroupID.z == 0;

    int radius = g_depthBilateralDistance;

    // Do nothing if outside of output bounds
    if(inPos.x >= (inSize.x - radius) || inPos.y >= (inSize.y - radius) || 
        inPos.x < radius || inPos.y < radius)
    {
        return;
    }
  
    uint inDepth = imageLoad(g_outputDepth, inPos).x;

    float depthSum = 0;
    float confidenceSum = 0;
    float offsetSum = 0;
    float backgroundSum = 0;
    float foregroundSum = 0;
    float occlusionSum = 0;
    float crossOcclusionSum = 0;
    float totalWeight =  0;  

    for (int y = -radius; y < radius; y++)
    {        
        for (int x = -radius; x < radius; x++)
        {
            CalculatePixel(depthSum, totalWeight, confidenceSum, offsetSum, backgroundSum, foregroundSum, occlusionSum, crossOcclusionSum, inPos, ivec2(x, y), inDepth, uvPos, pixelUVSize);
        }
    }

    float outDepth = totalWeight > 0.0 ? (depthSum / totalWeight) : 0;

    uint packedDepth = DEPTH_PACK(outDepth);

    packedDepth |= min(uint(round(confidenceSum / totalWeight)), 0xfu);
    packedDepth |= clamp(uint(abs(offsetSum / totalWeight)), 0u, 0x7fu) << 8;
    packedDepth |= offsetSum < 0.0 ? PACKED_OFFSET_X_SIGN : 0;
    packedDepth |= (backgroundSum / totalWeight) > 0.2 ? PACKED_DISCONTINUITY_BACKGROUND : 0;
    packedDepth |= (foregroundSum / totalWeight) > 0.5 ? PACKED_DISCONTINUITY_FOREGROUND : 0;
    packedDepth |= (occlusionSum / totalWeight) > 0.2 ? PACKED_OCCLUSION : 0;
    packedDepth |= (crossOcclusionSum / totalWeight) > 0.2 ? PACKED_CROSS_OCCLUSION : 0;

    imageStore(g_outputDepth, inPos, uvec4(packedDepth, 0, 0, 0));
}
