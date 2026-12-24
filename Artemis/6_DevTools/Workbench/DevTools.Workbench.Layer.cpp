module DevTools.Workbench.Layer;

import DevTools.Workbench.Launcher.Type;
import std;

namespace
{
    using DevTools::Workbench::Launcher::Type::Tab;
}

namespace DevTools::Workbench
{
    auto Layer::Initialize(const FrameContext&) -> void
    {
        m_LauncherUIService.OnInitialized();
    }

    auto Layer::Shutdown() -> void
    {
    }

    auto Layer::DrawFrame(const FrameContext& frame) -> void
    {
        if (!m_BackendGuiService.IsReady()) return;

        const bool isMenuVisible{ m_LauncherUIService.Update() };

        // A Play of the theater goes on with the menu closed.
        m_TheaterUIService.Update();

        if (isMenuVisible) m_LauncherUIService.DrawDockSpace();

        m_LauncherUIService.DrawTab(Tab::Simulation, "Simulation", [this] {
            m_SimulationUIService.Draw([this] {
                m_TickDumpUIService.Draw();
            }, [this] {
                m_BenchUIService.Draw();
                m_OracleUIService.Draw();
            });
        });
        m_SimulationUIService.DrawWindows();
        m_LauncherUIService.DrawTab(Tab::Viewer, "Viewer", [this] {
            m_ViewerUIService.Draw();
        });
        m_LauncherUIService.DrawTab(Tab::Theater, "Theater", [this] {
            m_TheaterUIService.Draw();
        });
        m_LauncherUIService.DrawTab(Tab::Director, "Director", [this] {
            m_DirectorUIService.Draw();
        });
        m_LauncherUIService.DrawTab(Tab::Animator, "Animator", [this] {
            m_AnimatorUIService.Draw();
        });
        m_LauncherUIService.DrawTab(Tab::DefinitionsInspector, "Definitions Inspector", [this] {
            m_DefinitionsInspectorUIService.Draw();
        });
        m_LauncherUIService.DrawTab(Tab::Settings, "Settings", [this] {
            m_SettingsUIService.Draw();
        });
        m_LauncherUIService.DrawTab(Tab::Logs, "Logs", [this] {
            m_LogsUIService.Draw();
        });

        m_LauncherUIService.Draw(frame);
    }
}