
#include "pch.h"
#include "settings_menu.h"
#include "desktop_window_win32.h"
#include "dashboard_overlay.h"
#include "version.h"

#include "imgui.h"
#include "imgui_internal.h"
#define VK_USE_PLATFORM_WIN32_KHR
#include "imgui_impl_vulkan.h"
#include "backends/imgui_impl_win32.h"

#include <vulkan/vulkan_beta.h>
#include "lodepng.h"
#include "resource.h"
#include "camera_enumerator.h"
#include "mathutil.h"
#include "spdlog_imgui_buffer_sink.h"

#include "fonts/roboto_medium.cpp"
#include "fonts/cousine_regular.cpp"



SettingsMenu::SettingsMenu(std::shared_ptr<ConfigManager> configManager, std::shared_ptr<DesktopWindowWin32> window, std::shared_ptr<MenuIPCServer> IPCServer, const std::string_view& imguiConfigPath)
	: m_configManager(configManager)
	, m_window(window)
	, m_IPCServer(IPCServer)
	, m_imguiConfigPath(imguiConfigPath)
	, m_defaultClientData()
{
	m_dashboardOverlay = std::make_unique<DashboardOverlay>();
	m_renderer = VulkanMenuRenderer();
	m_defaultClientData.ApplicationName = "No application";

	m_clientLogger = std::make_unique<spdlog::logger>("clients", g_logDisplayBuffer);
	m_clientLogger->set_pattern("%v");
}


SettingsMenu::~SettingsMenu()
{
	// Shutdown OpenVR before destroying Vulkan textures.
	m_dashboardOverlay.reset();

	ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
	m_renderer.WaitDeinitImGui();

	ImGui_ImplWin32_Shutdown();
	ImGui::DestroyContext();

	m_renderer.CleanupRenderer();
}


static void* TreeNodeHandler_ReadOpen(ImGuiContext*, ImGuiSettingsHandler* handler, const char* name)
{
	auto treeNodeData = reinterpret_cast<std::map<ImGuiID, bool>*>(handler->UserData);
	ImGuiID id = (uint32_t)atoi(name);

	std::pair<ImGuiID, bool>* entry = nullptr;

	if (treeNodeData->find(id) == treeNodeData->end())
	{
		treeNodeData->emplace(id, false);
	}
	uint64_t idPadded = id;
	return reinterpret_cast<void*>(idPadded);
}

static void TreeNodeHandler_ReadLine(ImGuiContext*, ImGuiSettingsHandler* handler, void* entry, const char* line)
{
	uint64_t idPadded = reinterpret_cast<uint64_t>(entry);
	ImGuiID id = static_cast<ImGuiID>(idPadded);

	auto treeNodeData = reinterpret_cast<std::map<ImGuiID, bool>*>(handler->UserData);

	int i;
	if (sscanf_s(line, "Collapsed=%d", &i) == 1)
	{
		(*treeNodeData)[id] = (i == 0);
	}

}

static void TreeNodeHandler_WriteAll(ImGuiContext* ctx, ImGuiSettingsHandler* handler, ImGuiTextBuffer* buf)
{
	auto treeNodeData = reinterpret_cast<std::map<ImGuiID, bool>*>(handler->UserData);

	for (auto const& [id, value] : *treeNodeData)
	{
		buf->appendf("[%s][%d]\n", handler->TypeName, id);
		buf->appendf("Collapsed=%d\n", value ? 0 : 1);
		buf->append("\n");
	}
}


bool SettingsMenu::InitMenu()
{
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGuiIO& io = ImGui::GetIO();

	// Handler for saving tree node state to disk
	ImGuiSettingsHandler treeNodeHandler = {};
	treeNodeHandler.TypeName = "TreeNode";
	treeNodeHandler.TypeHash = ImHashStr("TreeNode");
	treeNodeHandler.ReadOpenFn = TreeNodeHandler_ReadOpen;
	treeNodeHandler.ReadLineFn = TreeNodeHandler_ReadLine;
	treeNodeHandler.WriteAllFn = TreeNodeHandler_WriteAll;
	treeNodeHandler.UserData = &m_treeNodeData;
	ImGui::AddSettingsHandler(&treeNodeHandler);

	io.IniFilename = m_imguiConfigPath.data();
	io.LogFilename = nullptr;

	m_window->GetWindowDimensions(m_menuWidth, m_menuHeight);
	io.DisplaySize = ImVec2((float)m_menuWidth, (float)m_menuHeight);


	ImGui::StyleColorsDark();

	ImGuiStyle& style = ImGui::GetStyle();
	style.Colors[ImGuiCol_Text] = ImVec4(0.9f, 0.9f, 0.9f, 1.0f);
	style.WindowRounding = 0.0f;
	style.GrabMinSize = 20;
	style.ScrollbarSize = 20;

	m_mainFont = io.Fonts->AddFontFromMemoryCompressedTTF(roboto_medium_compressed_data, roboto_medium_compressed_size, 24);
	m_smallFont = io.Fonts->AddFontFromMemoryCompressedTTF(roboto_medium_compressed_data, roboto_medium_compressed_size, 22);
	m_fixedFont = io.Fonts->AddFontFromMemoryCompressedTTF(cousine_regular_compressed_data, cousine_regular_compressed_size, 18);
	

	m_renderer.SetupRenderer(m_window);
	ImGui_ImplWin32_Init(m_window->GetWindowHandle());
	m_renderer.InitImGui();

	std::vector<std::vector<uint8_t>> thumbnailData = {};
	uint32_t width, height;
	m_window->LoadDashboardThumbnails(thumbnailData, width, height);
	m_renderer.CreateDashboardThumbnails(thumbnailData, width, height);

	if (m_dashboardOverlay->InitRuntime())
	{
		if (m_dashboardOverlay->CreateOverlay(m_menuWidth, m_menuHeight))
		{
			m_dashboardOverlay->SetThumbnail(m_renderer.GetThumbnailTextureData(WindowIcon_Base));
		}
	}

	return true;
}

std::string GetImageFormatName(ERenderAPI api, int64_t format)
{
	switch (api)
	{
	case RenderAPI_Direct3D11:
	case RenderAPI_Direct3D12:

		switch (format)
		{		
		case 29:
			return "DXGI_FORMAT_R8G8B8A8_UNORM_SRGB";
		case 91:
			return "DXGI_FORMAT_B8G8R8A8_UNORM_SRGB";
		case 2:
			return "DXGI_FORMAT_R32G32B32A32_FLOAT";
		case 10:
			return "DXGI_FORMAT_R16G16B16A16_FLOAT";
		case 24:
			return "DXGI_FORMAT_R10G10B10A2_UNORM";
		case 40:
			return "DXGI_FORMAT_D32_FLOAT";
		case 55:
			return "DXGI_FORMAT_D16_UNORM";
		case 45:
			return "DXGI_FORMAT_D24_UNORM_S8_UINT";
		case 20:
			return "DXGI_FORMAT_D32_FLOAT_S8X24_UINT";

		default:
			return "Unknown format";
		}
	case RenderAPI_Vulkan:

		switch (format)
		{
		case 43:
			return "VK_FORMAT_R8G8B8A8_SRGB";
		case 50:
			return "VK_FORMAT_B8G8R8A8_SRGB";
		case 109: 
			return "VK_FORMAT_R32G32B32A32_SFLOAT";
		case 106: 
			return "VK_FORMAT_R32G32B32_SFLOAT";
		case 97: 
			return "VK_FORMAT_R16G16B16A16_SFLOAT";
		case 126: 
			return "VK_FORMAT_D32_SFLOAT";
		case 124: 
			return "VK_FORMAT_D16_UNORM";
		case 129: 
			return "VK_FORMAT_D24_UNORM_S8_UINT";
		case 130:
			return "VK_FORMAT_D32_SFLOAT_S8_UINT";

		default:
			return "Unknown format";
		}

	case RenderAPI_OpenGL:

		switch (format)
		{
		case 0x8C41:
			return "GL_SRGB8";
		case 0x8C43:
			return "GL_SRGB8_ALPHA8";
		case 0x8058:
			return "GL_RGBA8";
		case 0x8F97:
			return "GL_RGBA8_SNORM";
		case 0x8814:
			return "GL_RGBA32F";
		case 0x8815:
			return "GL_RGB32F";
		case 0x881A:
			return "GL_RGBA16F";
		case 0x8059:
			return "GL_RGB10_A2";
		case 0x8CAC:
			return "GL_DEPTH_COMPONENT32F";
		case 0x81A7:
			return "GL_DEPTH_COMPONENT32";
		case 0x81A6:
			return "GL_DEPTH_COMPONENT24";
		case 0x81A5:
			return "GL_DEPTH_COMPONENT16";
		case 0x88F0:
			return "GL_DEPTH24_STENCIL8";
		case 0x8CAD:
			return "GL_DEPTH32F_STENCIL8";
		case 0x8DAC:
			return "GL_DEPTH32F_STENCIL8_NV";

		default:
			return "Unknown format";
		}
		
	default:
		return "Unknown format";
	}
}


inline bool BigButton(const char* label)
{
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(20, 10));
	bool result = ImGui::Button(label);
	ImGui::PopStyleVar();
	return result;
}

inline bool ModalButton(const char* label, float width = 200.0f, bool centered = false)
{
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(20, 10));
	if (centered)
	{
		ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (ImGui::GetContentRegionAvail().x - width) / 2.0f);
	}
	
	bool result = ImGui::Button(label, ImVec2(width, 0));
	ImGui::PopStyleVar();
	return result;
}

inline bool ScrollableSlider(const char* label, float* v, float v_min, float v_max, const char* format, float scrollFactor)
{
	bool bUpdated = ImGui::SliderFloat(label, v, v_min, v_max, format, ImGuiSliderFlags_None);
	ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
	if (ImGui::IsItemHovered())
	{
		float wheel = ImGui::GetIO().MouseWheel;
		if (wheel)
		{
			if (ImGui::IsItemActive())
			{
				ImGui::ClearActiveID();
			}
			else
			{
				bUpdated = true;
				*v += wheel * scrollFactor;
				if (*v < v_min) { *v = v_min; }
				else if (*v > v_max) { *v = v_max; }
			}
		}
	}
	return bUpdated;
}


inline bool ScrollableSliderInt(const char* label, int* v, int v_min, int v_max, const char* format, int scrollFactor)
{
	bool bUpdated = ImGui::SliderInt(label, v, v_min, v_max, format, ImGuiSliderFlags_None);
	ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
	if (ImGui::IsItemHovered())
	{
		float wheel = ImGui::GetIO().MouseWheel;
		if (wheel)
		{
			if (ImGui::IsItemActive())
			{
				ImGui::ClearActiveID();
			}
			else
			{
				bUpdated = true;
				*v += (int)wheel * scrollFactor;
				if (*v < v_min) { *v = v_min; }
				else if (*v > v_max) { *v = v_max; }
			}
		}
	}
	return bUpdated;
}

#define IMGUI_BIG_SPACING ImGui::Dummy(ImVec2(0.0f, 20.0f))

inline void SettingsMenu::TextDescription(const char* fmt, ...)
{
	if (m_configManager->GetConfig_Main().ShowSettingDescriptions)
	{
		ImGui::Indent();
		ImGui::PushFont(m_smallFont);
		ImGui::PushTextWrapPos(ImGui::GetContentRegionAvail().x);
		va_list args;
		va_start(args, fmt);
		ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.6f, 1.0f), fmt, args);
		va_end(args);
		ImGui::PopTextWrapPos();
		ImGui::PopFont();
		ImGui::Unindent();
	}
}

inline void SettingsMenu::TextDescriptionSpaced(const char* fmt, ...)
{
	if (m_configManager->GetConfig_Main().ShowSettingDescriptions)
	{
		ImGui::Indent();
		ImGui::PushFont(m_smallFont);
		ImGui::PushTextWrapPos(ImGui::GetContentRegionAvail().x);
		va_list args;
		va_start(args, fmt);
		ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.6f, 1.0f), fmt, args);
		va_end(args);
		ImGui::PopTextWrapPos();
		ImGui::PopFont();
		ImGui::Unindent();
		IMGUI_BIG_SPACING;
	}
}

inline void PrintStreamFormat(int32_t streamFormat)
{
	switch (streamFormat)
	{
	case 1:
		ImGui::Text("RAW10");
		break;
	case 2:
		ImGui::Text("NV12");
		break;
	case 3:
		ImGui::Text("RGB24");
		break;
	case 4:
		ImGui::Text("NV12_2");
		break;
	case 5:
		ImGui::Text("YUYV16");
		break;
	case 6:
		ImGui::Text("BAYER16BG");
		break;
	case 7:
		ImGui::Text("MJPEG");
		break;
	case 8:
		ImGui::Text("RGBX32");
		break;
	default:
		ImGui::Text("Unknown");
	}
}

bool SettingsMenu::TreeNodePersistent(const char* label, ImGuiTreeNodeFlags flags)
{
	ImGuiWindow* window = ImGui::GetCurrentWindow();
	if (window->SkipItems) { return false; }

	ImGuiID id = window->GetID(label);

	if (m_treeNodeData.contains(id))
	{
		flags = m_treeNodeData[id] ? 
			flags | ImGuiTreeNodeFlags_DefaultOpen : 
			flags & ~ImGuiTreeNodeFlags_DefaultOpen;
	}

	bool isOpen = ImGui::TreeNodeBehavior(id, flags, label);

	if (GImGui->LastItemData.StatusFlags & ImGuiItemStatusFlags_ToggledOpen)
	{
		m_treeNodeData[id] = isOpen;
		ImGui::MarkIniSettingsDirty();
	}

	return isOpen;
}

bool SettingsMenu::CollapsingHeaderPersistent(const char* label, ImGuiTreeNodeFlags flags)
{
	return TreeNodePersistent(label, flags | ImGuiTreeNodeFlags_CollapsingHeader);
}

inline void BeginSoftDisabled(bool bIsDisabled)
{
	if (bIsDisabled)
	{
		ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().DisabledAlpha);
	}
}

inline void EndSoftDisabled(bool bIsDisabled)
{
	if (bIsDisabled)
	{
		ImGui::PopStyleVar();
	}
}

inline bool ConfirmModalDialog(const char* label, const char* text)
{
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 6));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);

	bool bResult = false;

	if (ImGui::BeginPopupModal(label, nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::Spacing();
		ImGui::Text(text);
		IMGUI_BIG_SPACING;

		if (ModalButton("OK"))
		{
			bResult = true;
			ImGui::CloseCurrentPopup();
		}

		ImGui::SetItemDefaultFocus();
		ImGui::SameLine();

		if (ModalButton("Cancel"))
		{
			ImGui::CloseCurrentPopup();
		}

		ImGui::EndPopup();
	}
	ImGui::PopStyleVar();
	ImGui::PopStyleVar();

	return bResult;
}

inline void ErrorModalPopup(const char* label, const char* text)
{
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 6));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);

	if (ImGui::BeginPopupModal(label, nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::Text(text);
		IMGUI_BIG_SPACING;

		if (ModalButton("OK", 200, true))
		{
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
	ImGui::PopStyleVar();
	ImGui::PopStyleVar();
}










bool SettingsMenu::TickMenu()
{
	// Function not reentrant from the same thread, return if we get recusive draws from windows messages.
	if (m_bIsRendering)
	{
		return false;
	}

	if (m_bClientTransientUpdatePending)
	{
		m_bClientTransientUpdatePending = false;
		DispatchTransientClientUpdate();
	}

	bool hasClients = m_clientData.size() > 0;
	if (hasClients && m_activeClient >= m_clientData.size())
	{
		m_activeClient = (int)m_clientData.size() - 1;
	}
	else if (hasClients && m_activeClient < 0)
	{
		m_activeClient = 0;
	}

	bool bHasOverlay = m_dashboardOverlay->HasOverlay();
	if (m_dashboardOverlay->IsRuntimeInitialized() && !bHasOverlay)
	{
		uint32_t width, height;
		m_window->GetWindowDimensions(width, height);

		bHasOverlay = m_dashboardOverlay->CreateOverlay(width, height);

		if (bHasOverlay)
		{
			m_dashboardOverlay->SetThumbnail(m_renderer.GetThumbnailTextureData(WindowIcon_Base));
		}
	}

	EWindowIcon setIcon;
	
	if (!hasClients || !m_clientData[m_activeClient]->Values.bSessionActive)
	{
		setIcon = WindowIcon_Base;
		
	}
	else if(m_clientData[m_activeClient]->Values.bCorePassthroughActive || m_clientData[m_activeClient]->Values.bFBPassthroughActive)
	{
		Config_Core& coreConfig = m_configManager->GetConfig_Core();
		Config_Depth& depthConfig = m_configManager->GetConfig_Depth();
		if (coreConfig.CoreForcePassthrough || depthConfig.DepthForceComposition || depthConfig.DepthForceRangeTest)
		{
			setIcon = WindowIcon_Override;
		}
		else
		{
			setIcon = WindowIcon_Play;
		}
	}
	else
	{
		setIcon = WindowIcon_Pause;
	}

	if (m_currentIcon != setIcon)
	{
		m_currentIcon = setIcon;
		m_window->SetIcon(m_currentIcon);

		// TODO: Updating dashboard thumbnails seems to be broken in SteamVR.
		/*if (bHasOverlay)
		{
			m_dashboardOverlay->SetThumbnail(m_renderer.GetThumbnailTextureData(m_currentIcon));
		}*/
	}
	

	if (bHasOverlay)
	{
		bHasOverlay = m_dashboardOverlay->HandleOverlayEvents(ImGui::GetIO());
	}

	bool bIsWindowVisible = m_window->IsVisible();
	bool bIsOverlayVisible = m_dashboardOverlay->IsOverlayVisible();

	if (m_bMenuIsVisible && !(bIsWindowVisible || bIsOverlayVisible))
	{
		m_configManager->DispatchUpdate();
	}
	m_bMenuIsVisible = (bIsWindowVisible || bIsOverlayVisible);

	if (bIsWindowVisible && bIsOverlayVisible)
	{
		m_bIsRendering = true;
		DrawMenu();
		m_renderer.RenderMenu(false);
		vr::VRVulkanTextureData_t* textureData = m_renderer.GetOverlayTextureData();
		m_dashboardOverlay->UpdateOverlay(textureData, ImGui::GetIO());
		m_dashboardOverlay->OverlayFrameSync();
		m_bIsRendering = false;
		return true;
	}
	else if (bIsWindowVisible)
	{
		m_bIsRendering = true;
		DrawMenu();
		m_renderer.RenderMenu(false);
		m_bIsRendering = false;
		return true;
	}
	else if(bIsOverlayVisible)
	{
		m_bIsRendering = true;
		DrawMenu();
		m_renderer.RenderMenu(true);
		vr::VRVulkanTextureData_t* textureData = m_renderer.GetOverlayTextureData();
		m_dashboardOverlay->UpdateOverlay(textureData, ImGui::GetIO());
		m_dashboardOverlay->OverlayFrameSync();
		m_bIsRendering = false;
		return true;
	}

	return false;
}

void SettingsMenu::DrawMenu()
{
	std::lock_guard<std::mutex> lock(m_menuWriteMutex);

	bool rendererResetPending = false;
	bool cameraParamChangesPending = false;
	bool frameDumpPending = false;
	bool bImmediateUpdate = false;

	Config_Main& mainConfig = m_configManager->GetConfig_Main();
	Config_Core& coreConfig = m_configManager->GetConfig_Core();
	Config_Extensions& extConfig = m_configManager->GetConfig_Extensions();
	Config_Stereo& stereoConfig = m_configManager->GetConfig_Stereo();
	Config_Stereo& stereoCustomConfig = m_configManager->GetConfig_CustomStereo();
	Config_Depth& depthConfig = m_configManager->GetConfig_Depth();
	Config_Camera& cameraConfig = m_configManager->GetConfig_Camera();

	bool hasClients = m_clientData.size() > 0;

	ClientData& clientData = hasClients ? *m_clientData[m_activeClient] : m_defaultClientData;
	ClientDataValues& displayValues = clientData.Values;

	ImVec4 colorTextGreen(0.2f, 0.8f, 0.2f, 1.0f);
	ImVec4 colorTextRed(0.8f, 0.2f, 0.2f, 1.0f);
	ImVec4 colorTextOrange(0.9f, 0.7f, 0.2f, 1.0f);
	ImVec4 colorTextBlue(0.55f, 0.6f, 1.0f, 1.0f);
	ImVec4 colorTextGrey(0.5f, 0.5f, 0.5f, 1.0f);

	ImGuiIO& io = ImGui::GetIO();

	LARGE_INTEGER frameStart, perfFrequency;
	QueryPerformanceCounter(&frameStart);
	QueryPerformanceFrequency(&perfFrequency);

	io.DeltaTime = ((float)(frameStart.QuadPart - m_lastFrameStart.QuadPart)) / perfFrequency.QuadPart;
	m_lastFrameStart = frameStart;

	ImGui_ImplVulkan_NewFrame();
	ImGui_ImplWin32_NewFrame();

	// Fix for the ImGui win32 implementation drawing an 0x0 window when minimized.
	if(!m_window->IsVisible())
	{
		if (io.DisplaySize.x == 0.0f || io.DisplaySize.y == 0.0f)
		{
			io.DisplaySize = ImVec2((float)m_menuWidth, (float)m_menuHeight);
		}
	}
	ImGui::NewFrame();

	ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
	ImGui::SetNextWindowSize(io.DisplaySize);

	ImGui::PushFont(m_mainFont);

	ImGui::Begin("OpenXR Passthrough", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoResize);

	ImGui::BeginChild("Tab buttons", ImVec2(216, 0));

	ImVec2 tabButtonSize(204, 55);
	ImVec4 colorActiveTab(0.25f, 0.52f, 0.88f, 1.0f);
	bool bIsActiveTab = false;
	EMenuTab lastActiveTab = m_activeTab;

#define TAB_BUTTON(name, tab) if (m_activeTab == tab) { ImGui::PushStyleColor(ImGuiCol_Button, colorActiveTab); bIsActiveTab = true; } \
if (ImGui::Button(name, tabButtonSize)) { lastActiveTab = m_activeTab; m_activeTab = tab; } \
if (bIsActiveTab) { ImGui::PopStyleColor(1); bIsActiveTab = false; }

	TAB_BUTTON("Main", TabMain);
	TAB_BUTTON("Image", TabImage);
	TAB_BUTTON("Composition", TabComposition);
	TAB_BUTTON("Camera", TabCamera);
	TAB_BUTTON("Stereo", TabStereo);
	TAB_BUTTON("Debug", TabDebug);

	ImGui::PushFont(m_smallFont);

	bool bAlphaSettingsOverride =
		coreConfig.CoreForcePremultipliedAlpha != -1 ||
		coreConfig.CoreForcePassthroughOpacity != 1.0f;

	if (coreConfig.CoreForcePassthrough || depthConfig.DepthForceComposition || depthConfig.DepthForceRangeTest || bAlphaSettingsOverride)
	{
		ImGui::Indent();
		ImGui::Text("Override:");
		if (depthConfig.DepthForceComposition) { ImGui::TextColored(colorTextOrange, "Depth Composition"); }
		if (depthConfig.DepthForceRangeTest) { ImGui::TextColored(colorTextOrange, "Depth Range"); }
		if (coreConfig.CoreForcePassthrough) { ImGui::TextColored(colorTextOrange, "Passthrough Mode"); }
		if (bAlphaSettingsOverride) { ImGui::TextColored(colorTextOrange, "Alpha Settings"); }
		ImGui::Unindent();
	}
	else
	{
		ImGui::BeginChild("Sep1", ImVec2(0, 20));
		ImGui::EndChild();
	}

	if (hasClients && ImGui::BeginListBox("##Clients", ImVec2(1200.0f * 0.17f, ImGui::GetContentRegionAvail().y)))
	{
		float labelStart = ImGui::GetCursorPosY();

		for (int i = 0; i < m_clientData.size(); i++)
		{
			ClientData& data = *m_clientData[i];

			ImGui::PushID(i);

			const char* exeName = data.ApplicationModuleName.empty() ? "Unnamed" : data.ApplicationModuleName.data();
			const char* label = data.ApplicationName.empty() ? exeName : data.ApplicationName.data();

			ImGui::SetCursorPosY(labelStart);

			if (ImGui::Selectable(label, m_activeClient == i, 0, ImVec2(0, 50)))
			{
				m_activeClient = i;
			}

			ImGui::SetNextItemAllowOverlap();
			ImGui::SetCursorPosY(labelStart + 25);
	
			float timeSinceFrame = ((float)(frameStart.QuadPart - data.Values.LastFrameTimestamp)) / perfFrequency.QuadPart;
			bool bPassthoughActive = (data.Values.bCorePassthroughActive || data.Values.bFBPassthroughActive);

			if (!data.Values.bSessionActive)
			{
				ImGui::TextColored(colorTextGrey, "Idle");
			}
			else if (data.Values.LastFrameTimestamp == 0 || timeSinceFrame > 1.0f)
			{
				ImGui::TextColored(colorTextRed, "Not Drawing");
			}
			else if (bPassthoughActive)
			{
				ImGui::TextColored(colorTextGreen, "AR");
			}
			else
			{
				ImGui::TextColored(colorTextBlue, "VR");
			}

			if (mainConfig.EnablePassthrough && !bPassthoughActive && data.Values.CoreCurrentMode == 3 && !(data.Values.FrameBufferFlags & XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT))
			{
				ImGui::SameLine();
				ImGui::TextColored(colorTextRed, "No Alpha");
			}
			else if (bPassthoughActive && data.Values.bDepthBlendingActive)
			{
				ImGui::SameLine();
				ImGui::TextColored(colorTextGreen, "Depth");
			}

			labelStart += 54;

			ImGui::PopID();
		}
		ImGui::EndListBox();
	}
	else
	{
		ImGui::BeginChild("Sep2", ImVec2(0, 20));
		ImGui::EndChild();
		ImGui::Indent();
		ImGui::Text("No applications");
		ImGui::Unindent();
	}
	ImGui::PopFont();
	ImGui::EndChild();
	ImGui::SameLine();



	if (m_activeTab == TabMain)
	{
		
		ImGui::BeginChild("Main#TabMain");
		ImGui::BeginChild("MainSettingsFill", ImVec2(0, -50));

		if (CollapsingHeaderPersistent("Main###MainHeader", ImGuiTreeNodeFlags_DefaultOpen))
		{
			if (hasClients)
			{
				ImGui::PushFont(m_fixedFont);
				const char* exeName = clientData.ApplicationModuleName.empty() ? "Unknown" : clientData.ApplicationModuleName.data();
				const char* label = clientData.ApplicationName.empty() ? exeName : clientData.ApplicationName.data();
				ImGui::Text("Selected Application: %s", label);

				float timeSinceFrame = ((float)(frameStart.QuadPart - clientData.Values.LastFrameTimestamp)) / perfFrequency.QuadPart;

				if (!clientData.Values.bSessionActive)
				{
					ImGui::Text("Application is idle (no acive OpenXR session)");
				}
				else if (clientData.Values.LastFrameTimestamp == 0)
				{
					ImGui::Text("Application hang (no submitted frames)");
				}
				else if (timeSinceFrame > 1.0f)
				{
					ImGui::Text("Application hang (last frame submitted %.0f seconds ago)", timeSinceFrame);
				}
				else if (clientData.Values.bCorePassthroughActive || clientData.Values.bFBPassthroughActive)
				{
					if (clientData.Values.CoreCurrentMode == 3 && !(clientData.Values.FrameBufferFlags & XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT))
					{
						ImGui::Text("Application has passthrough enabled, but is not submitting an alpha channel");
					}
					else if (clientData.Values.bDepthBlendingActive)
					{
						ImGui::Text("Passthrough active with depth testing");
					}
					else
					{
						ImGui::Text("Passthrough active");
					}

				}
				else
				{
					ImGui::Text("Passthrough inactive");
				}
			}
			else
			{
				ImGui::Text("No OpenXR applications running");
				ImGui::Text("");
			}
			ImGui::PopFont();
			IMGUI_BIG_SPACING;
		}
		
		if (CollapsingHeaderPersistent("Quick Settings", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::BeginGroup();

			ImGui::Checkbox("Enable Passthrough", &mainConfig.EnablePassthrough);

			ImGui::Dummy(ImVec2(min(250, ImGui::GetContentRegionAvail().x - 250), 95));

			bool bAllowRoomView = mainConfig.CameraProvider == CameraProvider_OpenVR;
			bool bAllowCustom2D = mainConfig.CameraProvider != CameraProvider_Augmented;
			bool bAllowCustom3D = mainConfig.CameraProvider != CameraProvider_OpenCV || cameraConfig.CameraFrameLayout != FrameLayout_Mono;

			ImGui::Text("Projection Mode");

			if (!bAllowRoomView) { ImGui::BeginDisabled(); }
			if (ImGui::RadioButton("2D Room View", mainConfig.ProjectionMode == Projection_RoomView2D))
			{
				if (mainConfig.ProjectionMode != Projection_RoomView2D)
				{
					mainConfig.ProjectionMode = Projection_RoomView2D;
					rendererResetPending = true;
				}
			}
			if (!bAllowRoomView) { ImGui::EndDisabled(); }

			if (!bAllowCustom2D) { ImGui::BeginDisabled(); }
			if (ImGui::RadioButton("2D Custom", mainConfig.ProjectionMode == Projection_Custom2D))
			{
				if (mainConfig.ProjectionMode != Projection_Custom2D)
				{
					mainConfig.ProjectionMode = Projection_Custom2D;
					rendererResetPending = true;
				}
			}
			if (!bAllowCustom2D) { ImGui::EndDisabled(); }

			if (!bAllowCustom3D) { ImGui::BeginDisabled(); }
			if (ImGui::RadioButton("3D Stereo", mainConfig.ProjectionMode == Projection_StereoReconstruction))
			{
				if (mainConfig.ProjectionMode != Projection_StereoReconstruction)
				{
					mainConfig.ProjectionMode = Projection_StereoReconstruction;
					rendererResetPending = true;
				}
			}
			if (!bAllowCustom3D) { ImGui::EndDisabled(); }

			ImGui::Dummy(ImVec2(min(250, ImGui::GetContentRegionAvail().x - 250), 40));

			ImGui::EndGroup();

			ImGui::SameLine();
			ImGui::SeparatorEx(ImGuiSeparatorFlags_Vertical);
			ImGui::SameLine();

			ImGui::BeginGroup();

			ImGui::Checkbox("Force Passthrough Mode", &coreConfig.CoreForcePassthrough);

			ImGui::Dummy(ImVec2(min(320, ImGui::GetContentRegionAvail().x - 320), 0));

			BeginSoftDisabled(!coreConfig.CoreForcePassthrough);

			ImGui::BeginGroup();
			if (ImGui::RadioButton("Alpha Blend###CoreForce3", coreConfig.CoreForceMode == 3))
			{
				coreConfig.CoreForceMode = 3;
			}
			if (ImGui::RadioButton("Alpha Test###CoreForce5", coreConfig.CoreForceMode == 5))
			{
				coreConfig.CoreForceMode = 5;
			}
			if (ImGui::RadioButton("Additive###CoreForce2", coreConfig.CoreForceMode == 2))
			{
				coreConfig.CoreForceMode = 2;
			}
			if (ImGui::RadioButton("Opaque###Coreforce1", coreConfig.CoreForceMode == 1))
			{
				coreConfig.CoreForceMode = 1;
			}
			if (ImGui::RadioButton("Masked (Chroma Key)###Coreforce0", coreConfig.CoreForceMode == 0))
			{
				coreConfig.CoreForceMode = 0;
			}
			ImGui::EndGroup();
			EndSoftDisabled(!coreConfig.CoreForcePassthrough);

			IMGUI_BIG_SPACING;

			bool bUseStereo = mainConfig.ProjectionMode == Projection_StereoReconstruction;

			BeginSoftDisabled(!depthConfig.DepthReadFromApplication || !bUseStereo);
			ImGui::Checkbox("Force Depth Composition", &depthConfig.DepthForceComposition);
			EndSoftDisabled(!depthConfig.DepthReadFromApplication || !bUseStereo);

			BeginSoftDisabled(!bUseStereo);
			ImGui::Checkbox("Force Depth Range Testing", &depthConfig.DepthForceRangeTest);
			EndSoftDisabled(!bUseStereo);

			ImGui::EndGroup();

			ImGui::SameLine();
			ImGui::SeparatorEx(ImGuiSeparatorFlags_Vertical);
			ImGui::SameLine();

			ImGui::BeginGroup();

			ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.65f);
			bImmediateUpdate |= ScrollableSlider("Brightness", &mainConfig.Brightness, -50.0f, 50.0f, "%.0f", 1.0f);
			if (fabsf(mainConfig.Brightness) < 1.0f) { mainConfig.Brightness = 0.0f; }

			bImmediateUpdate |= ScrollableSlider("Contrast", &mainConfig.Contrast, 0.0f, 2.0f, "%.2f", 0.01f);
			if (fabsf(mainConfig.Contrast - 1.0f) < 0.009f) { mainConfig.Contrast = 1.0f; }

			bImmediateUpdate |= ScrollableSlider("Saturation", &mainConfig.Saturation, 0.0f, 2.0f, "%.2f", 0.01f);
			if (fabsf(mainConfig.Saturation - 1.0f) < 0.009f) { mainConfig.Saturation = 1.0f; }

			bImmediateUpdate |= ScrollableSlider("Gamma", &mainConfig.GammaCorrection, 0.01f, 2.0f, "%.2f", 0.01f);
			if (fabsf(mainConfig.GammaCorrection - 1.0f) < 0.009f) { mainConfig.GammaCorrection = 1.0f; }

			bImmediateUpdate |= ScrollableSlider("Sharpness", &mainConfig.Sharpness, -1.0f, 1.0f, "%.1f", 0.1f);
			if (fabsf(mainConfig.Sharpness) < 0.1f) { mainConfig.Sharpness = 0.0f; }
			ImGui::PopItemWidth();

			IMGUI_BIG_SPACING;

			ImGui::Checkbox("Enable Temporal Filter", &mainConfig.EnableTemporalFiltering);

			BeginSoftDisabled(!bUseStereo);
			ImGui::Checkbox("Composite Stereo Cameras", &mainConfig.CompositeStereoCameras);
			EndSoftDisabled(!bUseStereo);

			BeginSoftDisabled(!bUseStereo || !mainConfig.CompositeStereoCameras);
			ImGui::Checkbox("Blend Stereo Cameras", &mainConfig.BlendStereoCameras);
			EndSoftDisabled(!bUseStereo || !mainConfig.CompositeStereoCameras);


			ImGui::EndGroup();


			
			TextDescription("Complete settings and descriptions are available in the other tabs.");

			ImGui::Spacing();
			IMGUI_BIG_SPACING;

		}


		if (CollapsingHeaderPersistent("Misc.###MainMisc"))
		{
			ImGui::Checkbox("Show Descriptions", &mainConfig.ShowSettingDescriptions);

			ImGui::Checkbox("Pause Passthrough When Idle", &mainConfig.PauseImageHandlingOnIdle);
			TextDescription("Stops the camera passthrough stream from being processed when no passthrough is being rendered.");

			BeginSoftDisabled(!mainConfig.PauseImageHandlingOnIdle);
			ImGui::Checkbox("Close Camera Stream On Pause", &mainConfig.CloseCameraStreamOnPause);
			TextDescription("Closes the camera provider when idle. It may take several seconds to start again.");
			ScrollableSlider("Idle Time (s)", &mainConfig.IdleTimeSeconds, 1.0f, 30.0f, "%.0f", 1.0f);
			TextDescription("How long to wait before stopping the processing when idle.");
			EndSoftDisabled(!mainConfig.PauseImageHandlingOnIdle);

			ImGui::Checkbox("Use legacy Vulkan renderer", &mainConfig.UseLegacyVulkanRenderer);
			TextDescription("Uses the old native Vulkan renderer for Vulkan applications. Not recommended since it is missing rendering features. Requires restart.");

			ImGui::Checkbox("Allow Vulkan without confirming required features", &mainConfig.AllowVulkanWithoutConfirmedFeatures);
			TextDescription("Enables the layer Vulkan applications even when the timeline semaphores feature can not be enabled. Disable this if you experience renderer crashes with Vulkan applications.");

			ImGui::Checkbox("Launch settings menu process automatically", &mainConfig.LaunchMenuOnStartup);
			TextDescription("Adds the settings menu to the systray and dashboard when an OpenXR application starts. If this is off, the settings menu can still be launched manually from the installation folder.");
			ImGui::Checkbox("Shutdown settings menu on application exit", &mainConfig.ShutdownMenuOnAppExit);
			TextDescription("Exits the settings menu when all OpenXR applications have exited. This will not affect instances of the menu launched manually. The menu will always stay open as long as the desktop window is open.");
		}
		IMGUI_BIG_SPACING;

		ImGui::EndChild(); // Fill

		if (BigButton("Reset To Defaults"))
		{
			ImGui::OpenPopup("Confirm###ConfirmResetSettings");
		}

		if(ConfirmModalDialog("Confirm###ConfirmResetSettings", "All settings will be lost!"))
		{
			EProjectionMode mode = mainConfig.ProjectionMode;
			ECameraProvider cam = mainConfig.CameraProvider;

			m_configManager->ResetToDefaults();

			if (mainConfig.ProjectionMode != mode || mainConfig.CameraProvider != cam)
			{
				rendererResetPending = true;
			}
		}

		ImGui::SameLine();

		if (BigButton("Quit Menu"))
		{
			m_window->SendQuitMessage();
		}

		ImGui::EndChild();
	}


	if (m_activeTab == TabImage)
	{
		ImGui::BeginChild("Image#TabImage");

		if (CollapsingHeaderPersistent("Image Settings", ImGuiTreeNodeFlags_DefaultOpen))
		{
			if (TreeNodePersistent("Image Controls", ImGuiTreeNodeFlags_DefaultOpen))
			{
				ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
				bImmediateUpdate |= ScrollableSlider("Brightness", &mainConfig.Brightness, -50.0f, 50.0f, "%.0f", 1.0f);
				if (fabsf(mainConfig.Brightness) < 1.0f) { mainConfig.Brightness = 0.0f; }

				bImmediateUpdate |= ScrollableSlider("Contrast", &mainConfig.Contrast, 0.0f, 2.0f, "%.2f", 0.01f);
				if (fabsf(mainConfig.Contrast - 1.0f) < 0.009f) { mainConfig.Contrast = 1.0f; }

				bImmediateUpdate |= ScrollableSlider("Saturation", &mainConfig.Saturation, 0.0f, 2.0f, "%.2f", 0.01f);
				if (fabsf(mainConfig.Saturation - 1.0f) < 0.009f) { mainConfig.Saturation = 1.0f; }

				bImmediateUpdate |= ScrollableSlider("Gamma Correction", &mainConfig.GammaCorrection, 0.01f, 2.0f, "%.2f", 0.01f);
				if (fabsf(mainConfig.GammaCorrection - 1.0f) < 0.009f) { mainConfig.GammaCorrection = 1.0f; }

				bImmediateUpdate |= ScrollableSlider("Sharpness", &mainConfig.Sharpness, -1.0f, 1.0f, "%.1f", 0.1f);
				if (fabsf(mainConfig.Sharpness) < 0.1f) { mainConfig.Sharpness = 0.0f; }
				ImGui::PopItemWidth();

				IMGUI_BIG_SPACING;

				ImGui::Checkbox("Enable Temporal Filter", &mainConfig.EnableTemporalFiltering);
				TextDescriptionSpaced("Improves image quality by removing noise and flickering, and sharpening it. Possibly slightly increases image resolution. Expensive on the GPU.");

				bool bUseStereo = mainConfig.ProjectionMode == Projection_StereoReconstruction;

				BeginSoftDisabled(!bUseStereo);
				ImGui::Checkbox("Composite Stereo Cameras", &mainConfig.CompositeStereoCameras);
				TextDescriptionSpaced("Draws the opposite side camera in areas that not visible to the nearest camera.");
				EndSoftDisabled(!bUseStereo);

				BeginSoftDisabled(!bUseStereo || !mainConfig.CompositeStereoCameras);
				ImGui::Checkbox("Blend Stereo Cameras", &mainConfig.BlendStereoCameras);
				TextDescriptionSpaced("Blends between both cameras when both have good visibility. Requires very good calibration to not be blurry.");
				ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
				bImmediateUpdate |= ScrollableSlider("Camera Blend Factor", &mainConfig.StereoBlendCameraFactor, 0.0f, 1.0f, "%.2f", 0.01f);
				bImmediateUpdate |= ScrollableSlider("Camera Blend Exponent", &mainConfig.StereoBlendExponent, 1.0f, 10.0f, "%.1f", 0.1f);
				ImGui::PopItemWidth();
				EndSoftDisabled(!bUseStereo || !mainConfig.CompositeStereoCameras);

				IMGUI_BIG_SPACING;

				if (TreeNodePersistent("Advanced###AdvancedImageControls"))
				{
					ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
					bImmediateUpdate |= ScrollableSlider("Temporal Filter Factor", &mainConfig.TemporalFilteringFactor, 0.0f, 1.0f, "%.2f", 0.01f);
					bImmediateUpdate |= ScrollableSlider("Temporal Filter Rejection Offset", &mainConfig.TemporalFilteringRejectionOffset, -0.2f, 0.2f, "%.2f", 0.01f);
					ImGui::PopItemWidth();

					ImGui::Text("Temporal Filter Sampling");
					if (ImGui::RadioButton("Nearest", mainConfig.TemporalFilteringSampling == 0))
					{
						mainConfig.TemporalFilteringSampling = 0;
					}
					if (ImGui::RadioButton("Bilinear", mainConfig.TemporalFilteringSampling == 1))
					{
						mainConfig.TemporalFilteringSampling = 1;
					}
					if (ImGui::RadioButton("Bicubic 4 samples", mainConfig.TemporalFilteringSampling == 2))
					{
						mainConfig.TemporalFilteringSampling = 2;
					}
					if (ImGui::RadioButton("Catmull-Rom 9 samples", mainConfig.TemporalFilteringSampling == 3))
					{
						mainConfig.TemporalFilteringSampling = 3;
					}
					if (ImGui::RadioButton("Lanczos 25 samples", mainConfig.TemporalFilteringSampling == 4))
					{
						mainConfig.TemporalFilteringSampling = 4;
					}

					ImGui::TreePop();
				}
				IMGUI_BIG_SPACING;

				ImGui::TreePop();
			}
		}

		if (CollapsingHeaderPersistent("Projection Settings", ImGuiTreeNodeFlags_DefaultOpen))
		{
			bool bAllowRoomView = mainConfig.CameraProvider == CameraProvider_OpenVR;
			bool bAllowCustom2D = mainConfig.CameraProvider != CameraProvider_Augmented;
			bool bAllowCustom3D = mainConfig.CameraProvider != CameraProvider_OpenCV || cameraConfig.CameraFrameLayout != FrameLayout_Mono;

			if (!bAllowRoomView) { ImGui::BeginDisabled(); }

			ImGui::Text("Projection Mode");
			TextDescription("Method for projecting the passthrough cameras to the VR view.");

			if (ImGui::RadioButton("2D Room View", mainConfig.ProjectionMode == Projection_RoomView2D))
			{
				if (mainConfig.ProjectionMode != Projection_RoomView2D)
				{
					mainConfig.ProjectionMode = Projection_RoomView2D;
					rendererResetPending = true;
				}
			}
			TextDescription("Cylindrical projection with floor. Matches the projection in the SteamVR Room View 2D mode.");

			if (!bAllowRoomView) { ImGui::EndDisabled(); }

			if (!bAllowCustom2D) { ImGui::BeginDisabled(); }

			if (ImGui::RadioButton("2D Custom", mainConfig.ProjectionMode == Projection_Custom2D))
			{
				if (mainConfig.ProjectionMode != Projection_Custom2D)
				{
					mainConfig.ProjectionMode = Projection_Custom2D;
					rendererResetPending = true;
				}
			}
			TextDescription("Cylindrical projection with floor. Custom distortion correction and projection calculation.");

			if (!bAllowCustom2D) { ImGui::EndDisabled(); }

			if (!bAllowCustom3D) { ImGui::BeginDisabled(); }

			if (ImGui::RadioButton("3D Stereo", mainConfig.ProjectionMode == Projection_StereoReconstruction))
			{
				if (mainConfig.ProjectionMode != Projection_StereoReconstruction)
				{
					mainConfig.ProjectionMode = Projection_StereoReconstruction;
					rendererResetPending = true;
				}
			}
			TextDescriptionSpaced("Full depth estimation.");

			if (!bAllowCustom3D) { ImGui::EndDisabled(); }

			ImGui::Checkbox("Project onto Render Models", &mainConfig.ProjectToRenderModels);
			TextDescriptionSpaced("Project the passthrough view to the correct distance on render models, such as controllers. Requires good camera calibration.");

			IMGUI_BIG_SPACING;

			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
			bImmediateUpdate |= ScrollableSlider("Projection Distance (m)", &mainConfig.ProjectionDistanceFar, 0.5f, 20.0f, "%.1f", 0.1f);
			TextDescriptionSpaced("The horizontal projection distance in 2D modes, and maximum projection distance in the 3D mode.");

			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
			bImmediateUpdate |= ScrollableSlider("Floor Height Offset (m)", &mainConfig.FloorHeightOffset, 0.0f, 2.0f, "%.2f", 0.01f);
			TextDescriptionSpaced("Allows setting the floor height higher in the 2D modes,\nfor example to have correct projection on a table surface.");
		}

		IMGUI_BIG_SPACING;

		ImGui::EndChild();
	}


	if(m_activeTab == TabComposition)
	{
		ImGui::BeginChild("Composition#TabComposition");

		if (CollapsingHeaderPersistent("Application Controlled"))
		{
			if (TreeNodePersistent("Status###CompositionStatus", ImGuiTreeNodeFlags_DefaultOpen))
			{
				ImGui::PushFont(m_fixedFont);
				ImGui::Text("Core passthrough:");
				ImGui::Indent();
				ImGui::SameLine();
				if (displayValues.bCorePassthroughActive)
				{
					ImGui::TextColored(colorTextGreen, "Active");
				}
				else
				{
					ImGui::TextColored(colorTextRed, "Inactive");
				}
				ImGui::Indent();
				ImGui::Text("Application requested mode:");
				ImGui::SameLine();
				if (displayValues.CoreCurrentMode == 3) { ImGui::Text("Alpha Blend"); }
				else if (displayValues.CoreCurrentMode == 2) { ImGui::Text("Additive"); }
				else if (displayValues.CoreCurrentMode == 1) { ImGui::Text("Opaque"); }
				else { ImGui::Text("Unknown"); }

				if (mainConfig.EnablePassthrough && !displayValues.bCorePassthroughActive && displayValues.CoreCurrentMode == 3 && !(displayValues.FrameBufferFlags & XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT))
				{
					ImGui::TextColored(colorTextRed, "No alpha channel provided!");
				}
				ImGui::Unindent();
				ImGui::Unindent();

				ImGui::Text("Extensions:");

				ImGui::Indent();
				ImGui::Text("XR_EXT_composition_layer_inverted_alpha:");
				ImGui::SameLine();
				if (displayValues.bExtInvertedAlphaActive)
				{
					ImGui::TextColored(colorTextGreen, "Active");
				}
				else
				{
					ImGui::TextColored(colorTextRed, "Inactive");
				}
				ImGui::Text("XR_ANDROID_passthrough_camera_state:");
				ImGui::SameLine();
				if (displayValues.bAndroidPassthroughStateActive)
				{
					ImGui::TextColored(colorTextGreen, "Active");
				}
				else
				{
					ImGui::TextColored(colorTextRed, "Inactive");
				}
				ImGui::Text("XR_FB_passthrough:");
				ImGui::SameLine();
				if (displayValues.bFBPassthroughExtensionActive)
				{
					ImGui::TextColored(colorTextGreen, "Active");
				}
				else
				{
					ImGui::TextColored(colorTextRed, "Inactive");
				}
				ImGui::Indent();
				ImGui::Text("Facebook Passthrough:");
				ImGui::SameLine();
				if (displayValues.bFBPassthroughActive)
				{
					ImGui::TextColored(colorTextGreen, "Active");
				}
				else
				{
					ImGui::TextColored(colorTextRed, "Inactive");
				}

				ImGui::Text("Facebook Passthrough Depth:");
				ImGui::SameLine();
				if (displayValues.bFBPassthroughDepthActive)
				{
					ImGui::TextColored(colorTextGreen, "Active");
				}
				else
				{
					ImGui::TextColored(colorTextRed, "Inactive");
				}
				ImGui::Unindent();

				ImGui::Text("XR_VARJO_environment_depth_estimation:");
				ImGui::SameLine();
				if (displayValues.bVarjoDepthEstimationExtensionActive)
				{
					ImGui::TextColored(colorTextGreen, "Active");
				}
				else
				{
					ImGui::TextColored(colorTextRed, "Inactive");
				}

				ImGui::Text("XR_VARJO_composition_layer_depth_test:");
				ImGui::SameLine();
				if (displayValues.bVarjoDepthCompositionExtensionActive)
				{
					ImGui::TextColored(colorTextGreen, "Active");
				}
				else
				{
					ImGui::TextColored(colorTextRed, "Inactive");
				}
				ImGui::Unindent();

				ImGui::PopFont();

				IMGUI_BIG_SPACING;
				ImGui::TreePop();
			}

			if (TreeNodePersistent("OpenXR Core###CompOpenXRCore"))
			{
				TextDescriptionSpaced("Options for application controlled passthrough features built into the OpenXR core specification. Allows using the environment blend modes for passthrough.");

				ImGui::Checkbox("Enable###CoreEnable", &coreConfig.CorePassthroughEnable);
				TextDescriptionSpaced("Allow OpenXR applications to enable passthrough.");
				ImGui::Spacing();

				BeginSoftDisabled(!coreConfig.CorePassthroughEnable);
				ImGui::BeginGroup();
				ImGui::Text("Blend Modes");
				TextDescription("Controls what blend modes are presented to the application. Requires a restart to apply.");
				ImGui::Checkbox("Alpha Blend###CoreAlpha", &coreConfig.CoreAlphaBlend);
				ImGui::Checkbox("Additive###CoreAdditive", &coreConfig.CoreAdditive);
				ImGui::EndGroup();

				ImGui::Spacing();

				ImGui::BeginGroup();
				ImGui::Text("Preferred Mode");
				TextDescription("Sets which blend mode the application should prefer. Most game engines will always use the preferred mode by default, even if the application does not support passthrough. Requires a restart to apply.");
				if (ImGui::RadioButton("Alpha Blend###CorePref3", coreConfig.CorePreferredMode == 3))
				{
					coreConfig.CorePreferredMode = 3;
				}
				if (ImGui::RadioButton("Additive###CorePref2", coreConfig.CorePreferredMode == 2))
				{
					coreConfig.CorePreferredMode = 2;
				}
				if (ImGui::RadioButton("Opaque###CorePref1", coreConfig.CorePreferredMode == 1))
				{
					coreConfig.CorePreferredMode = 1;
				}
				ImGui::EndGroup();
				EndSoftDisabled(!coreConfig.CorePassthroughEnable);

				IMGUI_BIG_SPACING;
				ImGui::TreePop();
			}

			if (TreeNodePersistent("OpenXR Extensions"))
			{
				if (TreeNodePersistent("Facebook###ExtensionsFacebook", ImGuiTreeNodeFlags_DefaultOpen))
				{
					ImGui::Checkbox("Enable Facebook Passthrough", &extConfig.ExtFBPassthrough);
					TextDescription("Allow applications to use passthrough through the XR_FB_passthrough extension. Requires a restart to apply.");

					BeginSoftDisabled(!extConfig.ExtFBPassthrough);
					ImGui::Checkbox("Allow Facebook Passthrough Depth Composition", &extConfig.ExtFBPassthroughAllowDepth);
					TextDescription("Allow applications to composite passthough using depth testing. Requires a restart to apply.");
					ImGui::Checkbox("Allow Facebook Passthrough Color Settings", &extConfig.ExtFBPassthroughAllowColorSettings);
					TextDescription("Allow applications to modify Brightness, Contrast and Saturation. Overrides the layer color settings when activated by application.");
					ImGui::Checkbox("Fake Unsupported Extension Features", &extConfig.ExtFBPassthroughFakeUnsupportedFeatures);
					TextDescription("Pretends that passthrough features unsupported by the layer are working, by reporting success to the application when it tries using them.");
					EndSoftDisabled(!extConfig.ExtFBPassthrough);

					IMGUI_BIG_SPACING;
					ImGui::TreePop();
				}

				if (TreeNodePersistent("Varjo###ExtensionsVarjo", ImGuiTreeNodeFlags_DefaultOpen))
				{
					ImGui::Checkbox("Enable Varjo Depth estimation", &extConfig.ExtVarjoDepthEstimation);
					TextDescription("Allow applications to use depth blending using the XR_VARJO_environment_depth_estimation extension. Requires a restart to apply.");

					ImGui::Checkbox("Enable Varjo Composition layer depth testing", &extConfig.ExtVarjoDepthComposition);
					TextDescription("Allow applications to compose submitted layers based on depth using the XR_VARJO_composition_layer_depth_test extension. Requires a restart to apply.");

					IMGUI_BIG_SPACING;
					ImGui::TreePop();
				}
				ImGui::TreePop();
			}
		}

		if (CollapsingHeaderPersistent("User Overrides###CompositionOverrides", ImGuiTreeNodeFlags_DefaultOpen))
		{
			if (TreeNodePersistent("Mode###CompositionOverrideMode", ImGuiTreeNodeFlags_DefaultOpen))
			{
				ImGui::Checkbox("Force Passthrough Mode", &coreConfig.CoreForcePassthrough);
				TextDescription("Forces passthrough on even if the application does not support it.");

				BeginSoftDisabled(!coreConfig.CoreForcePassthrough);

				IMGUI_BIG_SPACING;

				ImGui::BeginGroup();
				if (ImGui::RadioButton("Alpha Blend###CoreForce1_3", coreConfig.CoreForceMode == 3))
				{
					coreConfig.CoreForceMode = 3;
				}
				TextDescription("Blends passthrough with application submitted alpha mask.");
				if (ImGui::RadioButton("Alpha Test###CoreForce1_5", coreConfig.CoreForceMode == 5))
				{
					coreConfig.CoreForceMode = 5;
				}
				TextDescription("Blends passthrough with application submitted alpha mask. Uses a binary cutoff treshold.");
				if (ImGui::RadioButton("Additive###CoreForce1_2", coreConfig.CoreForceMode == 2))
				{
					coreConfig.CoreForceMode = 2;
				}
				TextDescription("Adds passthrough and application output together.");
				if (ImGui::RadioButton("Opaque###Coreforce1_1", coreConfig.CoreForceMode == 1))
				{
					coreConfig.CoreForceMode = 1;
				}
				TextDescription("Replaces the application output with passthrough.");
				if (ImGui::RadioButton("Masked (Chroma Key)###Coreforce1_0", coreConfig.CoreForceMode == 0))
				{
					coreConfig.CoreForceMode = 0;
				}
				TextDescription("Blends passthrough with the application output using a chroma key mask.");
				ImGui::EndGroup();
				EndSoftDisabled(!coreConfig.CoreForcePassthrough);

				IMGUI_BIG_SPACING;

				BeginSoftDisabled(!depthConfig.DepthReadFromApplication);
				ImGui::Checkbox("Force Depth Composition", &depthConfig.DepthForceComposition);
				TextDescription("Enables composing the passthrough by depth for applications that submit a depth buffer.");
				EndSoftDisabled(!depthConfig.DepthReadFromApplication);

				IMGUI_BIG_SPACING;

				ImGui::Checkbox("Force Depth Range Testing", &depthConfig.DepthForceRangeTest);
				TextDescription("Force passthrough to only render in a certain depth range.");

				ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
				bImmediateUpdate |= ScrollableSlider("Depth Range Min", &depthConfig.DepthForceRangeTestMin, 0.0f, 10.0f, "%.2f", 0.01f);
				bImmediateUpdate |= ScrollableSlider("Depth Range Max", &depthConfig.DepthForceRangeTestMax, 0.0f, 10.0f, "%.2f", 0.01f);
				ImGui::PopItemWidth();

				IMGUI_BIG_SPACING;

				ImGui::TreePop();
			}

			BeginSoftDisabled(!coreConfig.CoreForcePassthrough);
			if (TreeNodePersistent("Masked Croma Key Settings", ImGuiTreeNodeFlags_DefaultOpen))
			{
				ImGui::BeginGroup();
				ImGui::PushItemWidth(min(ImGui::GetContentRegionAvail().x * 0.35f, 200.0f));
				bImmediateUpdate |= ScrollableSlider("Chroma Range", &coreConfig.CoreForceMaskedFractionChroma, 0.0f, 1.0f, "%.2f", 0.01f);
				bImmediateUpdate |= ScrollableSlider("Luma Range", &coreConfig.CoreForceMaskedFractionLuma, 0.0f, 1.0f, "%.2f", 0.01f);
				bImmediateUpdate |= ScrollableSlider("Smoothing", &coreConfig.CoreForceMaskedSmoothing, 0.01f, 0.2f, "%.3f", 0.005f);
				ImGui::Checkbox("Invert mask", &coreConfig.CoreForceMaskedInvertMask);
				ImGui::Checkbox("Combine With Application Alpha", &coreConfig.CoreForceMaskedUseAppAlpha);

				ImGui::BeginGroup();
				ImGui::Text("Chroma Key Source");
				if (ImGui::RadioButton("Application", !coreConfig.CoreForceMaskedUseCameraImage))
				{
					coreConfig.CoreForceMaskedUseCameraImage = false;
				}
				if (ImGui::RadioButton("Passthrough Camera", coreConfig.CoreForceMaskedUseCameraImage))
				{
					coreConfig.CoreForceMaskedUseCameraImage = true;
				}
				ImGui::EndGroup();
				ImGui::PopItemWidth();

				ImGui::EndGroup();

				ImGui::SameLine();

				ImGui::BeginGroup();
				ImGui::SetNextItemWidth(min(ImGui::GetContentRegionAvail().x * 0.75f, 300.0f));
				bImmediateUpdate |= ImGui::ColorPicker3("Key", coreConfig.CoreForceMaskedKeyColor, ImGuiColorEditFlags_Uint8 | ImGuiColorEditFlags_DisplayRGB | ImGuiColorEditFlags_DisplayHSV | ImGuiColorEditFlags_PickerHueBar);
				ImGui::EndGroup();

				IMGUI_BIG_SPACING;

				ImGui::TreePop();
			}
			EndSoftDisabled(!coreConfig.CoreForcePassthrough);

				
			if (TreeNodePersistent("Advanced##AdvOverrides"))
			{
				ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
				bImmediateUpdate |= ScrollableSlider("Passthrough Opacity", &coreConfig.CoreForcePassthroughOpacity, 0.0f, 1.0f, "%.1f", 0.1f);
				if (coreConfig.CoreForcePassthroughOpacity > 0.99f) { coreConfig.CoreForcePassthroughOpacity = 1.0f; }

				bImmediateUpdate |= ScrollableSlider("Input Alpha Test Treshold", &coreConfig.CoreForceAlphaTestTreshold, 0.0f, 1.0f, "%.2f", 0.01f);
				ImGui::PopItemWidth();

				IMGUI_BIG_SPACING;

				ImGui::Text("Premultiplied Alpha");
				ImGui::BeginGroup();
				if (ImGui::RadioButton("Application Controlled", coreConfig.CoreForcePremultipliedAlpha == -1))
				{
					coreConfig.CoreForcePremultipliedAlpha = -1;
				}
				ImGui::SameLine();
				if (ImGui::RadioButton("Force On", coreConfig.CoreForcePremultipliedAlpha == 1))
				{
					coreConfig.CoreForcePremultipliedAlpha = 1;
				}
				ImGui::SameLine();
				if (ImGui::RadioButton("Force Off", coreConfig.CoreForcePremultipliedAlpha == 0))
				{
					coreConfig.CoreForcePremultipliedAlpha = 0;
				}
				TextDescription("Overrides alpha premultiplication handling for applications that report it incorrectly.");
				ImGui::EndGroup();

				IMGUI_BIG_SPACING;

				ImGui::Checkbox("Read Depth Buffers", &depthConfig.DepthReadFromApplication);
				TextDescription("Allow reading depth buffers submitted by the application.");

				BeginSoftDisabled(!depthConfig.DepthReadFromApplication);
				ImGui::Checkbox("Write Depth", &depthConfig.DepthWriteOutput);
				TextDescription("Allows writing passthrough depth to depth buffers submitted to the runtime.");
				EndSoftDisabled(!depthConfig.DepthReadFromApplication);

				ImGui::TreePop();
			}
		}

		IMGUI_BIG_SPACING;

		ImGui::EndChild();
	}



	if (m_activeTab == TabCamera)
	{
		if (!m_cameraTabBeenOpened)
		{
			CameraEnumerator::EnumerateCameras(m_cameraDevices);
			if (m_dashboardOverlay->IsRuntimeInitialized())
			{
				m_dashboardOverlay->GetDeviceIdentProperties(m_deviceIdentProps);
			}
			m_cameraTabBeenOpened = true;
		}

		ImGui::BeginChild("Camera Pane");

		ImGui::BeginChild("Camera Settings", ImVec2(0, -60));


		if (CollapsingHeaderPersistent("Status###CameraStatus", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::PushFont(m_fixedFont);
			if (displayValues.CameraProvider == CameraProvider_OpenVR)
			{
				if (displayValues.bCameraActive)
				{
					ImGui::Text("Current Camera API: OpenVR - %u x %u ", displayValues.CameraFrameWidth, displayValues.CameraFrameHeight);
				}
				else
				{
					ImGui::Text("Current Camera API: OpenVR - Inactive");
				}
			}
			else if (displayValues.CameraProvider == CameraProvider_OpenCV)
			{

				if (displayValues.bCameraActive)
				{
					ImGui::Text("Current Camera API: OpenCV - %u x %u @ %.0f fps", displayValues.CameraFrameWidth, displayValues.CameraFrameHeight, displayValues.CameraFrameRate);
				}
				else
				{
					ImGui::Text("Current Camera API: OpenCV - Inactive");
				}
			}
			else
			{
				ImGui::Text("Current Camera API: None");
			}

			switch (displayValues.CameraState)
			{
			case CameraState_Uninitialized:
				ImGui::Text("Camera state: Uninitialized");
				break;
			case CameraState_Idle:
				ImGui::Text("Camera state: Idle");
				break;
			case CameraState_Waiting:
				ImGui::Text("Camera state: Waiting");
				break;
			case CameraState_Active:
				ImGui::Text("Camera state: Active");
				break;
			case CameraState_Error:
				ImGui::Text("Camera state: Error");
				break;
			default:
				ImGui::Text("Camera state: Invalid state!");
			}

			IMGUI_BIG_SPACING;
			ImGui::PopFont();
		}

		if (CollapsingHeaderPersistent("Common###CameraCommon"))
		{
			ImGui::Text("Camera Provider");
			TextDescription("Source for passthrough camera images.");
			if (ImGui::RadioButton("SteamVR", mainConfig.CameraProvider == CameraProvider_OpenVR))
			{
				if (mainConfig.CameraProvider != CameraProvider_OpenVR)
				{
					mainConfig.CameraProvider = CameraProvider_OpenVR;
					rendererResetPending = true;
				}
			}
			TextDescription("Use the passthrough cameras on a compatible HMD. Uses the OpenVR Tracked Camera interface.");

			if (ImGui::RadioButton("Webcam (Experimental)", mainConfig.CameraProvider == CameraProvider_OpenCV))
			{
				if (mainConfig.CameraProvider != CameraProvider_OpenCV)
				{
					mainConfig.CameraProvider = CameraProvider_OpenCV;
					mainConfig.ProjectionMode = Projection_Custom2D;
					rendererResetPending = true;
				}
			}
			TextDescription("Use a regular webcam from the OpenCV camera interface. Requires manual configuration.");

			if (ImGui::RadioButton("Augmented (Experimental)", mainConfig.CameraProvider == CameraProvider_Augmented))
			{
				if (mainConfig.CameraProvider != CameraProvider_Augmented)
				{
					mainConfig.CameraProvider = CameraProvider_Augmented;
					mainConfig.ProjectionMode = Projection_StereoReconstruction;
					rendererResetPending = true;
				}
			}
			TextDescription("Use SteamVR for calculating depth, and a webcam for color data. Requires a HMD with a stereo camera and manual configuration.");

			IMGUI_BIG_SPACING;

			ImGui::Checkbox("Clamp Camera Frame", &cameraConfig.ClampCameraFrame);
			TextDescription("Only draws passthrough in the actual frame area. When turned off the edge pixels are extended past the frame into a 360 degree view.");

			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
			bImmediateUpdate |= ScrollableSlider("Field of View Scale", &mainConfig.FieldOfViewScale, 0.1f, 2.0f, "%.2f", 0.01f);
			TextDescription("Sets the size of the rendered area in the Custom 2D and Stereo 3D projection modes.");

			IMGUI_BIG_SPACING;

			ImGui::Text("Override Lens Distortion Model");
			if (ImGui::RadioButton("Off", cameraConfig.CameraForceDistortionMode == CameraDistortionMode_NotSet))
			{
				cameraConfig.CameraForceDistortionMode = CameraDistortionMode_NotSet;
			}
			ImGui::SameLine();
			if (ImGui::RadioButton("Normal Lens (Pinhole Camera)", cameraConfig.CameraForceDistortionMode == CameraDistortionMode_RegularLens))
			{
				cameraConfig.CameraForceDistortionMode = CameraDistortionMode_RegularLens;
			}
			ImGui::SameLine();
			if (ImGui::RadioButton("Fisheye Lens (F-Theta)", cameraConfig.CameraForceDistortionMode == CameraDistortionMode_Fisheye))
			{
				cameraConfig.CameraForceDistortionMode = CameraDistortionMode_Fisheye;
			}

			IMGUI_BIG_SPACING;
		}

		if (CollapsingHeaderPersistent("Webcam Configuration"))
		{
			TextDescription("These settings are for the experimental webcam provider only.");

			ImGui::Text("Camera Selection");
			if (ImGui::Button("Refresh###RefreshCams"))
			{
				CameraEnumerator::EnumerateCameras(m_cameraDevices);
			}

			ImGui::SameLine();

			std::string comboPreview = "No device";

			if (m_cameraDevices.size() > cameraConfig.Camera0DeviceIndex)
			{
				comboPreview.assign(std::format("[{}] {}", cameraConfig.Camera0DeviceIndex, m_cameraDevices[cameraConfig.Camera0DeviceIndex]));
			}


			if (ImGui::BeginCombo("Devices", comboPreview.c_str()))
			{
				for (int i = 0; i < m_cameraDevices.size(); i++)
				{
					std::string comboValue = std::format("[{}] {}", i, m_cameraDevices[i]);

					const bool bIsSelected = (cameraConfig.Camera0DeviceIndex == i);
					if (ImGui::Selectable(comboValue.c_str(), bIsSelected))
					{
						cameraConfig.Camera0DeviceIndex = i;
					}

					if (bIsSelected)
					{
						ImGui::SetItemDefaultFocus();
					}
				}
				ImGui::EndCombo();
			}

			IMGUI_BIG_SPACING;

			ImGui::Checkbox("Camera is Attached to Tracked Device", &cameraConfig.UseTrackedDevice);
			TextDescription("Enable if the camera is attached to to a tracked device, such as a HMD or tracker.");

			BeginSoftDisabled(!cameraConfig.UseTrackedDevice);

			ImGui::BeginDisabled(!m_dashboardOverlay->IsRuntimeInitialized());
			if (ImGui::Button("Refresh"))
			{
				if (m_dashboardOverlay->IsRuntimeInitialized())
				{
					m_dashboardOverlay->GetDeviceIdentProperties(m_deviceIdentProps);
				}
			}
			ImGui::EndDisabled();

			ImGui::SameLine();

			std::string camComboPreview = "No device";

			if (m_deviceIdentProps.size() > m_currentIdentDevice)
			{
				camComboPreview.assign(std::format("[{}] {} - {}", m_currentIdentDevice, m_deviceIdentProps[m_currentIdentDevice].DeviceName, m_deviceIdentProps[m_currentIdentDevice].DeviceSerial));
			}


			if (ImGui::BeginCombo("Cameras", camComboPreview.c_str()))
			{
				for (int i = 0; i < m_deviceIdentProps.size(); i++)
				{
					std::string comboValue = std::format("[{}] {} - {}", i, m_deviceIdentProps[i].DeviceName, m_deviceIdentProps[i].DeviceSerial);

					const bool bIsSelected = (m_currentIdentDevice == i);
					if (ImGui::Selectable(comboValue.c_str(), bIsSelected))
					{
						m_currentIdentDevice = i;
						strncpy_s(cameraConfig.TrackedDeviceSerialNumber, m_deviceIdentProps[i].DeviceSerial.data(), MAX_CAMERA_SERIAL_NUMBER_SIZE);
					}

					if (bIsSelected)
					{
						ImGui::SetItemDefaultFocus();
					}
				}
				ImGui::EndCombo();
			}
			ImGui::Text("Device Serial Number set: %s", cameraConfig.TrackedDeviceSerialNumber);

			TextDescription("Select the device the camera is attached to. The device is tracked by its serial number.");

			EndSoftDisabled(!cameraConfig.UseTrackedDevice);

			IMGUI_BIG_SPACING;


			ImGui::Checkbox("Auto Exposure", &cameraConfig.AutoExposureEnable);

			bool prevAutoeExp = cameraConfig.AutoExposureEnable;
			float prefExp = cameraConfig.ExposureValue;

			BeginSoftDisabled(cameraConfig.AutoExposureEnable);
			ImGui::DragFloat("Exposure", &cameraConfig.ExposureValue, 0.1f, 0.0f, 0.0f, "%.1f");
			EndSoftDisabled(cameraConfig.AutoExposureEnable);

			if (prevAutoeExp != cameraConfig.AutoExposureEnable || prefExp != cameraConfig.ExposureValue)
			{
				cameraParamChangesPending = true;
			}

			IMGUI_BIG_SPACING;

			ImGui::DragFloat("Frame Delay Offset (s)", &cameraConfig.FrameDelayOffset, 0.001f, 0.0f, 1.0f, "%.3f");
			TextDescription("The delay from the camera capturing the image to it being received by the application. This may vary between cameras. Adjust until the view stops lagging when moving your head.");

			ImGui::Checkbox("Request Custom Resolution", &cameraConfig.RequestCustomFrameSize);
			TextDescription("Set a resolution to use. The system may select the closest matching available one. If turned off, the system will attempt to select the best available resolution.");

			BeginSoftDisabled(!cameraConfig.RequestCustomFrameSize);
			ImGui::DragInt2("Width x Height###FrameWH", cameraConfig.CustomFrameDimensions, 1.0f, 1, 8192);
			ImGui::DragInt("FPS###FrameFPS", &cameraConfig.CustomFrameRate, 1.0f, 1, 120);

			EndSoftDisabled(!cameraConfig.RequestCustomFrameSize);

			ImGui::Text("Camera Frame Layout");
			if (ImGui::RadioButton("Monocular", cameraConfig.CameraFrameLayout == FrameLayout_Mono))
			{
				cameraConfig.CameraFrameLayout = FrameLayout_Mono;
			}

			if (ImGui::RadioButton("Stereo Vertical", cameraConfig.CameraFrameLayout == FrameLayout_StereoVertical))
			{
				cameraConfig.CameraFrameLayout = FrameLayout_StereoVertical;
			}

			if (ImGui::RadioButton("Stereo Horizontal", cameraConfig.CameraFrameLayout == FrameLayout_StereoHorizontal))
			{
				cameraConfig.CameraFrameLayout = FrameLayout_StereoHorizontal;
			}

			IMGUI_BIG_SPACING;

			ImGui::Text("Lens Distortion Model");
			if (ImGui::RadioButton("Normal Lens (Pinhole Camera)###CamFTanTheta", !cameraConfig.CameraHasFisheyeLens))
			{
				cameraConfig.CameraHasFisheyeLens = false;
			}
			ImGui::SameLine();
			if (ImGui::RadioButton("Fisheye Lens (F-Theta)###CamFTheta", cameraConfig.CameraHasFisheyeLens))
			{
				cameraConfig.CameraHasFisheyeLens = true;
			}

			IMGUI_BIG_SPACING;

			if (TreeNodePersistent("Left Camera###LeftCamCalibration"))
			{
				ImGui::Text("Camera Extrinsics");
				ImGui::DragFloat3("Camera Offset (m)", cameraConfig.Camera0_Translation, 0.001f, 0.0f, 0.0f, "%.3f");
				ImGui::DragFloat3("Camera Rotation (degrees)", cameraConfig.Camera0_Rotation, 0.001f, -180.0f, 180.0f, "%.3f");
				ImGui::Text("Camera Intrinsics");
				ImGui::DragFloat2("Focal Length", cameraConfig.Camera0_IntrinsicsFocal, 0.001f, 0.0f, 0.0f, "%.5f");
				ImGui::DragFloat2("Center", cameraConfig.Camera0_IntrinsicsCenter, 0.001f, 0.0f, 0.0f, "%.5f");
				ImGui::DragInt2("Sensor Pixels", cameraConfig.Camera0_IntrinsicsSensorPixels, 1.0f, 1, 8192);
				ImGui::DragFloat4("Distortion", cameraConfig.Camera0_IntrinsicsDist, 0.001f, 0.0f, 0.0f, "%.5f");
				ImGui::SameLine();
				ImGui::Text(cameraConfig.CameraHasFisheyeLens ? "k1, k2, k3, k4" : "k1, k2, p1, p2");

				IMGUI_BIG_SPACING;
				ImGui::TreePop();
			}

			if (TreeNodePersistent("Right Camera###RightCamCalibration"))
			{
				ImGui::Text("Camera Extrinsics");
				ImGui::DragFloat3("Camera Offset (m)###RightOffset", cameraConfig.Camera1_Translation, 0.001f, 0.0f, 0.0f, "%.3f");
				ImGui::DragFloat3("Camera Rotation (degrees)###RightRotation", cameraConfig.Camera1_Rotation, 0.001f, -180.0f, 180.0f, "%.3f");

				ImGui::Text("Camera Intrinsics");
				ImGui::DragFloat2("Focal Length###RightF", cameraConfig.Camera1_IntrinsicsFocal, 0.001f, 0.0f, 0.0f, "%.5f");
				ImGui::DragFloat2("Center###RightC", cameraConfig.Camera1_IntrinsicsCenter, 0.001f, 0.0f, 0.0f, "%.5f");
				ImGui::DragInt2("Sensor Pixels###RightPx", cameraConfig.Camera1_IntrinsicsSensorPixels, 1.0f, 1, 8192);
				ImGui::DragFloat4("Distortion###RightDist", cameraConfig.Camera1_IntrinsicsDist, 0.001f, 0.0f, 0.0f, "%.5f");
				ImGui::SameLine();
				ImGui::Text(cameraConfig.CameraHasFisheyeLens ? "k1, k2, k3, k4" : "k1, k2, p1, p2");

				IMGUI_BIG_SPACING;
				ImGui::TreePop();
			}

			IMGUI_BIG_SPACING;
		}

		if (CollapsingHeaderPersistent("SteamVR Camera Configuration"))
		{
			ImGui::Checkbox("Use OpenVR Block Queue Interface", &cameraConfig.OpenVR_UseBlockQueue);
			TextDescription("Uses a lower latency interface for retriving camera frames. Disable if there are block queue related errors in the log.");

			IMGUI_BIG_SPACING;

			ImGui::Checkbox("Enable Custom Calibration for SteamVR Camera", &cameraConfig.OpenVRCustomCalibration);

			IMGUI_BIG_SPACING;

			ImGui::BeginDisabled(false && !m_dashboardOverlay->IsRuntimeInitialized());
			if (BigButton("Copy SteamVR Camera Parameters to Custom Calibration"))
			{
				ImGui::OpenPopup("Confirm###ConfirmCopySteamVRCalib");
			}
			
			if(ConfirmModalDialog("Confirm###ConfirmCopySteamVRCalib", "The custom calibration will be overwritten!"))
			{			
				m_dashboardOverlay->GetCameraDebugProperties(m_deviceDebugProps);

				if (m_deviceDebugProps.size() > 0)
				{
					DeviceDebugProperties& props = m_deviceDebugProps[0];

					cameraConfig.OpenVR_CameraHasFisheyeLens = props.CameraProps[0].DistortionFunction != vr::VRDistortionFunctionType_None;

					{
						CameraDebugProperties& camera0Props = props.CameraProps[0];
						vr::HmdMatrix34_t cam0InvView = camera0Props.CameraToHeadTransform;

						cameraConfig.OpenVR_Camera0_Translation[0] = cam0InvView.m[0][3];
						cameraConfig.OpenVR_Camera0_Translation[1] = cam0InvView.m[1][3];
						cameraConfig.OpenVR_Camera0_Translation[2] = cam0InvView.m[2][3];

						EulerAngles angles = HMDMatRotationToEuler(cam0InvView);
						cameraConfig.OpenVR_Camera0_Rotation[0] = (float)angles.X;
						cameraConfig.OpenVR_Camera0_Rotation[1] = (float)angles.Y;
						cameraConfig.OpenVR_Camera0_Rotation[2] = (float)angles.Z;

						// Assuming the regular undistorted frame size matches the distorted for FTheta,
						// and max undistorted matches for FTheta Extended and None (true for Index and Vive).
						if (camera0Props.DistortionFunction == vr::VRDistortionFunctionType_FTheta)
						{
							cameraConfig.OpenVR_Camera0_IntrinsicsFocal[0] =
								camera0Props.UndistortedFocalLength.v[0];
							cameraConfig.OpenVR_Camera0_IntrinsicsFocal[1] =
								camera0Props.UndistortedFocalLength.v[1];
							cameraConfig.OpenVR_Camera0_IntrinsicsCenter[0] =
								camera0Props.UndistortedOpticalCenter.v[0];
							cameraConfig.OpenVR_Camera0_IntrinsicsCenter[1] =
								camera0Props.UndistortedOpticalCenter.v[1];
						}
						else
						{
							cameraConfig.OpenVR_Camera0_IntrinsicsFocal[0] =
								camera0Props.MaximumUndistortedFocalLength.v[0];
							cameraConfig.OpenVR_Camera0_IntrinsicsFocal[1] =
								camera0Props.MaximumUndistortedFocalLength.v[1];
							cameraConfig.OpenVR_Camera0_IntrinsicsCenter[0] =
								camera0Props.MaximumUndistortedOpticalCenter.v[0];
							cameraConfig.OpenVR_Camera0_IntrinsicsCenter[1] =
								camera0Props.MaximumUndistortedOpticalCenter.v[1];
						}

						cameraConfig.OpenVR_Camera0_IntrinsicsSensorPixels[0] = props.DistortedFrameWidth;
						cameraConfig.OpenVR_Camera0_IntrinsicsSensorPixels[1] = props.DistortedFrameHeight;

						if (props.CameraFrameLayout & vr::EVRTrackedCameraFrameLayout_HorizontalLayout)
						{
							cameraConfig.OpenVR_Camera0_IntrinsicsSensorPixels[0] /= 2;
						}
						else if (props.CameraFrameLayout & vr::EVRTrackedCameraFrameLayout_VerticalLayout)
						{
							cameraConfig.OpenVR_Camera0_IntrinsicsSensorPixels[1] /= 2;
						}

						cameraConfig.OpenVR_Camera0_IntrinsicsDist[0] =
							(float)camera0Props.DistortionCoefficients[0];
						cameraConfig.OpenVR_Camera0_IntrinsicsDist[1] =
							(float)camera0Props.DistortionCoefficients[1];
						cameraConfig.OpenVR_Camera0_IntrinsicsDist[2] =
							(float)camera0Props.DistortionCoefficients[2];
						cameraConfig.OpenVR_Camera0_IntrinsicsDist[3] =
							(float)camera0Props.DistortionCoefficients[3];
					}

					if (props.CameraFrameLayout & vr::EVRTrackedCameraFrameLayout_Stereo)
					{
						CameraDebugProperties& camera1Props = props.CameraProps[1];
						vr::HmdMatrix34_t cam1InvView = camera1Props.CameraToHeadTransform;

						cameraConfig.OpenVR_Camera1_Translation[0] = cam1InvView.m[0][3];
						cameraConfig.OpenVR_Camera1_Translation[1] = cam1InvView.m[1][3];
						cameraConfig.OpenVR_Camera1_Translation[2] = cam1InvView.m[2][3];

						EulerAngles angles = HMDMatRotationToEuler(cam1InvView);
						cameraConfig.OpenVR_Camera1_Rotation[0] = (float)angles.X;
						cameraConfig.OpenVR_Camera1_Rotation[1] = (float)angles.Y;
						cameraConfig.OpenVR_Camera1_Rotation[2] = (float)angles.Z;

						// Assuming the regular undistorted frame size matches the distorted for FTheta,
						// and max undistorted matches for FTheta Extended and None (true for Index and Vive).
						if (camera1Props.DistortionFunction == vr::VRDistortionFunctionType_FTheta)
						{
							cameraConfig.OpenVR_Camera1_IntrinsicsFocal[0] =
								camera1Props.UndistortedFocalLength.v[0];
							cameraConfig.OpenVR_Camera1_IntrinsicsFocal[1] =
								camera1Props.UndistortedFocalLength.v[1];
							cameraConfig.OpenVR_Camera1_IntrinsicsCenter[0] =
								camera1Props.UndistortedOpticalCenter.v[0];
							cameraConfig.OpenVR_Camera1_IntrinsicsCenter[1] =
								camera1Props.UndistortedOpticalCenter.v[1];
						}
						else
						{
							cameraConfig.OpenVR_Camera1_IntrinsicsFocal[0] =
								camera1Props.MaximumUndistortedFocalLength.v[0];
							cameraConfig.OpenVR_Camera1_IntrinsicsFocal[1] =
								camera1Props.MaximumUndistortedFocalLength.v[1];
							cameraConfig.OpenVR_Camera1_IntrinsicsCenter[0] =
								camera1Props.MaximumUndistortedOpticalCenter.v[0];
							cameraConfig.OpenVR_Camera1_IntrinsicsCenter[1] =
								camera1Props.MaximumUndistortedOpticalCenter.v[1];
						}

						cameraConfig.OpenVR_Camera1_IntrinsicsSensorPixels[0] = props.DistortedFrameWidth;
						cameraConfig.OpenVR_Camera1_IntrinsicsSensorPixels[1] = props.DistortedFrameHeight;

						if (props.CameraFrameLayout & vr::EVRTrackedCameraFrameLayout_HorizontalLayout)
						{
							cameraConfig.OpenVR_Camera1_IntrinsicsSensorPixels[0] /= 2;
						}
						else if (props.CameraFrameLayout & vr::EVRTrackedCameraFrameLayout_VerticalLayout)
						{
							cameraConfig.OpenVR_Camera1_IntrinsicsSensorPixels[1] /= 2;
						}

						cameraConfig.OpenVR_Camera1_IntrinsicsDist[0] =
							(float)camera1Props.DistortionCoefficients[0];
						cameraConfig.OpenVR_Camera1_IntrinsicsDist[1] =
							(float)camera1Props.DistortionCoefficients[1];
						cameraConfig.OpenVR_Camera1_IntrinsicsDist[2] =
							(float)camera1Props.DistortionCoefficients[2];
						cameraConfig.OpenVR_Camera1_IntrinsicsDist[3] =
							(float)camera1Props.DistortionCoefficients[3];
					}

					g_logger->info("Stock SteamVR camera parameters written to custom calibration");
				}
				else
				{
					g_logger->warn("No SteamVR camera parameters available!");

					ImGui::OpenPopup("Error###ErrorCopySteamVRCalib");
				}
			}

			ErrorModalPopup("Error###ErrorCopySteamVRCalib", "No SteamVR camera parameters available!");		
			ImGui::EndDisabled();

			IMGUI_BIG_SPACING;

			BeginSoftDisabled(!cameraConfig.OpenVRCustomCalibration);

			ImGui::Text("Lens Distortion Model");
			if (ImGui::RadioButton("Normal Lens (Pinhole Camera)###SteamVRCamFTanTheta", !cameraConfig.OpenVR_CameraHasFisheyeLens))
			{
				cameraConfig.OpenVR_CameraHasFisheyeLens = false;
			}
			ImGui::SameLine();
			if (ImGui::RadioButton("Fisheye Lens (F-Theta)###SteamVRCamFTheta", cameraConfig.OpenVR_CameraHasFisheyeLens))
			{
				cameraConfig.OpenVR_CameraHasFisheyeLens = true;
			}

			IMGUI_BIG_SPACING;

			if (TreeNodePersistent("SteamVR Camera 0"))
			{
				ImGui::Text("Camera Extrinsics");
				ImGui::DragFloat3("Camera Offset (m)###OpenVROffset", cameraConfig.OpenVR_Camera0_Translation, 0.001f, 0.0f, 0.0f, "%.3f");
				ImGui::DragFloat3("Camera Rotation (degrees)###OpenVRRot", cameraConfig.OpenVR_Camera0_Rotation, 0.001f, -180.0f, 180.0f, "%.3f");
				ImGui::Text("Camera Intrinsics");
				ImGui::DragFloat2("Focal Length###OpenVRF", cameraConfig.OpenVR_Camera0_IntrinsicsFocal, 0.001f, 0.0f, 0.0f, "%.5f");
				ImGui::DragFloat2("Center###OpenVRC", cameraConfig.OpenVR_Camera0_IntrinsicsCenter, 0.001f, 0.0f, 0.0f, "%.5f");
				ImGui::DragInt2("Sensor Pixels###OpenVRPx", cameraConfig.OpenVR_Camera0_IntrinsicsSensorPixels, 1.0f, 1, 8192);
				ImGui::DragFloat4("Distortion###OpenVRDist", cameraConfig.OpenVR_Camera0_IntrinsicsDist, 0.001f, 0.0f, 0.0f, "%.5f");
				ImGui::SameLine();
				ImGui::Text(cameraConfig.OpenVR_CameraHasFisheyeLens ? "k1, k2, k3, k4" : "k1, k2, p1, p2");

				IMGUI_BIG_SPACING;
				ImGui::TreePop();
			}

			if (TreeNodePersistent("SteamVR Camera 1"))
			{
				ImGui::Text("Camera Extrinsics");
				ImGui::DragFloat3("Camera Offset (m)###OpenVRRightOffset", cameraConfig.OpenVR_Camera1_Translation, 0.001f, 0.0f, 0.0f, "%.3f");
				ImGui::DragFloat3("Camera Rotation (degrees)###OpenVRRightRotation", cameraConfig.OpenVR_Camera1_Rotation, 0.001f, -180.0f, 180.0f, "%.3f");
				ImGui::Text("Camera Intrinsics");
				ImGui::DragFloat2("Focal Length###OpenVRRightF", cameraConfig.OpenVR_Camera1_IntrinsicsFocal, 0.001f, 0.0f, 0.0f, "%.5f");
				ImGui::DragFloat2("Center###OpenVRRightC", cameraConfig.OpenVR_Camera1_IntrinsicsCenter, 0.001f, 0.0f, 0.0f, "%.5f");
				ImGui::DragInt2("Sensor Pixels###OpenVRRightPx", cameraConfig.OpenVR_Camera1_IntrinsicsSensorPixels, 1.0f, 1, 8192);
				ImGui::DragFloat4("Distortion###OpenVRRightDist", cameraConfig.OpenVR_Camera1_IntrinsicsDist, 0.001f, 0.0f, 0.0f, "%.5f");
				ImGui::SameLine();
				ImGui::Text(cameraConfig.OpenVR_CameraHasFisheyeLens ? "k1, k2, k3, k4" : "k1, k2, p1, p2");

				IMGUI_BIG_SPACING;
				ImGui::TreePop();
			}

			EndSoftDisabled(!cameraConfig.OpenVRCustomCalibration);
		}

		IMGUI_BIG_SPACING;

		ImGui::EndChild();

		ImGui::Spacing();

		if (BigButton("Apply Camera Parameters"))
		{
			rendererResetPending = true;
		}

		ImGui::EndChild();
	}



	if (m_activeTab == TabStereo)
	{
		ImGui::BeginChild("Stereo#TabStereo");

		if (CollapsingHeaderPersistent("Status###StereoStatus", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::PushFont(m_fixedFont);

			if (displayValues.RenderAPI == RenderAPI_Vulkan)
			{
				ImGui::TextColored(colorTextRed, "Stereo reconstruction not supported under Vulkan!");
			}
			else if (mainConfig.ProjectionMode == Projection_StereoReconstruction)
			{
				ImGui::TextColored(colorTextGreen, "Stereo reconstruction enabled");
			}
			else
			{
				ImGui::TextColored(colorTextRed, "Stereo reconstruction disabled");
			}

			ImGui::Text("Depth exposure to render latency: %.1fms", displayValues.DepthToRenderLatencyMS);
			ImGui::Text("Depth exposure to photons latency: %.1fms", displayValues.DepthToPhotonsLatencyMS);
			ImGui::Text("Passthrough CPU render duration: %.2fms", displayValues.RenderTimeMS);
			ImGui::Text("Stereo reconstruction CPU duration: %.2fms", displayValues.StereoReconstructionTimeMS);
			ImGui::Text("Stereo reconstruction GPU duration: %.2fms", displayValues.StereoRenderTimeMS);

			ImGui::PopFont();

			IMGUI_BIG_SPACING;
		}

		if (CollapsingHeaderPersistent("Stereo Presets", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::BeginGroup();
			if (ImGui::RadioButton("Very Low", mainConfig.StereoPreset == StereoPreset_VeryLow))
			{
				mainConfig.StereoPreset = StereoPreset_VeryLow;
				rendererResetPending = true;
			}

			if (ImGui::RadioButton("Low", mainConfig.StereoPreset == StereoPreset_Low))
			{
				mainConfig.StereoPreset = StereoPreset_Low;
				rendererResetPending = true;
			}

			if (ImGui::RadioButton("Medium", mainConfig.StereoPreset == StereoPreset_Medium))
			{
				mainConfig.StereoPreset = StereoPreset_Medium;
				rendererResetPending = true;
			}

			if (ImGui::RadioButton("High", mainConfig.StereoPreset == StereoPreset_High))
			{
				mainConfig.StereoPreset = StereoPreset_High;
				rendererResetPending = true;
			}

			if (ImGui::RadioButton("Very High", mainConfig.StereoPreset == StereoPreset_VeryHigh))
			{
				mainConfig.StereoPreset = StereoPreset_VeryHigh;
				rendererResetPending = true;
			}

			if (ImGui::RadioButton("Custom", mainConfig.StereoPreset == StereoPreset_Custom))
			{
				mainConfig.StereoPreset = StereoPreset_Custom;
				rendererResetPending = true;
			}
			ImGui::EndGroup();

			IMGUI_BIG_SPACING;
		}

		BeginSoftDisabled(mainConfig.StereoPreset != StereoPreset_Custom);

		if (CollapsingHeaderPersistent("Main Settings###StereoMainSettings", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
			ScrollableSliderInt("Image Downscale Factor", &stereoCustomConfig.StereoDownscaleFactor, 1, 16, "%d", 1);
			TextDescriptionSpaced("Ratio of the stereo processed image to the camera frame. Larger values will improve performance.");

			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
			ScrollableSliderInt("Disparity Smoothing", &stereoCustomConfig.StereoDisparityFilterWidth, 0, 20, "%d", 1);
			TextDescriptionSpaced("Applies smoothing to areas with low projection confidence.");

			ImGui::Checkbox("Calculate Disparity for Both Cameras", &stereoCustomConfig.StereoDisparityBothEyes);
			TextDescriptionSpaced("Calculates a separate disparity map for each camera, instead of using the left one for both.");

			ImGui::Checkbox("Composite Both Cameras for Each Eye", &stereoCustomConfig.StereoCutoutEnabled);
			TextDescriptionSpaced("Detects areas occluded to the main camera and renders them with the other camera where possible.\nCan also combine cameas to improve resolution.");

			ImGui::Checkbox("Use Projection Temporal Filtering", &stereoCustomConfig.StereoUseDisparityTemporalFiltering);
			TextDescription("Smoothes out and improves quality of the projection depth.");

			ImGui::Checkbox("Use Motion Vectors for Temporal Filtering", &stereoCustomConfig.StereoDisparityTemporalFiltering_UseOFMotionVectors);
			TextDescription("Allows temporal filtering of moving objects. Requires Nvidia GPU with optical flow support.");

			IMGUI_BIG_SPACING;

			ImGui::Text("Filtering");

			ImGui::Checkbox("Weighted Least Squares(CPU)###FiltWLS", &stereoCustomConfig.StereoFilteringWLS_Enable);
			TextDescription("CPU-side high quality filter. Takes up much CPU time but produces generally good results.");

			ImGui::Checkbox("Edge Enhancement(GPU)###FiltEdgeEnhance", &stereoCustomConfig.StereoFilteringEdgeEnhance_Enable);
			TextDescription("Uses the camera frame to refine close edges.");

			ImGui::Checkbox("Hole Filling(GPU)###FiltHoleFilling", &stereoCustomConfig.StereoFillHoles);
			TextDescription("Fills in invalid depth values.");

			ImGui::Checkbox("Joint Bilateral Filter(GPU)###FiltBilateral", &stereoCustomConfig.StereoFilteringBilateral_Enable);
			TextDescription("Additional GPU-side filtering. Can also upscale the depth map.");

			ImGui::Checkbox("Last-Step Bilateral Filter(GPU)###FiltPostBilateral", &stereoCustomConfig.StereoFilteringPostBilateral_Enable);
			TextDescription("Filtering applied after camera and temporal composition. Removes artifacts and smoothes the output.");

			IMGUI_BIG_SPACING;

			ImGui::BeginGroup();
			ImGui::Text("Stereo Matching Mode");
			if (ImGui::RadioButton("SGBM (CPU)", stereoCustomConfig.StereoEstimationMode == StereoEstimation_SGBM))
			{
				stereoCustomConfig.StereoEstimationMode = StereoEstimation_SGBM;
			}
			if (ImGui::RadioButton("Optical Flow (GPU) (Experimental)", stereoCustomConfig.StereoEstimationMode == StereoEstimation_OpticalFlow))
			{
				stereoCustomConfig.StereoEstimationMode = StereoEstimation_OpticalFlow;
			}
			TextDescription("Optical flow requires Nvidia GPU with optical flow support.");
			ImGui::EndGroup();

			IMGUI_BIG_SPACING;
		}


		if (CollapsingHeaderPersistent("Advanced Settings###StereoAdvSettings"))
		{
			if (TreeNodePersistent("Performance###StereoPerformance", ImGuiTreeNodeFlags_DefaultOpen))
			{
				ImGui::Checkbox("Use Multiple Cores", &stereoCustomConfig.StereoUseMulticore);
				TextDescriptionSpaced("Allows the stereo calculations to use multiple CPU cores. This can be turned off for CPU limited applications.");

				ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
				ScrollableSliderInt("Frame Skip Ratio", &stereoCustomConfig.StereoFrameSkip, 0, 14, "%d", 1);
				TextDescription("Skip stereo processing of this many frames for each frame processed. This does not affect the frame rate of viewed camera frames, every frame will still be reprojected on the latest stereo data.");

				IMGUI_BIG_SPACING;
				ImGui::TreePop();
			}

			if (TreeNodePersistent("Projection###StereoAdvSettingsProjection", ImGuiTreeNodeFlags_DefaultOpen))
			{
				ImGui::Spacing();

				ImGui::Checkbox("Use Hexagon Grid Mesh", &stereoCustomConfig.StereoUseHexagonGridMesh);
				TextDescription("Mesh with smoother corners for less artifacting. May introduce warping.");

				ImGui::Checkbox("Draw Background", &stereoCustomConfig.StereoDrawBackground);
				TextDescription("Extra pass to render a cylinder mesh behind the stereo mesh.");

				IMGUI_BIG_SPACING;

				
				BeginSoftDisabled(!stereoCustomConfig.StereoFillHoles);
				ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
				ScrollableSliderInt("Hole Filling Iterations", &stereoCustomConfig.StereoFillHolesIterations, 1, 15, "%d", 1);
				EndSoftDisabled(!stereoCustomConfig.StereoFillHoles);

				/*ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
				ScrollableSliderInt("Depth Map Scale", &stereoCustomConfig.StereoDepthMapScale, 1, 4, "%d", 1);
				TextDescriptionSpaced("Scale of generated depth maps releative to the processed disparity maps.");*/

				ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
				ScrollableSlider("Disparity Smoothing Confidence Cutout", &stereoCustomConfig.StereoDisparityFilterConfidenceCutout, 0.0f, 1.0f, "%.2f", 0.01f);
				TextDescriptionSpaced("Maximum confidence for applying disparity smoothing. Setting this to 1 will always apply smoothing.");

				IMGUI_BIG_SPACING;
				ImGui::TreePop();
			}

			
			if (TreeNodePersistent("Edge Enhancement###StereoAdvSettingsEdgeEnh", ImGuiTreeNodeFlags_DefaultOpen))
			{
				BeginSoftDisabled(!stereoCustomConfig.StereoFilteringEdgeEnhance_Enable);
				ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
				ScrollableSliderInt("Edge Enhancement Search Distance", &stereoCustomConfig.StereoFilteringEdgeEnhance_SearchDistance, 1, 15, "%d", 1);
				ScrollableSlider("Edge Enhancement Disparity Treshold", &stereoCustomConfig.StereoFilteringEdgeEnhance_DisparityTreshold, 0.0f, 1.0f, "%.2f", 0.01f);
				ScrollableSlider("Edge Enhancement Luma Treshold", &stereoCustomConfig.StereoFilteringEdgeEnhance_LumaTreshold, 0.0f, 1.0f, "%.2f", 0.01f);
				ScrollableSlider("Edge Enhancement Chroma Treshold", &stereoCustomConfig.StereoFilteringEdgeEnhance_ChromaTreshold, 0.0f, 1.0f, "%.2f", 0.01f);
				EndSoftDisabled(!stereoCustomConfig.StereoFilteringEdgeEnhance_Enable);
				ImGui::PopItemWidth();

				IMGUI_BIG_SPACING;
				ImGui::TreePop();
			}


			if (TreeNodePersistent("Camera Composition###StereoAdvSettingsComp", ImGuiTreeNodeFlags_DefaultOpen))
			{
				
				BeginSoftDisabled(!stereoCustomConfig.StereoCutoutEnabled);
				ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
				ScrollableSlider("Composition Cutout Factor", &stereoCustomConfig.StereoCutoutFactor, 0.0f, 3.0f, "%.2f", 0.01f);
				ScrollableSlider("Composition Cutout Offset", &stereoCustomConfig.StereoCutoutOffset, 0.0f, 2.0f, "%.2f", 0.01f);
				ScrollableSlider("Composition Cutout Filter Distance", &stereoCustomConfig.StereoCutoutFilterWidth, 0.1f, 2.0f, "%.1f", 0.1f);
				EndSoftDisabled(!stereoCustomConfig.StereoCutoutEnabled);

				ImGui::PopItemWidth();

				IMGUI_BIG_SPACING;
				ImGui::TreePop();
			}


			if (TreeNodePersistent("Depth Fold###StereoAdvSettingsFold", ImGuiTreeNodeFlags_DefaultOpen))
			{
				TextDescription("Adjusts depth mesh vertices to smooth out contours in areas with large depth discontinuities.\nThis helps with depth aliasing.");
				ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
				ScrollableSlider("Depth Fold Strength", &stereoCustomConfig.StereoDepthContourStrength, 0.0f, 5.0f, "%.1f", 0.1f);
				TextDescription("Strength of the effect.");
				ScrollableSlider("Depth Fold Theshold", &stereoCustomConfig.StereoDepthContourThreshold, 0.0f, 2.0f, "%.1f", 0.1f);
				TextDescription("Minimum depth difference treshold for applying contour adjustment.");
				ImGui::PopItemWidth();

				IMGUI_BIG_SPACING;
				ImGui::TreePop();
			}

			if (TreeNodePersistent("Occlusion Pixel Offset###StereoAdvSettingsOcclusionOffset", ImGuiTreeNodeFlags_DefaultOpen))
			{
				TextDescription("Controls for how filling in pixels in occluded areas works.");

				ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
				ScrollableSlider("Sample Offset Factor", &stereoCustomConfig.StereoOcclusionSampleOffsetFactor, 0.0f, 2.0f, "%.1f", 0.1f);
				TextDescription("Factor for camera sampling offset. Values around 1 will smear the border pixels, while larger values will mirror the background.");
				
				ScrollableSliderInt("Sample Offset Border Shift", &stereoCustomConfig.StereoOcclusionSampleOffsetBorderShift, 0, 8, "%d", 1);
				TextDescription("Number of additional pixels to shift the sampling by. Helps against sampling foreground pixels.");

				ImGui::PopItemWidth();

				IMGUI_BIG_SPACING;
				ImGui::TreePop();
			}

			if (TreeNodePersistent("Projection Temporal Filtering", ImGuiTreeNodeFlags_DefaultOpen))
			{
				ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
				BeginSoftDisabled(!stereoCustomConfig.StereoUseDisparityTemporalFiltering);
				ScrollableSlider("Temporal Filtering Strength", &stereoCustomConfig.StereoDisparityTemporalFilteringStrength, 0.0f, 1.0f, "%.2f", 0.01f);
				ScrollableSlider("Temporal Filtering Maximum Blend Distance", &stereoCustomConfig.StereoDisparityTemporalFilteringMaxBlendDistance, 0.0f, 1.0f, "%.3f", 0.001f);
				ScrollableSliderInt("Temporal Filtering Decay Buffer Frames", &stereoCustomConfig.StereoDisparityTemporalFilteringDecayBuffer, 0, 6, "%d", 1);
				EndSoftDisabled(!stereoCustomConfig.StereoUseDisparityTemporalFiltering);
				ImGui::PopItemWidth();

				IMGUI_BIG_SPACING;
				ImGui::TreePop();
			}

			IMGUI_BIG_SPACING;

			if (TreeNodePersistent("Bilateral Filtering", ImGuiTreeNodeFlags_DefaultOpen))
			{
				ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
				BeginSoftDisabled(!stereoCustomConfig.StereoFilteringBilateral_Enable);
				ScrollableSliderInt("Bilateral Output Scale", &stereoCustomConfig.StereoFilteringBilateral_OutputScale, 1, 4, "%d", 1);
				ScrollableSliderInt("Bilateral Distance", &stereoCustomConfig.StereoFilteringBilateral_Distance, 2, 10, "%d", 1);
				ScrollableSlider("Bilateral Disparity Cutoff", &stereoCustomConfig.StereoFilteringBilateral_DispCutoff, 0.0f, 1.0f, "%.2f", 0.01f);
				ScrollableSlider("Bilateral Sigma Space", &stereoCustomConfig.StereoFilteringBilateral_SigmaSpace, 1.0f, 20.0f, "%.2f", 1.0f);
				ScrollableSlider("Bilateral Sigma Luma", &stereoCustomConfig.StereoFilteringBilateral_SigmaLuma, 0.001f, 0.030f, "%.3f", 0.001f);
				ScrollableSlider("Bilateral Sigma Chroma", &stereoCustomConfig.StereoFilteringBilateral_SigmaChroma, 0.001f, 0.030f, "%.3f", 0.001f);
				ScrollableSlider("Bilateral Joint Color Influence", &stereoCustomConfig.StereoFilteringBilateral_JointInfluence, 0.0f, 1.0f, "%.1f", 0.1f);

				EndSoftDisabled(!stereoCustomConfig.StereoFilteringBilateral_Enable);

				IMGUI_BIG_SPACING;

				BeginSoftDisabled(!stereoCustomConfig.StereoFilteringPostBilateral_Enable);
				ScrollableSliderInt("Last-Step Bilateral Distance", &stereoCustomConfig.StereoFilteringPostBilateral_Distance, 1, 5, "%d", 1);
				ScrollableSlider("Last-Step Bilateral Sigma Space", &stereoCustomConfig.StereoFilteringPostBilateral_SigmaSpace, 1.0f, 20.0f, "%.2f", 1.0f);
				ScrollableSlider("Last-Step Bilateral Sigma Depth", &stereoCustomConfig.StereoFilteringPostBilateral_SigmaDepth, 0.01f, 1.0f, "%.2f", 0.01f);

				EndSoftDisabled(!stereoCustomConfig.StereoFilteringPostBilateral_Enable);
				ImGui::PopItemWidth();

				IMGUI_BIG_SPACING;
				ImGui::TreePop();
			}

			IMGUI_BIG_SPACING;

			if (TreeNodePersistent("Stereo Matching", ImGuiTreeNodeFlags_DefaultOpen))
			{
				ImGui::Spacing();

				ImGui::Checkbox("Use Color", &stereoCustomConfig.StereoUseColor);
				TextDescription("Uses full color images for stereo proecssing.");

				ImGui::Checkbox("Use Frame Alpha Channel", &stereoCustomConfig.StereoUseBWInputAlpha);
				TextDescription("Uses existing alpha channel in camera frames instead of desaturating the color channels.\n May not work on all HMDs.");

				ImGui::Checkbox("Rectification Filtering", &stereoCustomConfig.StereoRectificationFiltering);
				TextDescriptionSpaced("Applies linear filtering before stereo processing.");

				IMGUI_BIG_SPACING;

				BeginSoftDisabled(stereoCustomConfig.StereoEstimationMode != StereoEstimation_SGBM);
				ImGui::BeginGroup();
				ImGui::Text("SGBM Algorithm");
				if (ImGui::RadioButton("Single Pass: 3 Samples", stereoCustomConfig.StereoSGBM_Mode == StereoMode_SGBM3Way))
				{
					stereoCustomConfig.StereoSGBM_Mode = StereoMode_SGBM3Way;
				}
				if (ImGui::RadioButton("Single Pass: 5 Samples", stereoCustomConfig.StereoSGBM_Mode == StereoMode_SGBM))
				{
					stereoCustomConfig.StereoSGBM_Mode = StereoMode_SGBM;
				}
				if (ImGui::RadioButton("Full Pass: 4 Samples", stereoCustomConfig.StereoSGBM_Mode == StereoMode_HH4))
				{
					stereoCustomConfig.StereoSGBM_Mode = StereoMode_HH4;
				}
				if (ImGui::RadioButton("Full Pass: 8 Samples", stereoCustomConfig.StereoSGBM_Mode == StereoMode_HH))
				{
					stereoCustomConfig.StereoSGBM_Mode = StereoMode_HH;
				}
				ImGui::EndGroup();

				IMGUI_BIG_SPACING;

				ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
				ScrollableSliderInt("BlockSize", &stereoCustomConfig.StereoBlockSize, 1, 35, "%d", 2);
				if (stereoCustomConfig.StereoBlockSize % 2 == 0) { stereoCustomConfig.StereoBlockSize += 1; }

				//ScrollableSliderInt("MinDisparity", &stereoCustomConfig.StereoMinDisparity, 0, 128, "%d", 1);
				ScrollableSliderInt("MaxDisparity", &stereoCustomConfig.StereoMaxDisparity, 16, 256, "%d", 1);
				if (stereoCustomConfig.StereoMinDisparity % 2 != 0) { stereoCustomConfig.StereoMinDisparity += 1; }
				if (stereoCustomConfig.StereoMinDisparity >= stereoCustomConfig.StereoMaxDisparity) { stereoCustomConfig.StereoMaxDisparity = stereoCustomConfig.StereoMinDisparity + 2; }
				if (stereoCustomConfig.StereoMaxDisparity < 16) { stereoCustomConfig.StereoMaxDisparity = 16; }
				if (stereoCustomConfig.StereoMaxDisparity % 16 != 0) { stereoCustomConfig.StereoMaxDisparity -= stereoCustomConfig.StereoMaxDisparity % 16; }

				ScrollableSliderInt("SGBM P1", &stereoCustomConfig.StereoSGBM_P1, 0, 256, "%d", 8);
				ScrollableSliderInt("SGBM P2", &stereoCustomConfig.StereoSGBM_P2, 0, 256, "%d", 32);
				ScrollableSliderInt("SGBM DispMaxDiff", &stereoCustomConfig.StereoSGBM_DispMaxDiff, 0, 256, "%d", 1);
				ScrollableSliderInt("SGBM PreFilterCap", &stereoCustomConfig.StereoSGBM_PreFilterCap, 0, 128, "%d", 1);
				ScrollableSliderInt("SGBM UniquenessRatio", &stereoCustomConfig.StereoSGBM_UniquenessRatio, 1, 32, "%d", 1);
				ScrollableSliderInt("SGBM SpeckleWindowSize", &stereoCustomConfig.StereoSGBM_SpeckleWindowSize, 0, 300, "%d", 10);
				ScrollableSliderInt("SGBM SpeckleRange", &stereoCustomConfig.StereoSGBM_SpeckleRange, 1, 8, "%d", 1);
				ImGui::PopItemWidth();
				EndSoftDisabled(stereoCustomConfig.StereoEstimationMode != StereoEstimation_SGBM);

				IMGUI_BIG_SPACING;
				ImGui::TreePop();
			}

			if (TreeNodePersistent("WLS Disparity Filtering", ImGuiTreeNodeFlags_DefaultOpen))
			{
				BeginSoftDisabled(!stereoCustomConfig.StereoFilteringWLS_Enable);
				ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
				ScrollableSlider("WLS Lambda", &stereoCustomConfig.StereoFilteringWLS_Lambda, 1.0f, 10000.0f, "%.0f", 100.0f);
				ScrollableSlider("WLS Sigma", &stereoCustomConfig.StereoFilteringWLS_Sigma, 0.5f, 2.0f, "%.1f", 0.1f);
				ScrollableSlider("WLS Confidence Radius", &stereoCustomConfig.StereoFilteringWLS_ConfidenceRadius, 0.1f, 2.0f, "%.1f", 0.1f);
				EndSoftDisabled(!stereoCustomConfig.StereoFilteringWLS_Enable);

				IMGUI_BIG_SPACING;

				ImGui::PopItemWidth();

				ImGui::TreePop();
			}

			IMGUI_BIG_SPACING;
		}

		EndSoftDisabled(mainConfig.StereoPreset != StereoPreset_Custom);

		if (mainConfig.StereoPreset == StereoPreset_Custom)
		{
			m_configManager->GetConfig_Stereo() = stereoCustomConfig;
		}

		IMGUI_BIG_SPACING;

		ImGui::EndChild();
	}




	if (m_activeTab == TabDebug)
	{
		if (!m_debugTabBeenOpened)
		{
			if (m_dashboardOverlay->IsRuntimeInitialized())
			{
				m_dashboardOverlay->GetCameraDebugProperties(m_deviceDebugProps);
				m_dashboardOverlay->GetBlockQueueDebugProperties(m_blockQueueDebugProps);
			}
			m_debugTabBeenOpened = true;
		}

		ImGui::BeginChild("TabDebug");

		if (CollapsingHeaderPersistent("Debug###DebugMain", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::BeginGroup();
			ImGui::Checkbox("Freeze Stereo Projection", &mainConfig.DebugStereoReconstructionFreeze);

			ImGui::BeginGroup();
			ImGui::Text("Debug Source");
			if (ImGui::RadioButton("None###DebugSourceNone", mainConfig.DebugSource == DebugSource_None))
			{
				mainConfig.DebugSource = DebugSource_None;
			}
			if (ImGui::RadioButton("Application Alpha", mainConfig.DebugSource == DebugSource_ApplicationAlpha))
			{
				mainConfig.DebugSource = DebugSource_ApplicationAlpha;
			}
			if (ImGui::RadioButton("Application Depth", mainConfig.DebugSource == DebugSource_ApplicationDepth))
			{
				mainConfig.DebugSource = DebugSource_ApplicationDepth;
			}
			if (ImGui::RadioButton("Output Depth", mainConfig.DebugSource == DebugSource_OutputDepth))
			{
				mainConfig.DebugSource = DebugSource_OutputDepth;
			}
			ImGui::EndGroup();

			ImGui::BeginGroup();
			ImGui::Text("Debug Overlay");
			if (ImGui::RadioButton("None###DebugOverlayNone", mainConfig.DebugOverlay == DebugOverlay_None))
			{
				mainConfig.DebugOverlay = DebugOverlay_None;
			}
			if (ImGui::RadioButton("Stereo Confidence", mainConfig.DebugOverlay == DebugOverlay_ProjectionConfidence))
			{
				mainConfig.DebugOverlay = DebugOverlay_ProjectionConfidence;
			}
			if (ImGui::RadioButton("Camera Selection", mainConfig.DebugOverlay == DebugOverlay_CameraSelction))
			{
				mainConfig.DebugOverlay = DebugOverlay_CameraSelction;
			}
			if (ImGui::RadioButton("Temporal Blending", mainConfig.DebugOverlay == DebugOverlay_TemporalBlending))
			{
				mainConfig.DebugOverlay = DebugOverlay_TemporalBlending;
			}
			if (ImGui::RadioButton("Temporal Clipping", mainConfig.DebugOverlay == DebugOverlay_TemporalClipping))
			{
				mainConfig.DebugOverlay = DebugOverlay_TemporalClipping;
			}
			if (ImGui::RadioButton("Disparity Filtering", mainConfig.DebugOverlay == DebugOverlay_DiscontinuityFiltering))
			{
				mainConfig.DebugOverlay = DebugOverlay_DiscontinuityFiltering;
			}
			if (ImGui::RadioButton("Camera Pixel Offset", mainConfig.DebugOverlay == DebugOverlay_CameraPixelOffset))
			{
				mainConfig.DebugOverlay = DebugOverlay_CameraPixelOffset;
			}
			if (ImGui::RadioButton("Motion Vectors", mainConfig.DebugOverlay == DebugOverlay_MotionVectors))
			{
				mainConfig.DebugOverlay = DebugOverlay_MotionVectors;
			}
			ImGui::EndGroup();

			ImGui::BeginGroup();
			ImGui::Text("Debug Texture");
			if (ImGui::RadioButton("None", mainConfig.DebugTexture == DebugTexture_None))
			{
				mainConfig.DebugTexture = DebugTexture_None;
			}
			if (ImGui::RadioButton("Test Image", mainConfig.DebugTexture == DebugTexture_TestImage))
			{
				mainConfig.DebugTexture = DebugTexture_TestImage;
			}
			if (ImGui::RadioButton("Disparity Map", mainConfig.DebugTexture == DebugTexture_Disparity))
			{
				mainConfig.DebugTexture = DebugTexture_Disparity;
			}
			if (ImGui::RadioButton("Confidence Map", mainConfig.DebugTexture == DebugTexture_Confidence))
			{
				mainConfig.DebugTexture = DebugTexture_Confidence;
			}
			ImGui::EndGroup();

			ImGui::EndGroup();

			ImGui::SameLine();
			ImGui::SeparatorEx(ImGuiSeparatorFlags_Vertical);
			ImGui::SameLine();

			ImGui::BeginGroup();
		
			ImGui::PushFont(m_fixedFont);
			ImGui::Text("Layer Version: %s", VersionString.c_str());
			IMGUI_BIG_SPACING;

			if (!hasClients)
			{
				ImGui::Text("No Application");
			}
			else if (!clientData.ApplicationName.empty())
			{
				ImGui::Text("Application: %s (%s:%u), version %u", clientData.ApplicationName.c_str(), clientData.ApplicationModuleName.c_str(), clientData.Values.ApplicationPID, clientData.Values.ApplicationVersion);
			}
			else
			{
				ImGui::Text("Unknown Application");
			}
			if (!clientData.EngineName.empty())
			{
				ImGui::Text("Engine: %s, version %u", clientData.EngineName.c_str(), clientData.Values.EngineVersion);
			}
			if (clientData.Values.XRVersion > 0)
			{
				ImGui::Text("OpenXR API Version requested: %d.%d.%d", XR_VERSION_MAJOR(clientData.Values.XRVersion), XR_VERSION_MINOR(clientData.Values.XRVersion), XR_VERSION_PATCH(clientData.Values.XRVersion));
			}

			switch (displayValues.AppRenderAPI)
			{
			case RenderAPI_Direct3D11:
				ImGui::Text("Application Render API: DirectX 11");
				break;
			case RenderAPI_Direct3D12:
				ImGui::Text("Application Render API: DirectX 12");
				break;
			case RenderAPI_Vulkan:
				ImGui::Text("Application Render API: Vulkan");
				break;
			case RenderAPI_OpenGL:
				ImGui::Text("Application Render API: OpenGL");
				break;
			default:
				ImGui::Text("Application Render API: None");
			}

			switch (displayValues.RenderAPI)
			{
			case RenderAPI_Direct3D11:
				ImGui::Text("Layer Render API: DirectX 11");
				break;
			case RenderAPI_Vulkan:
				ImGui::Text("Layer Render API: Vulkan (Legacy)");
				break;
			default:
				ImGui::Text("Layer Render API: None");
			}
			IMGUI_BIG_SPACING;

			if (displayValues.LastFrameTimestamp != 0)
			{
				float timeSinceFrame = ((float)(frameStart.QuadPart - displayValues.LastFrameTimestamp)) / perfFrequency.QuadPart;
				if (timeSinceFrame > 1.0f)
				{
					ImGui::Text("Last application frame submitted %.0fs ago", timeSinceFrame);
				}
				else
				{
					ImGui::Text("Last application frame submitted %4.0fms ago", timeSinceFrame * 1000.0f);
				}

				ImGui::Text("Submitted %i composition layers, %s", displayValues.NumCompositionLayers, displayValues.bDepthLayerSubmitted ? "depth submitted" : "depth NOT submitted");
				ImGui::Text("Resolution: %i x %i", displayValues.FrameBufferWidth, displayValues.FrameBufferHeight);
				ImGui::Text("Framebuffer Flags: 0x%x", displayValues.FrameBufferFlags);

				ImGui::Indent();
				if (ImGui::BeginTable("FrameBufferValsTable", 2, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_NoHostExtendX | ImGuiTableFlags_SizingFixedFit))
				{
					ImGui::TableNextColumn();
					ImGui::Text("Chromatic Abberation Correction");
					ImGui::TableNextColumn();
					displayValues.FrameBufferFlags& XR_COMPOSITION_LAYER_CORRECT_CHROMATIC_ABERRATION_BIT ?
						ImGui::TextColored(colorTextOrange, "Forced (1) (Deprecated)") :
						ImGui::TextColored(colorTextGreen, "Runtime Controlled (0)");

					ImGui::TableNextColumn();
					ImGui::Text("Alpha Channel");
					ImGui::TableNextColumn();
					displayValues.FrameBufferFlags& XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT ?
						ImGui::TextColored(colorTextGreen, "Enabled (1)") :
						ImGui::TextColored(colorTextRed, "Disabled (0)");

					ImGui::TableNextColumn();
					ImGui::Text("Alpha Premultiplication");
					ImGui::TableNextColumn();
					displayValues.FrameBufferFlags& XR_COMPOSITION_LAYER_UNPREMULTIPLIED_ALPHA_BIT ?
						ImGui::TextColored(colorTextRed, "Not Premultipled (1)") :
						ImGui::TextColored(colorTextGreen, "Premultipled by Application (0)");

					ImGui::TableNextColumn();
					ImGui::Text("Inverted Alpha");
					ImGui::TableNextColumn();
					displayValues.FrameBufferFlags& XR_COMPOSITION_LAYER_INVERTED_ALPHA_BIT_EXT ?
						(displayValues.bExtInvertedAlphaActive ?
							ImGui::TextColored(colorTextGreen, "Enabled (1)") :
							ImGui::TextColored(colorTextOrange, "Enabled (1) (Without extension!)")) :
						ImGui::TextColored(colorTextRed, "Disabled (0)");
					ImGui::EndTable();
				}
				ImGui::Unindent();

				ImGui::Text("Framebuffer format: %s (%li)", GetImageFormatName(displayValues.AppRenderAPI, displayValues.FrameBufferFormat).c_str(), displayValues.FrameBufferFormat);
				ImGui::Text("Depthbuffer format: %s (%li)", GetImageFormatName(displayValues.AppRenderAPI, displayValues.DepthBufferFormat).c_str(), displayValues.DepthBufferFormat);
				std::isinf(displayValues.NearZ) ? ImGui::Text("Near Z: Infinity") : ImGui::Text("Near Z: %.3f", displayValues.NearZ);
				std::isinf(displayValues.FarZ) ? ImGui::Text("Far Z: Infinity") : ImGui::Text("Far Z: %.3f", displayValues.FarZ);
			}
			else
			{
				ImGui::Text("No application frames submitted");
				IMGUI_BIG_SPACING;
			}

			

			ImGui::Spacing();

			switch (displayValues.CameraState)
			{
			case CameraState_Uninitialized:
				ImGui::Text("Camera state: Uninitialized");
				break;
			case CameraState_Idle:
				ImGui::Text("Camera state: Idle");
				break;
			case CameraState_Waiting:
				ImGui::Text("Camera state: Waiting");
				break;
			case CameraState_Active:
				ImGui::Text("Camera state: Active");
				break;
			case CameraState_Error:
				ImGui::Text("Camera state: Error");
				break;
			default:
				ImGui::Text("Camera state: Invalid state!");
			}

			if (displayValues.LastCameraTimestamp != 0)
			{
				float timeSinceCameraFrame = ((float)(frameStart.QuadPart - displayValues.LastCameraTimestamp)) / perfFrequency.QuadPart;
				if (timeSinceCameraFrame > 1.0f)
				{
					ImGui::Text("Last camera frame submitted %.0fs ago", timeSinceCameraFrame);
				}
				else
				{
					ImGui::Text("Last camera frame submitted %4.0fms ago", timeSinceCameraFrame * 1000.0f);
				}
				ImGui::Text("Camera exposure to render latency: %.1fms", displayValues.FrameToRenderLatencyMS);
				ImGui::Text("Camera exposure to photons latency: %.1fms", displayValues.FrameToPhotonsLatencyMS);
				ImGui::Text("Depth exposure to render latency: %.1fms", displayValues.DepthToRenderLatencyMS);
				ImGui::Text("Depth exposure to photons latency: %.1fms", displayValues.DepthToPhotonsLatencyMS);
				ImGui::Text("Passthrough CPU render duration: %.2fms", displayValues.RenderTimeMS);
				ImGui::Text("Stereo reconstruction CPU duration: %.2fms", displayValues.StereoReconstructionTimeMS);
				ImGui::Text("Stereo reconstruction GPU duration: %.2fms", displayValues.StereoRenderTimeMS);
				ImGui::Text("CPU Camera frame retrieval duration: %.2fms", displayValues.CPUFrameRetrievalTimeMS);
				ImGui::Text("GPU Camera frame retrieval duration: %.2fms", displayValues.GPUFrameRetrievalTimeMS);
			}
			else
			{
				ImGui::Text("No camera frames submitted");
			}

			ImGui::Spacing();
			ImGui::Text("Menu framerate: %.1fHz", io.Framerate);

			/*static int frameIdx = 0;
			if (frameIdx == 0)		{ ImGui::Text("Frame Index: 1       "); }
			else if (frameIdx == 1) { ImGui::Text("Frame Index:  2      "); }
			else if (frameIdx == 2) { ImGui::Text("Frame Index:   3     "); }
			else if (frameIdx == 3) { ImGui::Text("Frame Index:    4    "); }
			else if (frameIdx == 4) { ImGui::Text("Frame Index:     5   "); }
			else if (frameIdx == 5) { ImGui::Text("Frame Index:      6  "); }
			else if (frameIdx == 6) { ImGui::Text("Frame Index:       7 "); }
			else if (frameIdx == 7) { ImGui::Text("Frame Index:        8"); }
			frameIdx = (frameIdx + 1) % 8;*/

			ImGui::PopFont();

			IMGUI_BIG_SPACING;
			if (TreeNodePersistent("GPU Debugging Options"))
			{
				ImGui::PushFont(m_smallFont);
				ImGui::TextColored(colorTextOrange, "WARNING: These options may crash the client application");
				ImGui::PopFont();
				ImGui::Spacing();

				ImGui::Checkbox("Enable RenderDoc Debugging", &mainConfig.EnableRenderDocDebugging);
				BeginSoftDisabled(!mainConfig.EnableRenderDocDebugging);
				ImGui::Checkbox("Start Attachable RenderDoc Instance", &mainConfig.AutostartRenderDocInstance);
				ImGui::Checkbox("Asyncronous Depth Renderer RenderDoc Markers", &mainConfig.InsertAsyncRendererRenderDocMarkers);
				ImGui::Checkbox("Asyncronous Frame Decoder RenderDoc Markers", &mainConfig.InsertFrameDecoderRenderDocMarkers);
				EndSoftDisabled(!mainConfig.EnableRenderDocDebugging);
				ImGui::Checkbox("Enable Asyncronous Renderer Vulkan Validation", &mainConfig.EnableAsyncVulkanValidation);

				ImGui::TreePop();
			}
			IMGUI_BIG_SPACING;

			if (BigButton("Dump Camera Frame to File"))
			{
				frameDumpPending = true;
			}

			ImGui::EndGroup();		
		}

		if (CollapsingHeaderPersistent("Device Properties", 0))
		{

			ImGui::BeginDisabled(!m_dashboardOverlay->IsRuntimeInitialized());
			if (ImGui::Button("Refresh###RefreshDeviceeProps"))
			{
				if (m_dashboardOverlay->IsRuntimeInitialized())
				{
					m_dashboardOverlay->GetCameraDebugProperties(m_deviceDebugProps);
				}
			}
			ImGui::EndDisabled();

			ImGui::SameLine();

			std::string comboPreview = "No device";

			if (m_deviceDebugProps.size() > m_currentDebugDevice)
			{
				comboPreview.assign(std::format("[{}] {}", m_currentDebugDevice, m_deviceDebugProps[m_currentDebugDevice].DeviceName));
			}
			 

			if (ImGui::BeginCombo("Devices", comboPreview.c_str()))
			{
				for (int i = 0; i < m_deviceDebugProps.size(); i++)
				{
					std::string comboValue = std::format("[{}] {}", i, m_deviceDebugProps[i].DeviceName);

					const bool bIsSelected = (m_currentDebugDevice == i);
					if (ImGui::Selectable(comboValue.c_str(), bIsSelected))
					{
						m_currentDebugDevice = i;
					}

					if (bIsSelected)
					{
						ImGui::SetItemDefaultFocus();
					}
				}
				ImGui::EndCombo();
			}

			ImGui::Spacing();
			if (m_deviceDebugProps.size() > m_currentDebugDevice)
			{
				DeviceDebugProperties& props = m_deviceDebugProps[m_currentDebugDevice];

				ImGui::PushFont(m_fixedFont);

				ImGui::Text("Class:");
				ImGui::SameLine();
				switch (props.DeviceClass)
				{
				case vr::TrackedDeviceClass_HMD:
					ImGui::Text("HMD");
					break;
				case vr::TrackedDeviceClass_Controller:
					ImGui::Text("Controller");
					break;
				case vr::TrackedDeviceClass_GenericTracker:
					ImGui::Text("Generic Tracker");
					break;
				case vr::TrackedDeviceClass_TrackingReference:
					ImGui::Text("Tracking Reference");
					break;
				case vr::TrackedDeviceClass_DisplayRedirect:
					ImGui::Text("Display Redirect");
					break;
				default:
					ImGui::Text("Unknown");
				}

				if (props.bHasCamera) { ImGui::Text("Has camera: True"); } else { ImGui::Text("Has camera: False"); }
				ImGui::Text("Number of cameras: %u", props.NumCameras);
				ImGui::Text("Camera firmware: %s, version: %lu", props.CameraFirmwareDescription.c_str(), props.CameraFirmwareVersion);
				ImGui::Text("HMD firmware version: %lu, FPGA version: %lu",props.HMDFirmwareVersion, props.FPGAFirmwareVersion);

				if (props.bAllowCameraToggle) { ImGui::Text("Camera toggle allowed: True"); }
				else { ImGui::Text("Camera toggle allowed: False"); }
				if (props.bAllowLightSourceFrequency) { ImGui::Text("Camera supports changing light source frequency: True"); }
				else { ImGui::Text("Camera supports changing light source frequency: False"); }
				if (props.bHMDSupportsRoomViewDirect) { ImGui::Text("HMD supports Room View Direct: True"); }
				else { ImGui::Text("HMD supports Room View Direct: False"); }
				if (props.bSupportsRoomViewDepthProjection) { ImGui::Text("Camera supports Room View depth projection: True"); }
				else { ImGui::Text("Camera supports Room View depth projection: False"); }

				ImGui::Text("Camera compatibility mode: %u", props.CameraCompatibilityMode);
				if (props.bCameraSupportsCompatibilityModes) { ImGui::Text("Camera supports compatibility modes: True"); }
				else { ImGui::Text("Camera supports compatibility modes: False"); }
				ImGui::Text("Camera exposure time: %f", props.CameraExposureTime);
				ImGui::Text("Camera global gain: %f", props.CameraGlobalGain);

				ImGui::Text("Camera frame layout:");
				if (props.CameraFrameLayout & vr::EVRTrackedCameraFrameLayout_Mono)
				{
					ImGui::SameLine();
					ImGui::Text("Mono");
				}
				if (props.CameraFrameLayout & vr::EVRTrackedCameraFrameLayout_Stereo)
				{
					ImGui::SameLine();
					ImGui::Text("Stereo");
				}
				if (props.CameraFrameLayout & vr::EVRTrackedCameraFrameLayout_HorizontalLayout)
				{
					ImGui::SameLine();
					ImGui::Text("Horizontal");
				}
				if (props.CameraFrameLayout & vr::EVRTrackedCameraFrameLayout_VerticalLayout)
				{
					ImGui::SameLine();
					ImGui::Text("Vertical");
				}
				if (props.CameraFrameLayout & ~0x33)
				{
					ImGui::SameLine();
					ImGui::Text("Unknown flags!");
				}

				ImGui::Text("Camera stream format:");
				ImGui::SameLine();
				PrintStreamFormat(props.CameraStreamFormat);

				ImGui::Text("Camera to head transform:");
				for (int y = 0; y < 3; y++)
				{
					ImGui::Text("[");
					ImGui::SameLine();
					for (int x = 0; x < 4; x++)
					{
						ImGui::Text("%f", props.CameraToHeadTransform.m[y][x]);
						ImGui::SameLine();
					}
					ImGui::Text("]");
				}

				ImGui::Text("Distorted camera frame size: %d x %d", props.DistortedFrameWidth, props.DistortedFrameHeight);
				ImGui::Text("Undistorted camera frame size: %d x %d", props.UndistortedFrameWidth, props.UndistortedFrameHeight);
				ImGui::Text("Max undistorted camera frame size: %d x %d", props.MaximumUndistortedFrameWidth, props.MaximumUndistortedFrameHeight);

				IMGUI_BIG_SPACING;

				for (uint32_t i = 0; i < props.NumCameras; i++)
				{
					ImGui::BeginGroup();

					ImGui::Text("Camera %u:", i);

					ImGui::Text("Undistorted intrinsics:\nf = [ %.2f %.2f ] c = [ %.2f %.2f ]", props.CameraProps[i].UndistortedFocalLength.v[0], props.CameraProps[i].UndistortedFocalLength.v[1], props.CameraProps[i].UndistortedOpticalCenter.v[0], props.CameraProps[i].UndistortedOpticalCenter.v[1]);

					ImGui::Text("Max undistorted intrinsics:\nf = [ %.2f %.2f ] c = [ %.2f %.2f ]", props.CameraProps[i].MaximumUndistortedFocalLength.v[0], props.CameraProps[i].MaximumUndistortedFocalLength.v[1], props.CameraProps[i].MaximumUndistortedOpticalCenter.v[0], props.CameraProps[i].MaximumUndistortedOpticalCenter.v[1]);

					ImGui::Spacing();

					ImGui::Text("Camera to head transform:");
					for (int y = 0; y < 3; y++)
					{
						ImGui::Text("[");
						ImGui::SameLine();
						for (int x = 0; x < 4; x++)
						{
							ImGui::Text("%f", props.CameraProps[i].CameraToHeadTransform.m[y][x]);
							ImGui::SameLine();
						}
						ImGui::Text("]");
					}
					EulerAngles angles = HMDMatRotationToEuler(props.CameraProps[i].CameraToHeadTransform);
					ImGui::Text("Rotation(deg): %.2f %.2f %.2f", angles.X, angles.Y, angles.Z);
					
					ImGui::Spacing();

					ImGui::Text("Undistorted projection:");
					for (int y = 0; y < 4; y++)
					{
						ImGui::Text("[");
						ImGui::SameLine();
						for (int x = 0; x < 4; x++)
						{
							ImGui::Text("%f", props.CameraProps[i].UndistortedProjecton.m[y][x]);
							ImGui::SameLine();
						}
						ImGui::Text("]");
					}

					ImGui::Text("Max undistorted projection:");
					for (int y = 0; y < 4; y++)
					{
						ImGui::Text("[");
						ImGui::SameLine();
						for (int x = 0; x < 4; x++)
						{
							ImGui::Text("%f", props.CameraProps[i].MaximumUndistortedProjecton.m[y][x]);
							ImGui::SameLine();
						}
						ImGui::Text("]");
					}

					ImGui::Spacing();

					ImGui::Text("White balance:\n[ %f %f %f %f ]", props.CameraProps[i].WhiteBalance.v[0], props.CameraProps[i].WhiteBalance.v[1], props.CameraProps[i].WhiteBalance.v[2], props.CameraProps[i].WhiteBalance.v[3]);

					ImGui::Spacing();

					ImGui::Text("Distortion function:");
					ImGui::SameLine();
					switch (props.CameraProps[i].DistortionFunction)
					{
					case vr::VRDistortionFunctionType_None:
						ImGui::Text("None");
						break;
					case vr::VRDistortionFunctionType_FTheta:
						ImGui::Text("F-theta");
						break;
					case vr::VRDistortionFunctionType_Extended_FTheta:
						ImGui::Text("Extended F-theta");
						break;
					default:
						ImGui::Text("Unknown");
					}

					ImGui::Text("Distortion coefficients:\n[ %f %f %f %f ]\n[ %f %f %f %f ]", props.CameraProps[i].DistortionCoefficients[0], props.CameraProps[i].DistortionCoefficients[1], props.CameraProps[i].DistortionCoefficients[2], props.CameraProps[i].DistortionCoefficients[3], props.CameraProps[i].DistortionCoefficients[4], props.CameraProps[i].DistortionCoefficients[5], props.CameraProps[i].DistortionCoefficients[6], props.CameraProps[i].DistortionCoefficients[7]);


					ImGui::EndGroup();

					if (i % 2 == 0 && i < props.NumCameras - 1)
					{
						ImGui::SameLine();
					}
				}

				ImGui::PopFont();
			}
			IMGUI_BIG_SPACING;
		}

		if (CollapsingHeaderPersistent("Block Queue Properties", 0))
		{

			ImGui::BeginDisabled(!m_dashboardOverlay->IsRuntimeInitialized());
			if (ImGui::Button("Refresh###RefreshBlockQueueProps"))
			{
				if (m_dashboardOverlay->IsRuntimeInitialized())
				{
					m_dashboardOverlay->GetBlockQueueDebugProperties(m_blockQueueDebugProps);
				}
			}
			ImGui::EndDisabled();
			ImGui::Spacing();

			ImGui::PushFont(m_fixedFont);

			if (m_blockQueueDebugProps.bInterfaceFound) { ImGui::Text("Interface found: True"); }
			else { ImGui::Text("Interface found: False"); }

			if (m_blockQueueDebugProps.bBlockQueueFound) { ImGui::Text("Block queue found: True"); }
			else { ImGui::Text("Block queue found: False"); }

			ImGui::Text("Frame format:");
			ImGui::SameLine();
			PrintStreamFormat(m_blockQueueDebugProps.Format);

			ImGui::Text("Frame size: %d x %d", m_blockQueueDebugProps.Width, m_blockQueueDebugProps.Height);

			IMGUI_BIG_SPACING;

			if (m_blockQueueDebugProps.bFrameAvailable) { ImGui::Text("Frame available: True"); }
			else { ImGui::Text("Frame available: False"); }

			ImGui::Text("Frame memory size: %d bytes", m_blockQueueDebugProps.FrameSize);
			ImGui::Text("Frame sequence: %u", m_blockQueueDebugProps.FrameSequence);
			ImGui::Text("Frame time montonic: %f seconds", m_blockQueueDebugProps.FrameTimeMonotonic);
			ImGui::Text("Server time ticks: %u", m_blockQueueDebugProps.ServerTimeTicks);
			ImGui::Text("Delivery rate: %f seconds", m_blockQueueDebugProps.DeliveryRate);
			ImGui::Text("Elapsed time: %f seconds", m_blockQueueDebugProps.ElapsedTime);

			ImGui::PopFont();

			IMGUI_BIG_SPACING;
		}

		if (CollapsingHeaderPersistent("Log###LogView", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::PushFont(m_fixedFont);
			ImGui::PushTextWrapPos(ImGui::GetContentRegionAvail().x);

			g_logDisplayBuffer->draw_log("clients");

			ImGui::PopTextWrapPos();
			ImGui::PopFont();
		}

		IMGUI_BIG_SPACING;

		ImGui::EndChild();
	}

	ImGui::End();

	bool bInteractionEnded = !ImGui::IsAnyItemActive() && m_bElementActiveLastFrame;
	m_bElementActiveLastFrame = ImGui::IsAnyItemActive();	

	if (bInteractionEnded || bImmediateUpdate) 
	{ 
		m_bSettingsUpdatedThisSession = true; 

		m_configManager->ConfigUpdated();

		MenuIPCMessage message = {};

		switch (lastActiveTab)
		{
		case TabMain:
		{
			message.Header.Type = MessageType_SendConfig_Main;
			message.Header.PayloadSize = sizeof(Config_Main);
			memcpy(message.Payload, &mainConfig, sizeof(Config_Main));
			m_IPCServer->BroadcastMessage(message);

			message.Header.Type = MessageType_SendConfig_Core;
			message.Header.PayloadSize = sizeof(Config_Core);
			memcpy(message.Payload, &coreConfig, sizeof(Config_Core));
			m_IPCServer->BroadcastMessage(message);

			message.Header.Type = MessageType_SendConfig_Depth;
			message.Header.PayloadSize = sizeof(Config_Depth);
			memcpy(message.Payload, &depthConfig, sizeof(Config_Depth));
			m_IPCServer->BroadcastMessage(message);

			break;
		}
		case TabComposition:
		{
			message.Header.Type = MessageType_SendConfig_Core;
			message.Header.PayloadSize = sizeof(Config_Core);
			memcpy(message.Payload, &coreConfig, sizeof(Config_Core));
			m_IPCServer->BroadcastMessage(message);

			message.Header.Type = MessageType_SendConfig_Extensions;
			message.Header.PayloadSize = sizeof(Config_Extensions);
			memcpy(message.Payload, &extConfig, sizeof(Config_Extensions));
			m_IPCServer->BroadcastMessage(message);

			message.Header.Type = MessageType_SendConfig_Depth;
			message.Header.PayloadSize = sizeof(Config_Depth);
			memcpy(message.Payload, &depthConfig, sizeof(Config_Depth));
			m_IPCServer->BroadcastMessage(message);

			break;
		}
		case TabImage:
		{
			message.Header.Type = MessageType_SendConfig_Main;
			message.Header.PayloadSize = sizeof(Config_Main);
			memcpy(message.Payload, &mainConfig, sizeof(Config_Main));
			m_IPCServer->BroadcastMessage(message);

			break;
		}
		case TabCamera:
		{
			message.Header.Type = MessageType_SendConfig_Main;
			message.Header.PayloadSize = sizeof(Config_Main);
			memcpy(message.Payload, &mainConfig, sizeof(Config_Main));
			m_IPCServer->BroadcastMessage(message);

			message.Header.Type = MessageType_SendConfig_Camera;
			message.Header.PayloadSize = sizeof(Config_Camera);
			memcpy(message.Payload, &cameraConfig, sizeof(Config_Camera));
			m_IPCServer->BroadcastMessage(message);

			break;
		}
		case TabStereo:
		{
			message.Header.Type = MessageType_SendConfig_Main;
			message.Header.PayloadSize = sizeof(Config_Main);
			memcpy(message.Payload, &mainConfig, sizeof(Config_Main));
			m_IPCServer->BroadcastMessage(message);

			message.Header.Type = MessageType_SendConfig_Stereo;
			message.Header.PayloadSize = sizeof(Config_Stereo);
			memcpy(message.Payload, &stereoCustomConfig, sizeof(Config_Stereo));
			m_IPCServer->BroadcastMessage(message);

			break;
		}
		case TabDebug:
		{
			m_bDebugSettingsUpdatedThisSession = true;

			message.Header.Type = MessageType_SendConfig_Main;
			message.Header.PayloadSize = sizeof(Config_Main);
			memcpy(message.Payload, &mainConfig, sizeof(Config_Main));
			m_IPCServer->BroadcastMessage(message);

			break;
		}
		default:
			break;
		}
		
	}

	if (rendererResetPending)
	{
		MenuIPCMessage message = {};
		message.Header.Type = MessageType_SendCommand_ApplyRendererReset;
		message.Header.PayloadSize = 0;
		m_IPCServer->BroadcastMessage(message);
	}

	if (cameraParamChangesPending)
	{
		MenuIPCMessage message = {};
		message.Header.Type = MessageType_SendCommand_ApplyCameraParamChanges;
		message.Header.PayloadSize = 0;
		m_IPCServer->BroadcastMessage(message);
	}

	if (frameDumpPending)
	{
		MenuIPCMessage message = {};
		message.Header.Type = MessageType_SendCommand_DumpFrameTexture;
		message.Header.PayloadSize = 0;
		m_IPCServer->BroadcastMessage(message);
	}

	ImGui::PopFont();
}



extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

LRESULT SettingsMenu::HandleWin32Events(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	if (m_window->IsVisible() && !m_dashboardOverlay->HasFocus())
	{
		if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
		{
			return true;
		}
	}

	switch (msg)
	{
	case WM_SIZE:
		
		uint32_t resizeWidth = (UINT)LOWORD(lParam);
		uint32_t resizeHeight = (UINT)HIWORD(lParam);
		if (resizeWidth > 0 && resizeHeight > 0)
		{
			m_menuWidth = resizeWidth;
			m_menuHeight = resizeHeight;
			m_renderer.ResizeWindow(resizeWidth, resizeHeight);
		}
		return 0;


	}
	return 0;
}

void SettingsMenu::MenuIPCClientConnected(int clientIndex)
{
	bool bUpdateConfig = m_configManager->IsUpdatePending();

	{
		std::lock_guard<std::mutex> lock(m_menuWriteMutex);

		if (m_clientData.size() != clientIndex)
		{
			g_logger->error("Client count desynced: {} != {}", clientIndex, m_clientData.size());
		}

		while (m_clientData.size() <= clientIndex)
		{
			m_clientData.push_back(std::make_unique<ClientData>());
		}

		if (m_activeClient < 0) { m_activeClient = clientIndex; }
	}
	m_window->OnClientConnected();

	if (!m_dashboardOverlay->IsRuntimeInitialized())
	{
		m_dashboardOverlay->InitRuntime();
	}

	if (bUpdateConfig)
	{
		m_configManager->DispatchUpdate();

		MenuIPCMessage message = {};
		message.Header.Type = MessageType_InformReloadConfigFile;
		message.Header.PayloadSize = 0;
		m_IPCServer->WriteMessage(message, clientIndex);
	}

	if (m_bSettingsUpdatedThisSession || m_bDebugSettingsUpdatedThisSession)
	{
		m_bClientTransientUpdatePending = true;
		m_clientData[clientIndex]->bTransientUpdatePending = true;
	}
}


void SettingsMenu::DispatchTransientClientUpdate()
{
	for (int i = 0; i < m_clientData.size(); i++)
	{
		if (!m_clientData[i]->bTransientUpdatePending)
		{
			continue;
		}
		m_clientData[i]->bTransientUpdatePending = false;

		MenuIPCMessage message = {};
		message.Header.Type = MessageType_SendConfig_Main;
		message.Header.PayloadSize = sizeof(Config_Main);
		memcpy(message.Payload, &m_configManager->GetConfig_Main(), sizeof(Config_Main));
		m_IPCServer->WriteMessage(message, i);
	}
}



void SettingsMenu::MenuIPCClientDisconnected(int clientIndex)
{
	m_configManager->DispatchUpdate();

	std::lock_guard<std::mutex> lock(m_menuWriteMutex);
	if (clientIndex < m_clientData.size())
	{
		m_clientData.erase(m_clientData.begin() + clientIndex);
	}
	else
	{
		g_logger->error("Client count desynced: {} >= {}", clientIndex, m_clientData.size());
	}

	if (m_IPCServer->GetNumClients() == 0)
	{
		m_window->OnAllClientsDisconnected(m_configManager->GetConfig_Main().ShutdownMenuOnAppExit);
	}
}

void SettingsMenu::MenuIPCMessageReceived(MenuIPCMessage& message, int clientIndex)
{
	if (clientIndex >= m_clientData.size())
	{
		g_logger->error("IPC message from invalid client index: {} >= {}", clientIndex, m_clientData.size());
		return;
	}

	switch (message.Header.Type)
	{
	case MessageType_Log:

		if (message.Header.PayloadSize > 3)
		{
			// Strip trailing line break.
			message.Payload[message.Header.PayloadSize - 1] = '\0';

			m_clientLogger->log(static_cast<spdlog::level::level_enum>(message.Payload[0]), "[{}:{}] {}", clientIndex, m_clientData[clientIndex]->ApplicationModuleName, reinterpret_cast<const char *>(message.Payload + 1));
		}
		else
		{
			g_logger->error("Empty log mesasge from IPC: {}", (int)message.Header.PayloadSize);
		}
		break;


	case MessageType_SetClientDataValues:

		if (message.Header.PayloadSize == sizeof(ClientDataValues))
		{
			std::lock_guard<std::mutex> lock(m_menuWriteMutex);

			m_clientData[clientIndex]->Values = *reinterpret_cast<ClientDataValues*>(message.Payload);
		}
		else
		{
			g_logger->error("Invalid size ClientDataValues from IPC: {}", (int)message.Header.PayloadSize);
		}

		break;

	case MessageType_SetAppName:

		if (message.Header.PayloadSize < IPC_PAYLOAD_SIZE && message.Payload[message.Header.PayloadSize - 1] == '\0')
		{
			std::lock_guard<std::mutex> lock(m_menuWriteMutex);

			m_clientData[clientIndex]->ApplicationName = std::string(reinterpret_cast<const char*>(message.Payload));
		}
		else
		{
			g_logger->error("Invalid application name string from IPC!");
		}

		break;

	case MessageType_SetAppModuleName:

		if (message.Header.PayloadSize < IPC_PAYLOAD_SIZE && message.Payload[message.Header.PayloadSize - 1] == '\0')
		{
			std::lock_guard<std::mutex> lock(m_menuWriteMutex);

			m_clientData[clientIndex]->ApplicationModuleName = std::string(reinterpret_cast<const char*>(message.Payload));
		}
		else
		{
			g_logger->error("Invalid application module name string from IPC!");
		}

		break;

	case MessageType_SetAppEngineName:

		if (message.Header.PayloadSize < IPC_PAYLOAD_SIZE && message.Payload[message.Header.PayloadSize - 1] == '\0')
		{
			std::lock_guard<std::mutex> lock(m_menuWriteMutex);

			m_clientData[clientIndex]->EngineName = std::string(reinterpret_cast<const char*>(message.Payload));
		}
		else
		{
			g_logger->error("Invalid engine name string from IPC!");
		}

		break;

	default:

		g_logger->error("Unhandled IPC message type {}", (int)message.Header.Type);

	}
}


