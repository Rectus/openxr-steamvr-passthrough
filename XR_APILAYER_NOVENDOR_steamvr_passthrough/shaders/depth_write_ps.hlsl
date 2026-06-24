

#include "common_ps.hlsl"
#include "vs_outputs.hlsl"
#include "util.hlsl"


int4 main(VS_OUTPUT input) : SV_Target
{
	int confidence = Remap(input.projectionConfidence, 0.0, 1.0, -15.0, 127.0);
	return int4(confidence, input.cameraSelect,  input.cameraSampleOffset,  0);
}
