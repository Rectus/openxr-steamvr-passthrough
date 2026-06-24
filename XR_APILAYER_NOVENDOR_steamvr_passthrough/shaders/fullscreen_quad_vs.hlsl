
//#include "common_vs.hlsl"
#include "vs_outputs.hlsl"

VS_OUTPUT main(uint vertexID : SV_VertexID)
{
    VS_OUTPUT output;

	// Single triangle from (0, 0) to (2, 2).
    float2 uvCoords = float2((min(vertexID, 2) >> 1) * 2, (min(vertexID, 2) & 1) * 2) * 2 - 1;

    output.position = float4(uvCoords, 0, 1);
    
    output.cameraReprojectedUVs = float4(uvCoords, 1, 1);
    output.crossCameraReprojectedUVs = float4(uvCoords, 1, 1);
    output.screenPos = float4(uvCoords, 1, 1);
    
    output.projectionConfidence = 1;      
    output.cameraSelect = 0.0;
    output.cameraBlendFactor = 0.0;
    output.cameraSampleOffset = 0.0;
    output.prevHMDFrameScreenPos = 0;
    output.prevCameraFrameScreenPos = 0;
    output.motionVectors = 0.0;

#ifdef VULKAN
	output.position.y *= -1.0;
#endif
 
    return output;
}
