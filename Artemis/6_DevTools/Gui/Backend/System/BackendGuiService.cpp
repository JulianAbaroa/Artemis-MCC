module;

#include <windows.h>
#include <d3d11.h>
#include "External/imgui/imgui.h"
#include <backends/imgui_impl_win32.h>
#include <backends/imgui_impl_dx11.h>

module DevTools.Gui.Backend.System;
import :Backend;

import DevTools.Gui.Style.Type;
import std;

extern "C++"
{
    extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(
        HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
}

namespace
{
    using DevTools::Gui::Style::Type::k_MinimumAlpha;
    using DevTools::Gui::Style::Type::k_MinimumScale;
    using DevTools::Gui::Style::Type::k_MaximumScale;

    // Resets the style to the Artemis look. The scale is applied separately.
    auto ApplyDefaultStyle() -> void
    {
        ImGuiStyle& style = ImGui::GetStyle();
        style = ImGuiStyle();

        style.WindowRounding = 5.0f;
        style.FrameRounding = 3.0f;
        style.FramePadding = ImVec2(8, 6);
        style.WindowPadding = ImVec2(12, 12);
        style.ItemSpacing = ImVec2(10, 8);
        style.ScrollbarSize = 15.0f;

        ImVec4* colors = style.Colors;
        colors[ImGuiCol_WindowBg] = ImVec4(0.06f, 0.06f, 0.06f, 0.94f);
        colors[ImGuiCol_Header] = ImVec4(0.2f, 0.2f, 0.2f, 1.0f);
        colors[ImGuiCol_HeaderHovered] = ImVec4(0.3f, 0.3f, 0.3f, 1.0f);
        colors[ImGuiCol_Button] = ImVec4(0.15f, 0.15f, 0.15f, 1.0f);
        colors[ImGuiCol_ButtonHovered] = ImVec4(0.25f, 0.25f, 0.25f, 1.0f);
        colors[ImGuiCol_Tab] = ImVec4(0.1f, 0.1f, 0.1f, 1.0f);
        colors[ImGuiCol_TabActive] = ImVec4(0.2f, 0.4f, 0.6f, 1.0f);
    }

    // Loads Segoe UI sized by the game width, and its bold one after it (k_BoldFontIndex). Falls back to Arial, then to the ImGui default font.
    auto LoadFont(std::uint32_t width) -> void
    {
        float fontSize{ 22.0f };
        if (width >= 3840) fontSize = 38.0f;
        else if (width >= 2560) fontSize = 30.0f;

        ImGuiIO& io = ImGui::GetIO();
        ImFont* font = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", fontSize);
        if (font == nullptr) font = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\arial.ttf", fontSize);
        if (font == nullptr) io.Fonts->AddFontDefault();

        if (io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeuib.ttf", fontSize) == nullptr) io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\arialbd.ttf", fontSize);
    }

    auto IsMouseMessage(std::uint32_t message) -> bool
    {
        return message >= WM_MOUSEFIRST && message <= WM_MOUSELAST;
    }

    auto IsKeyboardMessage(std::uint32_t message) -> bool
    {
        return message >= WM_KEYFIRST && message <= WM_KEYLAST;
    }
}

namespace DevTools::Gui::Backend::System
{
    auto BackendGuiService::Initialize(const FrameContext& frame) -> void
    {
        if (frame.Device == nullptr || frame.Context == nullptr
            || frame.Window == nullptr)
        {
            m_Log.Message("[BackendGuiService] ERROR:"
                " Failed to initialize the backend, the frame context is incomplete.");
            return;
        }

        if (m_IsInitialized.load()) this->Shutdown();

        ImGui::CreateContext();

        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;

        LoadFont(frame.Width);
        ApplyDefaultStyle();
        m_AppliedScale = 0.0f;

        if (!ImGui_ImplWin32_Init(frame.Window))
        {
            m_Log.Message("[BackendGuiService] ERROR: Failed to initialize the Win32 backend.");
            ImGui::DestroyContext();
            return;
        }

        if (!ImGui_ImplDX11_Init(frame.Device, frame.Context))
        {
            m_Log.Message("[BackendGuiService] ERROR: Failed to initialize the DX11 backend.");
            ImGui_ImplWin32_Shutdown();
            ImGui::DestroyContext();
            return;
        }

        m_IsInitialized.store(true);
        m_Log.Message("[BackendGuiService] INFO: Backend initialized ({}x{}).",
            frame.Width, frame.Height);
    }

    auto BackendGuiService::OnResize(const FrameContext& frame) -> void
    {
        if (!m_IsInitialized.load())
        {
            this->Initialize(frame);
            return;
        }

        ImGui_ImplDX11_InvalidateDeviceObjects();
        ImGui_ImplDX11_CreateDeviceObjects();

        m_Log.Message("[BackendGuiService] INFO: Refreshed the device objects ({}x{}).",
            frame.Width, frame.Height);
    }

    auto BackendGuiService::Shutdown() -> void
    {
        if (!m_IsInitialized.exchange(false)) return;

        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();

        m_Log.Message("[BackendGuiService] INFO: Backend shut down.");
    }

    auto BackendGuiService::NewFrame() -> void
    {
        if (!this->IsReady()) return;

        this->ApplyPreferences();
        this->ApplyInputMode(m_SettingsStore.IsMenuVisible());

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
    }

    auto BackendGuiService::Render() -> void
    {
        if (!this->IsReady()) return;

        ImGui::Render();

        auto* context = m_RenderStore.GetContext();
        auto* renderTarget = m_RenderStore.GetRenderTarget();
        if (context == nullptr || renderTarget == nullptr) return;

        ID3D11RenderTargetView* previousTarget{};
        ID3D11DepthStencilView* previousDepth{};
        context->OMGetRenderTargets(1, &previousTarget, &previousDepth);

        context->OMSetRenderTargets(1, &renderTarget, nullptr);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        context->OMSetRenderTargets(1, &previousTarget, previousDepth);

        if (previousTarget) previousTarget->Release();
        if (previousDepth) previousDepth->Release();
    }

    auto BackendGuiService::ForwardMessage(WindowMessage& message) -> bool
    {
        if (!m_IsInitialized.load() || ImGui::GetCurrentContext() == nullptr) return false;

        const LRESULT result = ImGui_ImplWin32_WndProcHandler(
            static_cast<HWND>(message.Window), message.Message,
            static_cast<WPARAM>(message.WParam), static_cast<LPARAM>(message.LParam));

        message.Result = static_cast<std::intptr_t>(result);

        return result != 0;
    }

    auto BackendGuiService::WantsCapture(std::uint32_t message) const -> bool
    {
        if (!m_IsInitialized.load() || ImGui::GetCurrentContext() == nullptr) return false;

        const ImGuiIO& io = ImGui::GetIO();

        if (IsMouseMessage(message)) return io.WantCaptureMouse;
        if (IsKeyboardMessage(message)) return io.WantCaptureKeyboard || io.WantTextInput;

        return false;
    }

    auto BackendGuiService::IsInitialized() const -> bool
    {
        return m_IsInitialized.load();
    }

    auto BackendGuiService::IsReady() const -> bool
    {
        return m_IsInitialized.load() && m_RenderStore.IsReady();
    }

    auto BackendGuiService::ApplyPreferences() -> void
    {
        const float scale = std::clamp(m_SettingsStore.GetUIScale(),
            k_MinimumScale, k_MaximumScale);

        if (scale != m_AppliedScale)
        {
            ApplyDefaultStyle();
            ImGui::GetStyle().ScaleAllSizes(scale);

#if IMGUI_VERSION_NUM >= 19200
            ImGui::GetStyle().FontScaleMain = scale;
#else
            ImGui::GetIO().FontGlobalScale = scale;
#endif

            m_AppliedScale = scale;
        }

        ImGui::GetStyle().Alpha = (std::max)(m_SettingsStore.GetMenuAlpha(), k_MinimumAlpha);
    }

    auto BackendGuiService::ApplyInputMode(bool isMenuVisible) -> void
    {
        ImGuiIO& io = ImGui::GetIO();

        io.MouseDrawCursor = isMenuVisible;

        if (isMenuVisible)
        {
            io.ConfigFlags &= ~ImGuiConfigFlags_NoMouse;
            io.ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
        }
        else
        {
            io.ConfigFlags |= ImGuiConfigFlags_NoMouse;
            io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
        }
    }
}