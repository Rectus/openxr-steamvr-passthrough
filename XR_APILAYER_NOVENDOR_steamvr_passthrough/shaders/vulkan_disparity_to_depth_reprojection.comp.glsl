
#version 450

#ifndef VULKAN // To make the VS GLSL extension shut up
#extension GL_KHR_vulkan_glsl: enable
#endif

#define FLT_INFINITY_POS (uintBitsToFloat(0x7F800000))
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


#define DISCONTINUITY_THRESHOLD pow(2, 11)
#define DISCONTINUITY_DELTA_THRESHOLD 0.02


#define PACKED_DEPTH_BITS 0xffff0000
#define PACKED_DEPTH_METADATA_BITS 0x0000ffff
#define PACKED_CONFIDENCE_BITS 0x0000000f
#define PACKED_OCCLUSION_BITS 0x000000f0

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


#define IS_LEFT_SIDE (gl_WorkGroupID.z == 0)
#define FRAME_SIDE (gl_WorkGroupID.z)
#define SAMPLE_LEFT_SIDE (g_push.bDoCrossEye != IS_LEFT_SIDE)

layout( binding = 5, rg16i ) uniform iimage2D g_dispConf;
layout( binding = 6, r32ui ) uniform volatile uimage2D g_crossEyeDepth;
layout( binding = 7, r32ui ) uniform volatile uimage2D g_outputDepth;



vec4 GetHMDDepthProjection(in ivec2 inPos, in vec2 frameSize)
{
	ivec2 sampledInPos = g_push.bDoCrossEye ? ivec2(mod(inPos.x + frameSize.x, frameSize.x * 2), inPos.y) : inPos;

	ivec2 dispConf = imageLoad(g_dispConf, clamp(sampledInPos, ivec2(0), ivec2(frameSize.x * 2, frameSize.y))).xy;

	if(g_bRightEyeOutputDisparityInverted && sampledInPos.x >= frameSize.x)
	{
		dispConf.x *= -1;
	}

	if(dispConf.x >= g_maxDisparity || dispConf.x <= g_minDisparity)
	{
		dispConf.x = g_minDisparity;
	}

	float disparity = dispConf.x / float(SINT_16_MAX);
	float confidence = dispConf.y / float(SINT_16_MAX);

	vec2 uvPos = (vec2(mod(inPos.x, frameSize.x), inPos.y) + vec2(0.5, 0.5)) / frameSize;

	vec4 cameraViewPos = g_ubo.DisparityToDepth * vec4(uvPos, disparity, 1.0);

	vec4 hmdViewPos = (SAMPLE_LEFT_SIDE ? g_ubo.CameraToHMDViewLeft : g_ubo.CameraToHMDViewRight) * cameraViewPos;

	vec4 hmdProjection = (IS_LEFT_SIDE ? g_ubo.HMDViewToProjectionNDCLeft : g_ubo.HMDViewToProjectionNDCRight) * hmdViewPos;

	hmdProjection.xyz /= hmdProjection.w;

	hmdProjection.w = confidence; // Pack confidence in output
	return hmdProjection;
}

vec4 GetHMDDepthProjectionRanged(in ivec2 inPos, inout vec2 depthMinMax, in vec2 frameSize)
{
	vec4 hmdProjection = GetHMDDepthProjection(inPos, frameSize);

	depthMinMax.x = min(depthMinMax.x, hmdProjection.z);
	depthMinMax.y = max(depthMinMax.y, hmdProjection.z);

    return hmdProjection;
}

vec2 GetHMDDepthProjectionNeighbor(in ivec2 inPos, inout vec2 depthMinMax, in vec2 frameSize)
{
	vec4 hmdProjection = GetHMDDepthProjection(inPos, frameSize);

	depthMinMax.x = min(depthMinMax.x, hmdProjection.z);
	depthMinMax.y = max(depthMinMax.y, hmdProjection.z);

    return hmdProjection.zw;
}


//uint GetDepthPackedBilinear(out uint depthUnfiltered, out vec2 depthDelta, out uvec2 neighborDepthMinMax, out ivec2 outPos, in ivec2 inPos, in vec2 frameSize, in uint side)
//{
//	vec2 depthMinMax = vec2(FLT_INFINITY_POS, 0.0);
//
//	vec4 hmdProjection = GetHMDDepthProjectionRanged(inPos, depthMinMax, frameSize);
//
//	vec2 subPixelPos = (hmdProjection.xy + vec2(1.0, -1.0)) / vec2(2.0, -2.0) * frameSize;
//	vec2 pixelPos = round(subPixelPos);
//
//	int hDir = ((subPixelPos.x - pixelPos.x + 0.5) < 0) ? -1 : 1;
//	int vDir = ((subPixelPos.y - pixelPos.y + 0.5) < 0) ? -1 : 1;
//
//	vec4 hmdProjectionH = GetHMDDepthProjectionRanged(inPos + ivec2(hDir, 0), depthMinMax, frameSize);
//
//	vec4 hmdProjectionV = GetHMDDepthProjectionRanged(inPos + ivec2(0, vDir), depthMinMax, frameSize);
//
//	vec4 hmdProjectionHV = GetHMDDepthProjectionRanged(inPos + ivec2(hDir, vDir), depthMinMax, frameSize);
//
//	vec2 posDelta = abs(subPixelPos - pixelPos);
//
//	float depthH = mix(hmdProjection.z, hmdProjectionH.z, posDelta.x);
//	float depthV = mix(hmdProjectionV.z, hmdProjectionHV.z, posDelta.x);
//	float depth = mix(depthH, depthV, posDelta.y);
//
//	float outConfH = mix(hmdProjection.w, hmdProjectionH.w, posDelta.x);
//	float outConfV = mix(hmdProjectionV.w, hmdProjectionHV.w, posDelta.x);
//	float outConf = mix(outConfH, outConfV, posDelta.y);
//
//	depthUnfiltered = DEPTH_PACK(hmdProjection.z) | CONFIDENCE_PACK(hmdProjection.w);
//	depthDelta = vec2((hmdProjectionH.z - hmdProjection.z) * hDir / 2.0, (hmdProjectionV.z - hmdProjection.z) * vDir / 2.0);
//	neighborDepthMinMax = uvec2(DEPTH_PACK(depthMinMax.x), DEPTH_PACK(depthMinMax.y));
//
//	outPos = ivec2(pixelPos) + ivec2(side * frameSize.x, 0);
//
//	return DEPTH_PACK(depth) | CONFIDENCE_PACK(outConf);
//}

// Filters depth bilinearily and applies sobel edge detection. 
uint GetDepthPackedBilinearSobel(out uint depthUnfiltered, out vec2 depthDelta, out uvec2 neighborDepthMinMax, out ivec2 outPos, in ivec2 inPos, in vec2 frameSize)
{
	vec2 depthMinMax = vec2(FLT_INFINITY_POS, 0.0);

	vec4 hmdProjection = GetHMDDepthProjectionRanged(inPos, depthMinMax, frameSize);

	vec2 subPixelPos = (hmdProjection.xy + vec2(1.0, -1.0)) / vec2(2.0, -2.0) * frameSize;
	vec2 pixelPos = round(subPixelPos);

	vec2 hmdProjectionL = GetHMDDepthProjectionNeighbor(inPos + ivec2(-1, 0), depthMinMax, frameSize);
	vec2 hmdProjectionR = GetHMDDepthProjectionNeighbor(inPos + ivec2(1, 0), depthMinMax, frameSize);

	vec2 hmdProjectionUL = GetHMDDepthProjectionNeighbor(inPos + ivec2(-1, -1), depthMinMax, frameSize);
	vec2 hmdProjectionU = GetHMDDepthProjectionNeighbor(inPos + ivec2(0, -1), depthMinMax, frameSize);
	vec2 hmdProjectionUR = GetHMDDepthProjectionNeighbor(inPos + ivec2(1, -1), depthMinMax, frameSize);

	vec2 hmdProjectionDL = GetHMDDepthProjectionNeighbor(inPos + ivec2(-1, 1), depthMinMax, frameSize);
	vec2 hmdProjectionD = GetHMDDepthProjectionNeighbor(inPos + ivec2(0, 1), depthMinMax, frameSize);
	vec2 hmdProjectionDR = GetHMDDepthProjectionNeighbor(inPos + ivec2(1, 1), depthMinMax, frameSize);


	vec2 posDelta = abs(subPixelPos - pixelPos);

	bool hFwd = (subPixelPos.x - pixelPos.x + 0.5) >= 0;
	bool vDown = (subPixelPos.y - pixelPos.y + 0.5) >= 0;

	vec2 hmdProjectionH = hFwd ? hmdProjectionR : hmdProjectionL;
	vec2 hmdProjectionV = vDown ? hmdProjectionD : hmdProjectionU;
	vec2 hmdProjectionHV = vDown ? (hFwd ? hmdProjectionDR : hmdProjectionDL) : (hFwd ? hmdProjectionUR : hmdProjectionUL);

	float depthH = mix(hmdProjection.z, hmdProjectionH.x, posDelta.x);
	float depthV = mix(hmdProjectionV.x, hmdProjectionHV.x, posDelta.x);
	float depth = mix(depthH, depthV, posDelta.y);

	float outConfH = mix(hmdProjection.w, hmdProjectionH.y, posDelta.x);
	float outConfV = mix(hmdProjectionV.y, hmdProjectionHV.y, posDelta.x);
	float outConf = mix(outConfH, outConfV, posDelta.y);

	depthUnfiltered = DEPTH_PACK(hmdProjection.z) | CONFIDENCE_PACK(hmdProjection.w);

	float sobelX = -hmdProjectionUL.x - hmdProjectionL.x * 2 - hmdProjectionDL.x + hmdProjectionUR.x + hmdProjectionR.x * 2 + hmdProjectionDR.x; 
    float sobelY = -hmdProjectionUL.x - hmdProjectionU.x * 2 - hmdProjectionUR.x + hmdProjectionDL.x + hmdProjectionD.x * 2 + hmdProjectionDR.x;

	depthDelta = vec2(sobelX, sobelY);
	neighborDepthMinMax = uvec2(DEPTH_PACK(depthMinMax.x), DEPTH_PACK(depthMinMax.y));

	outPos = ivec2(pixelPos) + ivec2(FRAME_SIDE * frameSize.x, 0);

	return DEPTH_PACK(depth) | CONFIDENCE_PACK(outConf);
}


uint GetDepthPackedNearest(out ivec2 outPos, in ivec2 inPos, in vec2 frameSize)
{
	vec4 hmdProjection = GetHMDDepthProjection(inPos, frameSize);

	vec2 subPixelPos = (hmdProjection.xy + vec2(1.0, -1.0)) / vec2(2.0, -2.0) * frameSize;
	ivec2 pixelPos = ivec2(round(subPixelPos));

	outPos = pixelPos + ivec2(FRAME_SIDE * frameSize.x, 0);
	return DEPTH_PACK(hmdProjection.z) | CONFIDENCE_PACK(hmdProjection.w);
}


ivec2 FillPixelDown(in uint depth, in ivec2 depthPos, inout bool bDiscontinuity, in uint occlusion, in ivec2 inPos, in vec2 frameSize)
{
	ivec2 outPosDown;
	uint depthDown = GetDepthPackedNearest(outPosDown, inPos + ivec2(0, 1), frameSize);

	ivec2 steps = outPosDown - depthPos;

	int depthDeltaDown = int(depth >> 16) - int(depthDown >> 16);
	bDiscontinuity = abs(depthDeltaDown) > DISCONTINUITY_THRESHOLD || bDiscontinuity;

	if(steps.y == 2)
	{
		float fac = 0.5;
		ivec2 offset = ivec2(steps.x / 2, 1);

		uint blendDepth = uint(mix(float(depth >> 16), float(depthDown >> 16), fac)) << 16;

		uint blendConf = bDiscontinuity ? 0 : uint(mix(float(depth & PACKED_CONFIDENCE_BITS), float(depthDown & PACKED_CONFIDENCE_BITS), fac)) & PACKED_CONFIDENCE_BITS;

		ivec2 writePos = clamp(depthPos + offset, ivec2(IS_LEFT_SIDE ? 0 : frameSize.x, 0), ivec2(IS_LEFT_SIDE ? frameSize.x - 1 : frameSize.x * 2, frameSize.y));

		uint packedDepth = blendDepth | occlusion | blendConf;

		uint prevValDown = g_push.bDoCrossEye ? 
			imageAtomicMax(g_crossEyeDepth, writePos, packedDepth) : 
			imageAtomicMax(g_outputDepth, writePos, packedDepth);

	}

	return outPosDown;
}


void FillPixelForward(in uint depth, in ivec2 depthPos, in ivec2 fillPosDown, inout bool bDiscontinuity, in uint occlusion, in ivec2 inPos, in vec2 frameSize)
{
	ivec2 outPosNext;

	int forwardDir = (IS_LEFT_SIDE == g_ubo.bCameraIPDGreaterThanHMD) != g_push.bDoCrossEye ? 1 : -1;

	uint depthNext = GetDepthPackedNearest(outPosNext, inPos + ivec2(forwardDir, 0), frameSize);

	int depthDeltaNext = int(depth >> 16) - int(depthNext >> 16);
	bDiscontinuity = abs(depthDeltaNext) > DISCONTINUITY_THRESHOLD || bDiscontinuity;

	ivec2 steps = outPosNext - depthPos;

	if(abs(steps.x) == 2)
	{
		float fac = 0.5;
		ivec2 offset = ivec2(forwardDir, steps.y / 2);

		uint blendDepth = uint(mix(float(depth >> 16), float(depthNext >> 16), fac)) << 16;

		uint blendConf = bDiscontinuity ? 0 : uint(mix(float(depth & 0xf), float(depthNext & 0xf), fac)) & PACKED_CONFIDENCE_BITS;

		ivec2 writePos = clamp(depthPos + offset, ivec2(IS_LEFT_SIDE ? 0 : frameSize.x, 0), ivec2(IS_LEFT_SIDE ? frameSize.x - 1 : frameSize.x * 2, frameSize.y));

		uint packedDepth = blendDepth | occlusion | blendConf;

		uint prevValPrev = g_push.bDoCrossEye ? 
			imageAtomicMax(g_crossEyeDepth, writePos, packedDepth) :
			imageAtomicMax(g_outputDepth, writePos, packedDepth);

		int numStepsDown = fillPosDown.y - depthPos.y;

		if(numStepsDown == 2)
		{

			ivec2 outPosCorner;
			uint depthCorner = GetDepthPackedNearest(outPosCorner, inPos + ivec2(forwardDir, 1), frameSize);

			float facDown = 0.5;

			uint blendDepthCorner = uint(mix(float(blendDepth >> 16), float(depthCorner >> 16), facDown)) << 16;

			uint blendConfCorner = bDiscontinuity ? 0 : uint(mix(float(blendConf), float(depthCorner & 0xf), facDown)) & PACKED_CONFIDENCE_BITS;

			writePos = clamp(depthPos + offset + ivec2(0, 1), ivec2(IS_LEFT_SIDE ? 0 : frameSize.x, 0), ivec2(IS_LEFT_SIDE ? frameSize.x - 1 : frameSize.x * 2, frameSize.y));


			uint packedDepthCorner = blendDepthCorner | occlusion | blendConfCorner;

			uint prevValCorner = g_push.bDoCrossEye ?
				imageAtomicMax(g_crossEyeDepth, writePos, packedDepthCorner) : 
				imageAtomicMax(g_outputDepth, writePos, packedDepthCorner);

		}
	}
}






layout( local_size_x = 16, local_size_y = 16, local_size_z = 1 ) in;

void main()
{	
	ivec2 inSize = imageSize(g_dispConf);
	vec2 dispFrameSize = vec2(inSize.x / 2, inSize.y);
	int frameWidth = inSize.x / 2;
	
	ivec2 framePos = ivec2(gl_GlobalInvocationID.xy);
	ivec2 inPos = ivec2(framePos.x + FRAME_SIDE * frameWidth, framePos.y);

	ivec2 outPos = ivec2(0, 0);

	
	uint depthUnfiltered;
	vec2 depthDelta;
	uvec2 depthRange;

	//uint depth = GetDepthPackedBilinear(depthUnfiltered, depthDelta, outPos, inPos, dispFrameSize, side);
	uint depth = GetDepthPackedBilinearSobel(depthUnfiltered, depthDelta, depthRange, outPos, inPos, dispFrameSize);

	int distToEdge = min(
		min((outPos.x + 1) % frameWidth, frameWidth - (outPos.x % frameWidth)),
		min((outPos.y + 1), inSize.y - outPos.y));

	if(outPos.x < frameWidth != inPos.x < frameWidth) // Goes across frames
	{
		distToEdge = 0;
	}

	if(distToEdge <= 1)
	{
		return;
	}

	int revOcclusionDir = (IS_LEFT_SIDE == g_ubo.bCameraIPDGreaterThanHMD) != g_push.bDoCrossEye ? -1 : 1;
	bool bDiscontinuity = length(depthDelta) > DISCONTINUITY_DELTA_THRESHOLD;
	bool bForwardOcclusion = (depthDelta.x * revOcclusionDir) > DISCONTINUITY_DELTA_THRESHOLD;

	uint diff = depthRange.y - depthRange.x;
	bool inForeground = bDiscontinuity && (depthRange.y - (depth & PACKED_DEPTH_BITS)) < diff / 3;
	bool inBackground = bDiscontinuity && ((depth & PACKED_DEPTH_BITS) - depthRange.x) < diff / 3;

	uint occlusionBits = bForwardOcclusion ? (g_push.bDoCrossEye ? PACKED_CROSS_OCCLUSION : PACKED_OCCLUSION) : 0;

	if(inBackground) 
	{
		occlusionBits |= PACKED_DISCONTINUITY_BACKGROUND;
	}
	else if(inForeground)
	{
		occlusionBits |= PACKED_DISCONTINUITY_FOREGROUND;
	}

	uint outDepth = (bDiscontinuity ? depthUnfiltered : depth) | occlusionBits;

	g_push.bDoCrossEye ? 
		imageAtomicMax(g_crossEyeDepth, outPos, outDepth) : 
		imageAtomicMax(g_outputDepth, outPos, outDepth);
		

	// Do fill even when the pixel write comparison fails, to preserve write order.
	if(distToEdge > 2 && (depthUnfiltered & PACKED_DEPTH_BITS) != 0)
	{
		ivec2 fillPosDown = FillPixelDown(depthUnfiltered, outPos, bDiscontinuity, occlusionBits, inPos, dispFrameSize);

		if(!bForwardOcclusion || !inForeground)
		{
			FillPixelForward(depthUnfiltered, outPos, fillPosDown, bDiscontinuity, occlusionBits, inPos, dispFrameSize);
		}
	}
}
