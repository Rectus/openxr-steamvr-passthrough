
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


layout( binding = 8, r32ui ) uniform volatile uimage2D g_depthHistory;
layout( binding = 9, r32ui ) uniform readonly uimage2D g_prevDepth;
layout( binding = 11 ) uniform isampler2DArray g_temporalMotionVectors;
layout( binding = 12 ) uniform usampler2DArray g_temporalCost;
layout( binding = 15, rg16 ) uniform writeonly image2D g_outputMotionVectors;


float ReprojectDepth(out vec2 outPos, in uint depth, in ivec2 framePos, in vec2 frameSize)
{
	vec2 framePosNDC = (framePos * vec2(2.0, -2.0) / frameSize) - vec2(1.0, -1.0);
	vec4 historyProjection = vec4(framePosNDC, DEPTH_UNPACK(depth), 1);

	vec4 hmdProjection = (IS_LEFT_SIDE ? g_ubo.HMDPrevProjectionToProjectionNDCLeft : g_ubo.HMDPrevProjectionToProjectionNDCRight) * historyProjection;

	hmdProjection.xyz /= hmdProjection.w;

	outPos = (hmdProjection.xy + vec2(1.0, -1.0)) * frameSize / vec2(2.0, -2.0);
	outPos += vec2(IS_LEFT_SIDE ? 0 : frameSize.x, 0);

	return hmdProjection.z;
}

void ReprojectMotionVector(inout ivec2 outPos, inout float confidence, inout vec2 outputMV, in vec2 subPixelPos, in ivec2 inPrevPos, in float depth, in vec2 frameSize)
{
	mat4x4 projMat = (IS_LEFT_SIDE ? g_ubo.CameraProjectionUVNormToHMDProjectionUVNormLeft : g_ubo.CameraProjectionUVNormToHMDProjectionUVNormRight);

	mat4x4 invProjMat = inverse(projMat);

	vec2 posDelta = subPixelPos - inPrevPos;

	vec2 inUVPrevPos = (inPrevPos - ivec2(FRAME_SIDE * frameSize.x, 0)) / frameSize;
	vec4 camPrevProj = invProjMat * vec4(inUVPrevPos, depth, 1);

	vec2 camUVPrevPos = (camPrevProj.xy / camPrevProj.w);

	vec2 camMotionVec = vec2(texture(g_temporalMotionVectors, vec3(camUVPrevPos, FRAME_SIDE)).xy) / (frameSize * 16.0) * vec2(-1.0, -1.0);
	float motionVecConf = float(15 - texture(g_temporalCost, vec3(camUVPrevPos, FRAME_SIDE)).x) / 15.0;

	vec2 flowPosCam = (camUVPrevPos + camMotionVec);

	vec4 flowUVPos = projMat * vec4(flowPosCam, camPrevProj.z / camPrevProj.w, 1);
	vec2 flowPos = (flowUVPos.xy / flowUVPos.w) * frameSize;

	flowPos += vec2(frameSize.x * FRAME_SIDE, 0);

	if(motionVecConf > 0.2)
	{
		//outPos = ivec2(round(flowPos));
		outPos = ivec2(round(mix(outPos, flowPos, min(motionVecConf * 2.0, 1.0))));
		

		if(confidence > 0.0 && motionVecConf > 0.5)
		{
			outputMV = (flowPos - subPixelPos) / imageSize(g_outputMotionVectors);

			//imageStore(g_outputMotionVectors, outPos, vec4(outputMV, 0, 0));
		}
		confidence = motionVecConf;
	}
}

uint GetHistoryDepth(out uint depthUnfiltered, inout ivec2 outPos, inout vec2 outputMV, in ivec2 inPrevPos, in ivec2 framePos, in vec2 frameSize)
{
	uint depth = imageLoad(g_prevDepth, inPrevPos).x;

	vec2 subPixelOutPos;
	float reprojectedDepth = ReprojectDepth(subPixelOutPos, depth, framePos, frameSize);

	outPos = ivec2(round(subPixelOutPos));


	int hDir = ((subPixelOutPos.x - outPos.x + 0.5) < 0) ? -1 : 1;
	int vDir = ((subPixelOutPos.y - outPos.y + 0.5) < 0) ? -1 : 1;

	vec2 subpixelDelta = abs(subPixelOutPos - outPos);

	vec2 _dummy;
	float depthH = ReprojectDepth(_dummy, imageLoad(g_prevDepth, inPrevPos + ivec2(hDir, 0)).x, framePos + ivec2(hDir, 0), frameSize);
	float depthV = ReprojectDepth(_dummy, imageLoad(g_prevDepth, inPrevPos + ivec2(0, vDir)).x, framePos + ivec2(0, vDir), frameSize);
	float depthHV = ReprojectDepth(_dummy, imageLoad(g_prevDepth, inPrevPos + ivec2(hDir, vDir)).x, framePos + ivec2(hDir, vDir), frameSize);

	float bilineardepthH = mix(reprojectedDepth, depthH, subpixelDelta.x);
	float bilineardepthV = mix(depthV, depthHV, subpixelDelta.x);
	float bilinearDepth = mix(bilineardepthH, bilineardepthV, subpixelDelta.y);

	float confidence = CONFIDENCE_UNPACK(depth);

	if(g_bUseHistoryMotionVectors)
	{
		ReprojectMotionVector(outPos, confidence, outputMV, subPixelOutPos, inPrevPos, bilinearDepth, frameSize);
	}

	uint depthMetadata = (depth & PACKED_OCCLUSION_BITS | PACKED_OFFSET_X | PACKED_OFFSET_X_SIGN) | CONFIDENCE_PACK(confidence);

	depthUnfiltered = DEPTH_PACK(reprojectedDepth) | depthMetadata;

	return DEPTH_PACK(bilinearDepth) | depthMetadata;
}

uint GetHistoryDepthNearest(out ivec2 outPos, inout vec2 outputMV, in ivec2 inPrevPos, in ivec2 framePos, in vec2 frameSize)
{
	uint depth = imageLoad(g_prevDepth, inPrevPos).x;

	vec2 subPixelOutPos;
	float reprojectedDepth = ReprojectDepth(subPixelOutPos, depth, framePos, frameSize);

	outPos = ivec2(round(subPixelOutPos));

	float confidence = CONFIDENCE_UNPACK(depth);

	if(g_bUseHistoryMotionVectors)
	{
		ReprojectMotionVector(outPos, confidence, outputMV, subPixelOutPos, inPrevPos, reprojectedDepth, frameSize);
	}

	uint depthMetadata = (depth & PACKED_OCCLUSION_BITS | PACKED_OFFSET_X | PACKED_OFFSET_X_SIGN) | CONFIDENCE_PACK(confidence);

	return DEPTH_PACK(reprojectedDepth) | depthMetadata;
}



ivec2 FillPixelDown(in uint depth, in ivec2 depthPos, in ivec2 inPrevPos, in ivec2 framePos, in vec2 frameSize)
{
	ivec2 outPosDown;
	vec2 outputMV = vec2(0);
	uint depthDown = GetHistoryDepthNearest(outPosDown, outputMV, inPrevPos + ivec2(0, 1), framePos + ivec2(0, 1), frameSize);

	ivec2 steps = outPosDown - depthPos;

	int depthDeltaDown = int(depth >> 16) - int(depthDown >> 16);

	if(steps.y == 2)
	{
		float fac = 0.5;
		ivec2 offset = ivec2(steps.x / 2, 1);

		uint blendDepth = uint(mix(float(depth >> 16), float(depthDown >> 16), fac)) << 16;

		uint blendConf = uint(mix(float(depth & PACKED_CONFIDENCE_BITS), float(depthDown & PACKED_CONFIDENCE_BITS), fac)) & PACKED_CONFIDENCE_BITS;

		ivec2 writePos = clamp(depthPos + offset, ivec2(IS_LEFT_SIDE ? 0 : frameSize.x, 0), ivec2(IS_LEFT_SIDE ? frameSize.x - 1 : frameSize.x * 2, frameSize.y));

		uint packedDepth = blendDepth | (depth & (PACKED_OCCLUSION_BITS | PACKED_OFFSET_X | PACKED_OFFSET_X_SIGN)) | blendConf;

		
		uint prevVal = imageAtomicMax(g_depthHistory, writePos, packedDepth);

		if(g_bUseHistoryMotionVectors && prevVal < packedDepth)
		{
			imageStore(g_outputMotionVectors, writePos, vec4(outputMV, 0, 0));
		}
	}

	return outPosDown;
}


void FillPixelForward(in uint depth, in ivec2 depthPos, in ivec2 fillPosDown, in ivec2 inPrevPos, in ivec2 framePos, in vec2 frameSize)
{
	ivec2 outPosNext;
	vec2 outputMV = vec2(0);

	int forwardDir = (IS_LEFT_SIDE == g_ubo.bCameraIPDGreaterThanHMD) != g_push.bDoCrossEye ? 1 : -1;

	uint depthNext = GetHistoryDepthNearest(outPosNext, outputMV, inPrevPos + ivec2(forwardDir, 0),framePos + ivec2(forwardDir, 0), frameSize);

	int depthDeltaNext = int(depth >> 16) - int(depthNext >> 16);

	ivec2 steps = outPosNext - depthPos;

	if(abs(steps.x) == 2)
	{
		float fac = 0.5;
		ivec2 offset = ivec2(forwardDir, steps.y / 2);

		uint blendDepth = uint(mix(float(depth >> 16), float(depthNext >> 16), fac)) << 16;

		uint blendConf = uint(mix(float(depth & 0xf), float(depthNext & 0xf), fac)) & PACKED_CONFIDENCE_BITS;

		ivec2 writePos = clamp(depthPos + offset, ivec2(IS_LEFT_SIDE ? 0 : frameSize.x, 0), ivec2(IS_LEFT_SIDE ? frameSize.x - 1 : frameSize.x * 2, frameSize.y));

		uint packedDepth = blendDepth | (depth & (PACKED_OCCLUSION_BITS | PACKED_OFFSET_X | PACKED_OFFSET_X_SIGN)) | blendConf;

		uint prevVal = imageAtomicMax(g_depthHistory, writePos, packedDepth);

		if(g_bUseHistoryMotionVectors && prevVal < packedDepth)
		{
			imageStore(g_outputMotionVectors, writePos, vec4(outputMV, 0, 0));
		}

		int numStepsDown = fillPosDown.y - depthPos.y;

		if(numStepsDown == 2)
		{

			ivec2 outPosCorner;
			outputMV = vec2(0);

			uint depthCorner = GetHistoryDepthNearest(outPosCorner, outputMV, inPrevPos + ivec2(forwardDir, 1), framePos + ivec2(forwardDir, 1), frameSize);

			float facDown = 0.5;

			uint blendDepthCorner = uint(mix(float(blendDepth >> 16), float(depthCorner >> 16), facDown)) << 16;

			uint blendConfCorner = uint(mix(float(blendConf), float(depthCorner & 0xf), facDown)) & PACKED_CONFIDENCE_BITS;

			writePos = clamp(depthPos + offset + ivec2(0, 1), ivec2(IS_LEFT_SIDE ? 0 : frameSize.x, 0), ivec2(IS_LEFT_SIDE ? frameSize.x - 1 : frameSize.x * 2, frameSize.y));


			uint packedDepthCorner = blendDepthCorner | (depth & (PACKED_OCCLUSION_BITS | PACKED_OFFSET_X | PACKED_OFFSET_X_SIGN)) | blendConfCorner;
		
			uint prevVal = imageAtomicMax(g_depthHistory, writePos, packedDepthCorner);

			if(g_bUseHistoryMotionVectors && prevVal < packedDepthCorner)
			{
				imageStore(g_outputMotionVectors, writePos, vec4(outputMV, 0, 0));
			}
		}
	}
}





layout( local_size_x = 16, local_size_y = 16, local_size_z = 1 ) in;

void main()
{	
	ivec2 inSize = imageSize(g_depthHistory);
	vec2 dispFrameSize = vec2(inSize.x / 2, inSize.y);
	int frameWidth = inSize.x / 2;
	
	ivec2 framePos = ivec2(gl_GlobalInvocationID.xy);
	ivec2 inPrevPos = ivec2(framePos.x + FRAME_SIDE * frameWidth, framePos.y);

	ivec2 outPos;
	uint depthUnfiltered;
	vec2 outputMV = vec2(0);

	uint outDepth = GetHistoryDepth(depthUnfiltered, outPos, outputMV, inPrevPos, framePos, dispFrameSize);

	int distToEdge = min(
		min((outPos.x + 1) % frameWidth, frameWidth - (outPos.x % frameWidth)),
		min((outPos.y + 1), inSize.y - outPos.y));

	if(outPos.x < frameWidth != inPrevPos.x < frameWidth) // Goes across frames
	{
		distToEdge = 0;
	}

	if(distToEdge <= 1)
	{
		return;
	}

	uint prevVal = imageAtomicMax(g_depthHistory, outPos, outDepth);

	if(g_bUseHistoryMotionVectors && prevVal < outDepth)
	{
		imageStore(g_outputMotionVectors, outPos, vec4(outputMV, 0, 0));
	}


	// Do fill even when the pixel write comparison fails, to preserve write order.
	if(distToEdge > 2 && (outDepth & PACKED_DEPTH_BITS) != 0)
	{
		ivec2 fillPosDown = FillPixelDown(depthUnfiltered, outPos, inPrevPos, framePos, dispFrameSize);
		FillPixelForward(depthUnfiltered, outPos, fillPosDown, inPrevPos, framePos, dispFrameSize);
	}
}
