export module DevTools.Workbench.Viewer.System;

import Services.Observed.State;
import Engine.Base.Puppet.State;
import Engine.Render.DrawCapture.State;
import Bridge.Codec.Tick.Type;
import Bridge.Codec.Tick.State;
import DevTools.Viewer.Options.Type;
import DevTools.Viewer.Options.State;
import DevTools.Viewer.Camera.State;
import DevTools.Viewer.Inspector.System;
import DevTools.Viewer.Recap.State;
import DevTools.Viewer.Recap.System;
import std;

namespace
{
    using DevTools::Viewer::Options::Type::k_LayerCount;
}

export namespace DevTools::Workbench::Viewer::System
{
    // Draws the Viewer tab: the state line, the preset, the camera, the layers with their level and the development options.
    class ViewerUIService
    {
    private:
        using ObservedPlayerStore = Services::Observed::State::ObservedPlayerStore;
        using PuppetRequestStore = Engine::Base::Puppet::State::PuppetRequestStore;
        using DrawCaptureStore = Engine::Render::DrawCapture::State::DrawCaptureStore;
        using EntryInjectionStore = Engine::Render::DrawCapture::State::EntryInjectionStore;
        using TickStore = Bridge::Codec::Tick::State::TickStore;

        using Layer = DevTools::Viewer::Options::Type::Layer;
        using LayerInfo = DevTools::Viewer::Options::Type::LayerInfo;
        using OptionsStore = DevTools::Viewer::Options::State::OptionsStore;
        using CameraStore = DevTools::Viewer::Camera::State::CameraStore;
        using InspectorService = DevTools::Viewer::Inspector::System::InspectorService;
        using RecapStore = DevTools::Viewer::Recap::State::RecapStore;
        using RecapReaderService = DevTools::Viewer::Recap::System::RecapReaderService;

    public:
        // Builds the tooltip of each layer from the flag table.
        ViewerUIService(OptionsStore& optionsStore, CameraStore& cameraStore, const ObservedPlayerStore& observedStore, TickStore& tickStore,
            InspectorService& inspectorService, PuppetRequestStore& puppetRequestStore,
            DrawCaptureStore& drawCaptureStore, EntryInjectionStore& entryInjectionStore, RecapStore& recapStore, RecapReaderService& recapReaderService);
        ~ViewerUIService() = default;

        ViewerUIService(const ViewerUIService&) = delete;
        auto operator=(const ViewerUIService&) -> ViewerUIService& = delete;

        // Draws the content of the Viewer tab.
        auto Draw() -> void;

    private:
        OptionsStore& m_OptionsStore;
        CameraStore& m_CameraStore;
        const ObservedPlayerStore& m_ObservedStore;
        TickStore& m_TickStore;
        InspectorService& m_InspectorService;
        PuppetRequestStore& m_PuppetRequestStore;
        DrawCaptureStore& m_DrawCaptureStore;
        EntryInjectionStore& m_EntryInjectionStore;
        RecapStore& m_RecapStore;
        RecapReaderService& m_RecapReaderService;

        // The match file picked in the combo, by its name, and whether the folder was looked at.
        std::string m_RecapName{};
        bool m_IsRecapListed{ false };

        // What each level of each layer shows, in the order of Layer.
        std::array<std::string, k_LayerCount> m_LayerTooltips{};

        // Draws whether the Viewer is active, its mode and the player it follows.
        auto DrawState() -> void;

        // Draws the preset combo. Only Debug can be picked for now.
        auto DrawPreset() -> void;

        // Draws the Viewer switches (active, mode), the Free camera static switch, the game HUD and first person switches and the camera scalars.
        // note: Active and mode are runtime states and are not saved with the preferences.
        auto DrawCamera() -> void;

        // Draws the labels switch and their scalars, then one row per layer.
        auto DrawLayers() -> void;

        // Draws a layer as a folded grey header (its label and tooltip) with the selector of its level at the right of the same row. Unfolded it shows
        // the content of the layer (DrawLayerContent).
        auto DrawLayerRow(const LayerInfo& layer) -> void;

        // Draws the checkboxes of a layer (its Custom values, which put the layer at Custom when touched). The Perception layer adds the focus combo and the
        // length mode of the objective arrows, the Match recap layer the file of the match, and below them come its own scalars.
        auto DrawLayerContent(const LayerInfo& layer) -> void;

        // Draws the combo that picks the focus of the View layer (the block shown at full strength, DA0402).
        auto DrawViewFocus() -> void;

        // Draws the match files there are, with the buttons that load one and take it away, and what the last load says.
        auto DrawRecapFile() -> void;

        // Draws the combo that picks how long the arrows of the Objectives block are (Normalized or Policy, DA0409).
        auto DrawObjectiveArrows() -> void;

        // Draws the three buttons Off, Custom and Full of a layer in the given width, or a combo of that width when isCombo.
        auto DrawLevelSelector(Layer layer, float width, bool isCombo) -> void;

        // Draws the inspector of the selected object.
        auto DrawInspector() -> void;

        // Draws the development options, folded by default.
        auto DrawDevelopment() -> void;

        // Gives the draw capture the biped the Viewer follows: the one of the observed player, else the first local player. None when
        // the tick has no such player.
        auto PublishPuppetSource() -> void;

        // The flag nearest to the camera of the followed player (on its stand, else dropped, ChooseNearestFlag), which the capture of the flag takes.
        // k_NoHandle when the tick has no objectives or no such flag.
        auto ChooseFlagInView() -> std::uint32_t;

        // The button of the draw capture (TEMPORAL RE-G2a) with its state and the file it wrote.
        auto DrawDrawCapture() -> void;

        // The test of the render entry table (TEMPORAL RE-H1): the counters of the tables of the engine and the copies drawn by its model render.
        auto DrawEntryInjection() -> void;
    };
}