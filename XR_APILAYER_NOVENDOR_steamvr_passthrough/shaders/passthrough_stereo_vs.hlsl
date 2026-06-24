
#include "common_vs.hlsl"
#include "vs_outputs.hlsl"
#include "util.hlsl"


SamplerState g_samplerState : register(s0);
Texture2D<uint> g_depthTexture : register(t0);
Texture2D<float2> g_motionVectors : register(t1);

#define PACKED_DEPTH_BITS 0xffff0000
#define PACKED_DEPTH_METADATA_BITS 0x0000ffff
#define PACKED_CONFIDENCE_BITS 0x00000007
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


float gaussian(float2 value)
{
    return exp(-0.5 * dot(value /= (g_depthFilterWidth * 2 * 0.25), value)) / 
        (2 * PI * pow(g_depthFilterWidth * 2 * 0.25, 2));
}

#define IS_BACKGROUND_NEIGHBOR(depth, minDepth, maxDepth) ((maxDepth - depth) > (depth - minDepth) ? 1 : 0)

VS_OUTPUT main(float3 inPosition : POSITION, uint vertexID : SV_VertexID)
{
	VS_OUTPUT output;
    
    float2 depthUVs = inPosition.xy * (g_depthUVBounds.zw - g_depthUVBounds.xy) + g_depthUVBounds.xy;
    uint3 texturePos = uint3(floor(depthUVs * g_depthTextureSize), 0);
    
    texturePos = clamp(texturePos, uint3(0, 0, 0), uint3(g_depthTextureSize.x - 1, g_depthTextureSize.y - 1, 0));
    
    uint depthPacked = g_depthTexture.Load(texturePos);
    
    float2 motionVectors = 0;
    
    if(g_bUseMotionVectors)
    {
        motionVectors = g_motionVectors.Load(texturePos);
        motionVectors *= g_motionVectorTimeFactor * float2(2.0, 1.0);
    }
    
    float depth = DEPTH_UNPACK(depthPacked);
    float confidence = CONFIDENCE_UNPACK(depthPacked);
    bool occlusion = (depthPacked & PACKED_OCCLUSION) != 0;
    bool crossOcclusion = (depthPacked & PACKED_CROSS_OCCLUSION) != 0;
    bool bValidDepth = (depthPacked >> 16) > 1;
    
    if(!bValidDepth)
    {
        depth = 1.0 / float(0xffff);
    }
    
    int offsetDirection = (depthPacked & PACKED_OFFSET_X_SIGN) ? -1 : 1;
    int pixelOffsetX = ((depthPacked & PACKED_OFFSET_X) >> 8) * offsetDirection;   
    
    // If the depth data has a valid pixel offset, follow it until we find a pixel without an offset.
    int numJumps = 0;
    if ((occlusion || !bValidDepth) && pixelOffsetX != 0 && g_occlusionSampleOffsetFactor > 0.0)
    {
        for (int i = 0; i < 4; i++)
        {
            numJumps++;
            uint depthPackedOffset = g_depthTexture.Load((int3) texturePos + int3(pixelOffsetX, 0, 0));
            
            int newOffsetX = ((depthPackedOffset & PACKED_OFFSET_X) >> 8) * offsetDirection;
            
            
            if (newOffsetX == 0)
            {
                // Offset away from the border to to prevent foreground bleed in
                pixelOffsetX += offsetDirection * g_occlusionSampleOffsetBorderShift;
                
                break;
            }
            
            pixelOffsetX += newOffsetX;
        }
    }
    //else if(g_occlusionSampleOffsetBorderShift > 0 && 
    //    (depthPacked & PACKED_DISCONTINUITY_FOREGROUND) == 0 && pixelOffsetX == 0)
    //{
    //    // Shift foreground pixels away from discontinuity
        
    //    uint depthL = g_depthTexture.Load(texturePos + uint3(-1, 0, 0));
    //    uint depthR = g_depthTexture.Load(texturePos + uint3(1, 0, 0));
        
    //    if((depthL & PACKED_OFFSET_X) != 0)
    //    {
    //        pixelOffsetX = g_occlusionSampleOffsetBorderShift * ((depthL & PACKED_OFFSET_X_SIGN) ? -1 : 1);
    //    }
    //    else if((depthR & PACKED_OFFSET_X) != 0)
    //    {
    //        pixelOffsetX = g_occlusionSampleOffsetBorderShift * ((depthR & PACKED_OFFSET_X_SIGN) ? 1 : -1);
    //    }
    //}
    
    float2 positionOffset = 0.0;
    
    uint maxFilterWidth = max(g_depthFilterWidth, 1);
    
    // Prevent filtering if it would sample across the image edge
    [branch]
    if (texturePos.x < maxFilterWidth || texturePos.x >= g_depthTextureSize.x - maxFilterWidth || 
             texturePos.y < maxFilterWidth || texturePos.y >= g_depthTextureSize.y - maxFilterWidth)
    {
        confidence = 0;
    } 
    else if (g_depthFilterWidth > 0 &&
        (g_depthFilterConfidenceCutout >= 1.0 || confidence < g_depthFilterConfidenceCutout))
    {
        // Simple Gaussian blur filter. Makes everything smooth and blobby. 
        // Optionally apply only on low confidence areas.     
        
        float totalWeight = 0;
        float outDepth = 0;
        
        for (int x = -g_depthFilterWidth; x <= g_depthFilterWidth; x++)
        {
            for (int y = -g_depthFilterWidth; y <= g_depthFilterWidth; y++)
            {
                uint sampleDepthInt = g_depthTexture.Load(texturePos + uint3(x, y, 0));
                float sampleDepth = float(sampleDepthInt >> 16) / float(0xffff);
                    
                float weight = gaussian(float2(x, y));
                totalWeight += weight;
                outDepth += sampleDepth * weight;
            }
        }

        depth = outDepth / totalWeight;
    }
    else if (g_depthFoldStrength > 0.0)
    {   
        // Sample neighboring pixels using a modified clamped Sobel filter, and offset any pixels along discontinuity lines.
            
        float depthU = DEPTH_UNPACK(g_depthTexture.Load(texturePos + int3(0, -1, 0)));
        float depthD = DEPTH_UNPACK(g_depthTexture.Load(texturePos + int3(0, 1, 0)));
        float depthL = DEPTH_UNPACK(g_depthTexture.Load(texturePos + int3(-1, 0, 0)));
        float depthR = DEPTH_UNPACK(g_depthTexture.Load(texturePos + int3(1, 0, 0)));
            
        float depthUL = DEPTH_UNPACK(g_depthTexture.Load(texturePos + int3(-1, -1, 0)));
        float depthDL = DEPTH_UNPACK(g_depthTexture.Load(texturePos + int3(-1, 1, 0)));
        float depthUR = DEPTH_UNPACK(g_depthTexture.Load(texturePos + int3(1, -1, 0)));
        float depthDR = DEPTH_UNPACK(g_depthTexture.Load(texturePos + int3(1, 1, 0)));
    
        float filterX = depthUL + depthL * 2.0 + depthDL - depthUR - depthR * 2.0 - depthDR; 
        float filterY = depthUL + depthU * 2.0 + depthUR - depthDL - depthD * 2.0 - depthDR;
    
        float minDepth = min(depth, min(depthU, min(depthD, min(depthL, min(depthR, min(depthUL, min(depthDL, min(depthUR, depthDR))))))));
        float maxDepth = max(depth, max(depthU, max(depthD, max(depthL, max(depthR, max(depthUL, max(depthDL, max(depthUR, depthDR))))))));
    
        float magnitude = length(float2(filterX, filterY));

        if(magnitude > g_depthFoldTreshold * 0.01)
        {
            bool inForeground = (maxDepth - depth) < (depth - minDepth) || 
                (depthPacked & PACKED_DISCONTINUITY_FOREGROUND) != 0;
                
            float2 pixelUVOffset = float2(1.0, 1.0) / (float2)g_depthTextureSize;
                
            float2 direction = normalize(float2(filterX, filterY));
                
            int numBackNeighbors = 0;
            numBackNeighbors += IS_BACKGROUND_NEIGHBOR(depthU, minDepth, maxDepth);
            numBackNeighbors += IS_BACKGROUND_NEIGHBOR(depthD, minDepth, maxDepth);
            numBackNeighbors += IS_BACKGROUND_NEIGHBOR(depthL, minDepth, maxDepth);
            numBackNeighbors += IS_BACKGROUND_NEIGHBOR(depthR, minDepth, maxDepth);
            numBackNeighbors += IS_BACKGROUND_NEIGHBOR(depthUL, minDepth, maxDepth);
            numBackNeighbors += IS_BACKGROUND_NEIGHBOR(depthDL, minDepth, maxDepth);
            numBackNeighbors += IS_BACKGROUND_NEIGHBOR(depthUR, minDepth, maxDepth);
            numBackNeighbors += IS_BACKGROUND_NEIGHBOR(depthDR, minDepth, maxDepth);
                
            float offsetFactor = 0.0;
                
            if(inForeground)
            {
                if(numBackNeighbors > 3)
                {
                    direction *= -1;
                    offsetFactor = 0.15;
                        
                }
                // no offset on 3
                else if(numBackNeighbors == 2)
                {
                    direction *= 1;
                    offsetFactor = 0.5;
                }
                else if(numBackNeighbors == 1)
                {
                    direction *= 1;
                    offsetFactor = 0.72;
                }
            }
            else
            {
                direction *= -1;
                    
                if(numBackNeighbors == 7)
                {
                    offsetFactor = 3.0;
                }
                else if(numBackNeighbors == 6)
                {
                    offsetFactor = 2.5;
                }
                else
                {
                    offsetFactor = 1.5;
                }
            }
                
            positionOffset = direction * pixelUVOffset * g_depthFoldStrength * offsetFactor;
                
            if(pixelOffsetX != 0)
            {
                pixelOffsetX -= (direction.x * g_depthFoldStrength * offsetFactor);                    
            }
        }
    }

    inPosition.xy += (positionOffset + motionVectors);
    float4 inPosNDC = float4(Remap(inPosition.xy, float2(0.0, 0.0), float2(1.0, 1.0), float2(-1.0, 1.0), float2(1.0, -1.0)), depth, 1.0);
    
    float4 worldSpacePoint = mul((g_cameraViewIndex == 0) ? g_depthFrameProjectionToWorldLeft : g_depthFrameProjectionToWorldRight, inPosNDC); 
    
    worldSpacePoint /= worldSpacePoint.w;
    
    // Clamp positions to floor height
    if ((worldSpacePoint.y) < g_floorHeightOffset)
    {
        float3 ray = normalize(worldSpacePoint.xyz - g_projectionOriginWorld);
        
        float num = (dot(float3(0, 1, 0), float3(0, g_floorHeightOffset, 0)) - dot(float3(0, 1, 0), g_projectionOriginWorld));
        float denom = dot(float3(0, 1, 0), ray);

        if (denom < 0)
        {
            worldSpacePoint = float4(g_projectionOriginWorld + ray * num / denom, 1);
        }
    }
    
    output.position = mul(g_worldToHMDProjection, worldSpacePoint);
    
    // Achor border vertices to edge of view
    if(inPosition.z > 0.0)
    {
        output.position = float4(inPosNDC.xy * output.position.w, output.position.zw);
    }
    
    output.screenPos = output.position;
    
    output.projectionConfidence = Remap(confidence, 0.0, 1.0, -0.2, 1.0);
    output.cameraSelect = (occlusion && !crossOcclusion) ? 1.0 : 0.0;
    output.cameraBlendFactor = (!occlusion && !crossOcclusion) ? 1.0 : 0.0;
    output.cameraSampleOffset = (float)pixelOffsetX * g_occlusionSampleOffsetFactor / (float)g_depthTextureSize.x;
    output.motionVectors = motionVectors;
	
#ifdef VULKAN
	output.position.y *= -1.0;
    
#else
    float4 cameraUVs = mul((g_cameraViewIndex == 0) ? g_worldToCameraFrameProjectionUVNormLeft : g_worldToCameraFrameProjectionUVNormRight, worldSpacePoint);
	output.cameraReprojectedUVs = cameraUVs;
    
    float4 crossCameraUVs = mul((g_cameraViewIndex == 0) ? g_worldToCameraFrameProjectionUVNormRight : g_worldToCameraFrameProjectionUVNormLeft, worldSpacePoint);
    output.crossCameraReprojectedUVs = crossCameraUVs;
    
    output.prevCameraFrameScreenPos = mul(g_prevCameraFrame_WorldToHMDProjection, worldSpacePoint);
    output.prevHMDFrameScreenPos = mul(g_prevHMDFrame_WorldToHMDProjection, worldSpacePoint);
    
#endif

	return output;
}
