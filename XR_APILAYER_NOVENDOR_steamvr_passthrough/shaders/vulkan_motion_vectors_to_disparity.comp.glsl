
#version 450

#ifndef VULKAN // To make the VS GLSL extension shut up
#extension GL_KHR_vulkan_glsl: enable
#endif


layout(constant_id = 0) const int g_minDisparity = 0;
layout(constant_id = 1) const int g_maxDisparity = 96 * 16;
layout(constant_id = 2) const float g_minZ = 0.05;
layout(constant_id = 3) const bool g_bRightEyeInputDisparityInverted = false;
layout(constant_id = 4) const bool g_bRightEyeOutputDisparityInverted = false;
layout(constant_id = 5) const bool g_bUseInputConfidence = true;
layout(constant_id = 6) const bool g_bUseHistoryMotionVectors = false;
layout(constant_id = 7) const int g_disparityBilateralDistance = 5;
layout(constant_id = 8) const int g_depthBilateralDistance = 2;


layout( binding = 4, rg16i ) uniform writeonly iimage2D g_dispconf;
layout( binding = 13 ) uniform isampler2DArray g_stereoMotionVectors;
layout( binding = 14 ) uniform usampler2DArray g_stereoCost;


layout( local_size_x = 16, local_size_y = 16, local_size_z = 1 ) in;

void main()
{
    ivec2 inPos = ivec2(gl_GlobalInvocationID.xy);
    uint frameSide = gl_WorkGroupID.z;
    float frameSideSign = gl_WorkGroupID.z == 0 ? 1.0 : -1.0;

    ivec2 inSize = textureSize(g_stereoMotionVectors, 0).xy;
    
    vec2 uvPos = (vec2(inPos) + vec2(0.5, 0.5)) / vec2(inSize);

    ivec2 outPos = inPos + ivec2(inSize.x * frameSide, 0);

    // Don't process outside image boundary.
    if(inPos.x >= inSize.x || inPos.y >= inSize.y)
    {
        return;
    }

    vec2 motionVec = vec2(texture(g_stereoMotionVectors, vec3(uvPos, frameSide)).xy) / vec2(32.0, 32.0);
	int confidence = int(0xff - texture(g_stereoCost, vec3(uvPos, frameSide)).x) * 128;

    // Disparity range
    if(abs(motionVec.x) * 16 >= g_maxDisparity)
    {
        imageStore(g_dispconf, outPos, ivec4(g_maxDisparity / 16, 0, 0, 0));
        return;
    }

    // Opposite direction
    if((motionVec.x * frameSideSign) > 0.5)
    {
        imageStore(g_dispconf, outPos, ivec4(0, -1, 0, 0));
        return;
    } 

    // Invalid vertical offset
    if(abs(motionVec.y) >= 0.5)
    {
        confidence = confidence - int(abs(motionVec.y) * 500.0);
    }

    vec2 crossPos = uvPos + vec2(motionVec / vec2(inSize));

    // Left-right consistency check.
    if(crossPos.x >= 0.0 && crossPos.x < 1.0 && crossPos.y >= 0.0 && crossPos.y < 1.0)
    {
        vec2 crossMotionVec = vec2(texture(g_stereoMotionVectors, vec3(crossPos, 1 - frameSide)).xy) / vec2(32.0, 32.0);

        vec2 leftRightDelta = motionVec + crossMotionVec;

        float dist = length(leftRightDelta);

        if(dist > 8.0)
        {
            confidence = -2;
        }
        else if(dist > 0.5)
        {
            confidence = confidence - int(length(leftRightDelta) * 1000.0);
        }
    }
    else
    {
        confidence = -1;
    }

    imageStore(g_dispconf, outPos, ivec4(int(abs(motionVec.x * 16.0)) , confidence, 0, 0));
}
