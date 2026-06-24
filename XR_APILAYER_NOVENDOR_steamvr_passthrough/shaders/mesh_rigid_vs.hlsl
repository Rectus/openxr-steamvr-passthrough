
#include "common_vs.hlsl"
#include "vs_outputs.hlsl"


cbuffer vsMeshConstantBuffer : register(b2)
{
    float4x4 g_meshToWorldTransform;
};


VS_OUTPUT main(float3 inPosition : POSITION, uint vertexID : SV_VertexID)
{
    VS_OUTPUT output;

    float4 worldPos = mul(g_meshToWorldTransform, float4(inPosition, 1.0));
       
    float4 cameraUVs = mul((g_depthUVBounds.x < 0.5) ? g_worldToCameraFrameProjectionUVNormLeft : g_worldToCameraFrameProjectionUVNormRight, worldPos);
    output.cameraReprojectedUVs = cameraUVs;
    
    float4 crossCameraUVs = mul((g_depthUVBounds.x < 0.5) ? g_worldToCameraFrameProjectionUVNormRight : g_worldToCameraFrameProjectionUVNormLeft, worldPos);
    output.crossCameraReprojectedUVs = crossCameraUVs;
    
    output.position = mul(g_worldToHMDProjection, worldPos);
    output.screenPos = output.position;
    output.prevCameraFrameScreenPos = mul(g_prevCameraFrame_WorldToHMDProjection, worldPos);
    output.prevHMDFrameScreenPos = mul(g_prevHMDFrame_WorldToHMDProjection, worldPos);
    
    output.projectionConfidence = 1.0;
	output.cameraSelect = 0.0;
    output.cameraBlendFactor = 1.0;
    output.cameraSampleOffset = 0.0;
    output.motionVectors = 0.0;

    return output;
}
