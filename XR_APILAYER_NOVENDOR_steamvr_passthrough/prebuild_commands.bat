
powershell -Command "(Get-Content ..\shared\version.h) |ForEach-Object { if($_ -match '#define VERSION_BUILD (?<Ver>\d*)'){$_ = $_ -replace '#define VERSION_BUILD \d*', \"#define VERSION_BUILD $(([int]$matches[\"Ver\"])+1)\" } $_} | Set-Content ..\shared\version.h"

python framework\dispatch_generator.py

%VULKAN_SDK%\Bin\glslangValidator.exe -D -V -S vert -e main --vn g_FullscreenQuadVS shaders/fullscreen_quad_vs.hlsl  -o shaders\fullscreen_quad_vs.spv.h
%VULKAN_SDK%\Bin\glslangValidator.exe -D -V -S vert -e main --vn g_PassthroughVS shaders/passthrough_vs.hlsl  -o shaders\passthrough_vs.spv.h
%VULKAN_SDK%\Bin\glslangValidator.exe -D -V -S vert -e main --vn g_PassthroughStereoVS shaders/passthrough_stereo_vs.hlsl  -o shaders\passthrough_stereo_vs.spv.h

%VULKAN_SDK%\Bin\glslangValidator.exe -D -V -S frag -e main --vn g_AlphaPrepassPS shaders/alpha_prepass_ps.hlsl  -o shaders\alpha_prepass_ps.spv.h
%VULKAN_SDK%\Bin\glslangValidator.exe -D -V -S frag -e main --vn g_AlphaPrepassMaskedPS shaders/alpha_prepass_masked_ps.hlsl  -o shaders\alpha_prepass_masked_ps.spv.h
%VULKAN_SDK%\Bin\glslangValidator.exe -D -V -S frag -e main --vn g_AlphaCopyMaskedPS shaders/alpha_copy_masked_ps.hlsl  -o shaders\alpha_copy_masked_ps.spv.h
%VULKAN_SDK%\Bin\glslangValidator.exe -D -V -S frag -e main --vn g_PassthroughPS shaders/passthrough_ps.hlsl  -o shaders\passthrough_ps.spv.h

%VULKAN_SDK%\Bin\glslangValidator.exe -V -S comp -e main --vn g_DisparityEdgeEnhanceCS shaders/vulkan_disparity_guided_edge_enhance.comp.glsl  -o shaders\vulkan_disparity_guided_edge_enhance.comp.spv.h
%VULKAN_SDK%\Bin\glslangValidator.exe -V -S comp -e main --vn g_DisparityFillHolesCS shaders/vulkan_disparity_fill_holes.comp.glsl  -o shaders\vulkan_disparity_fill_holes.comp.spv.h

%VULKAN_SDK%\Bin\glslangValidator.exe -V -S comp -e main --vn g_DisparityJointBilateralCS shaders/vulkan_disparity_joint_bilateral.comp.glsl  -o shaders\vulkan_disparity_joint_bilateral.comp.spv.h
%VULKAN_SDK%\Bin\glslangValidator.exe -V -S comp -e main --vn g_DepthBilateralCS shaders/vulkan_depth_bilateral.comp.glsl  -o shaders\vulkan_depth_bilateral.comp.spv.h

%VULKAN_SDK%\Bin\glslangValidator.exe -V -S comp -e main --vn g_DisparityToDepthReprojectionCS shaders/vulkan_disparity_to_depth_reprojection.comp.glsl  -o shaders\vulkan_disparity_to_depth_reprojection.comp.spv.h
%VULKAN_SDK%\Bin\glslangValidator.exe -V -S comp -e main --vn g_DepthHistoryReprojectionCS shaders/vulkan_depth_history_reprojection.comp.glsl  -o shaders\vulkan_depth_history_reprojection.comp.spv.h

%VULKAN_SDK%\Bin\glslangValidator.exe -V -S comp -e main --vn g_DepthMapFillCS shaders/vulkan_depth_map_fill.comp.glsl  -o shaders\vulkan_depth_map_fill.comp.spv.h

%VULKAN_SDK%\Bin\glslangValidator.exe -V -S comp -e main --vn g_TextureDecodeCS shaders/vulkan_texture_decode.comp.glsl  -o shaders\vulkan_texture_decode.comp.spv.h

%VULKAN_SDK%\Bin\glslangValidator.exe -V -S comp -e main --vn g_FrameRectifyCS shaders/vulkan_frame_rectify.comp.glsl  -o shaders\vulkan_frame_rectify.comp.spv.h

%VULKAN_SDK%\Bin\glslangValidator.exe -V -S comp -e main --vn g_MotionVectorsToDisparityCS shaders/vulkan_motion_vectors_to_disparity.comp.glsl  -o shaders\vulkan_motion_vectors_to_disparity.comp.spv.h