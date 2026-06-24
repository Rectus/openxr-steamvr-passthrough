
#include "common_ps.hlsl"
#include "vs_outputs.hlsl"
#include "util.hlsl"


#ifdef VULKAN

SamplerState g_samplerState : register(s5);
Texture2D g_cameraFrameTexture : register(t5);
Texture2D<float2> g_fisheyeCorrectionTexture : register(t6);

#else

SamplerState g_samplerState : register(s0);
Texture2D<float4> g_cameraFrameTexture : register(t0);
Texture2D<float2> g_fisheyeCorrectionTexture : register(t1);

#endif


float4 main(VS_OUTPUT input) : SV_TARGET
{
    float alpha = 1.0;
	
    //if (g_doCutout)
    //{
    //    clip(input.cameraOcclusion.x);
    //    alpha = saturate(input.cameraOcclusion.x);
    //}
    
    if (g_bUseDepthCutoffRange)
    {
        float depth = g_bHasReversedDepth ? (1.0 - input.screenPos.z) : input.screenPos.z;
        clip(depth - g_depthCutoffRange.x);
        clip(g_depthCutoffRange.y - depth);
    }

	float2 outUvs = (input.cameraReprojectedUVs.xy / input.cameraReprojectedUVs.w);

    if (g_bClampCameraFrame)
    {
        clip(input.cameraReprojectedUVs.w);
        clip(outUvs);
        clip(1 - outUvs);
    }
    
    if (g_bUseFisheyeCorrection)
    {
        // Remap and clamp to frame UV bounds.
        outUvs = outUvs * (g_uvBounds.zw - g_uvBounds.xy) + g_uvBounds.xy;
        outUvs = clamp(outUvs, g_uvBounds.xy, g_uvBounds.zw);
        
        float2 correction = g_fisheyeCorrectionTexture.Sample(g_samplerState, outUvs);
        outUvs += correction;
    }
    else
    {
        outUvs.y = 1 - outUvs.y;
        
        // Remap and clamp to frame UV bounds.
        outUvs = outUvs * (g_uvBounds.zw - g_uvBounds.xy) + g_uvBounds.xy;
        outUvs = clamp(outUvs, g_uvBounds.xy, g_uvBounds.zw);
    }
    
    outUvs.x += input.cameraSampleOffset;
      
    float3 rgbColor = g_cameraFrameTexture.Sample(g_samplerState, outUvs).rgb;
    
    if (g_sharpness != 0.0)
    {
        float3 textureSize;
        g_cameraFrameTexture.GetDimensions(0, textureSize.x, textureSize.y, textureSize.z);
        rgbColor *= 1 + g_sharpness * 4;
        rgbColor -= g_cameraFrameTexture.Sample(g_samplerState, outUvs + float2(-1, 0) / textureSize.xy).rgb * g_sharpness;
        rgbColor -= g_cameraFrameTexture.Sample(g_samplerState, outUvs + float2(1, 0) / textureSize.xy).rgb * g_sharpness;
        rgbColor -= g_cameraFrameTexture.Sample(g_samplerState, outUvs + float2(0, -1) / textureSize.xy).rgb * g_sharpness;
        rgbColor -= g_cameraFrameTexture.Sample(g_samplerState, outUvs + float2(0, 1) / textureSize.xy).rgb * g_sharpness;
    }
    
    //rgbColor += float3(max(0, input.cameraOcclusion.x), -min(0, input.cameraOcclusion.x), 0);

    
	if (g_bDoColorAdjustment)
	{
        rgbColor = pow(abs(rgbColor), g_gammaCorrection);
        
		// Using CIELAB D65 to match the EXT_FB_passthrough adjustments.
		float3 labColor = LinearRGBtoLAB_D65(rgbColor);
		float LPrime = clamp((labColor.x - 50.0) * g_contrast + 50.0, 0.0, 100.0);
		float LBis = clamp(LPrime + g_brightness, 0.0, 100.0);
		float2 ab = labColor.yz * g_saturation;

		rgbColor = LABtoLinearRGB_D65(float3(LBis, ab.xy));
	}

    if (g_bDebugDepth)
    {
        float depth = (g_bHasReversedDepth ? ((g_depthRange.y - g_depthRange.x) - input.screenPos.z) : input.screenPos.z) / (g_depthRange.y - g_depthRange.x) - g_depthRange.x;
        rgbColor = float3(depth, depth, depth);
    }
    if (g_debugOverlay == 1) // Confidence
    {
        if (input.projectionConfidence < 0.0)
        {
            rgbColor.r += 0.5;
        }
        else if (input.projectionConfidence > 0.0)
        {
            rgbColor.g += input.projectionConfidence * 0.25;
        }
        else
        {
            rgbColor.b += 0.25;
        }
    }
    else if (g_debugOverlay == 6) // Camera pixel offset
    {
        if(input.cameraSampleOffset != 0.0)
        {
            rgbColor.g += max(input.cameraSampleOffset * 32.0, 0.0);
            rgbColor.b += max(-input.cameraSampleOffset * 32.0, 0.0);
        }
    }
    else if (g_debugOverlay == 7) // Motion vectors
    {
        rgbColor.rg += input.motionVectors * 8.0;
    }
    
    rgbColor = g_bPremultiplyAlpha ? rgbColor * g_opacity * alpha : rgbColor;
	
    return float4(rgbColor, g_opacity * alpha);
}
