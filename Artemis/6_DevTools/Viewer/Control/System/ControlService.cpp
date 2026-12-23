module;

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

module DevTools.Viewer.Control.System;

import Engine.Render.Window.Type;
import DevTools.Viewer.Camera.Type;
import DevTools.Viewer.Options.Type;
import DevTools.Viewer.Roster.Type;
import DevTools.Viewer.Roster.System;
import std;

namespace
{
    using DevTools::Viewer::Camera::Type::Mode;
    using DevTools::Viewer::Roster::System::DecideArrowTarget;
    using DevTools::Viewer::Roster::Type::ArrowTarget;
    using Engine::Render::Window::Type::IsKeyRepeat;
}

namespace DevTools::Viewer::Control::System
{
    auto ControlService::HandleMessage(WindowMessage& message) -> bool
    {
        const bool isKeyDown = message.Message == WM_KEYDOWN || message.Message == WM_SYSKEYDOWN;

        if (isKeyDown && this->HandleHotkey(message)) return true;

        if (m_SettingsStore.IsMenuVisible() || !m_CameraStore.IsActive()) return false;

        // In Game mode the game keeps every key. In Free mode too: the own camera of the engine flies with the input of the game (DA0399).
        if (m_CameraStore.GetMode() == Mode::Game) return false;

        // Only the press is consumed. The release always goes on, so the Gui and the game never miss it.
        if (message.Message == WM_LBUTTONDOWN)
        {
            m_SelectionStore.RequestPick();
            return true;
        }

        return false;
    }

    auto ControlService::HandleHotkey(const WindowMessage& message) -> bool
    {
        switch (message.WParam)
        {
        case VK_F4:
        {
            if (!IsKeyRepeat(message))
            {
                m_CameraStore.SetActive(!m_CameraStore.IsActive());
            }
            return true;
        }

        case VK_TAB:
        {
            // Not a viewer key while the viewer is off or the menu uses it to move between widgets.
            if (!m_CameraStore.IsActive() || m_SettingsStore.IsMenuVisible()) return false;

            if (!IsKeyRepeat(message)) m_CameraStore.ToggleMode();
            return true;
        }

        case VK_F7:
        {
            // The director plays or stops. Not a viewer key while the viewer is off or the menu is open.
            if (!m_CameraStore.IsActive() || m_SettingsStore.IsMenuVisible()) return false;

            if (!IsKeyRepeat(message)) m_DirectorStore.RequestTogglePlay();
            return true;
        }

        case VK_F8:
        {
            // The retake of the shot that plays, or of the last one. It turns the viewer on. Not a viewer key while the menu is open.
            if (m_SettingsStore.IsMenuVisible()) return false;

            if (!IsKeyRepeat(message))
            {
                m_CameraStore.SetActive(true);
                m_DirectorStore.RequestRetake(0);
            }
            return true;
        }

        case VK_INSERT:
        {
            // Saves the pose of the free camera as a fixed shot. In Game mode there is no pose of the viewer, so the key is the game's.
            if (!m_CameraStore.IsActive() || m_SettingsStore.IsMenuVisible() || m_CameraStore.GetMode() != Mode::Free) return false;

            if (!IsKeyRepeat(message)) m_DirectorStore.RequestAddFixed();
            return true;
        }

        case VK_RIGHT:
        case VK_LEFT:
        {
            // Right is the next and left the previous: shot while the director plays, else player. Up and down are the game's (its spectator). Not viewer
            // keys while the viewer is off or the menu is open. A held key asks for one step only.
            const ArrowTarget target{ DecideArrowTarget(m_CameraStore.IsActive(), m_SettingsStore.IsMenuVisible(), m_DirectorStore.IsPlaying()) };
            if (target == ArrowTarget::None) return false;

            const int delta{ message.WParam == VK_RIGHT ? 1 : -1 };

            if (!IsKeyRepeat(message))
            {
                if (target == ArrowTarget::Shot) m_DirectorStore.RequestStep(delta);
                else m_SelectionStore.RequestStep(delta);
            }

            return true;
        }

        case VK_F6:
        {
            if (!IsKeyRepeat(message))
            {
                m_OptionsStore.ToggleEnabled(DevTools::Viewer::Options::Type::Flag::Labels);
            }
            return true;
        }

        default:
            return false;
        }
    }
}