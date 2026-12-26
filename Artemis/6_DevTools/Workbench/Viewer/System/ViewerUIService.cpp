module;

#include "External/imgui/imgui.h"

module DevTools.Workbench.Viewer.System;

import Common.Engine.Type;
import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.System;
import Blam.Layout.Pose.Type;
import Perception.Players.Type;
import Perception.Details.Type;
import DevTools.Gui.Style.Type;
import DevTools.Gui.Format.System;
import DevTools.Gui.Widget.System;
import DevTools.Viewer.Camera.Type;
import DevTools.Viewer.Recap.Type;
import DevTools.Viewer.Theater.System;
import DevTools.Workbench.Options.System;
import std;

namespace
{
    using Perception::Players::Type::Player;
    using Perception::Players::Type::Players;
    using DevTools::Viewer::Camera::Type::Mode;
    using DevTools::Viewer::Recap::Type::RecapFile;
    using DevTools::Viewer::Recap::Type::RecapMatch;
    using DevTools::Viewer::Recap::Type::RecapStatus;
    using DevTools::Viewer::Options::Type::Flag;
    using DevTools::Viewer::Options::Type::FlagInfo;
    using DevTools::Viewer::Options::Type::Group;
    using DevTools::Viewer::Options::Type::Layer;
    using DevTools::Viewer::Options::Type::LayerInfo;
    using DevTools::Viewer::Options::Type::Level;
    using DevTools::Viewer::Options::Type::ObjectiveArrows;
    using DevTools::Viewer::Options::Type::ScalarInfo;
    using DevTools::Viewer::Options::Type::ViewFocus;
    using DevTools::Gui::Format::System::TeamFormater;
    using DevTools::Gui::Style::Type::StatusKind;
    using DevTools::Gui::Widget::System::DisabledScope;
    using DevTools::Gui::Widget::System::RowGuiService;
    using DevTools::Gui::Widget::System::StatusGuiService;
    using DevTools::Workbench::Options::System::OptionsUIService;

    using Common::Engine::Type::k_NoHandle;
    using Common::Math::Type::Vec3;
    using Engine::Render::DrawCapture::System::DescribeCaptureFailure;
    using Engine::Render::DrawCapture::System::DescribeCaptureState;
    using Engine::Render::DrawCapture::System::GhostLod;
    using Engine::Render::DrawCapture::System::IsCaptureRunning;
    using DevTools::Viewer::Theater::System::ChooseNearestFlag;
    using Engine::Render::DrawCapture::Type::DrawCaptureFailure;
    using Engine::Render::DrawCapture::Type::DrawCaptureStatus;
    using Engine::Render::DrawCapture::Type::EntryCandidate;
    using Engine::Render::DrawCapture::Type::EntryInjectionStatus;
    using Engine::Render::DrawCapture::Type::FarPartLimits;
    using Engine::Render::DrawCapture::Type::GhostLodLimits;
    using Engine::Render::DrawCapture::Type::k_FarPartReferenceFocal;
    using Engine::Render::DrawCapture::Type::k_GhostLodLevels;
    using Engine::Render::DrawCapture::Type::k_GhostLodMaxPixels;
    using Engine::Render::DrawCapture::Type::k_PalettePriorityLimit;
    using Blam::Layout::Pose::Type::PosePart;

    using DevTools::Viewer::Options::Type::DefaultCustomOf;
    using DevTools::Viewer::Options::Type::FlagOfViewFocus;
    using DevTools::Viewer::Options::Type::IsFlagOn;
    using DevTools::Viewer::Options::Type::IsViewBlockInObs;
    using DevTools::Viewer::Options::Type::k_Flags;
    using DevTools::Viewer::Options::Type::k_Layers;
    using DevTools::Viewer::Options::Type::k_Scalars;
    using DevTools::Viewer::Options::Type::ViewBlockOfFlag;

    constexpr std::array<const char*, 2> k_ModeLabels{ "Free camera", "Game camera" };
    constexpr std::array<const char*, 3> k_LevelLabels{ "Off", "Custom", "Full" };

    // Narrowest a row may get (in font sizes) before the three level buttons become a combo.
    constexpr float k_MinimumSelectorEms{ 14.0f };

    // Appends the text to a list separated by commas.
    auto Append(std::string& list, const char* text) -> void
    {
        if (!list.empty()) list += ", ";
        list += text;
    }

    // return: The description of the layer followed by the options each level turns on, taken from the flag table. Custom is described by its default:
    // the checkboxes of the layer are the definition of Custom, and the user changes them.
    auto BuildLayerTooltip(const LayerInfo& layer) -> std::string
    {
        std::string custom{};
        std::string added{};
        std::string dropped{};

        for (const FlagInfo& info : k_Flags)
        {
            if (info.Owner != layer.Id) continue;

            const bool isOnAtCustom{ IsFlagOn(info, Level::Custom, DefaultCustomOf(info)) };
            const bool isOnAtFull{ IsFlagOn(info, Level::Full, false) };

            if (isOnAtCustom) Append(custom, info.Label);
            if (isOnAtFull && !isOnAtCustom) Append(added, info.Label);
            if (isOnAtCustom && !isOnAtFull) Append(dropped, info.Label);
        }

        std::string text{ layer.Tooltip };

        // note: A layer without flags (the agent card) describes its levels in its own tooltip.
        if (custom.empty() && added.empty() && dropped.empty()) return text;

        text += "\nCustom (by default): " + custom + ". Its checkboxes are the ones you choose; touching one puts the layer at Custom.";
        if (!added.empty()) text += "\nFull adds: " + added + ".";
        if (!dropped.empty()) text += "\nFull drops: " + dropped + ".";
        return text;
    }

    // return: The text of a value of the focus in the combo: None, the label of the flag of a block, or the group of the blocks of the observation.
    auto ViewFocusLabel(ViewFocus focus) -> const char*
    {
        if (focus == ViewFocus::None) return "None";
        if (focus == ViewFocus::ObsOnly) return "Only [obs] blocks";

        return k_Flags[static_cast<std::size_t>(FlagOfViewFocus(focus))].Label;
    }

    // return: Whether the layer has scalars of its own to show folded below its row.
    auto HasOwnScalars(Layer layer) -> bool
    {
        return std::ranges::any_of(k_Scalars, [layer](const ScalarInfo& info) { return info.Owner == layer; });
    }

    // return: The player the Viewer follows: the observed one, else the first local player. Null when the tick has none.
    auto FindFollowed(const Players* players, std::uint32_t observed) -> const Player*
    {
        if (!players) return nullptr;

        for (const Player& player : players->Rows)
        {
            if (observed != k_NoHandle ? player.Handle == observed : player.LocalIndex == 0) return &player;
        }

        return nullptr;
    }
}

namespace DevTools::Workbench::Viewer::System
{
    ViewerUIService::ViewerUIService(OptionsStore& optionsStore, CameraStore& cameraStore, const ObservedPlayerStore& observedStore, TickStore& tickStore,
        InspectorService& inspectorService, PuppetRequestStore& puppetRequestStore,
        DrawCaptureStore& drawCaptureStore, EntryInjectionStore& entryInjectionStore, RecapStore& recapStore, RecapReaderService& recapReaderService) :
        m_OptionsStore(optionsStore), m_CameraStore(cameraStore), m_ObservedStore(observedStore), m_TickStore(tickStore),
        m_InspectorService(inspectorService), m_PuppetRequestStore(puppetRequestStore), m_DrawCaptureStore(drawCaptureStore),
        m_EntryInjectionStore(entryInjectionStore), m_RecapStore(recapStore), m_RecapReaderService(recapReaderService)
    {
        for (const LayerInfo& info : k_Layers)
        {
            m_LayerTooltips[static_cast<std::size_t>(info.Id)] = BuildLayerTooltip(info);
        }
    }

    auto ViewerUIService::Draw() -> void
    {
        this->PublishPuppetSource();

        if (ImGui::BeginChild("ViewerScroll", ImVec2(0, 0), false))
        {
            this->DrawState();
            this->DrawPreset();
            this->DrawCamera();
            this->DrawLayers();
            this->DrawInspector();
            this->DrawDevelopment();

            ImGui::Spacing();

            if (ImGui::Button("Reset viewer options")) m_OptionsStore.ResetToDefaults();
            StatusGuiService::ShowTooltip("Sets every viewer option back to its default, the ones of the Director tab included.");
        }

        ImGui::EndChild();
    }

    auto ViewerUIService::DrawState() -> void
    {
        const bool isActive{ m_CameraStore.IsActive() };
        StatusGuiService::DrawDot(isActive ? "Active" : "Inactive", isActive ? StatusKind::Active : StatusKind::Off);

        ImGui::SameLine();
        StatusGuiService::DrawChip(m_CameraStore.GetMode() == Mode::Free ? "Free" : "Game", StatusKind::Ok);

        const auto tick{ m_TickStore.Acquire() };
        const Players* players{ tick && tick->Players ? tick->Players.get() : nullptr };
        const Player* followed{ FindFollowed(players, m_ObservedStore.Get()) };

        ImGui::SameLine();

        if (followed)
        {
            ImGui::Text("%s (%s)", followed->Name.empty() ? "Player" : followed->Name.c_str(), TeamFormater::TeamToString(followed->Team));
        }
        else
        {
            ImGui::TextDisabled("No player");
        }
    }

    auto ViewerUIService::DrawPreset() -> void
    {
        RowGuiService::LabelBeforeItem("Preset", nullptr);

        if (!ImGui::BeginCombo("##ViewerPreset", "Debug")) return;

        ImGui::Selectable("Debug", true);

        for (const char* name : { "Showcase", "POV" })
        {
            DisabledScope disabled{ true, "Coming in VW.10" };
            ImGui::Selectable(name, false);
            disabled.Tooltip("");
        }

        ImGui::EndCombo();
    }

    auto ViewerUIService::DrawCamera() -> void
    {
        ImGui::SeparatorText("Camera");

        bool isActive{ m_CameraStore.IsActive() };
        if (ImGui::Checkbox("Viewer active", &isActive)) m_CameraStore.SetActive(isActive);

        StatusGuiService::ShowTooltip("Shows or hides the Viewer. Same as the F4 hotkey.");

        RowGuiService::LabelBeforeItem("Mode", "Free camera: the own camera of the engine (the debug director) flies with the keyboard and the mouse of the game, with no effects of the player.\n"
            "Game camera: the game keeps its controls and the Viewer draws from the camera of the game.");

        const int current{ static_cast<int>(m_CameraStore.GetMode()) };
        if (ImGui::BeginCombo("##ViewerMode", k_ModeLabels[current]))
        {
            for (int i{ 0 }; i < static_cast<int>(k_ModeLabels.size()); ++i)
            {
                const bool isSelected{ i == current };
                if (ImGui::Selectable(k_ModeLabels[i], isSelected)) m_CameraStore.SetMode(static_cast<Mode>(i));
                if (isSelected) ImGui::SetItemDefaultFocus();
            }

            ImGui::EndCombo();
        }

        OptionsUIService::DrawFlag(m_OptionsStore, Flag::FreeCameraStatic);
        OptionsUIService::DrawFlag(m_OptionsStore, Flag::HideGameHud);
        OptionsUIService::DrawFlag(m_OptionsStore, Flag::HideFirstPerson);
        OptionsUIService::DrawFlag(m_OptionsStore, Flag::LocalStaysOut);
        OptionsUIService::DrawFlag(m_OptionsStore, Flag::WatchPov);
        OptionsUIService::DrawFlag(m_OptionsStore, Flag::AgentStrip);
        OptionsUIService::DrawFlag(m_OptionsStore, Flag::RosterAgentsOnly);
        OptionsUIService::DrawFlag(m_OptionsStore, Flag::DrawOverlay);
        OptionsUIService::DrawFlag(m_OptionsStore, Flag::PossessBot);
        OptionsUIService::DrawScalars(m_OptionsStore, Group::Camera, Layer::Count);
    }

    auto ViewerUIService::DrawLayers() -> void
    {
        ImGui::SeparatorText("Layers");

        OptionsUIService::DrawFlag(m_OptionsStore, Flag::Labels);

        if (ImGui::TreeNodeEx("Label settings", ImGuiTreeNodeFlags_None))
        {
            OptionsUIService::DrawScalars(m_OptionsStore, Group::Layers, Layer::Count);
            ImGui::TreePop();
        }

        for (const LayerInfo& layer : k_Layers) this->DrawLayerRow(layer);
    }

    auto ViewerUIService::DrawLayerRow(const LayerInfo& layer) -> void
    {
        // note: The id is the key of the layer, so the folded state survives a change of label.
        ImGui::PushID(layer.Key);

        const float rowStart{ ImGui::GetCursorPosX() };
        const float rowWidth{ ImGui::GetContentRegionAvail().x };

        // note: AllowOverlap lets the level buttons drawn over the right of the header take the click instead of the header.
        const bool isOpen{ ImGui::TreeNodeEx(layer.Label, ImGuiTreeNodeFlags_Framed | ImGuiTreeNodeFlags_AllowOverlap) };
        StatusGuiService::ShowTooltip(m_LayerTooltips[static_cast<std::size_t>(layer.Id)].c_str());

        // The selector takes the right of the header row, what is left of the label. Narrower than k_MinimumSelectorEms it is a combo.
        const ImGuiStyle& style{ ImGui::GetStyle() };
        const float labelWidth{ ImGui::GetFontSize() + style.FramePadding.x * 3.0f + ImGui::CalcTextSize(layer.Label).x };
        const float room{ rowWidth - labelWidth - style.ItemSpacing.x };
        // note: The combo keeps a usable width even when the label leaves almost no room (it then reaches past the right edge of the label).
        const float selectorWidth{ (std::clamp)(room, ImGui::GetFontSize() * 4.0f, ImGui::GetFontSize() * k_MinimumSelectorEms) };

        ImGui::SameLine();
        ImGui::SetCursorPosX(rowStart + rowWidth - selectorWidth);
        this->DrawLevelSelector(layer.Id, selectorWidth, room < ImGui::GetFontSize() * k_MinimumSelectorEms);

        if (isOpen)
        {
            this->DrawLayerContent(layer);
            ImGui::TreePop();
        }

        ImGui::PopID();
    }

    auto ViewerUIService::DrawLayerContent(const LayerInfo& layer) -> void
    {
        bool hasOptions{ false };

        for (const FlagInfo& info : k_Flags)
        {
            if (info.Owner != layer.Id) continue;

            hasOptions = true;
            ImGui::PushID(info.Key);

            // note: A block of the observation of the policy is marked [obs] (DA0405).
            const bool isObs{ IsViewBlockInObs(ViewBlockOfFlag(info.Id)) };
            const std::string label{ isObs ? std::string{ info.Label } + " [obs]" : std::string{ info.Label } };

            bool value{ m_OptionsStore.IsCustom(info.Id) };
            if (ImGui::Checkbox(label.c_str(), &value)) m_OptionsStore.SetCustom(info.Id, value);

            StatusGuiService::ShowTooltip(isObs ? (std::string{ info.Tooltip } + "\nPart of the observation of the policy (v2).").c_str() : info.Tooltip);
            ImGui::PopID();
        }

        if (layer.Id == Layer::Perception)
        {
            hasOptions = true;
            this->DrawViewFocus();
            this->DrawObjectiveArrows();
        }

        if (layer.Id == Layer::Recap)
        {
            hasOptions = true;
            this->DrawRecapFile();
        }

        if (HasOwnScalars(layer.Id))
        {
            hasOptions = true;
            OptionsUIService::DrawScalars(m_OptionsStore, Group::Layers, layer.Id);
        }

        if (!hasOptions) ImGui::TextDisabled("No options");
    }

    auto ViewerUIService::DrawViewFocus() -> void
    {
        const ViewFocus current{ m_OptionsStore.GetViewFocus() };

        RowGuiService::LabelBeforeItem("Focus",
            "Explains one block of the Perception layer at a time: the chosen block is drawn as usual and the other blocks are dimmed. Only [obs] blocks keeps the blocks of the observation of the policy and dims the rest. None draws every block as usual.");

        ImGui::PushID("ViewFocus");
        const char* currentLabel{ ViewFocusLabel(current) };

        if (ImGui::BeginCombo("##focus", currentLabel))
        {
            for (std::size_t i{ 0 }; i < static_cast<std::size_t>(ViewFocus::Count); ++i)
            {
                const ViewFocus focus{ static_cast<ViewFocus>(i) };
                const bool isSelected{ focus == current };
                const char* label{ ViewFocusLabel(focus) };

                if (ImGui::Selectable(label, isSelected)) m_OptionsStore.SetViewFocus(focus);
                if (isSelected) ImGui::SetItemDefaultFocus();
            }

            ImGui::EndCombo();
        }

        ImGui::PopID();
    }

    auto ViewerUIService::DrawRecapFile() -> void
    {
        // note: The folder is looked at the first time the layer is open, and then only when the button asks.
        if (!std::exchange(m_IsRecapListed, true)) m_RecapReaderService.RequestList();

        const RecapStatus status{ m_RecapStore.CopyStatus() };
        const std::shared_ptr<const RecapMatch> match{ m_RecapStore.GetMatch() };
        const auto picked{ std::ranges::find(status.Files, m_RecapName, &RecapFile::Name) };

        ImGui::PushID("RecapFile");
        RowGuiService::LabelBeforeItem("Match", "The match files (.gmatch) of the folder Matches of Artemis, the newest first. Load the one of the film that is open: the recap goes by the tick of the film.");

        if (ImGui::BeginCombo("##match", picked != status.Files.end() ? picked->Name.c_str() : "Pick a match"))
        {
            for (const RecapFile& file : status.Files)
            {
                const std::string label{ std::format("{} ({:.1f} MB)", file.Name, static_cast<double>(file.Bytes) / 1048576.0) };
                if (ImGui::Selectable(label.c_str(), file.Name == m_RecapName)) m_RecapName = file.Name;
            }

            ImGui::EndCombo();
        }

        ImGui::BeginDisabled(status.IsBusy || picked == status.Files.end());
        if (ImGui::Button("Load")) m_RecapReaderService.RequestLoad(picked->Path);
        ImGui::EndDisabled();
        StatusGuiService::ShowTooltip("Loads the match for the film that is open now. Another film or match takes it away.");

        ImGui::SameLine();
        ImGui::BeginDisabled(!match);
        if (ImGui::Button("Unload")) m_RecapStore.SetMatch(nullptr, m_RecapStore.GetEngineStarts());
        ImGui::EndDisabled();

        ImGui::SameLine();
        ImGui::BeginDisabled(status.IsBusy);
        if (ImGui::Button("Refresh list")) m_RecapReaderService.RequestList();
        ImGui::EndDisabled();

        if (match) ImGui::TextWrapped("Loaded: %s", match->Summary.c_str());
        if (status.IsBusy) ImGui::TextDisabled("Reading...");
        else if (!status.Message.empty()) ImGui::TextWrapped("%s%s", status.IsProblem ? "Problem: " : "", status.Message.c_str());

        ImGui::PopID();
    }

    auto ViewerUIService::DrawObjectiveArrows() -> void
    {
        constexpr std::array<const char*, 2> k_Labels{ "Normalized", "Policy" };
        const ObjectiveArrows current{ m_OptionsStore.GetObjectiveArrows() };

        RowGuiService::LabelBeforeItem("Objective arrows",
            "How long the arrows of the Objectives block are. Normalized: the flag arrows as Obs arrow length says (0 reaches the flag) and the stand lines always reach the stand. "
            "Policy: the four arrows are Policy arrow length times tanh(d / 15), the saturation of what the policy receives.");

        ImGui::PushID("ObjectiveArrows");

        if (ImGui::BeginCombo("##arrows", k_Labels[static_cast<std::size_t>(current)]))
        {
            for (std::size_t i{ 0 }; i < k_Labels.size(); ++i)
            {
                const bool isSelected{ i == static_cast<std::size_t>(current) };

                if (ImGui::Selectable(k_Labels[i], isSelected)) m_OptionsStore.SetObjectiveArrows(static_cast<ObjectiveArrows>(i));
                if (isSelected) ImGui::SetItemDefaultFocus();
            }

            ImGui::EndCombo();
        }

        ImGui::PopID();
    }

    auto ViewerUIService::DrawLevelSelector(Layer layer, float width, bool isCombo) -> void
    {
        const int current{ static_cast<int>(m_OptionsStore.GetLevel(layer)) };

        if (isCombo)
        {
            ImGui::SetNextItemWidth(width);
            if (ImGui::BeginCombo("##Level", k_LevelLabels[current]))
            {
                for (int i{ 0 }; i < static_cast<int>(k_LevelLabels.size()); ++i)
                {
                    const bool isSelected{ i == current };
                    if (ImGui::Selectable(k_LevelLabels[i], isSelected)) m_OptionsStore.SetLevel(layer, static_cast<Level>(i));
                    if (isSelected) ImGui::SetItemDefaultFocus();
                }

                ImGui::EndCombo();
            }

            return;
        }

        const float spacing{ ImGui::GetStyle().ItemSpacing.x };
        const float buttonWidth{ (width - spacing * (k_LevelLabels.size() - 1)) / static_cast<float>(k_LevelLabels.size()) };

        for (int i{ 0 }; i < static_cast<int>(k_LevelLabels.size()); ++i)
        {
            if (i > 0) ImGui::SameLine();

            const bool isSelected{ i == current };
            if (isSelected) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));

            if (ImGui::Button(k_LevelLabels[i], ImVec2(buttonWidth, 0.0f))) m_OptionsStore.SetLevel(layer, static_cast<Level>(i));

            if (isSelected) ImGui::PopStyleColor();
        }
    }

    auto ViewerUIService::DrawInspector() -> void
    {
        ImGui::Spacing();

        if (!ImGui::CollapsingHeader("Inspector", ImGuiTreeNodeFlags_DefaultOpen)) return;

        m_InspectorService.Draw();
    }

    auto ViewerUIService::DrawDevelopment() -> void
    {
        ImGui::Spacing();

        if (!ImGui::CollapsingHeader("Development")) return;

        OptionsUIService::DrawFlag(m_OptionsStore, Flag::IconTestRow);
        this->DrawDrawCapture();
        this->DrawEntryInjection();
    }

    auto ViewerUIService::PublishPuppetSource() -> void
    {
        const auto tick{ m_TickStore.Acquire() };
        const Players* players{ tick && tick->Players ? tick->Players.get() : nullptr };
        const Player* followed{ FindFollowed(players, m_ObservedStore.Get()) };

        m_PuppetRequestStore.SetSourceBiped(followed ? followed->BipedHandle : k_NoHandle);
    }

    auto ViewerUIService::ChooseFlagInView() -> std::uint32_t
    {
        const auto tick{ m_TickStore.Acquire() };
        const Players* players{ tick && tick->Players ? tick->Players.get() : nullptr };
        const Player* followed{ FindFollowed(players, m_ObservedStore.Get()) };
        return tick && tick->ObjectiveDetails
            ? ChooseNearestFlag(*tick->ObjectiveDetails, followed ? std::optional<Vec3>{ followed->CameraPosition } : std::nullopt) : k_NoHandle;
    }

    auto ViewerUIService::DrawDrawCapture() -> void
    {
        ImGui::SeparatorText("Draw capture (temporary)");

        const DrawCaptureStatus status{ m_DrawCaptureStore.GetStatus() };
        const bool isRunning{ IsCaptureRunning(status.State) };

        ImGui::BeginDisabled(isRunning);
        if (ImGui::Button("Capture draws: target vs hidden")) m_DrawCaptureStore.Request(m_PuppetRequestStore.GetSourceBiped());
        ImGui::EndDisabled();
        StatusGuiService::ShowTooltip("Draws three frames of the same scene (the followed player, then hidden, then shown again) and writes the draw calls of the player to "
            "a file in the Captures folder of the Artemis folder. Keep the camera still. Needs the object_hide function of the engine.");

        // P8 (flag cloth): the same capture of the flag, to see how the game draws its cloth (the draws that go away with the flag hidden).
        {
            const std::uint32_t flag{ this->ChooseFlagInView() };
            DisabledScope disabled{ isRunning || flag == k_NoHandle, "A capture is running, or no flag is on its stand or dropped in this match." };
            if (ImGui::Button("Capture draws: flag vs hidden")) m_DrawCaptureStore.Request(flag);
            disabled.Tooltip("The same capture with the flag nearest to the camera (on its stand, else dropped) as the target, to measure how its cloth is drawn. "
                "Keep the flag and its cloth in view and the camera still.");
        }

        if (isRunning)
        {
            ImGui::SameLine();
            if (ImGui::Button("Cancel capture")) m_DrawCaptureStore.Cancel();
        }

        const std::string_view state{ DescribeCaptureState(status.State) };
        ImGui::TextDisabled("capture %.*s: draws A %u, B %u, C %u, difference %u", static_cast<int>(state.size()), state.data(), status.DrawsA, status.DrawsB,
            status.DrawsC, status.Difference);
        if (status.Failure != DrawCaptureFailure::None)
        {
            const std::string_view failure{ DescribeCaptureFailure(status.Failure) };
            ImGui::TextDisabled("failed: %.*s", static_cast<int>(failure.size()), failure.data());
        }

        if (!status.Path.empty()) ImGui::TextDisabled("file: %s", status.Path.c_str());
    }

    auto ViewerUIService::DrawEntryInjection() -> void
    {
        ImGui::SeparatorText("Render entries and theater ghosts");

        const EntryInjectionStatus status{ m_EntryInjectionStore.GetStatus() };

        if (!status.IsHooked) ImGui::TextDisabled("The pass list of the engine is not hooked (see the log): no counters.");

        ImGui::TextDisabled("last frame: entries %u of %u, visible lists %u of %u, palette cache %d of %u bytes (engine peak %d)", status.Frame.EntriesUsed,
            status.Frame.EntriesCapacity, status.Frame.ListsUsed, status.Frame.ListsCapacity, status.Frame.PaletteOffset, k_PalettePriorityLimit, status.Frame.PalettePeak);
        ImGui::TextDisabled("since reset: entries %u, visible lists %u, palette cache %d bytes", status.PeakEntriesUsed, status.PeakListsUsed, status.PeakPaletteOffset);
        ImGui::SameLine();
        if (ImGui::SmallButton("Reset peaks")) m_EntryInjectionStore.RequestReset();
        ImGui::SameLine();
        if (ImGui::SmallButton("Log entries")) m_EntryInjectionStore.RequestEntryLog();
        StatusGuiService::ShowTooltip("Writes every used entry of the next color pass to the log: model, regions, visible, flags, palette and place.");

        ImGui::TextDisabled("visible entries with a palette in the color pass: %u", status.VisibleEntries);

        if (ImGui::TreeNode("entries with the most matrices"))
        {
            for (const EntryCandidate& candidate : status.Candidates)
            {
                ImGui::TextDisabled("entry %u: model %u, %d regions, %u matrices%s, at %.1f %.1f %.1f", candidate.Index, candidate.Model, candidate.Regions,
                    candidate.Matrices, candidate.HasSecondPalette ? ", second palette" : "", candidate.Position.X, candidate.Position.Y, candidate.Position.Z);
            }

            ImGui::TreePop();
        }

        bool isDrawingGhosts{ m_EntryInjectionStore.IsDrawingGhosts() };
        if (ImGui::Checkbox("Draw theater ghosts", &isDrawingGhosts)) m_EntryInjectionStore.SetDrawingGhosts(isDrawingGhosts);
        StatusGuiService::ShowTooltip("Draws every object of the ghosts the theater shows (spartans, weapons, abilities, flags) as an object of the engine: each one "
            "is put in a fake table of objects with a copy of the datum of a real object of its model and its recorded pose, and the engine builds its entry itself "
            "(lighting, regions, level of detail). The datum of a model is taken once from an object of it in view and saved on disk for the next matches. The "
            "theater tab turns this on when it plays. Not saved. It turns itself off at a map change.");
        ImGui::SameLine();
        if (ImGui::SmallButton("Retake templates")) m_EntryInjectionStore.RequestTemplateReset();
        StatusGuiService::ShowTooltip("Forgets the templates and the models of the ghosts: each one is taken again from the next object of its model in view.");

        bool isDroppingFarParts{ m_EntryInjectionStore.IsDroppingFarParts() };
        if (ImGui::Checkbox("Drop far parts", &isDroppingFarParts)) m_EntryInjectionStore.SetDroppingFarParts(isDroppingFarParts);
        StatusGuiService::ShowTooltip("Leaves out the small parts of a ghost (knife, armor ability, weapons) past a distance, and they come back as the camera "
            "gets closer. The distance is the effective one: the distance of the object to the camera times the M11 of the reference over the current M11 of the "
            "game camera, so a zoom-in brings the parts back (what counts is the size on the screen). The biped, the vehicle and the flags are never left out. "
            "Not saved.");
        if (isDroppingFarParts)
        {
            const FarPartLimits limits{ m_EntryInjectionStore.GetFarPartLimits() };
            const std::array<std::pair<PosePart, const char*>, 4> parts{ { { PosePart::OtherChild, "Knife" }, { PosePart::ArmorAbility, "Armor ability" },
                { PosePart::UnequippedWeapon, "Unequipped weapon" }, { PosePart::EquippedWeapon, "Equipped weapon" } } };
            const std::array<float, 4> values{ limits.OtherChild, limits.ArmorAbility, limits.UnequippedWeapon, limits.EquippedWeapon };
            for (std::size_t index{ 0 }; index < parts.size(); ++index)
            {
                float value{ values[index] };
                if (ImGui::SliderFloat(parts[index].second, &value, 0.0f, 500.0f, "%.0f wu")) m_EntryInjectionStore.SetFarPartLimit(parts[index].first, value);
            }

            const float m11{ status.CameraM11 };
            const float factor{ m11 > 0.0f ? k_FarPartReferenceFocal / m11 : 0.0f };
            ImGui::TextDisabled("camera M11 %.3f, effective distance of 1 wu = %.3f wu (reference M11 %.3f)", m11, factor, k_FarPartReferenceFocal);
            ImGui::TextDisabled("left out last frame: %u (knife %u, armor ability %u, unequipped weapon %u, equipped weapon %u)", status.DroppedObjects,
                status.DroppedParts[static_cast<std::size_t>(PosePart::OtherChild)], status.DroppedParts[static_cast<std::size_t>(PosePart::ArmorAbility)],
                status.DroppedParts[static_cast<std::size_t>(PosePart::UnequippedWeapon)], status.DroppedParts[static_cast<std::size_t>(PosePart::EquippedWeapon)]);
            StatusGuiService::ShowTooltip("Distances in wu at normal zoom (M11 of the reference). A zoom-in raises the M11 and brings the parts back from farther.");
        }

        bool isHalvingFarGhosts{ m_EntryInjectionStore.IsHalvingFarGhosts() };
        if (ImGui::Checkbox("Prepare far ghosts every other frame", &isHalvingFarGhosts)) m_EntryInjectionStore.SetHalvingFarGhosts(isHalvingFarGhosts);
        StatusGuiService::ShowTooltip("A ghost whose biped is past the distance below (effective distance, like the far parts) is prepared in one frame of every "
            "two and drawn the other with what the frame before built, so its pose is one frame behind. Half of the far ghosts are prepared in each frame. "
            "Not saved.");
        if (isHalvingFarGhosts)
        {
            float halfRateDistance{ m_EntryInjectionStore.GetHalfRateDistance() };
            if (ImGui::SliderFloat("Half rate beyond", &halfRateDistance, 0.0f, 500.0f, "%.0f wu")) m_EntryInjectionStore.SetHalfRateDistance(halfRateDistance);
            ImGui::TextDisabled("far objects reused last frame: %u", status.ReusedObjects);
        }

        bool isSkippingUnseenGhosts{ m_EntryInjectionStore.IsSkippingUnseenGhosts() };
        if (ImGui::Checkbox("Leave ghosts out of view unbuilt", &isSkippingUnseenGhosts)) m_EntryInjectionStore.SetSkippingUnseenGhosts(isSkippingUnseenGhosts);
        StatusGuiService::ShowTooltip("A ghost object out of the view is not drawn, and with this it is not built nor prepared by the engine either, which saves its "
            "CPU. Off prepares it as before. On by default. Not saved.");
        ImGui::TextDisabled("out of view left unbuilt last frame: %u", status.UnseenObjects);

        bool isCorrectingBlockColors{ m_EntryInjectionStore.IsCorrectingBlockColors() };
        if (ImGui::Checkbox("Give each ghost its own team color", &isCorrectingBlockColors)) m_EntryInjectionStore.SetCorrectingBlockColors(isCorrectingBlockColors);
        StatusGuiService::ShowTooltip("The engine keeps the colors of a ghost object in a place that passes to another ghost when one takes or drops something, and the new one keeps "
            "the colors of the old, red or blue. With this on the colors are written again when they are not the ones of the ghost. "
            "Turned off, what was written stays until its place passes to another ghost: to compare, turn this off, then 'Draw theater ghosts' off and on, and wait for a ghost to take or drop something. "
            "On by default. Not saved.");

        bool isCopyingGhostPalettes{ m_EntryInjectionStore.IsCopyingGhostPalettes() };
        if (ImGui::Checkbox("Copy the ghost palettes to video memory before the rows", &isCopyingGhostPalettes)) m_EntryInjectionStore.SetCopyingGhostPalettes(isCopyingGhostPalettes);
        StatusGuiService::ShowTooltip("The bones of every instanced ghost are written by the CPU each frame. With this on they are copied in one block to video memory before the "
            "GPU builds the rows of the draws from them, so the GPU does not read them one by one from the memory of the CPU. On by default. Not saved.");

        bool isSkinningGhostPalettes{ m_EntryInjectionStore.IsSkinningGhostPalettes() };
        if (ImGui::Checkbox("Build the ghost palettes from the nodes on the GPU", &isSkinningGhostPalettes)) m_EntryInjectionStore.SetSkinningGhostPalettes(isSkinningGhostPalettes);
        StatusGuiService::ShowTooltip("The ghosts of a group take their bones from their nodes. With this on the CPU uploads only the nodes of each ghost and the GPU builds its "
            "bones from them, so the CPU neither builds nor uploads them. It works only with the copy of the palettes to video memory on. On, parts of the ghosts can flicker from close. "
            "Off by default. Not saved.");

        bool isUsingGhostLod{ m_EntryInjectionStore.IsUsingGhostLod() };
        if (ImGui::Checkbox("Simplified meshes for far ghosts (own LOD)", &isUsingGhostLod)) m_EntryInjectionStore.SetUsingGhostLod(isUsingGhostLod);
        StatusGuiService::ShowTooltip("The engine draws a spartan with all its triangles at any distance. On, each ghost object is drawn over the same vertices "
            "with fewer triangles once the error of a simplified level would cover at most the pixels below on screen (1080 high, effective distance like the far "
            "parts). Six levels, each with twice the error of the one before (0.5 % to 16 % of the size of the part), made by meshoptimizer the first time each part "
            "is drawn with them (a short stop then). Off draws them as the engine does, to compare. On by default. Not saved.");
        if (isUsingGhostLod)
        {
            const GhostLodLimits limits{ m_EntryInjectionStore.GetGhostLodLimits() };
            float maxPixels{ limits.MaxPixels };
            if (ImGui::SliderFloat("Most error on screen", &maxPixels, 0.0f, k_GhostLodMaxPixels, "%.1f px")) m_EntryInjectionStore.SetGhostLodMaxPixels(maxPixels);

            std::string distances{};
            for (std::size_t level{ 1 }; level <= k_GhostLodLevels; ++level)
            {
                distances += std::format("{}{:.0f}", distances.empty() ? "" : ", ", GhostLod::GetLevelDistance(level, limits));
            }

            ImGui::TextDisabled("levels 1 to %zu from %s wu", k_GhostLodLevels, distances.c_str());

            ImGui::TextDisabled("simplified meshes: %u, parts that could not be simplified: %u (see the log)", status.LodMeshes, status.LodFailures);
        }

        bool isInstancing{ m_EntryInjectionStore.IsInstancing() };
        if (ImGui::Checkbox("Draw equal ghosts as one (instancing)", &isInstancing)) m_EntryInjectionStore.SetInstancing(isInstancing);
        StatusGuiService::ShowTooltip("The ghost objects of one kind (biped, each weapon), one team and one area of the cell size below are drawn as one: the engine "
            "draws the first of each group, and each of its draws is made one instanced draw of the whole group, with the bones of each object. The others take the "
            "light of that first one, so a smaller cell gives closer light and more groups. The first group of each kind is checked once (drawn as always that "
            "frame). On by default. Not saved.");
        if (isInstancing)
        {
            float cellSize{ m_EntryInjectionStore.GetInstanceCellSize() };
            if (ImGui::SliderFloat("Cell size", &cellSize, 0.0f, 200.0f, cellSize > 0.0f ? "%.0f wu" : "whole map")) m_EntryInjectionStore.SetInstanceCellSize(cellSize);

            bool isOneBone{ m_EntryInjectionStore.IsOneBoneSkinning() };
            if (ImGui::Checkbox("Test: skin with one bone", &isOneBone)) m_EntryInjectionStore.SetOneBoneSkinning(isOneBone);
            StatusGuiService::ShowTooltip("Every vertex of the instanced ghosts takes the first bone of its object, so they are drawn rigid. A test of what the "
                "bones cost on the GPU, to measure against the same view without it. Off by default. Not saved.");
        }

        bool isLoggingTimings{ m_EntryInjectionStore.IsLoggingTimings() };
        if (ImGui::Checkbox("Log timings", &isLoggingTimings)) m_EntryInjectionStore.SetLoggingTimings(isLoggingTimings);
        StatusGuiService::ShowTooltip("Writes the times of the ghosts averaged over each second to the log. Not saved.");

        if (ImGui::SmallButton("Dump ghost vertex format")) m_EntryInjectionStore.RequestVertexDump();
        StatusGuiService::ShowTooltip("Needs the ghosts drawn as one (instancing) in view. After the next frame with them, writes a text file in the captures folder "
            "with, for each part they draw: the elements of the input layout, the disassembly of the vertex shader, the first vertices of each vertex buffer, the "
            "constant buffers of the vertex shader (but the palette) and the compression info of the model. The path goes to the log. It is only to read how the "
            "vertices are made: nothing changes in what is drawn.");

        if (!status.AreFunctionsFound) ImGui::TextDisabled("The model render of the engine was not found (see the log).");
        if (!status.Note.empty()) ImGui::TextDisabled("%s", status.Note.c_str());

        ImGui::TextDisabled("last frame: %u model renders in %.0f us (%.2f us per render), the engine built the entries in %.0f us, %u objects culled out of view",
            status.ModelCalls, status.Microseconds, status.ModelCalls > 0 ? status.Microseconds / static_cast<float>(status.ModelCalls) : 0.0f,
            status.PrepareMicroseconds, status.CulledObjects);
        const auto& average{ status.Averages };
        ImGui::TextDisabled("per frame over the last second (%u frames): frame %.2f ms, %.0f ghosts, datums %.2f ms, engine preparation %.2f ms, draw %.2f ms in "
            "%.0f model renders", average.Frames, average.FrameMilliseconds, average.Ghosts, average.DatumMilliseconds, average.EngineMilliseconds,
            average.DrawMilliseconds, average.ModelCalls);
        StatusGuiService::ShowTooltip("Datums: the fake tables and the copy of the datum of every ghost object (Artemis). Engine preparation: the engine builds "
            "the entry of each object (level of detail, regions, lighting, palette). Draw: the model render of every object in every pass. The frame is the whole "
            "frame of the game: compare it with the ghosts off.");
        ImGui::TextDisabled("last frame: %u objects built, %u refused by the engine, %u not visible to the engine, %u waiting for the object messaging queue, "
            "shared palette slot %u bytes", status.BuiltObjects, status.RefusedObjects, status.HiddenObjects, status.WaitingObjects, status.SharedPaletteBytes);
        ImGui::TextDisabled("theater: %u templates, %u ghosts with %u objects, %u objects drawn in a pass", status.Templates, status.TheaterGhosts,
            status.TheaterObjects, status.TheaterObjectsDrawn);
        ImGui::TextDisabled("theater: %u objects with no render model, %u without a template (drawn with the datum saved on disk when there is one)",
            status.UnresolvedObjects, status.ObjectsWithoutTemplate);

        if (!status.MissingModels.empty())
        {
            std::string models{};
            for (const std::uint16_t model : status.MissingModels) models += std::format(" {}", model);
            ImGui::TextDisabled("models waiting for one object in view:%s", models.c_str());
        }

        if (!status.FakeObjectNote.empty()) ImGui::TextDisabled("objects: %s", status.FakeObjectNote.c_str());
        ImGui::TextDisabled("calls skipped inside a separate batch: %u (outer mark depth %d)", status.BatchCalls, status.OuterMarkDepth);
    }
}