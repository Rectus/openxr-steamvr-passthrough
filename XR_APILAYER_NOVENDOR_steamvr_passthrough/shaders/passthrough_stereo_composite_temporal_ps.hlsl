
#include "common_ps.hlsl"
#include "vs_outputs.hlsl"
#include "util.hlsl"


SamplerState g_samplerState : register(s0);
Texture2D<float4> g_cameraFrameTexture : register(t0);
Texture2D<float2> g_fisheyeCorrectionTexture : register(t1);

Texture2D<half4> g_prevCameraHistory : register(t2);
RWTexture2D<half4> g_cameraHistory : register(u1);



float4 main(VS_OUTPUT input) : SV_TARGET
{
    float alpha = 1.0;
	
    //if (g_doCutout)
    //{
    //    clip(input.cameraBlendConfidence.x >= 0.5 ? -1 : 1);
    //    alpha = 1 - saturate(input.projectionConfidence.x * 2);
    //}
    
    if (g_bUseDepthCutoffRange)
    {
        float depth = g_bHasReversedDepth ? (1.0 - input.screenPos.z) : input.screenPos.z;
        clip(depth - g_depthCutoffRange.x);
        clip(g_depthCutoffRange.y - depth);
    }


	float2 outUvs = (input.cameraReprojectedUVs.xy / input.cameraReprojectedUVs.w);
    float2 crossUvs = (input.cameraReprojectedUVs.xy / input.cameraReprojectedUVs.w);

    if (g_bClampCameraFrame)
    {
        clip(input.cameraReprojectedUVs.w);
        clip(outUvs);
        clip(1 - outUvs);
    }

    
    // Remap and clamp to frame UV bounds.
    outUvs = outUvs * (g_uvBounds.zw - g_uvBounds.xy) + g_uvBounds.xy;
    outUvs = clamp(outUvs, g_uvBounds.xy, g_uvBounds.zw);   
    outUvs += g_fisheyeCorrectionTexture.Sample(g_samplerState, outUvs);

    outUvs.x += input.cameraSelect == 0.0 ? input.cameraSampleOffset : 0;
      
    
    float3 rgbColor = g_cameraFrameTexture.Sample(g_samplerState, outUvs).rgb;   
    float3 minColor = rgbColor;
    float3 maxColor = rgbColor;
    
    float sharpness = g_sharpness + 0.5;

    rgbColor *= (1 + sharpness * 4);
       
    float2 frameSize;
    g_cameraFrameTexture.GetDimensions(frameSize.x, frameSize.y);
    
    float3 sample = g_cameraFrameTexture.Sample(g_samplerState, outUvs + float2(-1, 0) / frameSize.xy).rgb;
    rgbColor -= sample * sharpness;
    minColor = min(minColor, sample);
    maxColor = max(maxColor, sample);
        
    sample = g_cameraFrameTexture.Sample(g_samplerState, outUvs + float2(1, 0) / frameSize.xy).rgb;
    rgbColor -= sample * sharpness;
    minColor = min(minColor, sample);
    maxColor = max(maxColor, sample);
        
    sample = g_cameraFrameTexture.Sample(g_samplerState, outUvs + float2(0, -1) / frameSize.xy).rgb;
    rgbColor -= sample * sharpness;
    minColor = min(minColor, sample);
    maxColor = max(maxColor, sample);
        
    sample = g_cameraFrameTexture.Sample(g_samplerState, outUvs + float2(0, 1) / frameSize.xy).rgb;
    rgbColor -= sample * sharpness;
    minColor = min(minColor, sample);
    maxColor = max(maxColor, sample);
    
    
    float3 crossRGBColor = rgbColor;
    float3 crossMinColor = rgbColor;
    float3 crossMaxColor = rgbColor;
    
    [branch]
    if(input.cameraSelect > 0.5 || input.cameraBlendFactor > 0.0)
    {
        crossUvs = crossUvs * (g_crossUVBounds.zw - g_crossUVBounds.xy) + g_crossUVBounds.xy;
        crossUvs = clamp(crossUvs, g_crossUVBounds.xy, g_crossUVBounds.zw);
        crossUvs += g_fisheyeCorrectionTexture.Sample(g_samplerState, crossUvs);
        
        crossRGBColor = g_cameraFrameTexture.Sample(g_samplerState, crossUvs).rgb;
        
        crossMinColor = crossRGBColor;
        crossMaxColor = crossRGBColor;
        
        crossRGBColor *= (1 + sharpness * 4);
        
        sample = g_cameraFrameTexture.Sample(g_samplerState, crossUvs + float2(-1, 0) / frameSize.xy).rgb;
        crossRGBColor -= sample * sharpness;
        crossMinColor = min(crossMinColor, sample);
        crossMaxColor = max(crossMaxColor, sample);
    
        sample = g_cameraFrameTexture.Sample(g_samplerState, crossUvs + float2(1, 0) / frameSize.xy).rgb;
        crossRGBColor -= sample * sharpness;
        crossMinColor = min(crossMinColor, sample);
        crossMaxColor = max(crossMaxColor, sample);
    
        sample = g_cameraFrameTexture.Sample(g_samplerState, crossUvs + float2(0, -1) / frameSize.xy).rgb;
        crossRGBColor -= sample * sharpness;
        crossMinColor = min(crossMinColor, sample);
        crossMaxColor = max(crossMaxColor, sample);
    
        sample = g_cameraFrameTexture.Sample(g_samplerState, crossUvs + float2(0, 1) / frameSize.xy).rgb;
        crossRGBColor -= sample * sharpness;
        crossMinColor = min(crossMinColor, sample);
        crossMaxColor = max(crossMaxColor, sample);
    }
    
    float3 crossRGBColorClamped = min(maxColor, max(crossRGBColor, minColor));
    
    
    // Blend together both cameras based on which ones are valid and have the closest pixels.
    
    float2 camTexCoords = outUvs * (frameSize - float2(1, 1));
    float2 camPixel = floor(camTexCoords);
    
    float2 crossCamTexCoords = crossUvs * (frameSize - float2(1, 1));
    float2 crossCamPixel = floor(crossCamTexCoords);
    
    // How far the current pixel is to the sampled one
    float distanceFactor = abs(camTexCoords.x - camPixel.x - 0.5) + abs(camTexCoords.y - camPixel.y - 0.5);
    float crossDistanceFactor = abs(crossCamTexCoords.x - crossCamPixel.x - 0.5) + abs(crossCamTexCoords.y - crossCamPixel.y - 0.5);
    
    float pixelDistanceBlend = saturate(distanceFactor * g_cameraCombineExponent + (1 - crossDistanceFactor * g_cameraCombineExponent));
 
    float combineFactor = saturate(input.cameraBlendFactor * g_cameraCombineFactor * input.projectionConfidence);
    float finalCameraBlendFactor = lerp(input.cameraSelect, pixelDistanceBlend, combineFactor);

    float3 blendColor = lerp(crossRGBColor, crossRGBColorClamped, combineFactor);
    rgbColor = lerp(rgbColor, blendColor, finalCameraBlendFactor);
    

    minColor = lerp(minColor, crossMinColor, input.cameraSelect);
    maxColor = lerp(maxColor, crossMaxColor, input.cameraSelect);

    
    float3 historyTextureSize;
    g_prevCameraHistory.GetDimensions(0, historyTextureSize.x, historyTextureSize.y, historyTextureSize.z);
    
    float2 prevScreenUvs = (input.prevCameraFrameScreenPos.xy / input.prevCameraFrameScreenPos.w) * float2(0.5, 0.5) + float2(0.5, 0.5);
    prevScreenUvs.y = 1 - prevScreenUvs.y;
    
    float2 newScreenUvs = (input.screenPos.xy / input.screenPos.w) * float2(0.5, 0.5) + float2(0.5, 0.5);
    newScreenUvs.y = 1 - newScreenUvs.y;
     
    float2 prevTexCoords = prevScreenUvs * historyTextureSize.xy;
    uint2 prevPixel = floor(prevTexCoords);
    
    float4 historyColor;
    
    [branch]
    if (g_temporalFilteringSampling == 0)
    {
        historyColor = g_prevCameraHistory.Load(uint3(prevPixel, 0));
    }
    else if (g_temporalFilteringSampling == 1)
    {
        historyColor = g_prevCameraHistory.SampleLevel(g_samplerState, prevScreenUvs, 0);
    }
    else if (g_temporalFilteringSampling == 2)
    {
        historyColor = bicubic_b_spline_4tap(g_prevCameraHistory, g_samplerState, prevScreenUvs, historyTextureSize.xy);
    }
    else if (g_temporalFilteringSampling == 3)
    {
        historyColor = catmull_rom_9tap(g_prevCameraHistory, g_samplerState, prevScreenUvs, historyTextureSize.xy);
    }
    else
    {
        historyColor = lanczos2(g_prevCameraHistory, prevScreenUvs, historyTextureSize.xy);
    }

    // Clip history color to AABB of neighborhood color values + some configurable leeway.
    
    float3 historyColorClipped = min(maxColor * (1.0 + g_temporalFilteringColorRangeCutoff), max(historyColor.rgb, minColor * (1.0 - g_temporalFilteringColorRangeCutoff)));

    // Flicker reduction attempt based on: 
    // C Glover - Temporal Anti Aliasing Implementation and Extensions
    // B Karis - High Quality Temporal Supersampling, SIGGRAPH 2014
    
    float isClipped = any(historyColor.rgb - historyColorClipped) ? 1 : 0;
    
    historyColor.rgb = isClipped != 0 ? lerp(historyColor.rgb, historyColorClipped, historyColor.a) : historyColor.rgb;

    float invAlphaFactor = 0.9;

    
    float prevDistanceFactor = clamp((abs(prevTexCoords.x - prevPixel.x - 0.5) + abs(prevTexCoords.y - prevPixel.y - 0.5)), 0.05, 1);
    
    float confidence = lerp(distanceFactor, crossDistanceFactor, finalCameraBlendFactor) + (1 - prevDistanceFactor);

    float finalHistoryFactor = clamp(confidence, 0, g_temporalFilteringFactor);
    rgbColor = lerp(rgbColor, historyColor.rgb, finalHistoryFactor);
    
    float clipHistory = (historyColor.a == 0) ? isClipped : lerp(isClipped, historyColor.a, finalHistoryFactor);
    
    if(g_bIsFirstRenderOfCameraFrame)
    {
        g_cameraHistory[floor(newScreenUvs * historyTextureSize.xy)] = float4(rgbColor, input.projectionConfidence >= 0 ? clipHistory : 1);
    }
    
    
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
    else if (g_debugOverlay == 2) // Camera selection
    {
        rgbColor.g += finalCameraBlendFactor;
    }
    else if (g_debugOverlay == 3) // Temporal blend
    {
        rgbColor.g += finalHistoryFactor;
    }
    else if (g_debugOverlay == 4) // Temporal clipping
    {
        rgbColor.b += clipHistory;
    }
    else if (g_debugOverlay == 6) // Camera pixel offset
    {
        if(input.cameraSelect == 0.0 && input.cameraSampleOffset != 0.0)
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
