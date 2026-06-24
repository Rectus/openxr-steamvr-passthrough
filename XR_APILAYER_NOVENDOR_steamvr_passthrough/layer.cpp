// MIT License
//
// Copyright(c) 2023 Rectus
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

#pragma once

#include "pch.h"
#include "layer.h"
#include "layer_structs.h"
#include "perfutil.h"
#include "pathutil.h"
#include "passthrough_system.h"
#include "config_manager.h"
#include "hmd_render_params.h"
#include <util.h>
#include <map>
#include <queue>
#include "psapi.h"

#define VOLK_IMPLEMENTATION
#include "volk.h"


HMODULE g_dllModule = NULL;

// Directory under AppData to write config.
#define CONFIG_FILE_DIR "\\OpenXR SteamVR Passthrough"
#define CONFIG_FILE_NAME "\\config.ini"
#define MENU_EXE_FILE_NAME L"\\passthrough-menu.exe"
#define MENU_EXE_ARGUMENTS L" --fromlayer"


namespace
{
    using namespace steamvr_passthrough;

    class OpenXrLayer : public steamvr_passthrough::OpenXrApi
    {
		public:

		OpenXrLayer() = default;

		~OpenXrLayer()
		{		
			m_passthroughSystem.reset();
			
			g_logger->flush();
		}

		XrResult xrCreateInstance(const XrInstanceCreateInfo* createInfo) override
		{
			if (createInfo->type != XR_TYPE_INSTANCE_CREATE_INFO)
			{
				return XR_ERROR_VALIDATION_FAILURE;
			}

			m_extensionData = ExtensionData{};

			std::vector<std::string> extensions = GetRequestedExtensions();
			for (uint32_t i = 0; i < extensions.size(); i++)
			{
				if (extensions[i].compare(XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME) == 0)
				{
					m_extensionData.bVulkan2ExtensionEnabled = true;
				}
				else if (extensions[i].compare(XR_EXT_COMPOSITION_LAYER_INVERTED_ALPHA_EXTENSION_NAME) == 0)
				{
					m_extensionData.bInverseAlphaExtensionEnabled = true;
				}
				else if (extensions[i].compare(XR_ANDROID_PASSTHROUGH_CAMERA_STATE_EXTENSION_NAME) == 0)
				{
					m_extensionData.bAndroidPassthroughStateExtensionEnabled = true;
				}
				else if (extensions[i].compare(XR_FB_PASSTHROUGH_EXTENSION_NAME) == 0)
				{
					m_extensionData.bFBPassthroughExtensionEnabled = true;
				}
				else if (extensions[i].compare(XR_VARJO_ENVIRONMENT_DEPTH_ESTIMATION_EXTENSION_NAME) == 0)
				{
					m_extensionData.bVarjoDepthExtensionEnabled = true;
				}
				else if (extensions[i].compare(XR_VARJO_COMPOSITION_LAYER_DEPTH_TEST_EXTENSION_NAME) == 0)
				{
					m_extensionData.bVarjoCompositionExtensionEnabled = true;
				}
			}
			
			XrResult result = OpenXrApi::xrCreateInstance(createInfo);

			if (result != XR_SUCCESS)
			{
				g_logger->error("xrCreateInstance returned error {}", static_cast<int32_t>(result));
				return result;
			}

			g_logger->info("Application {} creating OpenXR instance...", GetApplicationName());


			std::wstring dllPath(MAX_PATH, L'\0');
			if (FAILED(GetModuleFileNameW(g_dllModule, (LPWSTR)dllPath.c_str(), (DWORD)dllPath.size())))
			{
				g_logger->error("Error retreiving DLL path!");
			}

#ifndef OPENVR_BUILD_STATIC
			// Try to load the OpenVR DLL from the same directory the current DLL is in.
			std::wstring openVRPath = dllPath.substr(0, dllPath.find_last_of(L"/\\")) + L"\\openvr_api.dll";

			// If loading fails without error, hopefully it means the library is already loaded.
			if (LoadLibraryExW((LPWSTR)openVRPath.c_str(), NULL, 0) == nullptr && GetLastError() != 0)
			{
				g_logger->error("Error loading OpenVR DLL: {}", GetLastError());
				return result;
			}
#endif
			
			std::string filePath = GetRoamingAppData() + CONFIG_FILE_DIR + CONFIG_FILE_NAME;
			m_configManager = std::make_shared<ConfigManager>(filePath, false);
			bool bIsInitialConfig = m_configManager->ReadConfigFile();
			

			// Check that the SteamVR OpenXR runtime is being used.
			if (m_configManager->GetConfig_Main().RequireSteamVRRuntime)
			{
				XrInstanceProperties instanceProperties = { XR_TYPE_INSTANCE_PROPERTIES };
				OpenXrApi::xrGetInstanceProperties(GetXrInstance(), &instanceProperties);

				if (strncmp(instanceProperties.runtimeName, "SteamVR/OpenXR", 14))
				{
					g_logger->error("The active OpenXR runtime is {}, not SteamVR, passthrough layer not enabled!", instanceProperties.runtimeName);
					return result;
				}
			}

			if (m_configManager->GetConfig_Main().LaunchMenuOnStartup)
			{
				// Launch settings menu to the systray and dashboard.
				std::wstring menuEXEPath = dllPath.substr(0, dllPath.find_last_of(L"/\\")) + MENU_EXE_FILE_NAME;
				std::wstring menuEXECmdLine = menuEXEPath + MENU_EXE_ARGUMENTS;
				STARTUPINFOW startupInfo = { sizeof(STARTUPINFOW) };
				PROCESS_INFORMATION processInfo;

				if (CreateProcessW(menuEXEPath.data(), menuEXECmdLine.data(), NULL, NULL, false, 0, NULL, NULL, &startupInfo, &processInfo))
				{
					CloseHandle(processInfo.hProcess);
					CloseHandle(processInfo.hThread);
				}
				else
				{
					g_logger->error("Failed to launch settings menu process: {}", GetLastError());
				}
			}
			else
			{
				g_logger->info("Automatic settings menu launch disabled");
			}

			m_hmdRenderParams = std::make_shared<HMDRenderParams>();
			m_passthroughSystem = std::make_unique<PassthroughSystem>(g_dllModule, m_configManager, m_hmdRenderParams, bIsInitialConfig);
			m_passthroughSystem->SetExtensions(m_extensionData);

			ClientData& data = m_passthroughSystem->GetMenuClientData();

			if (m_extensionData.bVarjoDepthExtensionEnabled && m_configManager->GetConfig_Extensions().ExtVarjoDepthEstimation)
			{
				data.Values.bVarjoDepthEstimationExtensionActive = true;
				g_logger->info("Extension XR_VARJO_environment_depth_estimation enabled");
			}
			if (m_extensionData.bVarjoCompositionExtensionEnabled && m_configManager->GetConfig_Extensions().ExtVarjoDepthComposition)
			{
				data.Values.bVarjoDepthCompositionExtensionActive = true;
				g_logger->info("Extension XR_VARJO_composition_layer_depth_test enabled");
			}
			if (m_extensionData.bVulkan2ExtensionEnabled)
			{
				g_logger->info("Extension XR_KHR_vulkan_enable2 detected");
			}
			if (m_extensionData.bInverseAlphaExtensionEnabled)
			{
				data.Values.bExtInvertedAlphaActive = true;
				g_logger->info("Extension XR_EXT_composition_layer_inverted_alpha enabled");
			}
			if (m_extensionData.bAndroidPassthroughStateExtensionEnabled)
			{
				data.Values.bAndroidPassthroughStateActive = true;
				g_logger->info("Extension XR_ANDROID_passthrough_camera_state enabled");
			}
			if (m_extensionData.bFBPassthroughExtensionEnabled && m_configManager->GetConfig_Extensions().ExtFBPassthrough)
			{
				data.Values.bFBPassthroughExtensionActive = true;
				g_logger->info("Extension XR_FB_passthrough enabled");
			}
	
			data.ApplicationModuleName = GetProcessFileName();
			data.Values.ApplicationPID = GetCurrentProcessId();

			data.ApplicationName = std::string(createInfo->applicationInfo.applicationName);
			data.EngineName = std::string(createInfo->applicationInfo.engineName);
			data.Values.ApplicationVersion = createInfo->applicationInfo.applicationVersion;
			data.Values.EngineVersion = createInfo->applicationInfo.engineVersion;
			data.Values.XRVersion = createInfo->applicationInfo.apiVersion;

			m_passthroughSystem->DispatchMenuClientData();

			m_bSuccessfullyLoaded = true;
			g_logger->info("OpenXR instance successfully created");

			return result;
		}

		XrResult xrGetVulkanDeviceExtensionsKHR(XrInstance instance, XrSystemId systemId, uint32_t bufferCapacityInput, uint32_t* bufferCountOutput, char* buffer)
		{
			if (m_configManager->GetConfig_Main().UseLegacyVulkanRenderer)
			{
				return OpenXrApi::xrGetVulkanDeviceExtensionsKHR(instance, systemId, bufferCapacityInput, bufferCountOutput, buffer);
			}
			else
			{
				std::string exts = " VK_KHR_external_semaphore VK_KHR_external_semaphore_win32 VK_KHR_timeline_semaphore";

				if (bufferCapacityInput == 0)
				{
					XrResult res = OpenXrApi::xrGetVulkanDeviceExtensionsKHR(instance, systemId, bufferCapacityInput, bufferCountOutput, buffer);

					(*bufferCountOutput) += (uint32_t)exts.size();

					return res;
				}
				else
				{
					XrResult res = OpenXrApi::xrGetVulkanDeviceExtensionsKHR(instance, systemId, bufferCapacityInput, bufferCountOutput, buffer);

					if (bufferCapacityInput > exts.size() + 2)
					{
						strncpy_s(&buffer[bufferCapacityInput - exts.size() - 2], bufferCapacityInput, exts.c_str(), exts.size());
					}

					(*bufferCountOutput) += (uint32_t)exts.size();

					return res;
				}
			}
		}


		XrResult xrCreateVulkanDeviceKHR(XrInstance instance, const XrVulkanDeviceCreateInfoKHR* createInfo, VkDevice* vulkanDevice, VkResult* vulkanResult)
		{
			if (m_configManager->GetConfig_Main().UseLegacyVulkanRenderer)
			{
				return OpenXrApi::xrCreateVulkanDeviceKHR(instance, createInfo, vulkanDevice, vulkanResult);
			}
			else
			{
				std::vector<const char*> deviceExtensions;
				deviceExtensions.push_back(VK_KHR_EXTERNAL_SEMAPHORE_EXTENSION_NAME);
				deviceExtensions.push_back(VK_KHR_EXTERNAL_SEMAPHORE_WIN32_EXTENSION_NAME);
				deviceExtensions.push_back(VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME);

				if (createInfo->vulkanCreateInfo->ppEnabledExtensionNames)
				{
					for (unsigned int i = 0; i < createInfo->vulkanCreateInfo->enabledExtensionCount; i++)
					{
						deviceExtensions.push_back(createInfo->vulkanCreateInfo->ppEnabledExtensionNames[i]);
					}
				}
				XrVulkanDeviceCreateInfoKHR newCreateInfo = *createInfo;

				VkBaseInStructure* base = (VkBaseInStructure*)createInfo->vulkanCreateInfo->pNext;
				bool bFoundFeatStruct = false;
				while (base != nullptr)
				{
					if (base->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES)
					{
						bFoundFeatStruct = true;
						((VkPhysicalDeviceVulkan12Features*)base)->timelineSemaphore = true;
						break;
					}
					base = (VkBaseInStructure*)base->pNext;
				}

				VkDeviceCreateInfo newDeviceInfo = *createInfo->vulkanCreateInfo;
				newCreateInfo.vulkanCreateInfo = &newDeviceInfo;

				VkPhysicalDeviceVulkan12Features features = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };

				if (!bFoundFeatStruct)
				{
					features.timelineSemaphore = true;
					features.pNext = (void*)newDeviceInfo.pNext;
					newDeviceInfo.pNext = &features;
				}

				newDeviceInfo.enabledExtensionCount = (uint32_t)deviceExtensions.size();
				newDeviceInfo.ppEnabledExtensionNames = deviceExtensions.data();

				return OpenXrApi::xrCreateVulkanDeviceKHR(instance, &newCreateInfo, vulkanDevice, vulkanResult);
			}
		}


		XrResult xrGetSystem(XrInstance instance, const XrSystemGetInfo* getInfo, XrSystemId* systemId) override
		{
			if (m_configManager->GetConfig_Main().RequireSteamVRRuntime && !m_bSuccessfullyLoaded)
			{
				return OpenXrApi::xrGetSystem(instance, getInfo, systemId);
			}

			if (getInfo->type != XR_TYPE_SYSTEM_GET_INFO)
			{
				return XR_ERROR_VALIDATION_FAILURE;
			}

			const XrResult result = OpenXrApi::xrGetSystem(instance, getInfo, systemId);
			if (XR_SUCCEEDED(result) && getInfo->formFactor == XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY)
			{
			if (*systemId != m_systemId)
			{
				XrSystemProperties systemProperties{XR_TYPE_SYSTEM_PROPERTIES};
				OpenXrApi::xrGetSystemProperties(instance, *systemId, &systemProperties);

				g_logger->info("Using OpenXR system: {}", systemProperties.systemName);
			}

			// Remember the XrSystemId to use.
			m_systemId = *systemId;
			}

			return result;
		}


		XrResult xrGetSystemProperties(XrInstance instance, XrSystemId systemId, XrSystemProperties* properties)
		{
			if (!m_extensionData.bAndroidPassthroughStateExtensionEnabled && !m_extensionData.bFBPassthroughExtensionEnabled)
			{
				return OpenXrApi::xrGetSystemProperties(instance, systemId, properties);
			}

			XrBaseOutStructure* prevProperty = reinterpret_cast<XrBaseOutStructure*>(properties);
			XrBaseOutStructure* property = reinterpret_cast<XrBaseOutStructure*>(properties->next);

			bool bFoundCamStateProperty = false;
			XrSystemPassthroughCameraStatePropertiesANDROID* camStateProperty = nullptr;
			XrBaseOutStructure* camStatePrevProperty = nullptr;

			bool bFoundFBPassthroughProperty = false;
			XrSystemPassthroughPropertiesFB* FBPassthroughProperty = nullptr;
			XrBaseOutStructure* FBPassthroughPrevProperty = nullptr;

			bool bFoundFBPassthrough2Property = false;
			XrSystemPassthroughProperties2FB* FBPassthrough2Property = nullptr;
			XrBaseOutStructure* FBPassthrough2PrevProperty = nullptr;

			while (property != nullptr)
			{
				if (property->type == XR_TYPE_SYSTEM_PASSTHROUGH_CAMERA_STATE_PROPERTIES_ANDROID)
				{
					bFoundCamStateProperty = true;
					camStatePrevProperty = prevProperty;
					prevProperty->next = property->next; // Temporarily remove property struct from chain.

					camStateProperty = reinterpret_cast<XrSystemPassthroughCameraStatePropertiesANDROID*>(property);
					camStateProperty->supportsPassthroughCameraState = XR_TRUE;
				}
				else if (property->type == XR_TYPE_SYSTEM_PASSTHROUGH_PROPERTIES_FB)
				{
					bFoundCamStateProperty = true;
					FBPassthroughPrevProperty = prevProperty;
					prevProperty->next = property->next;


					FBPassthroughProperty = reinterpret_cast<XrSystemPassthroughPropertiesFB*>(property);
					FBPassthroughProperty->supportsPassthrough = XR_TRUE;
				}
				else if (property->type == XR_TYPE_SYSTEM_PASSTHROUGH_PROPERTIES2_FB)
				{
					bFoundCamStateProperty = true;
					FBPassthrough2PrevProperty = prevProperty;
					prevProperty->next = property->next;


					FBPassthrough2Property = reinterpret_cast<XrSystemPassthroughProperties2FB*>(property);
					FBPassthrough2Property->capabilities = XR_PASSTHROUGH_CAPABILITY_BIT_FB | XR_PASSTHROUGH_CAPABILITY_COLOR_BIT_FB;
					if (m_configManager->GetConfig_Extensions().ExtFBPassthroughAllowDepth)
					{
						FBPassthrough2Property->capabilities |= XR_PASSTHROUGH_CAPABILITY_LAYER_DEPTH_BIT_FB;
					}
				}

				prevProperty = property;
				property = property->next;
			}

			XrResult result = OpenXrApi::xrGetSystemProperties(instance, systemId, properties);


			// Restore property structs to chain in same order to maintain consecutive removed structs.

			property = reinterpret_cast<XrBaseOutStructure*>(properties->next);

			while (property != nullptr)
			{

				if (bFoundCamStateProperty && property == camStatePrevProperty)
				{
					property->next = reinterpret_cast<XrBaseOutStructure*>(camStateProperty);
				}
				else if (bFoundFBPassthroughProperty && property == FBPassthroughPrevProperty)
				{
					property->next = reinterpret_cast<XrBaseOutStructure*>(FBPassthroughProperty);
				}
				else if (bFoundFBPassthrough2Property && property == FBPassthrough2PrevProperty)
				{
					property->next = reinterpret_cast<XrBaseOutStructure*>(FBPassthrough2Property);
				}

				property = property->next;
			}

			return result;
		}


		XrResult xrCreateSession(XrInstance instance, const XrSessionCreateInfo* createInfo, XrSession* session) override
		{
			if (m_configManager->GetConfig_Main().RequireSteamVRRuntime && !m_bSuccessfullyLoaded)
			{
				return OpenXrApi::xrCreateSession(instance, createInfo, session);
			}

			if (createInfo->type != XR_TYPE_SESSION_CREATE_INFO)
			{
				return XR_ERROR_VALIDATION_FAILURE;
			}

			XrResult result = OpenXrApi::xrCreateSession(instance, createInfo, session);
			if (XR_SUCCEEDED(result))
			{
				if (!m_bSuccessfullyLoaded)
				{
					g_logger->error("Loading failed, not attaching to session!");
				}
				else if (IsSystemHandled(createInfo->systemId) && !IsCurrentSession(*session))
				{

					m_currentInstance = instance;
					m_currentSession = *session;
					if (m_passthroughSystem->SetupRenderer(instance, createInfo, session))
					{
						g_logger->info("Passthrough API layer enabled for session");
						m_bUsePassthrough = m_configManager->GetConfig_Main().EnablePassthrough;
					}
					else
					{
						m_bUsePassthrough = false;
						m_currentSession = XR_NULL_HANDLE;
						g_logger->error("Failed to initialize rendering system!");
					}
				}
			}

			return result;
		}


		XrResult xrDestroySession(XrSession session)
		{
			if (IsCurrentSession(session))
			{
				g_logger->info("Passthrough session ending...");

				m_passthroughSystem->ShutdownRenderer();

				if(m_bHasViewRefSpace)
				{
					OpenXrApi::xrDestroySpace(m_viewRefSpace);
					m_bHasViewRefSpace = false;
				}
				m_currentSession = XR_NULL_HANDLE;
				m_currentInstance = XR_NULL_HANDLE;
			}
			g_logger->flush();

			XrResult result = OpenXrApi::xrDestroySession(session);

			return result;
		}


		XrResult xrEnumerateEnvironmentBlendModes(XrInstance instance, XrSystemId systemId,	XrViewConfigurationType viewConfigurationType, uint32_t environmentBlendModeCapacityInput, uint32_t* environmentBlendModeCountOutput, XrEnvironmentBlendMode* environmentBlendModes)
		{
			const XrResult result = OpenXrApi::xrEnumerateEnvironmentBlendModes(instance, systemId, viewConfigurationType, environmentBlendModeCapacityInput, environmentBlendModeCountOutput, environmentBlendModes);

			// Ignore adding modes if not a regular stereo view.
			if (!IsSystemHandled(systemId) || !m_bSuccessfullyLoaded || !XR_SUCCEEDED(result) || viewConfigurationType != XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO)
			{
				return result;
			}

			bool additiveEnabled = false;
			bool alphaEnabled = false;
			unsigned numBlendModes = 1;
			if (m_configManager->GetConfig_Core().CoreAdditive) 
			{ 
				additiveEnabled = true;
				numBlendModes++;
			}

			if (m_configManager->GetConfig_Core().CoreAlphaBlend)
			{
				alphaEnabled = true;
				numBlendModes++;
			}
		
			if (environmentBlendModeCapacityInput < 1) {
				if (*environmentBlendModeCountOutput < numBlendModes)
				{
					*environmentBlendModeCountOutput = numBlendModes;
				}
				return XR_SUCCESS;
			}

			if (environmentBlendModeCapacityInput < numBlendModes)
			{
				*environmentBlendModeCountOutput = numBlendModes;
				return XR_ERROR_SIZE_INSUFFICIENT;
			}

			int pref = m_configManager->GetConfig_Core().CorePreferredMode;

			if (pref == 3 && alphaEnabled)
			{
				environmentBlendModes[0] = XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND;

				if (additiveEnabled)
				{
					environmentBlendModes[1] = XR_ENVIRONMENT_BLEND_MODE_ADDITIVE;
					environmentBlendModes[2] = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
				}
				else
				{
					environmentBlendModes[1] = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
				}
			}
			else if (pref == 2 && additiveEnabled)
			{
				environmentBlendModes[0] = XR_ENVIRONMENT_BLEND_MODE_ADDITIVE;

				if (alphaEnabled)
				{
					environmentBlendModes[1] = XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND;
					environmentBlendModes[2] = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
				}
				else
				{
					environmentBlendModes[1] = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
				}
			}
			else
			{
				environmentBlendModes[0] = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;

				if (additiveEnabled && alphaEnabled)
				{
					environmentBlendModes[1] = XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND;
					environmentBlendModes[2] = XR_ENVIRONMENT_BLEND_MODE_ADDITIVE;
				}
				else if (additiveEnabled)
				{
					environmentBlendModes[1] = XR_ENVIRONMENT_BLEND_MODE_ADDITIVE;
				}
				else if (alphaEnabled)
				{
					environmentBlendModes[1] = XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND;
				}
			}

			if (*environmentBlendModeCountOutput < numBlendModes)
			{
				*environmentBlendModeCountOutput = numBlendModes;
			}
			return XR_SUCCESS;
		}


		XrResult xrCreateReferenceSpace(XrSession session, const XrReferenceSpaceCreateInfo* createInfo, XrSpace* space) 
		{
			if (!IsCurrentSession(session))
			{
				return OpenXrApi::xrCreateReferenceSpace(session, createInfo, space);
			}

			XrResult result = OpenXrApi::xrCreateReferenceSpace(session, createInfo, space);
			if (XR_SUCCEEDED(result))
			{
				m_refSpaces[*space] = *createInfo;
			}

			return result;
		}


		XrResult xrDestroySpace(XrSpace space)
		{
			m_refSpaces.erase(space);

			return OpenXrApi::xrDestroySpace(space);
		}


		XrResult xrCreateSwapchain(XrSession session, const XrSwapchainCreateInfo* createInfo, XrSwapchain* swapchain)
		{
			if (!IsCurrentSession(session))
			{
				return OpenXrApi::xrCreateSwapchain(session, createInfo, swapchain);
			}

			XrSwapchainCreateInfo newCreateInfo = *createInfo;
			
			if (m_passthroughSystem->GetAppRenderAPI() == RenderAPI_Vulkan && 
				m_passthroughSystem->GetLayerRenderAPI() == RenderAPI_Direct3D11)
			{
				newCreateInfo.usageFlags |= (XR_SWAPCHAIN_USAGE_TRANSFER_SRC_BIT | XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT);
			}

			XrResult result = OpenXrApi::xrCreateSwapchain(session, &newCreateInfo, swapchain);
			if (XR_SUCCEEDED(result))
			{
				m_swapchainProperties[*swapchain] = *createInfo;

				g_logger->info("App created new {} x {} swapchain {}, createFlags 0x{:x}, usageFlags 0x{:X}, format {}, sampleCount {}, faceCount {}, arraySize {}, mipCount {}", createInfo->width, createInfo->height, reinterpret_cast<uint64_t>(*swapchain), createInfo->createFlags, createInfo->usageFlags, createInfo->format, createInfo->sampleCount, createInfo->faceCount, createInfo->arraySize, createInfo->mipCount);
			}
			return result;
		}


		XrResult xrDestroySwapchain(XrSwapchain swapchain)
		{
			m_acquiredSwapchains.erase(swapchain);
			m_waitedSwapchains.erase(swapchain);
			m_heldSwapchains.erase(swapchain);
			m_swapchainProperties.erase(swapchain);

			return OpenXrApi::xrDestroySwapchain(swapchain);
		}


		XrResult xrAcquireSwapchainImage(XrSwapchain swapchain, const XrSwapchainImageAcquireInfo* acquireInfo, uint32_t* index)
		{
			if (!m_swapchainProperties.contains(swapchain))
			{
				return OpenXrApi::xrAcquireSwapchainImage(swapchain, acquireInfo, index);
			}

			auto acq = m_acquiredSwapchains.find(swapchain);
			if (acq == m_acquiredSwapchains.end())
			{
				m_acquiredSwapchains.emplace(swapchain, std::queue<uint32_t>());
			}

			auto waited = m_waitedSwapchains.find(swapchain);
			if (waited == m_waitedSwapchains.end())
			{
				m_waitedSwapchains.emplace(swapchain, false);
			}

			auto held = m_heldSwapchains.find(swapchain);
			if (held == m_heldSwapchains.end())
			{
				m_heldSwapchains.emplace(swapchain, std::queue<uint32_t>());
			}

			XrResult result = OpenXrApi::xrAcquireSwapchainImage(swapchain, acquireInfo, index);
			if (XR_SUCCEEDED(result))
			{
				if (m_acquiredSwapchains.find(swapchain)->second.empty())
				{
					m_waitedSwapchains[swapchain] = false;
				}

				m_acquiredSwapchains[swapchain].push(*index);
			}
			else
			{
				g_logger->error("Error in xrAcquireSwapchainImage: {}", static_cast<int32_t>(result));
			}

			return result;
		}


		XrResult xrWaitSwapchainImage(XrSwapchain swapchain, const XrSwapchainImageWaitInfo* waitInfo)
		{
			if (!m_swapchainProperties.contains(swapchain))
			{
				return OpenXrApi::xrWaitSwapchainImage(swapchain, waitInfo);
			}
			else
			{
				// Release any held swapchain before we wait on the next, in order to comply to spec.
				// This may prevent passthrough rendering if the app calls xrEndFrame before releasing another swapchain.
				auto held = m_heldSwapchains.find(swapchain);
				if (held != m_heldSwapchains.end() && !held->second.empty())
				{
					g_logger->error("App waiting on a second swapchain per-frame!");
					held->second.pop();

					OpenXrApi::xrReleaseSwapchainImage(swapchain, nullptr);
				}

				XrResult result = OpenXrApi::xrWaitSwapchainImage(swapchain, waitInfo);

				if (XR_SUCCEEDED(result))
				{
					if (m_waitedSwapchains.find(swapchain) != m_waitedSwapchains.end())
					{
						m_waitedSwapchains[swapchain] = true;
					}
				}
				return result;
			}
		}


		XrResult xrReleaseSwapchainImage(XrSwapchain swapchain, const XrSwapchainImageReleaseInfo* releaseInfo)
		{
			if (!m_swapchainProperties.contains(swapchain))
			{
				return OpenXrApi::xrReleaseSwapchainImage(swapchain, releaseInfo);
			}

			// Delay releasing the swapchains until we can render the passthrough.
			auto acq = m_acquiredSwapchains.find(swapchain);
			if (acq != m_acquiredSwapchains.end() && !acq->second.empty())
			{
				// If passthrough is disabled, or the swapchain is being released without being waited on, we invalidate and let the runtime deal with it.
				if (!m_bUsePassthrough || m_waitedSwapchains.find(swapchain) != m_waitedSwapchains.end() && !m_waitedSwapchains[swapchain])
				{
					acq->second.pop();

					return OpenXrApi::xrReleaseSwapchainImage(swapchain, releaseInfo);
				}
				else
				{
					m_waitedSwapchains[swapchain] = false;
					m_heldSwapchains[swapchain].push(acq->second.front());
					acq->second.pop();
					
					return XR_SUCCESS;
				}
			}
			else
			{
				g_logger->info("Swapchain not acquired: {}", reinterpret_cast<uint64_t>(swapchain));
				return OpenXrApi::xrReleaseSwapchainImage(swapchain, releaseInfo);
			}
		}

		void ReleaseHeldSwapchainImages()
		{
			for (auto& held : m_heldSwapchains)
			{
				while (!held.second.empty())
				{
					held.second.pop();
					m_waitedSwapchains[held.first] = false;
					XrResult result = OpenXrApi::xrReleaseSwapchainImage(held.first, nullptr);
					if (XR_FAILED(result))
					{
						g_logger->error("Error in xrReleaseSwapchainImage: {}", static_cast<int32_t>(result));
					}
				}
			}

			m_heldSwapchains.clear();
		}


		void UpdateHMDRenderParams(const XrView* viewLeft, const XrView* viewRight, const XrTime displayTime)
		{
			float farZ = m_configManager->GetConfig_Main().ProjectionDistanceFar;
			float nearZ = NEAR_PROJECTION_DISTANCE;

			XrMatrix4x4f hmdProjection;
			XrMatrix4x4f_CreateProjectionFov(&hmdProjection, GRAPHICS_D3D, viewLeft->fov, farZ, nearZ);
			hmdProjection.m[10] = (nearZ) / (farZ - nearZ);
			hmdProjection.m[14] = (farZ * nearZ) / (farZ - nearZ);

			m_hmdRenderParams->SetHMDViewToProjectionNDCMatrix(hmdProjection, RenderEye_Left);

			hmdProjection.m[0] = -hmdProjection.m[0] / 2.0f;
			hmdProjection.m[5] = hmdProjection.m[5] / 2.0f;
			hmdProjection.m[8] = hmdProjection.m[8] / 2.0f + 0.5f;
			hmdProjection.m[9] = -hmdProjection.m[9] - 0.5f;

			hmdProjection.m[10] = 0;
			hmdProjection.m[14] = nearZ;

			m_hmdRenderParams->SetHMDViewToProjectionInfNormMatrix(hmdProjection, RenderEye_Left);


			XrMatrix4x4f_CreateProjectionFov(&hmdProjection, GRAPHICS_D3D, viewRight->fov, farZ, nearZ);
			hmdProjection.m[10] = (nearZ) / (farZ - nearZ);
			hmdProjection.m[14] = (farZ * nearZ) / (farZ - nearZ);

			m_hmdRenderParams->SetHMDViewToProjectionNDCMatrix(hmdProjection, RenderEye_Right);

			hmdProjection.m[0] = -hmdProjection.m[0] / 2.0f;
			hmdProjection.m[5] = hmdProjection.m[5] / 2.0f;
			hmdProjection.m[8] = hmdProjection.m[8] / 2.0f - 0.5f;
			hmdProjection.m[9] = hmdProjection.m[9] - 0.5f;

			hmdProjection.m[10] = 0;
			hmdProjection.m[14] = nearZ;

			m_hmdRenderParams->SetHMDViewToProjectionInfNormMatrix(hmdProjection, RenderEye_Right);


			// We need the head to HMD eye transform. The application might not create the appropriate space, so create it manually to be sure.

			if (!m_bHasViewRefSpace)
			{
				XrReferenceSpaceCreateInfo createInfo{ XR_TYPE_REFERENCE_SPACE_CREATE_INFO };
				createInfo.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
				createInfo.poseInReferenceSpace.orientation.w = 1.0;

				if (XR_SUCCEEDED(OpenXrApi::xrCreateReferenceSpace(m_currentSession, &createInfo, &m_viewRefSpace)))
				{
					m_bHasViewRefSpace = true;
				}
				else
				{
					g_logger->error("Failed to create view reference space!");
					return;
				}
			}

			XrViewLocateInfo viewLocateInfo{ XR_TYPE_VIEW_LOCATE_INFO };
			viewLocateInfo.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
			viewLocateInfo.space = m_viewRefSpace;
			viewLocateInfo.displayTime = displayTime;

			XrViewState viewState{ XR_TYPE_VIEW_STATE };
			uint32_t viewCountOutput; 
			XrView views[2] = { {XR_TYPE_VIEW}, {XR_TYPE_VIEW} };

			if (XR_SUCCEEDED(OpenXrApi::xrLocateViews(m_currentSession, &viewLocateInfo, &viewState, 2, &viewCountOutput, views)))
			{
				if (viewState.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT &&
					viewState.viewStateFlags & XR_VIEW_STATE_POSITION_VALID_BIT)
				{
					XrMatrix4x4f hmdViewToHead, hmdHeadToView;
					XrVector3f scale = { 1, 1, 1 };

					XrMatrix4x4f_CreateTranslationRotationScale(&hmdViewToHead, &views[0].pose.position, &views[0].pose.orientation, &scale);
					XrMatrix4x4f_Invert(&hmdHeadToView, &hmdViewToHead);

					m_hmdRenderParams->SetHMDHeadToViewMatrix(hmdHeadToView, RenderEye_Left);


					XrMatrix4x4f_CreateTranslationRotationScale(&hmdViewToHead, &views[1].pose.position, &views[1].pose.orientation, &scale);
					XrMatrix4x4f_Invert(&hmdHeadToView, &hmdViewToHead);

					m_hmdRenderParams->SetHMDHeadToViewMatrix(hmdHeadToView, RenderEye_Right);

					m_hmdRenderParams->SetValid();
				}
			}
			else
			{
				g_logger->error("Failed to locate view reference space!");
			}
		}


		XrResult xrLocateViews(XrSession session, const XrViewLocateInfo* viewLocateInfo, XrViewState* viewState,
			uint32_t viewCapacityInput, uint32_t* viewCountOutput, XrView* views)
		{
			XrResult result = OpenXrApi::xrLocateViews(session, viewLocateInfo, viewState, viewCapacityInput, viewCountOutput, views);

			// Get the HMD FoV as early as possible, but prefer the FoV submitted from the application
			if (IsCurrentSession(session) && 
				viewLocateInfo->viewConfigurationType == XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO &&
				!m_hmdRenderParams->IsValid() && viewCapacityInput >= 2 && views != nullptr)
			{
				UpdateHMDRenderParams(&views[0], &views[1], viewLocateInfo->displayTime);
			}

			return result;
		}


		XrResult xrBeginFrame(XrSession session, const XrFrameBeginInfo* frameBeginInfo)
		{
			m_bUsePassthrough = IsCurrentSession(session) && m_configManager->GetConfig_Main().EnablePassthrough;

			XrResult result = OpenXrApi::xrBeginFrame(session, frameBeginInfo);

			if (IsCurrentSession(session) && result == XR_SUCCESS)
			{
				m_bBeginframeCalled = true;
			}

			return result;
		}


		void UpdateSwapchains(const ERenderEye eye, const XrCompositionLayerProjection* layer, FrameRenderParameters& renderParams)
		{
			XrSwapchain* storedSwapchain = (eye == RenderEye_Left) ? &m_swapChainLeft : &m_swapChainRight;
			XrSwapchain* storedDepthSwapchain = (eye == RenderEye_Left) ? &m_depthSwapChainLeft : &m_depthSwapChainRight;
			int viewIndex = (eye == RenderEye_Left) ? 0 : 1;

			const XrSwapchain newSwapchain = layer->views[viewIndex].subImage.swapchain;

			auto props = m_swapchainProperties.find(newSwapchain);

			if (props == m_swapchainProperties.end())
			{
				return;
			}

			int64_t imageFormat = props->second.format;

			auto held = m_heldSwapchains.find(newSwapchain);
			if (held == m_heldSwapchains.end() || held->second.empty())
			{
				return;
			}

			int imageIndex = held->second.back();
			
			if (eye == RenderEye_Left)
			{
				m_passthroughSystem->GetMenuClientData().Values.FrameBufferFormat = props->second.format;
				renderParams.LeftFrameIndex = imageIndex;
			}
			else
			{
				renderParams.RightFrameIndex = imageIndex;
			}

			if (newSwapchain != *storedSwapchain)
			{
				g_logger->info("Updating swapchain {} to {} with eye {}, index {}, arraySize {}", reinterpret_cast<uint64_t>(*storedSwapchain), reinterpret_cast<uint64_t>(newSwapchain), static_cast<uint32_t>(eye), imageIndex, props->second.arraySize);
			
				XrStructureType type = XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR;

				ERenderAPI appAPI = m_passthroughSystem->GetAppRenderAPI();

				if (appAPI == RenderAPI_Direct3D12)
				{
					type = XR_TYPE_SWAPCHAIN_IMAGE_D3D12_KHR;
				}
				else if (appAPI == RenderAPI_Vulkan)
				{
					type = XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR;
				}
				if (appAPI == RenderAPI_OpenGL)
				{
					type = XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR;
				}

				// Assuming the structs are all the same size
				XrSwapchainImageD3D12KHR swapchainImages[3] = { };
				swapchainImages[0].type = type;
				swapchainImages[1].type = type;
				swapchainImages[2].type = type;

				uint32_t numImages = 0;

				XrResult result = OpenXrApi::xrEnumerateSwapchainImages(newSwapchain, 3, &numImages, (XrSwapchainImageBaseHeader*)swapchainImages);
				if (XR_SUCCEEDED(result))
				{
					for (uint32_t i = 0; i < numImages; i++)
					{
						m_passthroughSystem->InitRenderTarget(eye, swapchainImages[i].texture, i, props->second, newSwapchain);
					}
					*storedSwapchain = newSwapchain;
				}
				else
				{
					g_logger->error("Error in xrEnumerateSwapchainImages: {}", static_cast<int32_t>(result));

					if (eye == RenderEye_Left)
					{
						renderParams.LeftFrameIndex = -1;
					}
					else
					{
						renderParams.RightFrameIndex = -1;
					}
					return;
				}
			}

			if (!m_configManager->GetConfig_Depth().DepthReadFromApplication)
			{
				return;
			}

			// Find associated depth swapchain if one exists.
			auto depthInfo = (const XrCompositionLayerDepthInfoKHR*) layer->views[viewIndex].next;

			while (depthInfo != nullptr)
			{
				if (depthInfo->type == XR_TYPE_COMPOSITION_LAYER_DEPTH_INFO_KHR)
				{
					break;
				}
				depthInfo = (const XrCompositionLayerDepthInfoKHR*) depthInfo->next;
			}

			if (depthInfo != nullptr && depthInfo->subImage.swapchain != *storedDepthSwapchain)
			{
				auto depthProps = m_swapchainProperties.find(depthInfo->subImage.swapchain);

				if (depthProps != m_swapchainProperties.end())
				{
					if (eye == RenderEye_Left)
					{
						ClientData& data = m_passthroughSystem->GetMenuClientData();
						data.Values.DepthBufferFormat = depthProps->second.format;
						data.Values.NearZ = depthInfo->nearZ;
						data.Values.FarZ = depthInfo->farZ;
					}

					g_logger->info("Found depth swapchain {} for color swapchain {}, arraySize {}, depth range [{}:{}], Z-range[{:g}:{:g}]", reinterpret_cast<uint64_t>(depthInfo->subImage.swapchain), reinterpret_cast<uint64_t>(newSwapchain), depthProps->second.arraySize, depthInfo->minDepth, depthInfo->maxDepth, depthInfo->nearZ, depthInfo->farZ);

					const XrRect2Di& depthRect = depthInfo->subImage.imageRect;
					const XrRect2Di& colorRect = layer->views[viewIndex].subImage.imageRect;

					if (depthRect.offset.x != colorRect.offset.x || 
						depthRect.offset.y != colorRect.offset.y ||
						depthRect.extent.width != colorRect.extent.width || 
						depthRect.extent.height != depthRect.extent.height)
					{
						g_logger->error("The color and depth textures have mismatched imageRects, this is not supported by the layer: {}, {}, {}, {} : {}, {}, {}, {}", colorRect.offset.x, colorRect.offset.y, colorRect.extent.width, colorRect.extent.height, depthRect.offset.x, depthRect.offset.y, depthRect.extent.width, depthRect.extent.height);
					}

					XrStructureType type = XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR;

					ERenderAPI appAPI = m_passthroughSystem->GetAppRenderAPI();

					if (appAPI == RenderAPI_Direct3D12)
					{
						type = XR_TYPE_SWAPCHAIN_IMAGE_D3D12_KHR;
					}
					else if (appAPI == RenderAPI_Vulkan)
					{
						type = XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR;
					}
					if (appAPI == RenderAPI_OpenGL)
					{
						type = XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR;
					}

					XrSwapchainImageD3D12KHR depthImages[3] = { };
					depthImages[0].type = type;
					depthImages[1].type = type;
					depthImages[2].type = type;
					uint32_t numImages = 0;

					XrResult result = OpenXrApi::xrEnumerateSwapchainImages(depthInfo->subImage.swapchain, 3, &numImages, (XrSwapchainImageBaseHeader*)depthImages);
					if (XR_SUCCEEDED(result))
					{
						for (uint32_t i = 0; i < numImages; i++)
						{
							m_passthroughSystem->InitDepthBuffer(eye, depthImages[i].texture, i, depthProps->second, depthInfo->subImage.swapchain);
						}
						*storedDepthSwapchain = depthInfo->subImage.swapchain;
					}
					else
					{
						g_logger->error("Error in xrEnumerateSwapchainImages when enumerating depthbuffers: {}", static_cast<int32_t>(result));
					}
				}
			}

			if (depthInfo != nullptr)
			{
				auto depth = m_heldSwapchains.find(*storedDepthSwapchain);
				if (depth != m_heldSwapchains.end() && !depth->second.empty())
				{
					if (eye == RenderEye_Left)
					{
						renderParams.LeftDepthIndex = depth->second.back();
					}
					else
					{
						renderParams.RightDepthIndex = depth->second.back();
					}
				}
				else
				{
					g_logger->error("Error: No valid depth swapchain found!");
				}
			}
		}


		bool IsBlendModeEnabled(XrEnvironmentBlendMode blendMode, const XrCompositionLayerProjection* layer)
		{
			Config_Core& conf = m_configManager->GetConfig_Core();
			if (conf.CorePassthroughEnable)
			{
				if (conf.CoreForcePassthrough) { return true; }

				if ((conf.CoreAlphaBlend && blendMode == XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND &&
					layer->layerFlags & XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT) ||
					(conf.CoreAdditive && blendMode == XR_ENVIRONMENT_BLEND_MODE_ADDITIVE))
				{
					return true;
				}
			}
			return false;
		}

		
		XrResult xrEndFrame(XrSession session, const XrFrameEndInfo* frameEndInfo) 
		{
			if (!IsCurrentSession(session))
			{
				// Strip out blend mode even when we aren't handling the session.
				XrFrameEndInfo modifiedFrameEndInfo = *frameEndInfo;
				modifiedFrameEndInfo.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;

				std::vector<const XrCompositionLayerBaseHeader*>newLayers;

				if (m_extensionData.bFBPassthroughExtensionEnabled)
				{
					for (uint32_t i = 0; i < modifiedFrameEndInfo.layerCount; i++)
					{
						auto layer = modifiedFrameEndInfo.layers[i];

						if (layer->type == XR_TYPE_COMPOSITION_LAYER_PASSTHROUGH_FB)
						{
							continue;
						}

						newLayers.push_back(layer);
					}

					modifiedFrameEndInfo.layers = newLayers.data();
					modifiedFrameEndInfo.layerCount = static_cast<uint32_t>(newLayers.size());
				}
				return OpenXrApi::xrEndFrame(session, &modifiedFrameEndInfo);
			}

			
			m_passthroughSystem->OnPreRenderFrame(frameEndInfo);


			bool bResetPending = m_configManager->CheckResetRendererResetPending();
			bool bInvalidEndFrame = frameEndInfo->displayTime == 0 || !m_bBeginframeCalled;
			m_bBeginframeCalled = false;
			bool bDidRender = false;

			if (m_bUsePassthrough && !bResetPending && !bInvalidEndFrame)
			{
				bool bHasUnderlayLayer = false;
				FBPassthroughLayerInstance* fbLayer = nullptr;

				for (uint32_t i = 0; i < frameEndInfo->layerCount; i++)
				{
					// Check for underlay passthrough layers
					if (m_extensionData.bFBPassthroughExtensionEnabled && m_fbPassthough.PassthroughStarted && frameEndInfo->layers[i]->type == XR_TYPE_COMPOSITION_LAYER_PASSTHROUGH_FB)
					{
						auto layer = reinterpret_cast<const XrCompositionLayerPassthroughFB*>(frameEndInfo->layers[i]);

						for (auto& instance : m_fbPassthough.Layers)
						{
							if (instance.Handle != layer->layerHandle)
							{
								continue;
							}

							if (instance.LayerStarted)
							{
								bHasUnderlayLayer = true;
								fbLayer = &instance;
							}

							break;
						}
					}
					else if (frameEndInfo->layers[i]->type == XR_TYPE_COMPOSITION_LAYER_PROJECTION)
					{
						auto layer = reinterpret_cast<const XrCompositionLayerProjection*>(frameEndInfo->layers[i]);

						UpdateHMDRenderParams(reinterpret_cast<const XrView*>(& layer->views[0]), reinterpret_cast<const XrView*>(&layer->views[1]), frameEndInfo->displayTime);


						bool bCanRenderDirect = IsBlendModeEnabled(frameEndInfo->environmentBlendMode, layer);
						bool bCanRenderFBPassthrough = bHasUnderlayLayer && frameEndInfo->layers[i]->layerFlags & XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;

						if (bCanRenderDirect || bCanRenderFBPassthrough)
						{
							m_frameRenderParams = FrameRenderParameters{};
							m_frameRenderParams.bUseFBPassthrough = bCanRenderFBPassthrough;
							m_frameRenderParams.FBLayer = fbLayer;
							m_frameRenderParams.bVarjoDepthEnabled = m_bVarjoDepthEnabled;
							m_frameRenderParams.ReferenceSpace = m_refSpaces[layer->space];

							LARGE_INTEGER displayTime;
							OpenXrApi::xrConvertTimeToWin32PerformanceCounterKHR(m_currentInstance, frameEndInfo->displayTime, &displayTime);
							m_frameRenderParams.DisplayTime = displayTime.QuadPart;

							UpdateSwapchains(RenderEye_Left, layer, m_frameRenderParams);
							UpdateSwapchains(RenderEye_Right, layer, m_frameRenderParams);

							bDidRender = m_passthroughSystem->RenderPassthroughOnAppLayer(frameEndInfo, i, m_frameRenderParams);

							break;
						}
					}
				}
			}

			ReleaseHeldSwapchainImages();

			XrFrameEndInfo modifiedFrameEndInfo = *frameEndInfo;
			modifiedFrameEndInfo.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
			std::vector<const XrCompositionLayerBaseHeader*>newLayers;

			if (m_extensionData.bFBPassthroughExtensionEnabled)
			{
				for (uint32_t i = 0; i < modifiedFrameEndInfo.layerCount; i++)
				{
					auto layer = modifiedFrameEndInfo.layers[i];

					if (layer->type == XR_TYPE_COMPOSITION_LAYER_PASSTHROUGH_FB)
					{
						static bool bErrorShown = false;
						if (i > 0 && !bErrorShown)
						{
							bErrorShown = true;
							g_logger->error("Non-underlay XrCompositionLayerPassthroughFB detected (layer #{}). The API layer currently only supports underlay passthrough.", i);
						}

						continue;
					}

					newLayers.push_back(layer);
				}

				modifiedFrameEndInfo.layers = newLayers.data();
				modifiedFrameEndInfo.layerCount = static_cast<uint32_t>(newLayers.size());
			}

			XrResult result = OpenXrApi::xrEndFrame(session, &modifiedFrameEndInfo);

			if (bResetPending)
			{
				m_swapChainLeft = XR_NULL_HANDLE;
				m_swapChainRight = XR_NULL_HANDLE;
				m_depthSwapChainLeft = XR_NULL_HANDLE;
				m_depthSwapChainRight = XR_NULL_HANDLE;

				m_passthroughSystem->SetupProcessingPipeline();
			}
			else
			{
				// Never consider idle as long as FB passthrough is unpaused.
				m_passthroughSystem->OnPostRenderFrame(bDidRender, m_fbPassthough.PassthroughStarted);		
			}

			return result;
		}


		XrResult xrSetEnvironmentDepthEstimationVARJO(XrSession session, XrBool32 enabled)
		{
			if (!m_extensionData.bVarjoDepthExtensionEnabled)
			{
				g_logger->error("xrSetEnvironmentDepthEstimationVARJO called without enabling extension!");
				return XR_ERROR_RUNTIME_FAILURE;
			}

			if (!IsCurrentSession(session))
			{
				g_logger->error("xrSetEnvironmentDepthEstimationVARJO called on untracked session!");
				return XR_ERROR_HANDLE_INVALID;
			}

			bool bDepthSupported = m_passthroughSystem->IsDepthSupportedByRenderer();

			if (bDepthSupported && m_configManager->GetConfig_Extensions().ExtVarjoDepthEstimation && enabled)
			{
				m_bVarjoDepthEnabled = true;
				return XR_SUCCESS;
			}
			else if ((!bDepthSupported || !m_configManager->GetConfig_Extensions().ExtVarjoDepthEstimation) && enabled)
			{
				if (!bDepthSupported)
				{
					g_logger->error("Varjo depth estimation unsupported by current renderer.");
				}
				return XR_ERROR_FEATURE_UNSUPPORTED;
			}
			else
			{
				m_bVarjoDepthEnabled = false;
				return XR_SUCCESS;
			}
		}


		XrResult xrGetPassthroughCameraStateANDROID(XrSession session, const XrPassthroughCameraStateGetInfoANDROID* getInfo, XrPassthroughCameraStateANDROID* cameraStateOutput)
		{
			if (!m_extensionData.bAndroidPassthroughStateExtensionEnabled)
			{
				g_logger->error("xrGetPassthroughCameraStateANDROID called without enabling extension!");
				return XR_ERROR_RUNTIME_FAILURE;
			}

			if (!IsCurrentSession(session))
			{
				g_logger->error("xrGetPassthroughCameraStateANDROID called on untracked session!");
				return XR_ERROR_HANDLE_INVALID;
			}

			if (!m_passthroughSystem.get())
			{
				return XR_ERROR_RUNTIME_FAILURE;
			}

			switch (m_passthroughSystem->GetCameraState())
			{
			case CameraState_Uninitialized:
			case CameraState_Idle:
				*cameraStateOutput = XR_PASSTHROUGH_CAMERA_STATE_DISABLED_ANDROID;
				break;

			case CameraState_Waiting:
				*cameraStateOutput = XR_PASSTHROUGH_CAMERA_STATE_INITIALIZING_ANDROID;
				break;

			case CameraState_Active:
				*cameraStateOutput = XR_PASSTHROUGH_CAMERA_STATE_READY_ANDROID;
				break;

			case CameraState_Error:
			default:
				*cameraStateOutput = XR_PASSTHROUGH_CAMERA_STATE_ERROR_ANDROID;
			}

			return XR_SUCCESS;
		}



		XrResult xrCreatePassthroughFB(XrSession session, const XrPassthroughCreateInfoFB* createInfo, XrPassthroughFB* outPassthrough)
		{
			if (!m_extensionData.bFBPassthroughExtensionEnabled)
			{
				g_logger->error("xrCreatePassthroughFB called without enabling extension!");
				return XR_ERROR_RUNTIME_FAILURE;
			}

			if (!IsCurrentSession(session))
			{
				g_logger->error("xrCreatePassthroughFB called on untracked session!");
				return XR_ERROR_HANDLE_INVALID;
			}

			if (m_fbPassthough.InstanceCreated)
			{
				g_logger->error("Multiple calls to xrCreatePassthroughFB!");
				return XR_ERROR_FEATURE_ALREADY_CREATED_PASSTHROUGH_FB;
			}

			m_fbPassthough.InstanceCreated = true;
			m_fbPassthough.Layers.clear();
			m_fbPassthough.LastLayerHandle = XR_NULL_HANDLE;
			m_fbPassthough.InstanceHandle = reinterpret_cast<XrPassthroughFB>(1);
			*outPassthrough = m_fbPassthough.InstanceHandle;

			m_fbPassthough.PassthroughStarted = (createInfo->flags & XR_PASSTHROUGH_IS_RUNNING_AT_CREATION_BIT_FB);

			return XR_SUCCESS;
		}

		XrResult xrDestroyPassthroughFB(XrPassthroughFB passthrough)
		{
			if (!m_extensionData.bFBPassthroughExtensionEnabled)
			{
				g_logger->error("xrDestroyPassthroughFB called without enabling extension!");
				return XR_ERROR_RUNTIME_FAILURE;
			}

			if (!m_fbPassthough.InstanceCreated 
				|| passthrough == XR_NULL_HANDLE 
				|| passthrough != m_fbPassthough.InstanceHandle)
			{
				return XR_ERROR_HANDLE_INVALID;
			}

			m_fbPassthough.InstanceCreated = false;
			m_fbPassthough.Layers.clear();
			m_fbPassthough.LastLayerHandle = XR_NULL_HANDLE;
			m_fbPassthough.InstanceHandle = XR_NULL_HANDLE;

			return XR_SUCCESS;
		}

		XrResult xrPassthroughStartFB(XrPassthroughFB passthrough)
		{
			if (!m_extensionData.bFBPassthroughExtensionEnabled)
			{
				g_logger->error("xrPassthroughStartFB called without enabling extension!");
				return XR_ERROR_RUNTIME_FAILURE;
			}

			if (!m_fbPassthough.InstanceCreated
				|| passthrough == XR_NULL_HANDLE
				|| passthrough != m_fbPassthough.InstanceHandle)
			{
				return XR_ERROR_HANDLE_INVALID;
			}

			m_fbPassthough.PassthroughStarted = true;

			return XR_SUCCESS;
		}

		XrResult xrPassthroughPauseFB(XrPassthroughFB passthrough)
		{
			if (!m_extensionData.bFBPassthroughExtensionEnabled)
			{
				g_logger->error("xrPassthroughPauseFB called without enabling extension!");
				return XR_ERROR_RUNTIME_FAILURE;
			}

			if (!m_fbPassthough.InstanceCreated
				|| passthrough == XR_NULL_HANDLE
				|| passthrough != m_fbPassthough.InstanceHandle)
			{
				return XR_ERROR_HANDLE_INVALID;
			}

			m_fbPassthough.PassthroughStarted = false;

			return XR_SUCCESS;
		}

		XrResult xrCreatePassthroughLayerFB(XrSession session, const XrPassthroughLayerCreateInfoFB* createInfo, XrPassthroughLayerFB* outLayer)
		{

			if (!m_extensionData.bFBPassthroughExtensionEnabled)
			{
				g_logger->error("xrCreatePassthroughLayerFB called without enabling extension!");
				return XR_ERROR_RUNTIME_FAILURE;
			}

			if (!IsCurrentSession(session))
			{
				g_logger->error("xrCreatePassthroughLayerFB called on untracked session!");
				return XR_ERROR_HANDLE_INVALID;
			}

			if (!m_fbPassthough.InstanceCreated
				|| createInfo->passthrough == XR_NULL_HANDLE
				|| createInfo->passthrough != m_fbPassthough.InstanceHandle)
			{
				return XR_ERROR_HANDLE_INVALID;
			}

			if (createInfo->purpose != XR_PASSTHROUGH_LAYER_PURPOSE_RECONSTRUCTION_FB)
			{
				g_logger->error("xrCreatePassthroughLayerFB: unsupported purpose requested: {}", static_cast<int32_t>(createInfo->purpose));

				if (!m_configManager->GetConfig_Extensions().ExtFBPassthroughFakeUnsupportedFeatures)
				{
					return XR_ERROR_FEATURE_UNSUPPORTED;
				}
			}

			FBPassthroughLayerInstance& layer = m_fbPassthough.Layers.emplace_back();

			m_fbPassthough.LastLayerHandle = reinterpret_cast<XrPassthroughLayerFB>(reinterpret_cast<size_t>(m_fbPassthough.LastLayerHandle) + 1);
			layer.Handle = m_fbPassthough.LastLayerHandle;
			layer.LayerStarted = (createInfo->flags & XR_PASSTHROUGH_IS_RUNNING_AT_CREATION_BIT_FB);
			layer.DepthEnabled = (createInfo->flags & XR_PASSTHROUGH_LAYER_DEPTH_BIT_FB) && m_configManager->GetConfig_Extensions().ExtFBPassthroughAllowDepth;
			layer.ColorAdjustmentEnabled = false;
			layer.Opacity = 1.0f;

			*outLayer = layer.Handle;

			return XR_SUCCESS;
		}

		XrResult xrDestroyPassthroughLayerFB(XrPassthroughLayerFB layer)
		{
			if (!m_extensionData.bFBPassthroughExtensionEnabled)
			{
				g_logger->error("xrDestroyPassthroughLayerFB called without enabling extension!");
				return XR_ERROR_RUNTIME_FAILURE;
			}

			for (auto iterator = m_fbPassthough.Layers.begin(); iterator != m_fbPassthough.Layers.end();)
			{
				if ((*iterator).Handle == layer)
				{
					m_fbPassthough.Layers.erase(iterator);
					return XR_SUCCESS;
				}
			}

			return XR_ERROR_HANDLE_INVALID;
		}

		XrResult xrPassthroughLayerPauseFB(XrPassthroughLayerFB layer)
		{
			if (!m_extensionData.bFBPassthroughExtensionEnabled)
			{
				g_logger->error("xrPassthroughLayerPauseFB called without enabling extension!");
				return XR_ERROR_RUNTIME_FAILURE;
			}

			for (auto& instance : m_fbPassthough.Layers)
			{
				if (instance.Handle == layer)
				{
					instance.LayerStarted = false;

					return XR_SUCCESS;
				}
			}

			return XR_ERROR_HANDLE_INVALID;
		}

		XrResult xrPassthroughLayerResumeFB(XrPassthroughLayerFB layer)
		{
			if (!m_extensionData.bFBPassthroughExtensionEnabled)
			{
				g_logger->error("xrPassthroughLayerResumeFB called without enabling extension!");
				return XR_ERROR_RUNTIME_FAILURE;
			}

			for (auto& instance : m_fbPassthough.Layers)
			{
				if (instance.Handle == layer)
				{
					instance.LayerStarted = true;

					return XR_SUCCESS;
				}
			}

			return XR_ERROR_HANDLE_INVALID;
		}

		XrResult xrPassthroughLayerSetStyleFB(XrPassthroughLayerFB layer, const XrPassthroughStyleFB* style)
		{
			if (!m_extensionData.bFBPassthroughExtensionEnabled)
			{
				g_logger->error("xrPassthroughLayerSetStyleFB called without enabling extension!");
				return XR_ERROR_RUNTIME_FAILURE;
			}

			for (auto& instance : m_fbPassthough.Layers)
			{
				if (instance.Handle == layer)
				{
					bool bFoundStruct = false;
					const XrPassthroughBrightnessContrastSaturationFB* colorStruct = nullptr;
					auto chained = reinterpret_cast<const XrBaseInStructure*>(style->next);
					while (chained != nullptr)
					{
						if (bFoundStruct)
						{
							g_logger->error("Multiple chained structs passed to xrPassthroughLayerSetStyleFB!");
							return XR_ERROR_VALIDATION_FAILURE;
						}

						if (chained->type != XR_TYPE_PASSTHROUGH_BRIGHTNESS_CONTRAST_SATURATION_FB)
						{
							g_logger->error("Currently unsupported chained struct %u passed to xrPassthroughLayerSetStyleFB!", static_cast<int32_t>(chained->type));
							if (!m_configManager->GetConfig_Extensions().ExtFBPassthroughFakeUnsupportedFeatures)
							{
								return XR_ERROR_FEATURE_UNSUPPORTED;
							}
						}

						bFoundStruct = true;
						colorStruct = reinterpret_cast<const XrPassthroughBrightnessContrastSaturationFB*>(chained);

						chained = chained->next;
					}

					if (bFoundStruct && m_configManager->GetConfig_Extensions().ExtFBPassthroughAllowColorSettings)
					{
						instance.ColorAdjustmentEnabled = true;
						instance.Brightness = colorStruct->brightness;
						instance.Contrast = colorStruct->contrast;
						instance.Saturation = colorStruct->saturation;
					}
					else
					{
						instance.ColorAdjustmentEnabled = false;
					}

					instance.Opacity = style->textureOpacityFactor;

					return XR_SUCCESS;
				}
			}

			return XR_ERROR_HANDLE_INVALID;
		}

		XrResult xrCreateGeometryInstanceFB(XrSession session, const XrGeometryInstanceCreateInfoFB* createInfo, XrGeometryInstanceFB* outGeometryInstance)
		{
			if (!m_extensionData.bFBPassthroughExtensionEnabled)
			{
				g_logger->error("xrCreateGeometryInstanceFB called without enabling extension!");
				return XR_ERROR_RUNTIME_FAILURE;
			}

			g_logger->error("xrCreateGeometryInstanceFB is not currently supported!");

			if (!m_configManager->GetConfig_Extensions().ExtFBPassthroughFakeUnsupportedFeatures)
			{
				return XR_ERROR_FEATURE_UNSUPPORTED;
			}
			return XR_SUCCESS;
		}

		XrResult xrDestroyGeometryInstanceFB(XrGeometryInstanceFB  instance)
		{
			if (!m_extensionData.bFBPassthroughExtensionEnabled)
			{
				g_logger->error("xrDestroyGeometryInstanceFB called without enabling extension!");
				return XR_ERROR_RUNTIME_FAILURE;
			}

			g_logger->error("xrDestroyGeometryInstanceFB is not currently supported!");

			if (!m_configManager->GetConfig_Extensions().ExtFBPassthroughFakeUnsupportedFeatures)
			{
				return XR_ERROR_FEATURE_UNSUPPORTED;
			}
			return XR_SUCCESS;
		}

		XrResult xrGeometryInstanceSetTransformFB(XrGeometryInstanceFB instance, const XrGeometryInstanceTransformFB* transformation)
		{
			if (!m_extensionData.bFBPassthroughExtensionEnabled)
			{
				g_logger->error("xrGeometryInstanceSetTransformFB called without enabling extension!");
				return XR_ERROR_RUNTIME_FAILURE;
			}

			g_logger->error("xrGeometryInstanceSetTransformFB is not currently supported!");

			if (!m_configManager->GetConfig_Extensions().ExtFBPassthroughFakeUnsupportedFeatures)
			{
				return XR_ERROR_FEATURE_UNSUPPORTED;
			}
			return XR_SUCCESS;
		}


		private:

		bool IsSystemHandled(XrSystemId systemId) const { return systemId == m_systemId; }
		bool IsCurrentSession(XrSession session) const { return session == m_currentSession; }

		XrInstance m_currentInstance{XR_NULL_HANDLE};
		XrSystemId m_systemId{XR_NULL_SYSTEM_ID};
		XrSession m_currentSession{XR_NULL_HANDLE};

		std::unique_ptr<PassthroughSystem> m_passthroughSystem;
		std::shared_ptr<ConfigManager> m_configManager;
		std::shared_ptr<HMDRenderParams> m_hmdRenderParams;

		bool m_bSuccessfullyLoaded = false;
		bool m_bUsePassthrough = false;
		bool m_bBeginframeCalled = false;
		bool m_bVarjoDepthEnabled = false;
		ExtensionData m_extensionData{};

		XrSwapchain m_swapChainLeft{XR_NULL_HANDLE};
		XrSwapchain m_swapChainRight{XR_NULL_HANDLE};

		XrSwapchain m_depthSwapChainLeft{ XR_NULL_HANDLE };
		XrSwapchain m_depthSwapChainRight{ XR_NULL_HANDLE };

		XrSpace m_viewRefSpace{};
		bool m_bHasViewRefSpace = false;

		std::map<XrSpace, XrReferenceSpaceCreateInfo> m_refSpaces{};
		std::map<XrSwapchain, XrSwapchainCreateInfo> m_swapchainProperties{};
		std::map<XrSwapchain, std::queue<uint32_t>> m_acquiredSwapchains{};
		std::map<XrSwapchain, bool> m_waitedSwapchains{};
		std::map<XrSwapchain, std::queue<uint32_t>> m_heldSwapchains{};	

		FBPassthroughInstance m_fbPassthough;
		FrameRenderParameters m_frameRenderParams{};
    };

    std::unique_ptr<OpenXrLayer> g_instance = nullptr;
	

} // namespace

namespace steamvr_passthrough
{
    OpenXrApi* GetInstance()
    {
	if (!g_instance)
	{
	    g_instance = std::make_unique<OpenXrLayer>();
	}
	return g_instance.get();
    }

    void ResetInstance() { g_instance.reset(); }

} // namespace steamvr_passthrough

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved)
{
    switch (ul_reason_for_call)
    {
    case DLL_PROCESS_ATTACH:
		g_dllModule = hModule;
#if USE_TRACELOGGING
		TraceLoggingRegister(steamvr_passthrough::logging::g_traceProvider);
#endif
	break;

    case DLL_THREAD_ATTACH:
    case DLL_THREAD_DETACH:
    case DLL_PROCESS_DETACH:
	break;
    }
    return TRUE;
}
