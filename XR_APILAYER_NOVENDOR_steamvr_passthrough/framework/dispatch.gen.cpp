// *********** THIS FILE IS GENERATED - DO NOT EDIT ***********
// MIT License
//
// Copyright(c) 2021-2022 Matthieu Bucchianeri
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this softwareand associated documentation files(the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and /or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions :
//
// The above copyright noticeand this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#include "pch.h"

#include <layer.h>

#include "dispatch.h"

#ifndef LAYER_NAMESPACE
#error Must define LAYER_NAMESPACE
#endif

namespace LAYER_NAMESPACE
{

	// Auto-generated wrappers for the requested APIs.

	XrResult xrGetSystem(XrInstance instance, const XrSystemGetInfo* getInfo, XrSystemId* systemId)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrGetSystem");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrGetSystem(instance, getInfo, systemId);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrGetSystem_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrGetSystem: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrGetSystem_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrGetSystem failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrGetSystemProperties(XrInstance instance, XrSystemId systemId, XrSystemProperties* properties)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrGetSystemProperties");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrGetSystemProperties(instance, systemId, properties);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrGetSystemProperties_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrGetSystemProperties: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrGetSystemProperties_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrGetSystemProperties failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrEnumerateEnvironmentBlendModes(XrInstance instance, XrSystemId systemId, XrViewConfigurationType viewConfigurationType, uint32_t environmentBlendModeCapacityInput, uint32_t* environmentBlendModeCountOutput, XrEnvironmentBlendMode* environmentBlendModes)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrEnumerateEnvironmentBlendModes");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrEnumerateEnvironmentBlendModes(instance, systemId, viewConfigurationType, environmentBlendModeCapacityInput, environmentBlendModeCountOutput, environmentBlendModes);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrEnumerateEnvironmentBlendModes_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrEnumerateEnvironmentBlendModes: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrEnumerateEnvironmentBlendModes_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrEnumerateEnvironmentBlendModes failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrCreateSession(XrInstance instance, const XrSessionCreateInfo* createInfo, XrSession* session)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrCreateSession");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrCreateSession(instance, createInfo, session);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrCreateSession_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrCreateSession: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrCreateSession_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrCreateSession failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrDestroySession(XrSession session)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrDestroySession");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrDestroySession(session);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrDestroySession_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrDestroySession: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrDestroySession_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrDestroySession failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrCreateReferenceSpace(XrSession session, const XrReferenceSpaceCreateInfo* createInfo, XrSpace* space)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrCreateReferenceSpace");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrCreateReferenceSpace(session, createInfo, space);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrCreateReferenceSpace_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrCreateReferenceSpace: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrCreateReferenceSpace_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrCreateReferenceSpace failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrDestroySpace(XrSpace space)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrDestroySpace");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrDestroySpace(space);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrDestroySpace_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrDestroySpace: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrDestroySpace_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrDestroySpace failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrCreateSwapchain(XrSession session, const XrSwapchainCreateInfo* createInfo, XrSwapchain* swapchain)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrCreateSwapchain");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrCreateSwapchain(session, createInfo, swapchain);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrCreateSwapchain_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrCreateSwapchain: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrCreateSwapchain_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrCreateSwapchain failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrDestroySwapchain(XrSwapchain swapchain)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrDestroySwapchain");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrDestroySwapchain(swapchain);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrDestroySwapchain_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrDestroySwapchain: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrDestroySwapchain_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrDestroySwapchain failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrAcquireSwapchainImage(XrSwapchain swapchain, const XrSwapchainImageAcquireInfo* acquireInfo, uint32_t* index)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrAcquireSwapchainImage");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrAcquireSwapchainImage(swapchain, acquireInfo, index);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrAcquireSwapchainImage_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrAcquireSwapchainImage: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrAcquireSwapchainImage_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrAcquireSwapchainImage failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrWaitSwapchainImage(XrSwapchain swapchain, const XrSwapchainImageWaitInfo* waitInfo)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrWaitSwapchainImage");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrWaitSwapchainImage(swapchain, waitInfo);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrWaitSwapchainImage_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrWaitSwapchainImage: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrWaitSwapchainImage_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrWaitSwapchainImage failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrReleaseSwapchainImage(XrSwapchain swapchain, const XrSwapchainImageReleaseInfo* releaseInfo)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrReleaseSwapchainImage");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrReleaseSwapchainImage(swapchain, releaseInfo);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrReleaseSwapchainImage_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrReleaseSwapchainImage: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrReleaseSwapchainImage_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrReleaseSwapchainImage failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrBeginFrame(XrSession session, const XrFrameBeginInfo* frameBeginInfo)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrBeginFrame");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrBeginFrame(session, frameBeginInfo);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrBeginFrame_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrBeginFrame: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrBeginFrame_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrBeginFrame failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrEndFrame(XrSession session, const XrFrameEndInfo* frameEndInfo)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrEndFrame");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrEndFrame(session, frameEndInfo);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrEndFrame_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrEndFrame: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrEndFrame_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrEndFrame failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrLocateViews(XrSession session, const XrViewLocateInfo* viewLocateInfo, XrViewState* viewState, uint32_t viewCapacityInput, uint32_t* viewCountOutput, XrView* views)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrLocateViews");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrLocateViews(session, viewLocateInfo, viewState, viewCapacityInput, viewCountOutput, views);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrLocateViews_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrLocateViews: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrLocateViews_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrLocateViews failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrGetVulkanDeviceExtensionsKHR(XrInstance instance, XrSystemId systemId, uint32_t bufferCapacityInput, uint32_t* bufferCountOutput, char* buffer)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrGetVulkanDeviceExtensionsKHR");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrGetVulkanDeviceExtensionsKHR(instance, systemId, bufferCapacityInput, bufferCountOutput, buffer);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrGetVulkanDeviceExtensionsKHR_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrGetVulkanDeviceExtensionsKHR: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrGetVulkanDeviceExtensionsKHR_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrGetVulkanDeviceExtensionsKHR failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrCreateVulkanDeviceKHR(XrInstance instance, const XrVulkanDeviceCreateInfoKHR* createInfo, VkDevice* vulkanDevice, VkResult* vulkanResult)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrCreateVulkanDeviceKHR");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrCreateVulkanDeviceKHR(instance, createInfo, vulkanDevice, vulkanResult);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrCreateVulkanDeviceKHR_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrCreateVulkanDeviceKHR: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrCreateVulkanDeviceKHR_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrCreateVulkanDeviceKHR failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrCreatePassthroughFB(XrSession session, const XrPassthroughCreateInfoFB* createInfo, XrPassthroughFB* outPassthrough)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrCreatePassthroughFB");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrCreatePassthroughFB(session, createInfo, outPassthrough);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrCreatePassthroughFB_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrCreatePassthroughFB: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrCreatePassthroughFB_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrCreatePassthroughFB failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrDestroyPassthroughFB(XrPassthroughFB passthrough)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrDestroyPassthroughFB");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrDestroyPassthroughFB(passthrough);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrDestroyPassthroughFB_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrDestroyPassthroughFB: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrDestroyPassthroughFB_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrDestroyPassthroughFB failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrPassthroughStartFB(XrPassthroughFB passthrough)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrPassthroughStartFB");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrPassthroughStartFB(passthrough);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrPassthroughStartFB_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrPassthroughStartFB: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrPassthroughStartFB_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrPassthroughStartFB failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrPassthroughPauseFB(XrPassthroughFB passthrough)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrPassthroughPauseFB");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrPassthroughPauseFB(passthrough);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrPassthroughPauseFB_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrPassthroughPauseFB: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrPassthroughPauseFB_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrPassthroughPauseFB failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrCreatePassthroughLayerFB(XrSession session, const XrPassthroughLayerCreateInfoFB* createInfo, XrPassthroughLayerFB* outLayer)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrCreatePassthroughLayerFB");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrCreatePassthroughLayerFB(session, createInfo, outLayer);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrCreatePassthroughLayerFB_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrCreatePassthroughLayerFB: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrCreatePassthroughLayerFB_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrCreatePassthroughLayerFB failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrDestroyPassthroughLayerFB(XrPassthroughLayerFB layer)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrDestroyPassthroughLayerFB");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrDestroyPassthroughLayerFB(layer);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrDestroyPassthroughLayerFB_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrDestroyPassthroughLayerFB: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrDestroyPassthroughLayerFB_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrDestroyPassthroughLayerFB failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrPassthroughLayerPauseFB(XrPassthroughLayerFB layer)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrPassthroughLayerPauseFB");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrPassthroughLayerPauseFB(layer);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrPassthroughLayerPauseFB_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrPassthroughLayerPauseFB: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrPassthroughLayerPauseFB_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrPassthroughLayerPauseFB failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrPassthroughLayerResumeFB(XrPassthroughLayerFB layer)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrPassthroughLayerResumeFB");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrPassthroughLayerResumeFB(layer);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrPassthroughLayerResumeFB_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrPassthroughLayerResumeFB: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrPassthroughLayerResumeFB_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrPassthroughLayerResumeFB failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrPassthroughLayerSetStyleFB(XrPassthroughLayerFB layer, const XrPassthroughStyleFB* style)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrPassthroughLayerSetStyleFB");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrPassthroughLayerSetStyleFB(layer, style);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrPassthroughLayerSetStyleFB_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrPassthroughLayerSetStyleFB: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrPassthroughLayerSetStyleFB_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrPassthroughLayerSetStyleFB failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrCreateGeometryInstanceFB(XrSession session, const XrGeometryInstanceCreateInfoFB* createInfo, XrGeometryInstanceFB* outGeometryInstance)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrCreateGeometryInstanceFB");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrCreateGeometryInstanceFB(session, createInfo, outGeometryInstance);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrCreateGeometryInstanceFB_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrCreateGeometryInstanceFB: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrCreateGeometryInstanceFB_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrCreateGeometryInstanceFB failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrDestroyGeometryInstanceFB(XrGeometryInstanceFB instance)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrDestroyGeometryInstanceFB");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrDestroyGeometryInstanceFB(instance);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrDestroyGeometryInstanceFB_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrDestroyGeometryInstanceFB: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrDestroyGeometryInstanceFB_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrDestroyGeometryInstanceFB failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrGeometryInstanceSetTransformFB(XrGeometryInstanceFB instance, const XrGeometryInstanceTransformFB* transformation)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrGeometryInstanceSetTransformFB");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrGeometryInstanceSetTransformFB(instance, transformation);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrGeometryInstanceSetTransformFB_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrGeometryInstanceSetTransformFB: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrGeometryInstanceSetTransformFB_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrGeometryInstanceSetTransformFB failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrSetEnvironmentDepthEstimationVARJO(XrSession session, XrBool32 enabled)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrSetEnvironmentDepthEstimationVARJO");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrSetEnvironmentDepthEstimationVARJO(session, enabled);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrSetEnvironmentDepthEstimationVARJO_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrSetEnvironmentDepthEstimationVARJO: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrSetEnvironmentDepthEstimationVARJO_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrSetEnvironmentDepthEstimationVARJO failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}

	XrResult xrGetPassthroughCameraStateANDROID(XrSession session, const XrPassthroughCameraStateGetInfoANDROID* getInfo, XrPassthroughCameraStateANDROID* cameraStateOutput)
	{
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrGetPassthroughCameraStateANDROID");
#endif

		XrResult result;
		try
		{
			result = LAYER_NAMESPACE::GetInstance()->xrGetPassthroughCameraStateANDROID(session, getInfo, cameraStateOutput);
		}
		catch (std::exception exc)
		{
#if USE_TRACELOGGING
			TraceLoggingWrite(g_traceProvider, "xrGetPassthroughCameraStateANDROID_Error", TLArg(exc.what(), "Error"));
#endif
			g_logger->error("xrGetPassthroughCameraStateANDROID: {}", exc.what());
			result = XR_ERROR_RUNTIME_FAILURE;
		}
#if USE_TRACELOGGING
		TraceLoggingWrite(g_traceProvider, "xrGetPassthroughCameraStateANDROID_Result", TLArg(xr::ToCString(result), "Result"));
#endif
		if (XR_FAILED(result)) {
			g_logger->error("xrGetPassthroughCameraStateANDROID failed with {}", static_cast<int32_t>(result));
		}

		return result;
	}


	// Auto-generated dispatcher handler.
	XrResult OpenXrApi::xrGetInstanceProcAddr(XrInstance instance, const char* name, PFN_xrVoidFunction* function)
	{
		XrResult result = m_xrGetInstanceProcAddr(instance, name, function);

		const std::string apiName(name);

		if (apiName == "xrDestroyInstance")
		{
			m_xrDestroyInstance = reinterpret_cast<PFN_xrDestroyInstance>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrDestroyInstance);
		}
		else if (apiName == "xrGetSystem")
		{
			m_xrGetSystem = reinterpret_cast<PFN_xrGetSystem>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrGetSystem);
		}
		else if (apiName == "xrGetSystemProperties")
		{
			m_xrGetSystemProperties = reinterpret_cast<PFN_xrGetSystemProperties>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrGetSystemProperties);
		}
		else if (apiName == "xrEnumerateEnvironmentBlendModes")
		{
			m_xrEnumerateEnvironmentBlendModes = reinterpret_cast<PFN_xrEnumerateEnvironmentBlendModes>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrEnumerateEnvironmentBlendModes);
		}
		else if (apiName == "xrCreateSession")
		{
			m_xrCreateSession = reinterpret_cast<PFN_xrCreateSession>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrCreateSession);
		}
		else if (apiName == "xrDestroySession")
		{
			m_xrDestroySession = reinterpret_cast<PFN_xrDestroySession>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrDestroySession);
		}
		else if (apiName == "xrCreateReferenceSpace")
		{
			m_xrCreateReferenceSpace = reinterpret_cast<PFN_xrCreateReferenceSpace>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrCreateReferenceSpace);
		}
		else if (apiName == "xrDestroySpace")
		{
			m_xrDestroySpace = reinterpret_cast<PFN_xrDestroySpace>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrDestroySpace);
		}
		else if (apiName == "xrCreateSwapchain")
		{
			m_xrCreateSwapchain = reinterpret_cast<PFN_xrCreateSwapchain>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrCreateSwapchain);
		}
		else if (apiName == "xrDestroySwapchain")
		{
			m_xrDestroySwapchain = reinterpret_cast<PFN_xrDestroySwapchain>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrDestroySwapchain);
		}
		else if (apiName == "xrAcquireSwapchainImage")
		{
			m_xrAcquireSwapchainImage = reinterpret_cast<PFN_xrAcquireSwapchainImage>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrAcquireSwapchainImage);
		}
		else if (apiName == "xrWaitSwapchainImage")
		{
			m_xrWaitSwapchainImage = reinterpret_cast<PFN_xrWaitSwapchainImage>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrWaitSwapchainImage);
		}
		else if (apiName == "xrReleaseSwapchainImage")
		{
			m_xrReleaseSwapchainImage = reinterpret_cast<PFN_xrReleaseSwapchainImage>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrReleaseSwapchainImage);
		}
		else if (apiName == "xrBeginFrame")
		{
			m_xrBeginFrame = reinterpret_cast<PFN_xrBeginFrame>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrBeginFrame);
		}
		else if (apiName == "xrEndFrame")
		{
			m_xrEndFrame = reinterpret_cast<PFN_xrEndFrame>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrEndFrame);
		}
		else if (apiName == "xrLocateViews")
		{
			m_xrLocateViews = reinterpret_cast<PFN_xrLocateViews>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrLocateViews);
		}
		else if (apiName == "xrGetVulkanDeviceExtensionsKHR")
		{
			m_xrGetVulkanDeviceExtensionsKHR = reinterpret_cast<PFN_xrGetVulkanDeviceExtensionsKHR>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrGetVulkanDeviceExtensionsKHR);
			result = XR_SUCCESS;
		}
		else if (apiName == "xrCreateVulkanDeviceKHR")
		{
			m_xrCreateVulkanDeviceKHR = reinterpret_cast<PFN_xrCreateVulkanDeviceKHR>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrCreateVulkanDeviceKHR);
			result = XR_SUCCESS;
		}
		else if (apiName == "xrCreatePassthroughFB")
		{
			m_xrCreatePassthroughFB = reinterpret_cast<PFN_xrCreatePassthroughFB>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrCreatePassthroughFB);
			result = XR_SUCCESS;
		}
		else if (apiName == "xrDestroyPassthroughFB")
		{
			m_xrDestroyPassthroughFB = reinterpret_cast<PFN_xrDestroyPassthroughFB>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrDestroyPassthroughFB);
			result = XR_SUCCESS;
		}
		else if (apiName == "xrPassthroughStartFB")
		{
			m_xrPassthroughStartFB = reinterpret_cast<PFN_xrPassthroughStartFB>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrPassthroughStartFB);
			result = XR_SUCCESS;
		}
		else if (apiName == "xrPassthroughPauseFB")
		{
			m_xrPassthroughPauseFB = reinterpret_cast<PFN_xrPassthroughPauseFB>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrPassthroughPauseFB);
			result = XR_SUCCESS;
		}
		else if (apiName == "xrCreatePassthroughLayerFB")
		{
			m_xrCreatePassthroughLayerFB = reinterpret_cast<PFN_xrCreatePassthroughLayerFB>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrCreatePassthroughLayerFB);
			result = XR_SUCCESS;
		}
		else if (apiName == "xrDestroyPassthroughLayerFB")
		{
			m_xrDestroyPassthroughLayerFB = reinterpret_cast<PFN_xrDestroyPassthroughLayerFB>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrDestroyPassthroughLayerFB);
			result = XR_SUCCESS;
		}
		else if (apiName == "xrPassthroughLayerPauseFB")
		{
			m_xrPassthroughLayerPauseFB = reinterpret_cast<PFN_xrPassthroughLayerPauseFB>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrPassthroughLayerPauseFB);
			result = XR_SUCCESS;
		}
		else if (apiName == "xrPassthroughLayerResumeFB")
		{
			m_xrPassthroughLayerResumeFB = reinterpret_cast<PFN_xrPassthroughLayerResumeFB>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrPassthroughLayerResumeFB);
			result = XR_SUCCESS;
		}
		else if (apiName == "xrPassthroughLayerSetStyleFB")
		{
			m_xrPassthroughLayerSetStyleFB = reinterpret_cast<PFN_xrPassthroughLayerSetStyleFB>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrPassthroughLayerSetStyleFB);
			result = XR_SUCCESS;
		}
		else if (apiName == "xrCreateGeometryInstanceFB")
		{
			m_xrCreateGeometryInstanceFB = reinterpret_cast<PFN_xrCreateGeometryInstanceFB>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrCreateGeometryInstanceFB);
			result = XR_SUCCESS;
		}
		else if (apiName == "xrDestroyGeometryInstanceFB")
		{
			m_xrDestroyGeometryInstanceFB = reinterpret_cast<PFN_xrDestroyGeometryInstanceFB>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrDestroyGeometryInstanceFB);
			result = XR_SUCCESS;
		}
		else if (apiName == "xrGeometryInstanceSetTransformFB")
		{
			m_xrGeometryInstanceSetTransformFB = reinterpret_cast<PFN_xrGeometryInstanceSetTransformFB>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrGeometryInstanceSetTransformFB);
			result = XR_SUCCESS;
		}
		else if (apiName == "xrSetEnvironmentDepthEstimationVARJO")
		{
			m_xrSetEnvironmentDepthEstimationVARJO = reinterpret_cast<PFN_xrSetEnvironmentDepthEstimationVARJO>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrSetEnvironmentDepthEstimationVARJO);
			result = XR_SUCCESS;
		}
		else if (apiName == "xrGetPassthroughCameraStateANDROID")
		{
			m_xrGetPassthroughCameraStateANDROID = reinterpret_cast<PFN_xrGetPassthroughCameraStateANDROID>(*function);
			*function = reinterpret_cast<PFN_xrVoidFunction>(LAYER_NAMESPACE::xrGetPassthroughCameraStateANDROID);
			result = XR_SUCCESS;
		}


		return result;
	}

	// Auto-generated create instance handler.
	XrResult OpenXrApi::xrCreateInstance(const XrInstanceCreateInfo* createInfo)
    {
		if (XR_FAILED(m_xrGetInstanceProcAddr(m_instance, "xrGetInstanceProperties", reinterpret_cast<PFN_xrVoidFunction*>(&m_xrGetInstanceProperties))))
		{
			throw new std::runtime_error("Failed to resolve xrGetInstanceProperties");
		}
		if (XR_FAILED(m_xrGetInstanceProcAddr(m_instance, "xrGetSystemProperties", reinterpret_cast<PFN_xrVoidFunction*>(&m_xrGetSystemProperties))))
		{
			throw new std::runtime_error("Failed to resolve xrGetSystemProperties");
		}
		if (XR_FAILED(m_xrGetInstanceProcAddr(m_instance, "xrCreateReferenceSpace", reinterpret_cast<PFN_xrVoidFunction*>(&m_xrCreateReferenceSpace))))
		{
			throw new std::runtime_error("Failed to resolve xrCreateReferenceSpace");
		}
		if (XR_FAILED(m_xrGetInstanceProcAddr(m_instance, "xrDestroySpace", reinterpret_cast<PFN_xrVoidFunction*>(&m_xrDestroySpace))))
		{
			throw new std::runtime_error("Failed to resolve xrDestroySpace");
		}
		if (XR_FAILED(m_xrGetInstanceProcAddr(m_instance, "xrEnumerateViewConfigurationViews", reinterpret_cast<PFN_xrVoidFunction*>(&m_xrEnumerateViewConfigurationViews))))
		{
			throw new std::runtime_error("Failed to resolve xrEnumerateViewConfigurationViews");
		}
		if (XR_FAILED(m_xrGetInstanceProcAddr(m_instance, "xrEnumerateSwapchainFormats", reinterpret_cast<PFN_xrVoidFunction*>(&m_xrEnumerateSwapchainFormats))))
		{
			throw new std::runtime_error("Failed to resolve xrEnumerateSwapchainFormats");
		}
		if (XR_FAILED(m_xrGetInstanceProcAddr(m_instance, "xrCreateSwapchain", reinterpret_cast<PFN_xrVoidFunction*>(&m_xrCreateSwapchain))))
		{
			throw new std::runtime_error("Failed to resolve xrCreateSwapchain");
		}
		if (XR_FAILED(m_xrGetInstanceProcAddr(m_instance, "xrDestroySwapchain", reinterpret_cast<PFN_xrVoidFunction*>(&m_xrDestroySwapchain))))
		{
			throw new std::runtime_error("Failed to resolve xrDestroySwapchain");
		}
		if (XR_FAILED(m_xrGetInstanceProcAddr(m_instance, "xrEnumerateSwapchainImages", reinterpret_cast<PFN_xrVoidFunction*>(&m_xrEnumerateSwapchainImages))))
		{
			throw new std::runtime_error("Failed to resolve xrEnumerateSwapchainImages");
		}
		if (XR_FAILED(m_xrGetInstanceProcAddr(m_instance, "xrAcquireSwapchainImage", reinterpret_cast<PFN_xrVoidFunction*>(&m_xrAcquireSwapchainImage))))
		{
			throw new std::runtime_error("Failed to resolve xrAcquireSwapchainImage");
		}
		if (XR_FAILED(m_xrGetInstanceProcAddr(m_instance, "xrWaitSwapchainImage", reinterpret_cast<PFN_xrVoidFunction*>(&m_xrWaitSwapchainImage))))
		{
			throw new std::runtime_error("Failed to resolve xrWaitSwapchainImage");
		}
		if (XR_FAILED(m_xrGetInstanceProcAddr(m_instance, "xrReleaseSwapchainImage", reinterpret_cast<PFN_xrVoidFunction*>(&m_xrReleaseSwapchainImage))))
		{
			throw new std::runtime_error("Failed to resolve xrReleaseSwapchainImage");
		}
		if (XR_FAILED(m_xrGetInstanceProcAddr(m_instance, "xrBeginFrame", reinterpret_cast<PFN_xrVoidFunction*>(&m_xrBeginFrame))))
		{
			throw new std::runtime_error("Failed to resolve xrBeginFrame");
		}
		if (XR_FAILED(m_xrGetInstanceProcAddr(m_instance, "xrEndFrame", reinterpret_cast<PFN_xrVoidFunction*>(&m_xrEndFrame))))
		{
			throw new std::runtime_error("Failed to resolve xrEndFrame");
		}
		if (XR_FAILED(m_xrGetInstanceProcAddr(m_instance, "xrLocateViews", reinterpret_cast<PFN_xrVoidFunction*>(&m_xrLocateViews))))
		{
			throw new std::runtime_error("Failed to resolve xrLocateViews");
		}
		m_xrGetInstanceProcAddr(m_instance, "xrConvertTimeToWin32PerformanceCounterKHR", reinterpret_cast<PFN_xrVoidFunction*>(&m_xrConvertTimeToWin32PerformanceCounterKHR));
		m_applicationName = createInfo->applicationInfo.applicationName;
		return XR_SUCCESS;
	}

} // namespace LAYER_NAMESPACE

