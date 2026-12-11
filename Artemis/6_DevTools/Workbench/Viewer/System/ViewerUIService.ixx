export module DevTools.Workbench.Viewer.System;

import Services.Observed.State;
import Engine.Base.Puppet.State;
import Engine.Render.DrawCapture.State;
import Bridge.Codec.Tick.Type;
import Bridge.Codec.Tick.State;
import DevTools.Viewer.Options.Type;
import DevTools.Viewer.Options.State;
import DevTools.Viewer.Camera.State;
import DevTools.Viewer.Director.Type;
import DevTools.Viewer.Director.State;
import DevTools.Viewer.Inspector.System;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Theater.State;
import std;

namespace
{
    using DevTools::Viewer::Options::Type::k_LayerCount;

    constexpr std::size_t k_SequenceNameSize{ 64 };

    // The fields of the theater panel: a path and a map variant name.
    constexpr std::size_t k_TheaterTextSize{ 512 };
}

export namespace DevTools::Workbench::Viewer::System
{
    // Draws the Viewer tab: the state line, the preset, the camera, the layers with their level and the development options.
    class ViewerUIService
    {
    private:
        using ObservedPlayerStore = Services::Observed::State::ObservedPlayerStore;
        using PuppetRequestStore = Engine::Base::Puppet::State::PuppetRequestStore;
        using PuppetStatusStore = Engine::Base::Puppet::State::PuppetStatusStore;
        using RenderProbeStore = Engine::Base::Puppet::State::RenderProbeStore;
        using DrawCaptureStore = Engine::Render::DrawCapture::State::DrawCaptureStore;
        using DrawCloneStore = Engine::Render::DrawCapture::State::DrawCloneStore;
        using DrawRecipeStore = Engine::Render::DrawCapture::State::DrawRecipeStore;
        using TickStore = Bridge::Codec::Tick::State::TickStore;

        using DirectorFile = DevTools::Viewer::Director::Type::DirectorFile;
        using DirectorStatus = DevTools::Viewer::Director::Type::DirectorStatus;
        using Shot = DevTools::Viewer::Director::Type::Shot;

        using Flag = DevTools::Viewer::Options::Type::Flag;
        using Group = DevTools::Viewer::Options::Type::Group;
        using Layer = DevTools::Viewer::Options::Type::Layer;
        using LayerInfo = DevTools::Viewer::Options::Type::LayerInfo;
        using ScalarInfo = DevTools::Viewer::Options::Type::ScalarInfo;
        using OptionsStore = DevTools::Viewer::Options::State::OptionsStore;
        using CameraStore = DevTools::Viewer::Camera::State::CameraStore;
        using DirectorStore = DevTools::Viewer::Director::State::DirectorStore;
        using InspectorService = DevTools::Viewer::Inspector::System::InspectorService;
        using TheaterLoadRequest = DevTools::Viewer::Theater::Type::TheaterLoadRequest;
        using TheaterStore = DevTools::Viewer::Theater::State::TheaterStore;

    public:
        // Builds the tooltip of each layer from the flag table.
        ViewerUIService(OptionsStore& optionsStore, CameraStore& cameraStore, const ObservedPlayerStore& observedStore, TickStore& tickStore,
            InspectorService& inspectorService, DirectorStore& directorStore, PuppetRequestStore& puppetRequestStore, PuppetStatusStore& puppetStatusStore,
            RenderProbeStore& renderProbeStore, DrawCaptureStore& drawCaptureStore, DrawCloneStore& drawCloneStore,
            DrawRecipeStore& drawRecipeStore, TheaterStore& theaterStore);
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
        DirectorStore& m_DirectorStore;
        PuppetRequestStore& m_PuppetRequestStore;
        PuppetStatusStore& m_PuppetStatusStore;
        RenderProbeStore& m_RenderProbeStore;
        DrawCaptureStore& m_DrawCaptureStore;
        DrawCloneStore& m_DrawCloneStore;
        DrawRecipeStore& m_DrawRecipeStore;
        TheaterStore& m_TheaterStore;

        // What the theater panel will load: the outcome, the best N and the updates, and the texts of its fields.
        TheaterLoadRequest m_TheaterRequest{};
        std::array<char, k_TheaterTextSize> m_TheaterIndexPath{};
        std::array<char, k_TheaterTextSize> m_TheaterPosesFolder{};
        std::array<char, k_TheaterTextSize> m_TheaterMapVariant{};
        bool m_IsTheaterVariantFromGame{ true };

        // The name typed for the next New or Rename of a sequence.
        std::array<char, k_SequenceNameSize> m_SequenceName{};

        // What each level of each layer shows, in the order of Layer.
        std::array<std::string, k_LayerCount> m_LayerTooltips{};

        // Draws whether the Viewer is active, its mode and the player it follows.
        auto DrawState() -> void;

        // Draws the preset combo. Only Debug can be picked for now.
        auto DrawPreset() -> void;

        // Draws the Viewer switches (active, mode), the Free camera static switch, the game HUD and first person switches and the camera scalars.
        // note: Active and mode are runtime states and are not saved with the preferences.
        auto DrawCamera() -> void;

        // Draws the director (VW.14, VW.16): play and stop, the file of the map, the options, the buttons that add shots, the sequences and the library. The
        // shot that plays is marked.
        auto DrawDirector() -> void;

        // Draws the combo of the active sequence with New, Rename and Delete, and its list of shots, which is reordered by dragging. A shot dragged from the
        // library is inserted where it is dropped.
        auto DrawDirectorSequences(const DirectorFile& file, const DirectorStatus& status) -> void;

        // Makes the item just drawn a drop target of the list of the sequence: a slot of the list moves there and a shot of the library is inserted there.
        auto AcceptIntoSequence(const std::string& sequenceName, std::size_t slot) -> void;

        // Draws the library as a table: drag handle (reorders), on, name, type, end, add to the active sequence and delete.
        auto DrawDirectorLibrary(const DirectorFile& file, const DirectorStatus& status) -> void;

        // Draws the end of a shot (kind and value) and, for an orbit, its turn speed.
        auto DrawShotEnd(const Shot& shot) -> void;

        // Draws the fields of a Follow shot after its end: the preset and the frame, and folded the azimuth, elevation, distance, side, look ahead, spin and lag.
        auto DrawFollowFields(std::uint32_t id, const Shot& shot) -> void;

        // Draws the labels switch and their scalars, then one row per layer.
        auto DrawLayers() -> void;

        // Draws a layer as a folded grey header (its label and tooltip) with the selector of its level at the right of the same row. Unfolded it shows
        // the content of the layer (DrawLayerContent).
        auto DrawLayerRow(const LayerInfo& layer) -> void;

        // Draws the checkboxes of a layer (its Custom values, which put the layer at Custom when touched). The Perception layer adds the focus combo and the
        // length mode of the objective arrows, and below them come its own scalars.
        auto DrawLayerContent(const LayerInfo& layer) -> void;

        // Draws the combo that picks the focus of the View layer (the block shown at full strength, D402).
        auto DrawViewFocus() -> void;

        // Draws the combo that picks how long the arrows of the Objectives block are (Normalized or Policy, D409).
        auto DrawObjectiveArrows() -> void;

        // Draws the three buttons Off, Custom and Full of a layer in the given width, or a combo of that width when isCombo.
        auto DrawLevelSelector(Layer layer, float width, bool isCombo) -> void;

        // Draws the inspector of the selected object.
        auto DrawInspector() -> void;

        // Draws the development options, folded by default.
        auto DrawDevelopment() -> void;

        // Gives the puppet probe the biped the Viewer follows: the one of the observed player, else the first local player. None when the tick has no
        // such player.
        auto PublishPuppetSource() -> void;

        // Draws the controls and the status line of the puppet probe (TEMPORAL RE-G1a): spawn 1 and 10, the offset, physics off, write matrices and
        // delete all. Nothing is kept on disk.
        auto DrawPuppetProbe() -> void;

        // The button of the draw capture (TEMPORAL RE-G2a) with its state and the file it wrote.
        auto DrawDrawCapture() -> void;
        auto DrawDrawClone() -> void;
        auto DrawDrawRecipe() -> void;

        // Draws the theater (P6, Diseno/27): the index and the folder of the poses, the filter, Load and Unload, what was loaded, the controls of the player (pause,
        // speed, loop, seek, ghosts on) and what the recipe emission does with the ghosts.
        auto DrawTheater() -> void;

        // Draws the checkbox of a flag that belongs to no layer.
        auto DrawFlag(Flag flag) -> void;

        // Draws the slider of every scalar of the group that belongs to the layer (Layer::Count for none).
        auto DrawScalars(Group group, Layer owner) -> void;

        // Draws the slider of a scalar. A logarithmic one also shows its log2 and goes back to its default with a double click.
        auto DrawScalar(const ScalarInfo& info) -> void;
    };
}