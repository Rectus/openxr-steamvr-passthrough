
#version 450

#ifndef VULKAN // To make the VS GLSL extension shut up
#extension GL_KHR_vulkan_glsl: enable
#endif

#define FLT_INFINITY_POS (uintBitsToFloat(0x7F800000))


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



#define FILL_DIST_X 1
#define FILL_DIST_Y 1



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



layout( binding = 6, r32ui ) uniform volatile uimage2D g_crossEyeDepth;
layout( binding = 7, r32ui ) uniform volatile uimage2D g_outputDepth;
layout( binding = 8, r32ui ) uniform readonly uimage2D g_depthHistory;
layout( binding = 9, r32ui ) uniform readonly uimage2D g_prevDepth;



uint FindBackgroundPixel(in ivec2 pixelPos, in ivec2 texSize, in int occlusionDir)
{
	int frameWidth = texSize.x / 2;
	int distToEdge = min(pixelPos.x % frameWidth, frameWidth - (pixelPos.x % frameWidth));

	bool bReverseDir = false;

	// Search horizontally for unoccluded pixel.
	for(int x = 1; x < min(64, distToEdge); x++)
	{
		ivec2 offset = ivec2(occlusionDir * x , 0);

		uint depth = imageLoad(g_outputDepth, pixelPos + offset).x;

		if((depth & PACKED_DISCONTINUITY_FOREGROUND) != 0)
		{
			bReverseDir = true;
			break;
		}

		if( (depth & PACKED_DEPTH_BITS) != 0 && ((depth & PACKED_DISCONTINUITY_BACKGROUND) != 0 || (depth & PACKED_OCCLUSION) == 0))
		{
			// Store offset to the deepest valid pixel we filled from (7 bits - 127 pixels).
			int validPixel = clamp(x, 0, 0x7f);
			uint validPixelPacked = ((validPixel & 0x7f) << 8) | (occlusionDir < 0 ? PACKED_OFFSET_X_SIGN : 0);

			return (depth & PACKED_DEPTH_BITS) | validPixelPacked | PACKED_OCCLUSION | PACKED_DISCONTINUITY_BACKGROUND;
		}
	}

	// Fill in non-occlusions in the other direction
	if(bReverseDir)
	{
		for(int x = 1; x < min(64, distToEdge); x++)
		{
			ivec2 offset = ivec2(-occlusionDir * x , 0);

			uint depth = imageLoad(g_outputDepth, pixelPos + offset).x;

			if((depth & PACKED_DEPTH_BITS) != 0 && (depth & PACKED_DISCONTINUITY_FOREGROUND) == 0)
			{
				return (depth & PACKED_DEPTH_BITS);
			}
		}
	}

	return 0;
}

void GetNeighborPixel(inout uint depthSum, inout uint numNeighbors, inout bool bAtDiscontinuity, in ivec2 pos)
{
    uint depth = imageLoad(g_outputDepth, pos).x;

	if ((depth & (PACKED_DISCONTINUITY_FOREGROUND | PACKED_DISCONTINUITY_BACKGROUND | PACKED_OCCLUSION)) != 0)
    {
        bAtDiscontinuity = true;
    }
    else if ((depth & PACKED_DEPTH_BITS) != 0)
    {
        depthSum += DEPTH_UNPACK_UINT(depth);
		numNeighbors += 1;
    }
}

bool FillInvalidPixel(inout uint depth, in ivec2 inPos, in ivec2 texSize, in int occlusionDir)
{
	if(inPos.x < 1 || inPos.y < 1 || inPos.x > texSize.x - 2 || inPos.y > texSize.y - 2)
	{
		return false;
	}

    uint depthSum = 0;
    uint numNeighbors = 0;
	bool bAtDiscontinuity = false;

    GetNeighborPixel(depthSum, numNeighbors, bAtDiscontinuity, inPos + ivec2(-1, 0));
    GetNeighborPixel(depthSum, numNeighbors, bAtDiscontinuity, inPos + ivec2(1, 0));   
	GetNeighborPixel(depthSum, numNeighbors, bAtDiscontinuity, inPos + ivec2(0, -1));
    GetNeighborPixel(depthSum, numNeighbors, bAtDiscontinuity, inPos + ivec2(0, 1));

	if(!bAtDiscontinuity && numNeighbors >= 2)
	{
		depth = (depthSum / numNeighbors) << 16;
		return true; // Consider depth valid for blending purposes
	}

	depth = FindBackgroundPixel(inPos, texSize, occlusionDir);
	return false;
}



void GetFilterPixel(inout uint depthSum, inout uint numNeighbors, in ivec2 pos, inout uvec2 minMaxDepth, in bool bIsCrossEye)
{
    uint depth = bIsCrossEye ? imageLoad(g_crossEyeDepth, pos).x : imageLoad(g_outputDepth, pos).x ;

    if ((depth & PACKED_DEPTH_BITS) == 0)
    {
        return;
    }

	uint sampleDepth = DEPTH_UNPACK_UINT(depth);
	
	minMaxDepth = uvec2(min(minMaxDepth.x, sampleDepth), max(minMaxDepth.y, sampleDepth));

    depthSum += sampleDepth;
    numNeighbors += 1;
}

// Filter rogue single-pixel specks in valid areas
bool FilterValidPixel(inout uint depth, in ivec2 inPos, in ivec2 texSize, in bool bIsCrossEye)
{
	if(inPos.x < 1 || inPos.y < 1 || inPos.x > texSize.x - 2 || inPos.y > texSize.y - 2)
	{
		return true;
	}
	uint pixelDepth = DEPTH_UNPACK_UINT(depth);

    uint depthSum = pixelDepth;
    uint numNeighbors = 0;
	uvec2 minMaxNeighborDepth = uvec2(0x7fff, 0);

    GetFilterPixel(depthSum, numNeighbors, inPos + ivec2(-1, 0), minMaxNeighborDepth, bIsCrossEye);
    GetFilterPixel(depthSum, numNeighbors, inPos + ivec2(1, 0), minMaxNeighborDepth, bIsCrossEye);   
	GetFilterPixel(depthSum, numNeighbors, inPos + ivec2(0, -1), minMaxNeighborDepth, bIsCrossEye);
	GetFilterPixel(depthSum, numNeighbors, inPos + ivec2(0, 1), minMaxNeighborDepth, bIsCrossEye);

	uint metaDataBits = (depth & PACKED_DEPTH_METADATA_BITS);

	if(numNeighbors >= 3 && (minMaxNeighborDepth.y - minMaxNeighborDepth.x) < 16 && 
		(abs(pixelDepth - minMaxNeighborDepth.x) > 32 || abs(pixelDepth - minMaxNeighborDepth.y) > 32))
	{
		depth = ((depthSum / (numNeighbors + 1)) << 16) | metaDataBits;
	}

	return true;
}




layout( local_size_x = 16, local_size_y = 16, local_size_z = 1 ) in;

void main()
{	
	uint line = uint(gl_GlobalInvocationID.y);
	uint side = uint(gl_WorkGroupID.z);
	uint col = uint(gl_GlobalInvocationID.x);

	ivec2 texSize = imageSize(g_outputDepth);
	int frameWidth = texSize.x / 2;

	ivec2 inPos = ivec2(col + side * frameWidth, line);

	// Get direction of background occlusions.
	int occlusionDir = ((side == 0) == g_ubo.bCameraIPDGreaterThanHMD) ? 1 : -1;

	
	uint depth = imageLoad(g_outputDepth, inPos).x;
	bool bDepthValid = ((depth & PACKED_DEPTH_BITS) != 0);

	if(bDepthValid)
	{	
		bDepthValid = FilterValidPixel(depth, inPos, texSize, false);

		// Grow background occlusion edges to remove foreground pixel bleed
		if((depth & PACKED_DISCONTINUITY_BACKGROUND) != 0)
		{
			depth |= (0x100 | (occlusionDir < 0 ? PACKED_OFFSET_X_SIGN : 0));
		}	
	}
	else
	{
		bDepthValid = FillInvalidPixel(depth, inPos, texSize, occlusionDir);
	}

	bool bHasOcclusion = (depth & PACKED_OCCLUSION) != 0;
	

	uint crossDepth = g_push.bDoCrossEye ? imageLoad(g_crossEyeDepth, inPos).x : 0;
	bool bHasCrossOcclusion = (crossDepth & PACKED_CROSS_OCCLUSION) != 0;
	bool bCrossDepthValid = ((crossDepth & PACKED_DEPTH_BITS) != 0);

	if(bCrossDepthValid)
	{
		bCrossDepthValid = FilterValidPixel(crossDepth, inPos, texSize, true);
	}

	uint historyDepth = g_push.bUseDepthHistory ? imageLoad(g_depthHistory, inPos).x : 0;
	bool bHasHistoryOcclusion = (historyDepth & PACKED_OCCLUSION) != 0;
	bool bHistoryValid = ((historyDepth & PACKED_DEPTH_BITS) != 0);

	vec2 uvPos = vec2(inPos) / vec2(imageSize(g_depthHistory));


	uint outDepth;
	bool bMixWithHistory = bHistoryValid;
	bool bOccludedPixelChosen = false;

	// Choose cross-eye pixel
	if((bCrossDepthValid && !bDepthValid) || (bCrossDepthValid && bHasOcclusion && !bHasCrossOcclusion))
	{
		outDepth = (crossDepth & (PACKED_DEPTH_BITS | PACKED_OCCLUSION_BITS)) | ((crossDepth & PACKED_CONFIDENCE_BITS) >> 1);
		outDepth |= PACKED_OCCLUSION | (depth & (PACKED_OFFSET_BITS | PACKED_OCCLUSION_BITS));

		bMixWithHistory = bHistoryValid;
	}
	else if(bHistoryValid && !bDepthValid) // Fill in with history directly
	{

		outDepth = (historyDepth & PACKED_DEPTH_BITS) | (depth & PACKED_OFFSET_BITS) | PACKED_OCCLUSION | PACKED_CROSS_OCCLUSION | min((historyDepth & PACKED_CONFIDENCE_BITS), g_ubo.TemporalReprojectionDecayBuffer);

		bMixWithHistory = false;
	}
	else // Choose regular pixel
	{
		outDepth = depth | (crossDepth & PACKED_CROSS_OCCLUSION);
		bOccludedPixelChosen = bHasOcclusion;

		bMixWithHistory = bHistoryValid;
	}


	if(bMixWithHistory && (!bOccludedPixelChosen || !bHasHistoryOcclusion))
	{
		float depthDiff =  DEPTH_UNPACK(outDepth) - DEPTH_UNPACK(historyDepth);

		bool bOverMaxBlend = abs(depthDiff) > g_ubo.TemporalReprojectionMaxBlendDistance;

		uint inConf = outDepth & PACKED_CONFIDENCE_BITS;
		uint historyConf = historyDepth & PACKED_CONFIDENCE_BITS;


		if(bOverMaxBlend && historyConf == 0 && inConf > 1)
		{
			// Discard history if it's unstable 
		}
		else 
		if(bOverMaxBlend && historyConf == 0)// && depthDiff < 0.0)
		{
			// If the depth difference too great and we don't have a stable history, discard histroy and add a buffer of confidence.
			// This is to dampen flickering depth values.

			uint outConf = max(g_ubo.TemporalReprojectionDecayBuffer, inConf);

			outDepth = (outDepth & PACKED_DEPTH_BITS) | (outDepth & (PACKED_OCCLUSION_BITS | PACKED_OFFSET_BITS)) | outConf;
		}
		else // Blend history
		{		
			float diffFactor = bOverMaxBlend ? clamp((2.0 - abs(depthDiff)) / g_ubo.TemporalReprojectionMaxBlendDistance, 0.0, 1.0) : 1.0;

			float confFactor = clamp(1.0 + ((historyConf - inConf) / 15.0), 0.5, 1.0);

			float factor = diffFactor * confFactor * g_ubo.TemporalReprojectionBlendFactor;

			float depthBlend = mix(DEPTH_UNPACK(outDepth), DEPTH_UNPACK(historyDepth), factor);

			// Count down the confidence for each frame we have a valid depth discrepency.
			uint outConf = bOverMaxBlend ? clamp(historyConf - 1, 0u, g_ubo.TemporalReprojectionDecayBuffer) : clamp(max(inConf, historyConf), g_ubo.TemporalReprojectionDecayBuffer, 15u);

			
			outDepth = DEPTH_PACK(depthBlend) | (outDepth & (PACKED_OCCLUSION_BITS | PACKED_OFFSET_BITS)) | outConf;
		}
	}
	else if(g_push.bUseDepthHistory)
	{
		// Clamp confidence to prevent flicker in next frame
		uint outConf = clamp((outDepth & PACKED_CONFIDENCE_BITS), g_ubo.TemporalReprojectionDecayBuffer, 7u);

		outDepth = (outDepth & PACKED_DEPTH_BITS) | (outDepth & (PACKED_OCCLUSION_BITS | PACKED_OFFSET_BITS)) | outConf;
	}


	if(g_push.bDoCrossEye && (outDepth & PACKED_OCCLUSION) == 0 && (outDepth & PACKED_CROSS_OCCLUSION) == 0)
	{
		float depthDiff = abs(DEPTH_UNPACK(depth) - DEPTH_UNPACK(crossDepth));

		// Prevent blending cameras
		outDepth |= (depthDiff > 0.01) ? PACKED_CROSS_OCCLUSION : 0;
	}


	imageStore(g_outputDepth, inPos, uvec4(outDepth, 0, 0, 0));
}
