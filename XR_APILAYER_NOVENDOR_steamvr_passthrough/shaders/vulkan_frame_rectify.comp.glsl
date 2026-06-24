

#version 450

#ifndef VULKAN // To make the VS GLSL extension shut up
#extension GL_KHR_vulkan_glsl: enable
#endif


layout( binding = 2 ) uniform sampler2D g_cameraFrame;
layout( binding = 3 ) uniform sampler2D g_uvUndistortion;
layout( binding = 10 ) uniform writeonly image2DArray g_rectifiedFrame;




// Based on the code in https://gist.github.com/TheRealMJP/c83b8c0f46b63f3a88a5986f4fa982b1 and http://vec3.ca/bicubic-filtering-in-fewer-taps/

vec3 catmull_rom_9tap_vec4(in sampler2D tex, in vec2 uv, in vec2 texSize)
{
    vec2 samplePos = uv * texSize;
    vec2 texPos1 = floor(samplePos - 0.5f) + 0.5f;
    vec2 f = samplePos - texPos1;

    vec2 w0 = f * (-0.5f + f * (1.0f - 0.5f * f));
    vec2 w1 = 1.0f + f * f * (-2.5f + 1.5f * f);
    vec2 w2 = f * (0.5f + f * (2.0f - 1.5f * f));
    vec2 w3 = f * f * (-0.5f + 0.5f * f);

    vec2 w12 = w1 + w2;
    vec2 offset12 = w2 / (w1 + w2);

    vec2 texPos0 = texPos1 - 1;
    vec2 texPos3 = texPos1 + 2;
    vec2 texPos12 = texPos1 + offset12;

    texPos0 /= texSize;
    texPos3 /= texSize;
    texPos12 /= texSize;

    vec3 result = vec3(0);
    result += textureLod(tex, vec2(texPos0.x, texPos0.y), 0).rgb * w0.x * w0.y;
    result += textureLod(tex, vec2(texPos12.x, texPos0.y), 0).rgb * w12.x * w0.y;
    result += textureLod(tex, vec2(texPos3.x, texPos0.y), 0).rgb * w3.x * w0.y;

    result += textureLod(tex, vec2(texPos0.x, texPos12.y), 0).rgb * w0.x * w12.y;
    result += textureLod(tex, vec2(texPos12.x, texPos12.y), 0).rgb * w12.x * w12.y;
    result += textureLod(tex, vec2(texPos3.x, texPos12.y), 0).rgb * w3.x * w12.y;

    result += textureLod(tex, vec2(texPos0.x, texPos3.y), 0).rgb * w0.x * w3.y;
    result += textureLod(tex, vec2(texPos12.x, texPos3.y), 0).rgb * w12.x * w3.y;
    result += textureLod(tex, vec2(texPos3.x, texPos3.y), 0).rgb * w3.x * w3.y;

    return result;
}

vec3 RGBToYCbCr(in vec3 inRGB)
{
    // Using BT.709 YCrCb factors.
    mat3x3 conversion = mat3x3(
        0.2126,  0.7152, 0.0722,
	    -0.2126/1.8556 , -0.7152/1.8556, 0.5,
	    0.5, -0.7152/1.5748, -0.0722/1.5748
    );

    return inRGB * conversion + vec3(0, 0.5, 0.5);
}

vec3 LinearToSRGB(in vec3 linearRGB)
{
    vec3 sRGB;

    sRGB.r = linearRGB.r <= 0.0031308 ? linearRGB.r * 12.92 : pow(linearRGB.r, 1 / 2.4) * 1.055 - 0.055;
    sRGB.g = linearRGB.g <= 0.0031308 ? linearRGB.g * 12.92 : pow(linearRGB.g, 1 / 2.4) * 1.055 - 0.055;
    sRGB.b = linearRGB.b <= 0.0031308 ? linearRGB.b * 12.92 : pow(linearRGB.b, 1 / 2.4) * 1.055 - 0.055;

    return sRGB;
}




layout( local_size_x = 16, local_size_y = 16, local_size_z = 1 ) in;

void main()
{
    ivec2 inSize = textureSize(g_cameraFrame, 0);
    
    ivec2 outSize = imageSize(g_rectifiedFrame).xy;

    ivec2 inPos = ivec2(gl_GlobalInvocationID.xy);

    vec2 uvPos = (vec2(inPos) + vec2(0.5, 0.5)) / (vec2(outSize) * vec2(2, 1));

    uint outTexIndex = 0;
    ivec2 outPos = inPos;

    if(outPos.x >= outSize.x)
    {
        outPos.x -= (outSize.x);
        outTexIndex = 1;
    }

    

    // Do nothing if outside of output bounds
    if(outPos.x >= outSize.x || outPos.y >= outSize.y)
    {
        return;
    }

    vec2 samplePos = uvPos + texture(g_uvUndistortion, uvPos).xy;

    vec4 color = vec4(0, 0, 0, 0);

    // Don't sample across eyes
    if((uvPos.x < 0.5) == (samplePos.x < 0.5))
    {
        //color = vec4(texture(g_cameraFrame, samplePos).rgb, 1);
        color = vec4(catmull_rom_9tap_vec4(g_cameraFrame, samplePos, inSize), 1);
    }

    //imageStore(g_rectifiedFrame, ivec3(outPos, outTexIndex), vec4(RGBToYCbCr(color.rgb).bbb, 1));
    imageStore(g_rectifiedFrame, ivec3(outPos, outTexIndex), vec4(color.bgr, color.a));
}
