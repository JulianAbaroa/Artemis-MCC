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
import DevTools.Viewer.Director.Type;
import DevTools.Viewer.Director.System;
import DevTools.Viewer.Theater.System;
import std;

namespace
{
    using Perception::Players::Type::Player;
    using Perception::Players::Type::Players;
    using DevTools::Viewer::Camera::Type::Mode;
    using DevTools::Viewer::Director::State::DirectorStore;
    using DevTools::Viewer::Director::System::AddShot;
    using DevTools::Viewer::Director::System::AddToSequence;
    using DevTools::Viewer::Director::System::DefaultShotName;
    using DevTools::Viewer::Director::System::DeleteSequence;
    using DevTools::Viewer::Director::System::DescribeShotProgress;
    using DevTools::Viewer::Director::System::DoesShotNeedAgent;
    using DevTools::Viewer::Director::System::FindSequence;
    using DevTools::Viewer::Director::System::FindShotIndex;
    using DevTools::Viewer::Director::System::MoveInSequence;
    using DevTools::Viewer::Director::System::MoveShot;
    using DevTools::Viewer::Director::System::NewSequence;
    using DevTools::Viewer::Director::System::RemoveFromSequence;
    using DevTools::Viewer::Director::System::RemoveShot;
    using DevTools::Viewer::Director::System::ApplyFollowPreset;
    using DevTools::Viewer::Director::System::RenameSequence;
    using DevTools::Viewer::Director::System::SanitizeName;
    using DevTools::Viewer::Director::System::ShotKindName;
    using DevTools::Viewer::Director::Type::DirectorFile;
    using DevTools::Viewer::Director::Type::DirectorFileInfo;
    using DevTools::Viewer::Director::Type::FollowFrame;
    using DevTools::Viewer::Director::Type::FollowRole;
    using DevTools::Viewer::Director::Type::FollowPreset;
    using DevTools::Viewer::Director::Type::DirectorStatus;
    using DevTools::Viewer::Director::Type::Sequence;
    using DevTools::Viewer::Director::Type::Shot;
    using DevTools::Viewer::Director::Type::ShotEnd;
    using DevTools::Viewer::Director::Type::ShotEndKind;
    using DevTools::Viewer::Director::Type::ShotKind;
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
    using DevTools::Viewer::Director::Type::k_DefaultShotRounds;
    using DevTools::Viewer::Director::Type::k_DefaultShotSeconds;
    using DevTools::Viewer::Director::Type::k_FollowMaxElevation;
    using DevTools::Viewer::Director::Type::k_FollowPresets;

    constexpr std::array<const char*, 2> k_ModeLabels{ "Free camera", "Game camera" };
    constexpr std::array<const char*, 3> k_LevelLabels{ "Off", "Custom", "Full" };

    constexpr std::size_t k_NameBufferSize{ 64 };
    constexpr float k_MaxShotSeconds{ 600.0f };
    constexpr int k_MaxShotRounds{ 20 };

    // Names of the drag and drop payloads: a shot of the library (its id and place) and a slot of the sequence list (its place).
    constexpr const char* k_ShotPayload{ "DIRECTOR_SHOT" };
    constexpr const char* k_SlotPayload{ "DIRECTOR_SLOT" };
    constexpr float k_MaxDegreesPerSecond{ 60.0f };

    // Ranges of the numbers of a Follow shot (world units and seconds).
    constexpr float k_MinFollowDistance{ 0.5f };
    constexpr float k_MaxFollowDistance{ 40.0f };
    constexpr float k_MaxFollowSide{ 3.0f };
    constexpr float k_MaxFollowLookAhead{ 10.0f };
    constexpr float k_MaxFollowSpin{ 90.0f };
    constexpr float k_MaxFollowLagSeconds{ 2.0f };

    // Narrowest a row may get (in font sizes) before the three level buttons become a combo.
    constexpr float k_MinimumSelectorEms{ 14.0f };

    // What a row of the library carries while it is dragged.
    struct DragShot
    {
        std::uint32_t Id{ 0 };
        std::size_t Index{ 0 };
    };

    // Applies the change to the shot with the id, when it still exists.
    auto EditShot(DirectorStore& store, std::uint32_t id, const std::function<void(Shot&)>& change) -> void
    {
        store.Edit([id, &change](DirectorFile& file) {
            const std::optional<std::size_t> index{ FindShotIndex(file, id) };
            if (!index) return false;

            change(file.Shots[*index]);
            return true;
        });
    }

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
        InspectorService& inspectorService, DirectorStore& directorStore, PuppetRequestStore& puppetRequestStore,
        DrawCaptureStore& drawCaptureStore, EntryInjectionStore& entryInjectionStore) :
        m_OptionsStore(optionsStore), m_CameraStore(cameraStore), m_ObservedStore(observedStore), m_TickStore(tickStore),
        m_InspectorService(inspectorService), m_DirectorStore(directorStore), m_PuppetRequestStore(puppetRequestStore), m_DrawCaptureStore(drawCaptureStore),
        m_EntryInjectionStore(entryInjectionStore)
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
            StatusGuiService::ShowTooltip("Sets every viewer option back to its default.");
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

        this->DrawFlag(Flag::FreeCameraStatic);
        this->DrawFlag(Flag::HideGameHud);
        this->DrawFlag(Flag::HideFirstPerson);
        this->DrawFlag(Flag::LocalStaysOut);
        this->DrawFlag(Flag::WatchPov);
        this->DrawFlag(Flag::AgentStrip);
        this->DrawFlag(Flag::RosterAgentsOnly);
        this->DrawFlag(Flag::DrawOverlay);
        this->DrawFlag(Flag::PossessBot);
        this->DrawScalars(Group::Camera, Layer::Count);

        this->DrawDirector();
    }

    auto ViewerUIService::DrawDirector() -> void
    {
        ImGui::SeparatorText("Director");

        const bool isActive{ m_CameraStore.IsActive() };
        const bool isFree{ m_CameraStore.GetMode() == Mode::Free };
        const DirectorStatus status{ m_DirectorStore.GetStatus() };
        const DirectorFileInfo info{ m_DirectorStore.GetFileInfo() };

        // Playing needs the Viewer: a stop is always possible.
        ImGui::BeginDisabled(!isActive && !status.IsPlaying);
        if (ImGui::Button(status.IsPlaying ? "Stop (F7)" : "Play (F7)")) m_DirectorStore.RequestTogglePlay();
        ImGui::EndDisabled();

        ImGui::SameLine();

        const std::string playing{ status.SequenceName.empty() ? std::string{ "all shots" } : status.SequenceName };

        if (!status.IsPlaying) ImGui::TextDisabled(isActive ? "stopped" : "activate the Viewer to play");
        else if (status.IsHolding) ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.0f, 1.0f), "%s: waiting for a shot it can play", playing.c_str());
        else ImGui::Text("%s: shot %zu/%zu, %s", playing.c_str(), status.Index + 1, status.Count,
            DescribeShotProgress(status.End, static_cast<double>(status.ElapsedSeconds), status.RoundChanges).c_str());

        StatusGuiService::ShowTooltip("Plays the sequence of this map (or all its enabled shots when none is active) one shot after the other, in real time. "
            "Each shot is a pose of the free camera, an orbit or the first person view of the next Artemis bot, and ends by seconds, by rounds or never (hold). "
            "Stopping leaves the free camera where it was, or the game camera after a POV shot. Left and right arrows go to the previous and next shot while "
            "it plays (otherwise they change the player). Deactivating the Viewer (F4) stops it.");

        ImGui::Text("Map: %s", info.MapKey.empty() ? "?" : info.MapKey.c_str());
        ImGui::TextDisabled("%s", info.Path.empty() ? "(no file)" : info.Path.c_str());
        ImGui::TextDisabled("%s", info.Message.c_str());

        this->DrawFlag(Flag::DirectorAutoPlay);
        this->DrawScalars(Group::Director, Layer::Count);

        ImGui::BeginDisabled(!isFree);
        if (ImGui::Button("Add Fixed")) m_DirectorStore.RequestAddFixed();
        StatusGuiService::ShowTooltip("Saves the pose of the free camera as a shot. Same as the Insert key. Only in Free mode.");

        ImGui::SameLine();
        if (ImGui::Button("Add Orbit")) m_DirectorStore.RequestAddOrbit();
        StatusGuiService::ShowTooltip("Saves an orbit that starts where the free camera is and turns around the point it looks at, at the speed above. Only in Free mode.");
        ImGui::EndDisabled();

        const DirectorFile file{ m_DirectorStore.CopyFile() };

        ImGui::SameLine();
        if (ImGui::Button("Add POV"))
        {
            Shot shot{ .Kind = ShotKind::Pov, .Name = DefaultShotName(file.Shots, ShotKind::Pov) };
            shot.Id = m_DirectorStore.AllocateShotId();

            m_DirectorStore.Edit([&shot](DirectorFile& edited) {
                AddShot(edited, std::move(shot));
                return true;
            });
        }

        StatusGuiService::ShowTooltip("Adds a shot that shows the next Artemis bot in first person. Watches the next living bot in turn; the selected agent is not stored. "
            "It is skipped while there is no live bot.");

        ImGui::SameLine();
        if (ImGui::Button("Add Follow"))
        {
            Shot shot{ .Kind = ShotKind::Follow, .Name = DefaultShotName(file.Shots, ShotKind::Follow) };
            shot.Id = m_DirectorStore.AllocateShotId();

            m_DirectorStore.Edit([&shot](DirectorFile& edited) {
                AddShot(edited, std::move(shot));
                return true;
            });
        }

        StatusGuiService::ShowTooltip("Adds a shot that follows the next Artemis bot with the free camera from a point on a sphere around it (a preset, the frame and the numbers are in its row). "
            "It is skipped while there is no live bot, and the camera does not go through the walls of the map.");

        this->DrawDirectorSequences(file, status);
        this->DrawDirectorLibrary(file, status);
    }

    auto ViewerUIService::DrawDirectorSequences(const DirectorFile& file, const DirectorStatus& status) -> void
    {
        ImGui::SeparatorText("Sequences");

        constexpr const char* k_NoSequence{ "(none: the whole library)" };
        const Sequence* active{ FindSequence(file, file.ActiveSequence) };

        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14.0f);
        if (ImGui::BeginCombo("##sequence", active ? active->Name.c_str() : k_NoSequence))
        {
            if (ImGui::Selectable(k_NoSequence, active == nullptr))
            {
                m_DirectorStore.Edit([](DirectorFile& edited) {
                    edited.ActiveSequence.clear();
                    return true;
                });
            }

            for (const Sequence& sequence : file.Sequences)
            {
                if (!ImGui::Selectable(sequence.Name.c_str(), &sequence == active)) continue;

                m_DirectorStore.Edit([&sequence](DirectorFile& edited) {
                    edited.ActiveSequence = sequence.Name;
                    return true;
                });
            }

            ImGui::EndCombo();
        }

        StatusGuiService::ShowTooltip("The sequence that plays. With none, every enabled shot of the library plays in library order.");

        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10.0f);
        ImGui::InputText("##sequenceName", m_SequenceName.data(), m_SequenceName.size());

        const std::string typed{ m_SequenceName.data() };

        ImGui::SameLine();
        if (ImGui::Button("New"))
        {
            m_DirectorStore.Edit([&typed](DirectorFile& edited) {
                edited.ActiveSequence = NewSequence(edited, typed);
                return true;
            });
        }

        StatusGuiService::ShowTooltip("Adds an empty sequence with the name typed and makes it the active one.");

        ImGui::BeginDisabled(!active);
        ImGui::SameLine();
        if (ImGui::Button("Rename") && active)
        {
            m_DirectorStore.Edit([&](DirectorFile& edited) { return RenameSequence(edited, active->Name, typed).has_value(); });
        }

        ImGui::SameLine();
        if (ImGui::Button("Delete") && active)
        {
            m_DirectorStore.Edit([&](DirectorFile& edited) { return DeleteSequence(edited, active->Name); });
        }

        ImGui::EndDisabled();

        if (!active) return;

        // The shots the director plays are the enabled ones, so the shot that plays is found counting without the ones that are off.
        std::size_t playPosition{ 0 };
        const bool isThisPlaying{ status.IsPlaying && !status.IsHolding && status.SequenceName == active->Name };

        for (std::size_t slot{ 0 }; slot < active->ShotIds.size(); ++slot)
        {
            const std::uint32_t id{ active->ShotIds[slot] };
            const std::optional<std::size_t> index{ FindShotIndex(file, id) };
            const Shot* shot{ index ? &file.Shots[*index] : nullptr };

            const bool isCurrent{ isThisPlaying && shot && shot->IsEnabled && playPosition == status.Index };
            if (shot && shot->IsEnabled) ++playPosition;

            ImGui::PushID(static_cast<int>(slot));

            const std::string label{ shot ? std::format("{} {} {}{}", isCurrent ? ">" : "-", ShotKindName(shot->Kind), shot->Name, shot->IsEnabled ? "" : " (off)")
                : std::string{ "- (missing shot)" } };

            // note: The button goes FIRST and the row after it. The row is a Selectable as wide as the window, so a button placed after it (SameLine)
            // started at the right edge, outside the visible area, and the click never reached it. The name of the sequence is copied before the edit:
            // `active` points into the copy of the file of this frame.
            if (ImGui::SmallButton("x"))
            {
                const std::string sequenceName{ active->Name };

                m_DirectorStore.Edit([&sequenceName, slot](DirectorFile& edited) {
                    Sequence* sequence{ FindSequence(edited, sequenceName) };
                    return sequence && RemoveFromSequence(*sequence, slot);
                });
            }

            StatusGuiService::ShowTooltip("Takes the shot out of the sequence. It stays in the library.");

            ImGui::SameLine();
            ImGui::Selectable(label.c_str(), isCurrent);

            if (ImGui::BeginDragDropSource())
            {
                ImGui::SetDragDropPayload(k_SlotPayload, &slot, sizeof(slot));
                ImGui::TextUnformatted(label.c_str());
                ImGui::EndDragDropSource();
            }

            this->AcceptIntoSequence(active->Name, slot);

            ImGui::PopID();
        }

        ImGui::Selectable(active->ShotIds.empty() ? "(drag shots from the library here)" : "(drop here to put it last)", false, ImGuiSelectableFlags_Disabled);
        this->AcceptIntoSequence(active->Name, active->ShotIds.size());
    }

    auto ViewerUIService::AcceptIntoSequence(const std::string& sequenceName, std::size_t slot) -> void
    {
        if (!ImGui::BeginDragDropTarget()) return;

        if (const ImGuiPayload* payload{ ImGui::AcceptDragDropPayload(k_SlotPayload) })
        {
            const std::size_t from{ *static_cast<const std::size_t*>(payload->Data) };

            // note: A drop on the slot after the last one means "last", and the move is to the place the shot ends in.
            m_DirectorStore.Edit([&](DirectorFile& edited) {
                Sequence* sequence{ FindSequence(edited, sequenceName) };
                return sequence && MoveInSequence(*sequence, from, (std::min)(slot, sequence->ShotIds.size() - 1));
            });
        }
        else if (const ImGuiPayload* shotPayload{ ImGui::AcceptDragDropPayload(k_ShotPayload) })
        {
            const DragShot dragged{ *static_cast<const DragShot*>(shotPayload->Data) };

            m_DirectorStore.Edit([&](DirectorFile& edited) {
                Sequence* sequence{ FindSequence(edited, sequenceName) };
                return sequence && AddToSequence(*sequence, dragged.Id, slot);
            });
        }

        ImGui::EndDragDropTarget();
    }

    auto ViewerUIService::DrawDirectorLibrary(const DirectorFile& file, const DirectorStatus& status) -> void
    {
        ImGui::SeparatorText("Library");

        if (file.Shots.empty())
        {
            ImGui::TextDisabled("No shots for this map.");
            return;
        }

        const Sequence* active{ FindSequence(file, file.ActiveSequence) };

        // The shot that plays is marked here only when the whole library plays: a sequence marks its own list.
        const bool isLibraryPlaying{ status.IsPlaying && !status.IsHolding && active == nullptr };
        std::size_t playPosition{ 0 };

        constexpr ImGuiTableFlags k_Flags{ ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV };
        if (!ImGui::BeginTable("DirectorLibrary", 6, k_Flags)) return;

        ImGui::TableSetupColumn("##drag");
        ImGui::TableSetupColumn("On");
        ImGui::TableSetupColumn("Name");
        ImGui::TableSetupColumn("Type");
        ImGui::TableSetupColumn("End");
        ImGui::TableSetupColumn("##actions");
        ImGui::TableHeadersRow();

        for (std::size_t i{ 0 }; i < file.Shots.size(); ++i)
        {
            const Shot& shot{ file.Shots[i] };
            const std::uint32_t id{ shot.Id };

            const bool isCurrent{ isLibraryPlaying && shot.IsEnabled && playPosition == status.Index };
            if (shot.IsEnabled) ++playPosition;

            ImGui::PushID(static_cast<int>(id));
            ImGui::TableNextRow();

            ImGui::TableNextColumn();
            ImGui::Selectable(isCurrent ? ">>##drag" : "::##drag", isCurrent, ImGuiSelectableFlags_None, ImVec2(ImGui::GetFontSize() * 1.5f, 0.0f));

            if (ImGui::BeginDragDropSource())
            {
                const DragShot dragged{ .Id = id, .Index = i };
                ImGui::SetDragDropPayload(k_ShotPayload, &dragged, sizeof(dragged));
                ImGui::TextUnformatted(shot.Name.c_str());
                ImGui::EndDragDropSource();
            }

            if (ImGui::BeginDragDropTarget())
            {
                if (const ImGuiPayload* payload{ ImGui::AcceptDragDropPayload(k_ShotPayload) })
                {
                    const DragShot dragged{ *static_cast<const DragShot*>(payload->Data) };
                    m_DirectorStore.Edit([&](DirectorFile& edited) { return MoveShot(edited.Shots, dragged.Index, i); });
                }

                ImGui::EndDragDropTarget();
            }

            StatusGuiService::ShowTooltip("Drag to reorder the library, or drop it on a sequence below to put it there.");

            ImGui::TableNextColumn();
            bool isEnabled{ shot.IsEnabled };
            if (ImGui::Checkbox("##on", &isEnabled)) EditShot(m_DirectorStore, id, [isEnabled](Shot& edited) { edited.IsEnabled = isEnabled; });
            StatusGuiService::ShowTooltip("A shot that is off stays in the library and in the sequences but is not played.");

            ImGui::TableNextColumn();
            std::array<char, k_NameBufferSize> name{};
            std::copy_n(shot.Name.begin(), (std::min)(shot.Name.size(), name.size() - 1), name.begin());
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
            if (ImGui::InputText("##name", name.data(), name.size())) EditShot(m_DirectorStore, id, [&name](Shot& edited) { edited.Name = SanitizeName(name.data()); });

            ImGui::TableNextColumn();
            ImGui::TextUnformatted(std::string{ ShotKindName(shot.Kind) }.c_str());
            if (DoesShotNeedAgent(shot.Kind)) StatusGuiService::ShowTooltip("Follows the next living bot in turn; the selected agent is not stored.");

            ImGui::TableNextColumn();
            this->DrawShotEnd(shot);

            ImGui::TableNextColumn();
            if (ImGui::SmallButton("+"))
            {
                m_DirectorStore.Edit([&](DirectorFile& edited) {
                    Sequence* sequence{ FindSequence(edited, edited.ActiveSequence) };
                    return sequence && AddToSequence(*sequence, id, sequence->ShotIds.size());
                });
            }

            StatusGuiService::ShowTooltip("Adds the shot at the end of the active sequence.");

            ImGui::SameLine();
            if (ImGui::SmallButton("Del")) m_DirectorStore.Edit([id](DirectorFile& edited) { return RemoveShot(edited, id); });
            StatusGuiService::ShowTooltip("Deletes the shot from the library and from every sequence.");

            ImGui::PopID();
        }

        ImGui::EndTable();
    }

    auto ViewerUIService::DrawShotEnd(const Shot& shot) -> void
    {
        constexpr std::array<const char*, 3> k_EndLabels{ "Seconds", "Rounds", "Hold" };
        const std::uint32_t id{ shot.Id };

        int kind{ static_cast<int>(shot.End.Kind) };
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6.0f);
        if (ImGui::Combo("##endKind", &kind, k_EndLabels.data(), static_cast<int>(k_EndLabels.size())))
        {
            const ShotEndKind newKind{ static_cast<ShotEndKind>(kind) };
            const float value{ newKind == ShotEndKind::Seconds ? k_DefaultShotSeconds : newKind == ShotEndKind::Rounds ? k_DefaultShotRounds : 0.0f };
            EditShot(m_DirectorStore, id, [newKind, value](Shot& edited) { edited.End = ShotEnd{ .Kind = newKind, .Value = value }; });
        }

        StatusGuiService::ShowTooltip("Seconds: ends after that much real time (rounds do not cut it). Rounds: ends at the N-th round change since it started "
            "(a change in its first 3 seconds does not count). Hold: never ends by itself, use the arrow keys.");

        if (shot.End.Kind == ShotEndKind::Seconds)
        {
            float seconds{ shot.End.Value };
            ImGui::SameLine();
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 4.5f);
            if (ImGui::DragFloat("##seconds", &seconds, 0.5f, 1.0f, k_MaxShotSeconds, "%.0f s", ImGuiSliderFlags_AlwaysClamp))
            {
                EditShot(m_DirectorStore, id, [seconds](Shot& edited) { edited.End.Value = seconds; });
            }
        }
        else if (shot.End.Kind == ShotEndKind::Rounds)
        {
            int rounds{ static_cast<int>(shot.End.Value) };
            ImGui::SameLine();
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 4.5f);
            if (ImGui::DragInt("##rounds", &rounds, 0.1f, 1, k_MaxShotRounds, "%d r", ImGuiSliderFlags_AlwaysClamp))
            {
                EditShot(m_DirectorStore, id, [rounds](Shot& edited) { edited.End.Value = static_cast<float>(rounds); });
            }
        }

        if (shot.Kind == ShotKind::Orbit)
        {
            float degreesPerSecond{ shot.DegreesPerSecond };
            ImGui::SameLine();
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.5f);
            if (ImGui::DragFloat("##turn", &degreesPerSecond, 0.1f, -k_MaxDegreesPerSecond, k_MaxDegreesPerSecond, "%.1f deg/s", ImGuiSliderFlags_AlwaysClamp))
            {
                EditShot(m_DirectorStore, id, [degreesPerSecond](Shot& edited) { edited.DegreesPerSecond = degreesPerSecond; });
            }
        }

        if (shot.Kind == ShotKind::Follow) this->DrawFollowFields(id, shot);
    }

    auto ViewerUIService::DrawFollowFields(std::uint32_t id, const Shot& shot) -> void
    {
        // The preset fills every field at once (a combo that always shows its label), then each field is edited apart.
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);
        if (ImGui::BeginCombo("##followPreset", "Preset"))
        {
            for (const FollowPreset& preset : k_FollowPresets)
            {
                if (ImGui::Selectable(std::string{ preset.Name }.c_str())) EditShot(m_DirectorStore, id, [&preset](Shot& edited) { edited = ApplyFollowPreset(std::move(edited), preset); });
            }

            ImGui::EndCombo();
        }

        StatusGuiService::ShowTooltip("Preset: fills the frame, azimuth, elevation, distance, side, look ahead, spin and lag of this shot; every field can be edited after.");

        const std::array<const char*, 3> frameLabels{ "Aim", "Motion", "World" };
        int frame{ static_cast<int>(shot.FollowFrameKind) };
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6.0f);
        if (ImGui::Combo("##followFrame", &frame, frameLabels.data(), static_cast<int>(frameLabels.size())))
        {
            EditShot(m_DirectorStore, id, [frame](Shot& edited) { edited.FollowFrameKind = static_cast<FollowFrame>(frame); });
        }

        StatusGuiService::ShowTooltip("Frame: what the azimuth turns from. Aim: the heading of the agent. Motion: its direction of travel (the last one when it stands still). "
            "World: a fixed north, so the camera does not turn with anybody.");

        // What it frames (D419): the subject and, optionally, a second one. With two the camera frames both from behind the first looking at the second.
        const std::array<const char*, 5> roleLabels{ "Agent", "Own flag", "Enemy flag", "Own stand", "Enemy stand" };
        int subjectRole{ static_cast<int>(shot.FollowSubjectRole) };
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7.0f);
        if (ImGui::Combo("##followSubject", &subjectRole, roleLabels.data(), static_cast<int>(roleLabels.size())))
        {
            EditShot(m_DirectorStore, id, [subjectRole](Shot& edited) { edited.FollowSubjectRole = static_cast<FollowRole>(subjectRole); });
        }

        StatusGuiService::ShowTooltip("Subject: what the camera follows. The agent of the rotation, or its own flag, the enemy flag (where its carrier is while it is carried), "
            "its own stand or the enemy stand. If the objective is not there (no flags, the engine recreating it) the camera stays where it is.");

        const std::array<const char*, 6> secondLabels{ "No second", "Agent", "Own flag", "Enemy flag", "Own stand", "Enemy stand" };
        int second{ shot.FollowSecond ? static_cast<int>(*shot.FollowSecond) + 1 : 0 };
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7.0f);
        if (ImGui::Combo("##followSecond", &second, secondLabels.data(), static_cast<int>(secondLabels.size())))
        {
            EditShot(m_DirectorStore, id, [second](Shot& edited) { edited.FollowSecond = second == 0 ? std::nullopt : std::optional<FollowRole>{ static_cast<FollowRole>(second - 1) }; });
        }

        StatusGuiService::ShowTooltip("Second: another subject to frame with the first. The camera looks at the point between them from behind the first (azimuth 180), "
            "and backs off as they get apart. If it is not there the shot is the one of the first alone.");

        // The numbers go folded under the row, one per line (the cell of the table is narrow), in the same order as the file.
        struct Field
        {
            const char* Id;
            const char* Format;
            float Value;
            float Speed;
            float Min;
            float Max;
            const char* Tip;
            void (*Set)(Shot&, float);
        };

        const std::array<Field, 8> fields{ {
            { "##followAzimuth", "%.0f az", shot.FollowAzimuth, 1.0f, -180.0f, 180.0f, "Azimuth: degrees around the subject from the forward of the frame, positive to the left. 0 in front of the subject, 180 behind.",
                [](Shot& edited, float value) { edited.FollowAzimuth = value; } },
            { "##followElevation", "%.0f el", shot.FollowElevation, 0.5f, -k_FollowMaxElevation, k_FollowMaxElevation, "Elevation: degrees above the horizon (negative below). 89.5 is straight over the subject, -89.5 straight under.",
                [](Shot& edited, float value) { edited.FollowElevation = value; } },
            { "##followDistance", "%.2f away", shot.FollowDistance, 0.05f, k_MinFollowDistance, k_MaxFollowDistance, "Distance: world units from the eye of the subject.",
                [](Shot& edited, float value) { edited.FollowDistance = value; } },
            { "##followSide", "%.2f right", shot.FollowSide, 0.05f, -k_MaxFollowSide, k_MaxFollowSide, "Side: world units to the right of the camera, negative to the left. About 0.7 is over the shoulder.",
                [](Shot& edited, float value) { edited.FollowSide = value; } },
            { "##followLookAhead", "%.1f ahead", shot.FollowLookAhead, 0.05f, 0.0f, k_MaxFollowLookAhead, "Look ahead: world units ahead of the subject the camera looks at. 0 looks at the subject.",
                [](Shot& edited, float value) { edited.FollowLookAhead = value; } },
            { "##followSpin", "%.0f deg/s", shot.FollowSpin, 0.5f, -k_MaxFollowSpin, k_MaxFollowSpin, "Spin: degrees per second added to the azimuth in real time, an orbit around the subject. 0 stays.",
                [](Shot& edited, float value) { edited.FollowSpin = value; } },
            { "##followFrameLag", "%.2f s frame lag", shot.FollowFrameLagSeconds, 0.01f, 0.0f, k_MaxFollowLagSeconds, "Frame lag: real seconds the heading the azimuth turns from takes to cover half of a change. Lower follows the agent faster, 0 follows it at once.",
                [](Shot& edited, float value) { edited.FollowFrameLagSeconds = value; } },
            { "##followLag", "%.2f s lag", shot.FollowLagSeconds, 0.01f, 0.0f, k_MaxFollowLagSeconds, "Lag: real seconds the camera takes to cover half of a change. 0 follows with no smoothing.",
                [](Shot& edited, float value) { edited.FollowLagSeconds = value; } },
        } };

        if (!ImGui::TreeNodeEx("Pose##followPose", ImGuiTreeNodeFlags_None)) return;

        for (const Field& field : fields)
        {
            float value{ field.Value };

            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7.0f);
            if (ImGui::DragFloat(field.Id, &value, field.Speed, field.Min, field.Max, field.Format, ImGuiSliderFlags_AlwaysClamp))
            {
                EditShot(m_DirectorStore, id, [value, set = field.Set](Shot& edited) { set(edited, value); });
            }

            StatusGuiService::ShowTooltip(field.Tip);
        }

        ImGui::TreePop();
    }

    auto ViewerUIService::DrawLayers() -> void
    {
        ImGui::SeparatorText("Layers");

        this->DrawFlag(Flag::Labels);

        if (ImGui::TreeNodeEx("Label settings", ImGuiTreeNodeFlags_None))
        {
            this->DrawScalars(Group::Layers, Layer::Count);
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

            // note: A block of the observation of the policy is marked [obs] (D405).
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

        if (HasOwnScalars(layer.Id))
        {
            hasOptions = true;
            this->DrawScalars(Group::Layers, layer.Id);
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

        this->DrawFlag(Flag::IconTestRow);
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

        bool isOccludingGhosts{ m_EntryInjectionStore.IsOccludingGhosts() };
        if (ImGui::Checkbox("Leave ghosts behind the depth out (occlusion)", &isOccludingGhosts)) m_EntryInjectionStore.SetOccludingGhosts(isOccludingGhosts);
        StatusGuiService::ShowTooltip("The depth of the game is read back from the GPU a few frames late, and a ghost object whose sphere was behind all of it "
            "is left out like one out of the view. It is not used while the camera moves or turns. A ghost can show up a few frames late from behind a wall. "
            "Off by default. Not saved.");
        ImGui::TextDisabled("behind the depth last frame: %u", status.OccludedObjects);

        bool isCullingGhostParts{ m_EntryInjectionStore.IsCullingGhostParts() };
        if (ImGui::Checkbox("Leave ghost parts behind the depth out on the GPU", &isCullingGhostParts)) m_EntryInjectionStore.SetCullingGhostParts(isCullingGhostParts);
        StatusGuiService::ShowTooltip("The box of each part of a ghost object (an arm, a leg) is tested on the GPU against the view and the depth of the frame before. "
            "A part that is not seen is not drawn. A part that shows up from behind something can come a frame late. It needs the instancing, and an object drawn on its own "
            "is never tested. Off by default. Not saved.");

        bool isCopyingGhostPalettes{ m_EntryInjectionStore.IsCopyingGhostPalettes() };
        if (ImGui::Checkbox("Copy the ghost palettes to video memory before the rows", &isCopyingGhostPalettes)) m_EntryInjectionStore.SetCopyingGhostPalettes(isCopyingGhostPalettes);
        StatusGuiService::ShowTooltip("The bones of every instanced ghost are written by the CPU each frame. With this on they are copied in one block to video memory before the "
            "GPU builds the rows of the draws from them, so the GPU does not read them one by one from the memory of the CPU. On by default. Not saved.");

        bool isSkinningGhostPalettes{ m_EntryInjectionStore.IsSkinningGhostPalettes() };
        if (ImGui::Checkbox("Build the ghost palettes from the nodes on the GPU", &isSkinningGhostPalettes)) m_EntryInjectionStore.SetSkinningGhostPalettes(isSkinningGhostPalettes);
        StatusGuiService::ShowTooltip("The ghosts of a group take their bones from their nodes. With this on the CPU uploads only the nodes of each ghost and the GPU builds its "
            "bones from them, so the CPU neither builds nor uploads them. It works only with the copy of the palettes to video memory on. On by default. Not saved.");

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

        bool isShowingBoxes{ m_EntryInjectionStore.IsShowingPartBoxes() };
        if (ImGui::Checkbox("Show part boxes of the nearest ghosts", &isShowingBoxes)) m_EntryInjectionStore.SetShowingPartBoxes(isShowingBoxes);
        StatusGuiService::ShowTooltip("Needs the ghosts drawn as one (instancing) and the Viewer active. Draws, in the world, the box of every part (head, torso, arms, "
            "legs, weapons) of the 8 ghost objects nearest to the eye, one color per kind of object. It is the exact box that holds every vertex of the part for the pose "
            "of that frame (made from the bones of the object): each box has to wrap its part as it moves. Nothing changes in what is drawn by the game. Not saved.");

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

    auto ViewerUIService::DrawFlag(Flag flag) -> void
    {
        const FlagInfo& info{ k_Flags[static_cast<std::size_t>(flag)] };

        bool value{ m_OptionsStore.IsEnabled(info.Id) };
        if (ImGui::Checkbox(info.Label, &value)) m_OptionsStore.SetEnabled(info.Id, value);

        StatusGuiService::ShowTooltip(info.Tooltip);
    }

    auto ViewerUIService::DrawScalars(Group group, Layer owner) -> void
    {
        for (const ScalarInfo& info : k_Scalars)
        {
            if (info.Group == group && info.Owner == owner) this->DrawScalar(info);
        }
    }

    auto ViewerUIService::DrawScalar(const ScalarInfo& info) -> void
    {
        RowGuiService::LabelBeforeItem(info.Label, info.Tooltip);
        ImGui::PushID(info.Key);

        float value{ m_OptionsStore.GetScalar(info.Id) };
        const ImGuiSliderFlags sliderFlags{ info.IsLogarithmic ? ImGuiSliderFlags_Logarithmic : ImGuiSliderFlags_None };
        if (ImGui::SliderFloat("##value", &value, info.Min, info.Max, info.Format, sliderFlags)) m_OptionsStore.SetScalar(info.Id, value);

        if (info.IsLogarithmic)
        {
            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) m_OptionsStore.SetScalar(info.Id, info.Default);

            ImGui::TextDisabled("log2 %.2f", std::log2(m_OptionsStore.GetScalar(info.Id)));
        }

        ImGui::PopID();
    }
}