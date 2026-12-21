
#include "common_ps.hlsl"
#include "vs_outputs.hlsl"
#include "util.hlsl"


#ifdef VULKAN

SamplerState g_samplerState : register(s7);
Texture2DArray g_cameraFrameTexture : register(t7);
Texture2D<float2> g_fisheyeCorrectionTexture : register(t8);

#else

SamplerState g_samplerState : register(s0);
Texture2DArray g_cameraFrameTexture : register(t0);
Texture2D<float2> g_fisheyeCorrectionTexture : register(t1);

#endif


[earlydepthstencil]
float main(VS_OUTPUT input) : SV_TARGET
{	
	float3 color;
    
    bool bInvertOutput = g_bMaskedInvert;

	if (g_bMaskedUseCamera)
	{
        float2 outUvs = input.cameraReprojectedUVs.xy / input.cameraReprojectedUVs.w;
        outUvs = outUvs * (g_uvBounds.zw - g_uvBounds.xy) + g_uvBounds.xy;
        outUvs = clamp(outUvs, g_uvBounds.xy, g_uvBounds.zw);   
        
        outUvs.x += (!g_doCutout || input.cameraSelect == 0.0) ? input.cameraSampleOffset : 0;

        if (g_bUseFisheyeCorrection)
        {
            outUvs += g_fisheyeCorrectionTexture.Sample(g_samplerState, outUvs);
        }
		
		color = g_cameraFrameTexture.Sample(g_samplerState, float3(outUvs, 0)).rgb;
        
        if(g_bUseFisheyeCorrection && g_doCutout)
        {
            float2 crossUvs = (input.crossCameraReprojectedUVs.xy / input.crossCameraReprojectedUVs.w);
            crossUvs = crossUvs * (g_crossUVBounds.zw - g_crossUVBounds.xy) + g_crossUVBounds.xy;
            crossUvs = clamp(crossUvs, g_crossUVBounds.xy, g_crossUVBounds.zw);
            crossUvs += g_fisheyeCorrectionTexture.Sample(g_samplerState, crossUvs);
        
            float3 crossRGBColor = g_cameraFrameTexture.Sample(g_samplerState, float3(crossUvs, 0)).rgb;
            
            color = lerp(color, crossRGBColor, input.cameraSelect);
        }
        
        bInvertOutput = !bInvertOutput;
    }
	else
	{
        float2 outUvs = Remap(input.screenPos.xy / input.screenPos.w, float2(-1.0, -1.0), float2(1.0, 1.0), float2(0.0, 1.0), float2(1.0, 0.0));

        color = g_cameraFrameTexture.Sample(g_samplerState, 
			float3((outUvs * (g_uvPrepassBounds.zw - g_uvPrepassBounds.xy) + g_uvPrepassBounds.xy), float(g_arrayIndex))).rgb;
    }

	float3 difference = LinearRGBtoLAB_D65(color) - LinearRGBtoLAB_D65(g_maskedKey);

    float2 distChromaSqr = float2(pow(difference.y, 2), pow(difference.z, 2));
	float fracChromaSqr = pow(g_maskedFracChroma, 2);

	float distChroma = smoothstep(fracChromaSqr, fracChromaSqr + pow(g_maskedSmooth, 2), (distChromaSqr.x + distChromaSqr.y));
	float distLuma = smoothstep(g_maskedFracLuma, g_maskedFracLuma + g_maskedSmooth, abs(difference.x));
    
    return bInvertOutput ? 1.0 - max(distChroma, distLuma) : max(distChroma, distLuma);
}
