
#ifndef _VS_OUTPUTS_INCLUDED
#define _VS_OUTPUTS_INCLUDED

struct VS_OUTPUT
{
	float4 position : SV_POSITION;
    float4 screenPos : TEXCOORD0;
    float4 cameraReprojectedUVs : TEXCOORD1;
    float4 crossCameraReprojectedUVs : TEXCOORD2;
	float projectionConfidence : TEXCOORD3;
    float cameraSelect : TEXCOORD4;
    float cameraBlendFactor : TEXCOORD5;
    float cameraSampleOffset : TEXCOORD6;
    float4 prevHMDFrameScreenPos : TEXCOORD7;
    float4 prevCameraFrameScreenPos : TEXCOORD8;
    float2 motionVectors : TEXCOORD9;
};

#endif //_VS_OUTPUTS_INCLUDED
