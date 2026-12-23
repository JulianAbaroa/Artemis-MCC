export module DevTools.Viewer.Control.System;

import Services.Settings.State;
import Engine.Render.Window.Type;
import DevTools.Viewer.Camera.State;
import DevTools.Viewer.Director.State;
import DevTools.Viewer.Selection.State;
import DevTools.Viewer.Options.State;
import std;

export namespace DevTools::Viewer::Control::System
{
    // Turns window messages into viewer actions.
    // F4 toggles the viewer, TAB switches between the Free and the Game mode, F6 toggles the labels and the right and left arrows ask for the
    // next and previous player of the roster (VW.9b), in both modes, or for the next and previous shot while the director playlist plays
    // (Roster.System::DecideArrowTarget). Up and down are the game's. The director (VW.14) has F7 (play or stop), F8 (retake, which also turns the viewer on)
    // and Insert (adds a fixed shot from the free camera).
    // In Free mode the viewer takes only the left click (pick): the own camera of the engine flies with the keys and the mouse of the game (DA0399).
    // In Game mode it takes nothing but its own hotkeys, so the game keeps its controls.
    class ControlService
    {
    private:
        using SettingsStore = Services::Settings::State::SettingsStore;
        using WindowMessage = Engine::Render::Window::Type::WindowMessage;
        using CameraStore = DevTools::Viewer::Camera::State::CameraStore;
        using DirectorStore = DevTools::Viewer::Director::State::DirectorStore;
        using SelectionStore = DevTools::Viewer::Selection::State::SelectionStore;
        using OptionsStore = DevTools::Viewer::Options::State::OptionsStore;

    public:
        ControlService(SettingsStore& settingsStore, CameraStore& cameraStore,
            SelectionStore& selectionStore,
            OptionsStore& optionsStore, DirectorStore& directorStore) :
            m_CameraStore(cameraStore), m_SelectionStore(selectionStore),
            m_OptionsStore(optionsStore), m_DirectorStore(directorStore),
            m_SettingsStore(settingsStore) {}
        ~ControlService() = default;

        ControlService(const ControlService&) = delete;
        auto operator=(const ControlService&) -> ControlService& = delete;

        // return: True if the message was consumed. Nothing is consumed while the menu is visible.
        auto HandleMessage(WindowMessage& message) -> bool;

    private:
        CameraStore& m_CameraStore;
        SelectionStore& m_SelectionStore;
        OptionsStore& m_OptionsStore;
        DirectorStore& m_DirectorStore;
        SettingsStore& m_SettingsStore;

        // return: True if the key is a hotkey. A held key does not repeat the action.
        auto HandleHotkey(const WindowMessage& message) -> bool;
    };
}