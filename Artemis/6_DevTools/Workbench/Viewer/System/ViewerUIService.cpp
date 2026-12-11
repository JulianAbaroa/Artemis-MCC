module;

#include "External/imgui/imgui.h"

module DevTools.Workbench.Viewer.System;

import Common.Engine.Type;
import Common.Math.Type;
import Engine.Base.Puppet.Type;
import Engine.Base.Puppet.System;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.System;
import Blam.Runtime.Theater.Type;
import Perception.Players.Type;
import Perception.Details.Type;
import DevTools.Gui.Style.Type;
import DevTools.Gui.Format.System;
import DevTools.Gui.Widget.System;
import DevTools.Viewer.Camera.Type;
import DevTools.Viewer.Director.Type;
import DevTools.Viewer.Director.System;
import DevTools.Viewer.Theater.Type;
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
    using Engine::Base::Puppet::Type::k_OffsetMax;
    using Engine::Base::Puppet::Type::k_OffsetMin;
    using Engine::Base::Puppet::Type::ContextRelation;
    using Engine::Render::DrawCapture::System::DescribeCaptureFailure;
    using Engine::Render::DrawCapture::System::DescribeCloneState;
    using Engine::Render::DrawCapture::System::DescribeMissingHooks;
    using Engine::Render::DrawCapture::System::DescribeInstanceFallback;
    using Engine::Render::DrawCapture::System::DescribeRecipeExclusion;
    using Engine::Render::DrawCapture::System::DescribeRecipeState;
    using Engine::Render::DrawCapture::System::DescribeModeStatus;
    using Engine::Render::DrawCapture::System::DescribePaletteSource;
    using Engine::Render::DrawCapture::System::DescribeTargetReadPoint;
    using Engine::Render::DrawCapture::System::DescribePassMark;
    using Engine::Render::DrawCapture::System::DescribeCaptureState;
    using Engine::Render::DrawCapture::System::IsCaptureRunning;
    using DevTools::Viewer::Theater::System::ChooseMapVariant;
    using DevTools::Viewer::Theater::System::ChooseRecipeFlag;
    using Engine::Render::DrawCapture::Type::DrawCaptureFailure;
    using Engine::Render::DrawCapture::Type::DrawCaptureStatus;
    using Engine::Render::DrawCapture::Type::DrawCloneStatus;
    using Engine::Render::DrawCapture::Type::DrawRecipeStatus;
    using Engine::Render::DrawCapture::Type::RecipeExclusion;
    using Engine::Render::DrawCapture::Type::RecipeState;
    using Engine::Render::DrawCapture::Type::ListSummary;
    using Engine::Render::DrawCapture::Type::ObjectSummary;
    using Engine::Render::DrawCapture::Type::GhostPlacement;
    using Engine::Render::DrawCapture::Type::InstanceFallback;
    using Engine::Render::DrawCapture::Type::GpuTimingStatus;
    using Engine::Render::DrawCapture::Type::PaletteSource;
    using Engine::Render::DrawCapture::Type::TargetReadPoint;
    using Engine::Render::DrawCapture::Type::PassAverage;
    using Engine::Render::DrawCapture::Type::k_MatchBins;
    using Engine::Render::DrawCapture::Type::k_MaxClones;
    using Engine::Render::DrawCapture::Type::k_InstanceFallbackCount;
    using Engine::Render::DrawCapture::Type::k_RecipeExclusionCount;
    using Engine::Base::Puppet::System::ChooseRenderSlotMode;
    using Engine::Base::Puppet::Type::k_RenderSlotModeCount;
    using Engine::Base::Puppet::System::DescribeFailure;
    using Engine::Base::Puppet::System::DescribeInterpolationBlock;
    using Engine::Base::Puppet::Type::PuppetFailure;
    using Engine::Base::Puppet::Type::InterpolationBlock;
    using Engine::Base::Puppet::Type::PuppetWritePoint;
    using Engine::Base::Puppet::Type::k_InterpolationBlockCount;
    using Engine::Base::Puppet::Type::RenderCacheSample;
    using Blam::Runtime::Theater::Type::Run::RunOutcome;
    using DevTools::Viewer::Theater::Type::TheaterControls;
    using DevTools::Viewer::Theater::Type::TheaterLoadState;
    using DevTools::Viewer::Theater::Type::TheaterPlayback;
    using DevTools::Viewer::Theater::Type::TheaterRunInfo;
    using DevTools::Viewer::Theater::Type::TheaterStatus;
    using DevTools::Viewer::Theater::Type::k_MaxGhostRuns;
    using DevTools::Viewer::Theater::Type::k_MaxSpeed;
    using DevTools::Viewer::Theater::Type::k_MinSpeed;

    auto TheaterStateName(TheaterLoadState state) -> const char*
    {
        switch (state)
        {
        case TheaterLoadState::Empty: return "nothing loaded";
        case TheaterLoadState::Loading: return "loading";
        case TheaterLoadState::Loaded: return "loaded";
        case TheaterLoadState::Failed: return "failed";
        default: return "unknown";
        }
    }

    auto RelationName(ContextRelation relation) -> const char*
    {
        switch (relation)
        {
        case ContextRelation::Same: return "same";
        case ContextRelation::SameTable: return "mirror (same table)";
        case ContextRelation::Different: return "different";
        default: return "unknown";
        }
    }

    // return: The cache used of a sample, or -1 when it was not read, for the panel.
    auto UsedOf(const RenderCacheSample& sample) -> long long
    {
        return sample.IsRead ? sample.Used : -1;
    }
    using DevTools::Viewer::Options::Type::DefaultCustomOf;
    using DevTools::Viewer::Options::Type::FlagOfViewFocus;
    using DevTools::Viewer::Options::Type::IsFlagOn;
    using DevTools::Viewer::Options::Type::IsViewBlockInObs;
    using DevTools::Viewer::Options::Type::k_Flags;
    using DevTools::Viewer::Options::Type::k_LayerCount;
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
        InspectorService& inspectorService, DirectorStore& directorStore, PuppetRequestStore& puppetRequestStore, PuppetStatusStore& puppetStatusStore,
        RenderProbeStore& renderProbeStore, DrawCaptureStore& drawCaptureStore, DrawCloneStore& drawCloneStore,
        DrawRecipeStore& drawRecipeStore, TheaterStore& theaterStore) :
        m_OptionsStore(optionsStore), m_CameraStore(cameraStore), m_ObservedStore(observedStore), m_TickStore(tickStore),
        m_InspectorService(inspectorService), m_DirectorStore(directorStore), m_PuppetRequestStore(puppetRequestStore), m_PuppetStatusStore(puppetStatusStore), m_RenderProbeStore(renderProbeStore), m_DrawCaptureStore(drawCaptureStore), m_DrawCloneStore(drawCloneStore), m_DrawRecipeStore(drawRecipeStore),
        m_TheaterStore(theaterStore)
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
        this->DrawPuppetProbe();
        this->DrawDrawCapture();
        this->DrawDrawClone();
        this->DrawDrawRecipe();
        this->DrawTheater();
    }

    auto ViewerUIService::PublishPuppetSource() -> void
    {
        const auto tick{ m_TickStore.Acquire() };
        const Players* players{ tick && tick->Players ? tick->Players.get() : nullptr };
        const Player* followed{ FindFollowed(players, m_ObservedStore.Get()) };

        m_PuppetRequestStore.SetSourceBiped(followed ? followed->BipedHandle : k_NoHandle);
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

    auto ViewerUIService::DrawDrawRecipe() -> void
    {
        ImGui::SeparatorText("Draw recipe (temporary)");

        const DrawCaptureStatus capture{ m_DrawCaptureStore.GetStatus() };
        const bool isRunning{ IsCaptureRunning(capture.State) };

        ImGui::BeginDisabled(isRunning);
        if (ImGui::Button("Capture recipe")) m_DrawCaptureStore.RequestRecipe(m_PuppetRequestStore.GetSourceBiped());
        ImGui::EndDisabled();
        StatusGuiService::ShowTooltip("Runs the same capture as Capture draws (the followed player, then hidden, then shown again) and makes a recipe of the draws of the player "
            "from it. Keep the target and the camera still, and turn Hide target off first. Needs the object_hide function of the engine.");

        if (ImGui::Button("Dump recipe shaders")) m_DrawRecipeStore.RequestShaderDump();
        StatusGuiService::ShowTooltip("Writes IN1_<date>.txt in the Captures folder: for each vertex shader of the recipe its bytecode (size, hash, DXBC chunks and checksums), "
            "its reflection and disassembly (needs d3dcompiler_47.dll in System32) and the draws that use it. The bytecode is only known for shaders created after the hook was "
            "installed: load the map after the DLL is deployed.");

        bool isEmitting{ m_DrawRecipeStore.IsEmitting() };
        if (ImGui::Checkbox("Emit", &isEmitting)) m_DrawRecipeStore.SetEmitting(isEmitting);
        StatusGuiService::ShowTooltip("Draws the recipe again in each frame, N times (the copies and the offset of the clone), without the engine drawing the original for "
            "them. Not saved. It turns itself off at a map change.");

        int count{ static_cast<int>(m_DrawCloneStore.GetCount()) };
        if (ImGui::SliderInt("Recipe: copies", &count, 1, static_cast<int>(k_MaxClones))) m_DrawCloneStore.SetCount(static_cast<std::uint32_t>(count));

        const Vec3 offset{ m_DrawCloneStore.GetOffset() };
        std::array<float, 3> values{ offset.X, offset.Y, offset.Z };
        if (ImGui::InputFloat3("Recipe: offset (wu)", values.data(), "%.2f")) m_DrawCloneStore.SetOffset(Vec3{ .X = values[0], .Y = values[1], .Z = values[2] });

        const bool isGrid{ m_DrawRecipeStore.GetPlacement() == GhostPlacement::Grid };
        if (ImGui::RadioButton("Line", !isGrid)) m_DrawRecipeStore.SetPlacement(GhostPlacement::Line);
        ImGui::SameLine();
        if (ImGui::RadioButton("Grid", isGrid)) m_DrawRecipeStore.SetPlacement(GhostPlacement::Grid);
        ImGui::SameLine();
        ImGui::TextDisabled("placement");
        StatusGuiService::ShowTooltip("Line: ghost i at i times the offset (as the clone does). Grid: ghosts on a square grid of ceil(sqrt(N)) columns on the X and Y of the "
            "world, each cell as far from the next as the length of the X and Y of the offset. The cell 0 is the target's.");

        bool isHidden{ m_DrawRecipeStore.IsHideTarget() };
        if (ImGui::Checkbox("Hide target", &isHidden)) m_DrawRecipeStore.SetHideTarget(isHidden);
        StatusGuiService::ShowTooltip("Asks the engine to hide the followed player while the recipe is emitted: the original disappears and the copies stay. Let go when the "
            "emission stops.");

        bool isInstanced{ m_DrawRecipeStore.IsInstanced() };
        if (ImGui::Checkbox("Instanced", &isInstanced)) m_DrawRecipeStore.SetInstanced(isInstanced);
        StatusGuiService::ShowTooltip("Draws the ghosts of each draw with one instanced call per batch (up to 4096 float4 of palettes per call) using the vertex shaders of the "
            "game patched to read the palette of their instance, instead of a call per ghost. A draw that cannot be patched (no bytecode, refused patch, refused by the device) "
            "goes the old way and is counted below. Off by default. Not saved.");

        const DrawRecipeStatus status{ m_DrawRecipeStore.GetStatus() };
        const std::string_view state{ DescribeRecipeState(status.State) };
        if (!status.Note.empty()) ImGui::TextDisabled("%s", status.Note.c_str());
        ImGui::TextDisabled("recipe %.*s: %u draws, %llu bytes of copies%s", static_cast<int>(state.size()), state.data(), status.Draws,
            static_cast<unsigned long long>(status.CopyBytes), status.IsTargetHidden ? ", target hidden" : "");

        for (std::size_t i{ 0 }; i < status.Shapes.size(); ++i)
        {
            const auto& shape{ status.Shapes[i] };
            const std::string_view pass{ DescribePassMark(shape.Pass) };
            ImGui::PushID(static_cast<int>(i));

            bool isShapeOn{ shape.IsEnabled };
            if (ImGui::Checkbox("emit", &isShapeOn)) m_DrawRecipeStore.SetShapeEnabled(static_cast<std::uint32_t>(i), isShapeOn);
            ImGui::SameLine();
            ImGui::TextDisabled("shape %zu (%.*s): rtv %u dsv %u %ux%u, %u draws, %u live slots, %u copied slots, %u emissions", i, static_cast<int>(pass.size()), pass.data(),
                shape.TargetFormat, shape.DepthFormat, shape.Width, shape.Height, shape.Draws, shape.LiveSlots, shape.CopiedSlots, shape.Emissions);

            if (ImGui::TreeNode("draws"))
            {
                for (std::size_t draw{ 0 }; draw < shape.List.size(); ++draw)
                {
                    const auto& item{ shape.List[draw] };
                    ImGui::PushID(static_cast<int>(draw));

                    bool isDrawOn{ item.IsEnabled };
                    if (ImGui::Checkbox("##draw", &isDrawOn)) m_DrawRecipeStore.SetDrawEnabled(static_cast<std::uint32_t>(i), static_cast<std::uint32_t>(draw), isDrawOn);
                    ImGui::SameLine();
                    bool isOldPath{ item.IsOldPath };
                    if (ImGui::Checkbox("old path##old", &isOldPath)) m_DrawRecipeStore.SetDrawOldPath(static_cast<std::uint32_t>(i), static_cast<std::uint32_t>(draw), isOldPath);
                    ImGui::SameLine();
                    ImGui::TextDisabled("%zu: vs %llx (%s) ps %llx blend %llx count %u", draw, static_cast<unsigned long long>(item.VertexShader),
                        item.HasBytecode ? "bytecode" : "no bytecode", static_cast<unsigned long long>(item.PixelShader), static_cast<unsigned long long>(item.Blend), item.Count);
                    ImGui::PopID();
                }

                ImGui::TreePop();
            }

            ImGui::PopID();
        }

        for (std::size_t i{ 1 }; i < k_RecipeExclusionCount; ++i)
        {
            if (status.Excluded[i] == 0) continue;

            const std::string_view reason{ DescribeRecipeExclusion(static_cast<RecipeExclusion>(i)) };
            ImGui::TextDisabled("excluded: %u (%.*s)", status.Excluded[i], static_cast<int>(reason.size()), reason.data());
        }

        if (status.MissingHooks != 0)
        {
            const std::string missing{ DescribeMissingHooks(status.MissingHooks) };
            ImGui::TextDisabled("missing hooks (the emission refuses to run): %s", missing.c_str());
        }

        if (status.OutOfShapeDraws > 0) ImGui::TextDisabled("draws of the target in shapes that cannot be emitted: %u", status.OutOfShapeDraws);

        if (status.State == RecipeState::Emitting || status.EmissionsPerFrame > 0.0f)
        {
            ImGui::TextDisabled("per frame: %.1f emissions, %.0f draws, %.0f skipped, %.0f with no set, %.1f srv hazards skipped, %.0f us (%.2f us per draw)",
                status.EmissionsPerFrame, status.DrawsPerFrame, status.SkippedPerFrame, status.NoSetPerFrame, status.SrvHazardsPerFrame, status.MicrosecondsPerFrame,
                status.MicrosecondsPerDraw);
        }

        if (status.State == RecipeState::Emitting || status.InstancedBatchesPerFrame > 0.0f || status.OldPathGhostDrawsPerFrame > 0.0f)
        {
            ImGui::TextDisabled("instancing %s: %.0f draw calls per frame, %.0f instanced batches, ghost draws %.0f instanced and %.0f old path; variants %u made, %u refused",
                status.IsInstanced ? "on" : "off", status.DrawCallsPerFrame, status.InstancedBatchesPerFrame, status.InstancedGhostDrawsPerFrame,
                status.OldPathGhostDrawsPerFrame, status.VariantsMade, status.VariantsRefused);
            for (std::size_t i{ 1 }; i < k_InstanceFallbackCount; ++i)
            {
                if (status.FallbacksPerFrame[i] <= 0.0f) continue;

                const std::string_view reason{ DescribeInstanceFallback(static_cast<InstanceFallback>(i)) };
                ImGui::TextDisabled("  old path by fallback: %.1f draws per frame (%.*s)", status.FallbacksPerFrame[i], static_cast<int>(reason.size()), reason.data());
            }
        }

        if (status.HasRecipe || status.Shaders.Created > 0)
        {
            const auto& shaders{ status.Shaders };
            ImGui::TextDisabled("vertex shaders: hook %s, %u created (%u since the last map load), %u copies (%llu bytes), %u not kept; draws of the recipe with bytecode: %u of %u",
                shaders.IsHooked ? "installed" : "NOT installed", shaders.Created, shaders.CreatedSinceLoad, shaders.Stored, static_cast<unsigned long long>(shaders.Bytes),
                shaders.Dropped, status.DrawsWithBytecode, status.Draws);
        }

        if (!status.ShaderDumpPath.empty()) ImGui::TextDisabled("shader dump: %s", status.ShaderDumpPath.c_str());

        const GpuTimingStatus& gpu{ status.Gpu };
        if (status.State == RecipeState::Emitting || gpu.Samples > 0 || gpu.Counts.Disjoint > 0 || gpu.Counts.NoAnswer > 0)
        {
            if (!gpu.IsAvailable)
            {
                ImGui::TextDisabled("gpu timing: unavailable (the timestamp queries could not be created)");
            }
            else
            {
                ImGui::TextDisabled("gpu of the ghosts: %.3f ms per frame (mean of %u frames), max %.3f ms", gpu.RecipeMs, gpu.Samples, gpu.RecipeMsMax);
                ImGui::TextDisabled("gpu of the whole frame: %.2f ms (max %.2f ms)", gpu.FrameMs, gpu.FrameMsMax);
                ImGui::TextDisabled("per ghost (%.0f ghosts per frame): cpu %.2f us, gpu %.2f us", status.GhostsPerFrame, status.MicrosecondsPerGhost,
                    gpu.RecipeMsPerGhost * 1000.0f);
                ImGui::TextDisabled("gpu frames used %u, discarded: %u disjoint, %u with no answer", gpu.Counts.Used, gpu.Counts.Disjoint, gpu.Counts.NoAnswer);
            }

            ImGui::TextDisabled("gpu times are approximate: the gpu overlaps work, and the frame is the distance between two Presents (idle time under vsync included).");
        }
    }

    auto ViewerUIService::DrawTheater() -> void
    {
        ImGui::SeparatorText("Theater (P6)");

        ImGui::InputText("Theater: index (.gidx)", m_TheaterIndexPath.data(), m_TheaterIndexPath.size());
        StatusGuiService::ShowTooltip("The .gidx of a training, made from its folder with: python -m artemis.theater.index runs\\<name> (run from the Agent folder). By "
            "default it is runs\\<name>\\<name>.gidx.");
        ImGui::InputText("Theater: poses folder", m_TheaterPosesFolder.data(), m_TheaterPosesFolder.size());
        StatusGuiService::ShowTooltip("The folder of the .gpose files. Empty: the Poses folder of the Artemis folder in LOCALAPPDATA, where the recorder writes.");
        ImGui::Checkbox("Theater: map variant of the game", &m_IsTheaterVariantFromGame);
        StatusGuiService::ShowTooltip("Loads only the runs played on the map variant the game has loaded now. Off: the one typed below.");
        const std::string gameVariant{ m_DirectorStore.GetMapName() };
        if (m_IsTheaterVariantFromGame) ImGui::TextDisabled("map variant: %s", gameVariant.empty() ? "none loaded (every map variant)" : gameVariant.c_str());

        {
            DisabledScope typedVariant{ m_IsTheaterVariantFromGame, "Takes the map variant of the game: switch that off to type one." };
            ImGui::InputText("Theater: map variant", m_TheaterMapVariant.data(), m_TheaterMapVariant.size());
            typedVariant.Tooltip("Only the runs played on the map variant of this name (as the panel lists it below). Empty: every map variant. Load the same map "
                "variant in the game, or the ghosts walk through other walls.");
        }

        const std::array<const char*, 3> outcomes{ "any", "took a flag", "captured" };
        int outcome{ static_cast<int>(m_TheaterRequest.Outcome) };
        if (ImGui::Combo("Theater: outcome", &outcome, outcomes.data(), static_cast<int>(outcomes.size()))) m_TheaterRequest.Outcome = static_cast<RunOutcome>(outcome);

        int best{ static_cast<int>(m_TheaterRequest.Best) };
        if (ImGui::SliderInt("Theater: best runs", &best, 1, static_cast<int>(k_MaxGhostRuns))) m_TheaterRequest.Best = static_cast<std::uint32_t>(best);
        StatusGuiService::ShowTooltip("Loads the best this many runs by return, after the outcome, the updates and the map variant. Ctrl+click to type a number.");
        ImGui::SameLine();
        if (ImGui::Button("All##TheaterBest")) m_TheaterRequest.Best = k_MaxGhostRuns;
        StatusGuiService::ShowTooltip("Asks for every run of the filter, up to the most ghosts the recipe draws at once (256), best first.");

        std::array<int, 2> updates{ static_cast<int>(m_TheaterRequest.FirstUpdate), static_cast<int>(m_TheaterRequest.LastUpdate) };
        if (ImGui::InputInt2("Theater: updates (0 = no limit)", updates.data()))
        {
            m_TheaterRequest.FirstUpdate = static_cast<std::uint64_t>((std::max)(updates[0], 0));
            m_TheaterRequest.LastUpdate = static_cast<std::uint64_t>((std::max)(updates[1], 0));
        }

        const TheaterStatus status{ m_TheaterStore.GetStatus() };
        ImGui::BeginDisabled(status.State == TheaterLoadState::Loading || m_TheaterIndexPath[0] == '\0');
        if (ImGui::Button("Load runs"))
        {
            TheaterLoadRequest request{ m_TheaterRequest };
            request.IndexPath = m_TheaterIndexPath.data();
            request.PosesFolder = m_TheaterPosesFolder.data();
            request.MapVariantName = ChooseMapVariant(m_IsTheaterVariantFromGame, gameVariant, m_TheaterMapVariant.data());
            request.IsMapVariantFromGame = m_IsTheaterVariantFromGame;
            m_TheaterStore.RequestLoad(std::move(request));
        }
        ImGui::EndDisabled();
        StatusGuiService::ShowTooltip("Reads the index and the poses on a thread of their own. The runs then play at once, each from when it started in the training (Real time) or all from 0.");

        ImGui::SameLine();
        ImGui::BeginDisabled(status.State == TheaterLoadState::Empty);
        if (ImGui::Button("Unload")) m_TheaterStore.RequestUnload();
        ImGui::EndDisabled();

        ImGui::TextDisabled("theater %s%s%s", TheaterStateName(status.State), status.Message.empty() ? "" : ": ", status.Message.c_str());

        const auto& summary{ status.Summary };
        if (status.State == TheaterLoadState::Loaded || status.State == TheaterLoadState::Failed)
        {
            ImGui::TextDisabled("training %s: %zu lines in the index; %zu .gpose files (%zu unreadable, %zu cut) in %s", summary.TrainingName.c_str(), summary.IndexLines,
                summary.PoseFiles, summary.UnreadFiles, summary.CutFiles, summary.PosesFolder.c_str());
            ImGui::TextDisabled("left out: %zu by the filter, %zu without poses, %zu on another map variant, %zu invalid", summary.Filtered, summary.WithoutPoses,
                summary.OtherMapVariant, summary.Invalid);
            if (!summary.DroppedMapVariant.empty())
            {
                ImGui::TextDisabled("no run has the map variant of the game (%s), so every run is shown with its own", summary.DroppedMapVariant.c_str());
            }
        }

        if (status.State != TheaterLoadState::Loaded) return;

        TheaterControls controls{ m_TheaterStore.GetControls() };
        bool isChanged{ false };
        isChanged |= ImGui::Checkbox("Pause", &controls.IsPaused);
        ImGui::SameLine();
        isChanged |= ImGui::Checkbox("Loop", &controls.IsLoop);
        ImGui::SameLine();
        isChanged |= ImGui::Checkbox("Draw ghosts", &controls.IsShowGhosts);
        ImGui::SameLine();
        isChanged |= ImGui::Checkbox("Real time", &controls.IsRealTime);
        StatusGuiService::ShowTooltip("Each run starts when it started in the training: the game processes side by side, the matches of each one after the other. "
            "Off: every run starts at 0.");
        StatusGuiService::ShowTooltip("The recipe emission draws one ghost per run in place of the copies of the clone. Needs a recipe and Emit on. Off: the copies come back.");
        isChanged |= ImGui::SliderFloat("Theater: speed", &controls.Speed, k_MinSpeed, k_MaxSpeed, "%.2fx");
        if (isChanged) m_TheaterStore.SetControls(controls);

        const TheaterPlayback playback{ m_TheaterStore.GetPlayback() };
        float seconds{ static_cast<float>(playback.Seconds) };
        if (ImGui::SliderFloat("Theater: time (s)", &seconds, 0.0f, static_cast<float>(playback.Length), "%.1f")) m_TheaterStore.RequestSeek(seconds);

        ImGui::TextDisabled("runs: %u with poses, %u in a hole, %u ended, %u not started yet; %u objects", playback.Playing, playback.Missing, playback.Ended,
            playback.Waiting, playback.Objects);

        const DrawRecipeStatus recipe{ m_DrawRecipeStore.GetStatus() };
        if (!recipe.HasRecipe)
        {
            ImGui::TextDisabled("no recipe: capture one with a bot of the same kind (Capture recipe above), then Emit.");
        }
        else
        {
            ImGui::TextDisabled("recipe %s: %.0f ghosts per frame, %.0f ghost draws left out (no object of that definition); %u owners, %u without a definition tag",
                recipe.IsTheater ? "draws the theater" : "draws the copies", recipe.TheaterGhostsPerFrame, recipe.TheaterMissingPerFrame, recipe.Owners, recipe.OwnersWithoutTag);
            ImGui::TextDisabled("team color: %u draws of the recipe carry it, %.0f ghost draws per frame in the color of their team%s", recipe.TeamColorDraws,
                recipe.TeamColoredPerFrame, recipe.TeamColorDraws == 0 ? " (none: every ghost keeps the color of the target)" : "");

            // The flag that a ghost carries is not in the recipe of a bot: it is captured on its own and added to the recipe (only the pole, the cloth does not match a palette)
            const auto tick{ m_TickStore.Acquire() };
            const Players* players{ tick && tick->Players ? tick->Players.get() : nullptr };
            const Player* followed{ FindFollowed(players, m_ObservedStore.Get()) };
            const std::uint32_t flag{ tick && tick->ObjectiveDetails
                ? ChooseRecipeFlag(*tick->ObjectiveDetails, followed ? std::optional<Vec3>{ followed->CameraPosition } : std::nullopt) : k_NoHandle };
            const bool isCapturing{ IsCaptureRunning(m_DrawCaptureStore.GetStatus().State) };

            DisabledScope disabled{ isCapturing || flag == k_NoHandle, "A capture is running, or no flag is on its stand or dropped in this match." };
            if (ImGui::Button("Add flag to recipe")) m_DrawCaptureStore.RequestRecipeAddition(flag);
            disabled.Tooltip("Captures the flag nearest to the camera (on its stand, else dropped) and adds its draws to the recipe, so the ghosts that carry one draw its pole. "
                "Keep the flag in view and the camera still; Hide target off.");
            if (!recipe.Note.empty()) ImGui::TextDisabled("%s", recipe.Note.c_str());
        }

        if (ImGui::TreeNode("runs"))
        {
            for (const TheaterRunInfo& run : summary.Runs)
            {
                ImGui::TextDisabled("episode %llu, update %llu, player 0x%08X: return %.2f%s%s, starts at %.1f s, %.1f s, %zu samples, %s%s%s%s",
                    static_cast<unsigned long long>(run.Episode), static_cast<unsigned long long>(run.Update), run.Player, run.Return, run.Took ? ", took" : "",
                    run.Captured ? ", captured" : "", run.StartSeconds, run.Seconds, run.Samples,
                    run.MapVariantName.empty() ? "map variant unknown" : run.MapVariantName.c_str(), run.IsComplete ? "" : ", incomplete", run.IsAmbiguous ? ", ambiguous" : "",
                    run.Errors > 0 ? ", blocks unread" : "");
            }

            ImGui::TreePop();
        }
    }

    auto ViewerUIService::DrawDrawClone() -> void
    {
        ImGui::SeparatorText("Draw clone (temporary)");

        bool isEnabled{ m_DrawCloneStore.IsEnabled() };
        if (ImGui::Checkbox("Clone", &isEnabled)) m_DrawCloneStore.SetEnabled(isEnabled);
        StatusGuiService::ShowTooltip("Draws every draw call the engine issues for the followed player again, once per copy, with the skinning palette moved by the offset times "
            "the number of the copy, in every pass. The copies share the lights and the shadows of the original. Not saved. It turns itself off at a map change.");

        int count{ static_cast<int>(m_DrawCloneStore.GetCount()) };
        if (ImGui::SliderInt("Clone: copies", &count, 1, static_cast<int>(k_MaxClones))) m_DrawCloneStore.SetCount(static_cast<std::uint32_t>(count));

        const Vec3 offset{ m_DrawCloneStore.GetOffset() };
        std::array<float, 3> values{ offset.X, offset.Y, offset.Z };
        if (ImGui::InputFloat3("Clone: offset (wu)", values.data(), "%.2f")) m_DrawCloneStore.SetOffset(Vec3{ .X = values[0], .Y = values[1], .Z = values[2] });

        bool isMatching{ m_DrawCloneStore.IsMatchByContent() };
        if (ImGui::Checkbox("Clone: match by content", &isMatching)) m_DrawCloneStore.SetMatchByContent(isMatching);
        StatusGuiService::ShowTooltip("On: a palette written near the target is the target's only if its entries are the skins (the node matrix times the inverse of the model) "
            "of a palette list of its model. Off: any palette written near the target, as in the first version of the clone.");

        const std::array<PaletteSource, 2> sources{ PaletteSource::Engine, PaletteSource::Mirror };
        const std::string_view current{ DescribePaletteSource(m_DrawCloneStore.GetPaletteSource()) };
        if (ImGui::BeginCombo("Clone: palette source", current.data()))
        {
            for (const PaletteSource source : sources)
            {
                const std::string_view name{ DescribePaletteSource(source) };
                if (ImGui::Selectable(name.data(), source == m_DrawCloneStore.GetPaletteSource())) m_DrawCloneStore.SetPaletteSource(source);
            }
            ImGui::EndCombo();
        }
        StatusGuiService::ShowTooltip("Engine: the clone moves the palette the engine wrote. Mirror: the clone writes the skins computed from the matrices of the target in "
            "the object table (one tick old, so it can be a little jerky next to the original). Needs the match by content.");

        const std::array<TargetReadPoint, 2> points{ TargetReadPoint::Present, TargetReadPoint::FirstWrite };
        const std::string_view currentPoint{ DescribeTargetReadPoint(m_DrawCloneStore.GetReadPoint()) };
        if (ImGui::BeginCombo("Clone: read target at", currentPoint.data()))
        {
            for (const TargetReadPoint point : points)
            {
                const std::string_view name{ DescribeTargetReadPoint(point) };
                if (ImGui::Selectable(name.data(), point == m_DrawCloneStore.GetReadPoint())) m_DrawCloneStore.SetReadPoint(point);
            }
            ImGui::EndCombo();
        }
        StatusGuiService::ShowTooltip("When the clone reads the mirror, the slot and the skins of the target. Present: at the frame boundary, so they are the ones of the "
            "frame that ended. First palette write: again at the first palette write of the frame that is drawn, with the context of the render thread at that moment, "
            "which is what the draws of that frame read.");

        if (ImGui::Button("Dump palette map (one frame)")) m_DrawCloneStore.RequestDump();
        StatusGuiService::ShowTooltip("Writes the objects of the set (the target and its children), their models, the matrices and skins of the target and every palette "
            "written near the set in one frame, with the closest node of each entry and its place on the segment of the slot, to a file in the Captures folder of the "
            "Artemis folder. The clone must be running.");

        const DrawCloneStatus status{ m_DrawCloneStore.GetStatus() };
        const std::string_view state{ DescribeCloneState(status.State) };
        ImGui::TextDisabled("clone %.*s: %u palette buffers known", static_cast<int>(state.size()), state.data(), status.KnownBuffers);
        ImGui::TextDisabled("palette writes per frame: near %.1f, far %.1f, unknown %.1f", status.WritesNear, status.WritesFar, status.WritesUnknown);
        ImGui::TextDisabled("draws cloned per frame %.1f (emitted %.1f, over the cap %.1f), stale near %.1f, not indexed with a palette near %.1f", status.Cloned,
            status.Emitted, status.SkippedByCap, status.StaleNear, status.NonIndexedNear);
        ImGui::TextDisabled("clone cpu per frame %.0f us, per emitted draw %.2f us, interval between Present %.2f ms", status.CloneMicroseconds, status.MicrosecondsPerClone,
            status.PresentMilliseconds);

        for (const PassAverage& pass : status.Passes)
        {
            const std::string name{ DescribePassMark(pass.Mark) };
            ImGui::TextDisabled("  pass %s: %.1f draws per frame", name.c_str(), pass.Draws);
        }

        const std::string_view mode{ DescribeModeStatus(status.Mode.Status) };
        ImGui::TextDisabled("model of the target: %.*s, tag %#x, flags %#x, nodes %u (mirror %u), node maps %s, meshes %u", static_cast<int>(mode.size()), mode.data(),
            status.Mode.Tag, status.Mode.Flags, status.Mode.NodeCount, status.Mode.MirrorNodes, status.Mode.HasNodeMaps ? "yes" : "no", status.Mode.MeshCount);

        std::string lists{};
        for (const ListSummary& list : status.Mode.Lists) lists += std::format(" {}:{}", list.Mesh, list.Count);
        if (!lists.empty()) ImGui::TextDisabled("palette lists (mesh:matrices):%s", lists.c_str());

        ImGui::TextDisabled("writes near per frame: matched %.1f, unmatched %.1f, without own data %.1f. Draws not cloned for lack of a list %.1f", status.MatchedWrites,
            status.UnmatchedWrites, status.FallbackWrites, status.NoListDraws);
        ImGui::TextDisabled("match without slot (against the mirror, wide tolerance) %.1f, short list rejected %.1f", status.MatchedWithoutSlot, status.ShortListRejected);

        for (const ObjectSummary& object : status.Objects)
        {
            const std::string_view objectMode{ DescribeModeStatus(object.Status) };
            ImGui::TextDisabled("  object %#x: model %#x (%.*s), nodes %u, slot %s, writes matched per frame %.1f", object.Handle, object.Tag, static_cast<int>(objectMode.size()),
                objectMode.data(), object.NodeCount, object.HasSlot ? "yes" : "no", object.Writes);
        }

        std::string sizes{};
        for (std::size_t index{ 0 }; index < status.Matches.size() && index < k_MatchBins; ++index) sizes += std::format(" {}:{:.1f}", status.Matches[index].Count, status.Matches[index].Times);
        if (!sizes.empty()) ImGui::TextDisabled("matches per frame by matrices:%s", sizes.c_str());

        ImGui::TextDisabled("match error (engine palette vs the segment of the slot, or the mirror skin without one): translation max %.3f mean %.3f wu, rotation max %.3f mean %.3f", status.MaxTranslationError,
            status.MeanTranslationError, status.MaxRotationError, status.MeanRotationError);
        ImGui::TextDisabled("identification cpu per frame %.1f us, per identified write %.2f us", status.IdentifyMicroseconds, status.IdentifyMicrosecondsPerWrite);
        ImGui::TextDisabled("late read: node 0 moved since Present mean %.3f max %.3f wu. Frames with it %u, late read failed %u, object table changed %u, state bytes 0 / 1 changed %u",
            status.LateDistanceMean, status.LateDistanceMax, status.LateFrames, status.LateFailedFrames, status.TableChangedFrames, status.StateChangedFrames);
        if (!status.DumpPath.empty()) ImGui::TextDisabled("dump: %s", status.DumpPath.c_str());
    }

    auto ViewerUIService::DrawPuppetProbe() -> void
    {
        ImGui::SeparatorText("Puppet probe (temporary)");

        if (ImGui::Button("Puppet: spawn 1")) m_PuppetRequestStore.AddSpawns(1);
        StatusGuiService::ShowTooltip("Puppets copy the player the Viewer follows. With nobody observed, that is the first local player. A source inside a vehicle is ignored.");

        ImGui::SameLine();
        if (ImGui::Button("Puppet: spawn 10")) m_PuppetRequestStore.AddSpawns(10);

        ImGui::SameLine();
        if (ImGui::Button("Puppet: spawn until fail")) m_PuppetRequestStore.RequestSpawnUntilFail();
        StatusGuiService::ShowTooltip("Creates one puppet per frame until the engine refuses one or the probe limit is reached, then logs what ran out. Delete all stops it.");

        float offset{ m_PuppetRequestStore.GetOffset() };
        if (ImGui::SliderFloat("Puppet: offset (wu)", &offset, k_OffsetMin, k_OffsetMax, "%.2f")) m_PuppetRequestStore.SetOffset(offset);

        bool isPhysicsOff{ m_PuppetRequestStore.IsPhysicsOff() };
        if (ImGui::Checkbox("Puppet: physics off", &isPhysicsOff)) m_PuppetRequestStore.SetPhysicsOff(isPhysicsOff);

        bool isNoWeapon{ m_PuppetRequestStore.IsNoWeapon() };
        if (ImGui::Checkbox("Puppet: no weapon", &isNoWeapon)) m_PuppetRequestStore.SetNoWeapon(isNoWeapon);
        StatusGuiService::ShowTooltip("Deletes the children of each puppet (its weapon) right after it is created, to measure what a puppet costs with and without it.");

        bool isMatrixWrite{ m_PuppetRequestStore.IsMatrixWrite() };
        if (ImGui::Checkbox("Puppet: write matrices", &isMatrixWrite)) m_PuppetRequestStore.SetMatrixWrite(isMatrixWrite);

        // RE-G1e: what is written in the slots of the interpolation buffer. Valid makes the render interpolate the puppets as it does the player.
        const char* const slotModes[]{ "Off", "Matrices", "Valid" };
        int slotMode{ static_cast<int>(m_PuppetRequestStore.GetRenderSlotMode()) };
        if (ImGui::Combo("Puppet: render slot", &slotMode, slotModes, static_cast<int>(k_RenderSlotModeCount))) m_PuppetRequestStore.SetRenderSlotMode(ChooseRenderSlotMode(slotMode));
        StatusGuiService::ShowTooltip("Off leaves the slot alone. Matrices writes the matrices only in a slot that is already the puppet's. Valid copies the two slots of the source after each simulation and marks the slot valid, so the render interpolates the puppet.");

        // RE-G1d: where the matrices are copied again. The copy at the end of each tick is always done.
        const char* const writePoints[]{ "tick end", "after sim" };
        int writePoint{ static_cast<int>(m_PuppetRequestStore.GetWritePoint()) };
        if (ImGui::Combo("Puppet: write point", &writePoint, writePoints, 2)) m_PuppetRequestStore.SetWritePoint(static_cast<PuppetWritePoint>(writePoint));
        StatusGuiService::ShowTooltip("After sim copies the matrices, origin, sphere and appearance again right after the simulation of the frame returned, besides the copy at the end of each tick.");

        bool isFreezeUpdate{ m_PuppetRequestStore.IsFreezeUpdate() };
        if (ImGui::Checkbox("Puppet: freeze update", &isFreezeUpdate)) m_PuppetRequestStore.SetFreezeUpdate(isFreezeUpdate);
        StatusGuiService::ShowTooltip("Clears the update bit (0x04 of entry + 2) of every puppet before the ticks of each frame, so the engine does not recompute its matrices.");

        bool isCopyAppearance{ m_PuppetRequestStore.IsCopyAppearance() };
        if (ImGui::Checkbox("Puppet: copy appearance", &isCopyAppearance)) m_PuppetRequestStore.SetCopyAppearance(isCopyAppearance);

        if (ImGui::Button("Puppet: delete all")) m_PuppetRequestStore.RequestDeleteAll();

        const auto status{ m_PuppetStatusStore.Get() };
        ImGui::TextDisabled("alive %u / asked %u, created %u, failed %u, writes/tick %u, faults %u, write %.1f us", status.Alive, status.Requested,
            status.Created, status.Failed, status.WritesPerTick, status.Faults, static_cast<double>(status.WriteNanoseconds) / 1000.0);
        ImGui::TextDisabled("render slots written %llu, skipped: no buffer %llu, no state %llu, inside tick %llu, foreign %llu, invalid %llu", status.SlotsWritten,
            status.SlotsNoBuffer, status.SlotsInactive, status.SlotsInsideTick, status.SlotsForeign, status.SlotsInvalid);
        ImGui::TextDisabled("slot write: %u puppets, %.1f us, %llu bytes per tick, source invalid %llu, inside tick %llu", status.SlotPuppets,
            static_cast<double>(status.SlotNanoseconds) / 1000.0, status.SlotBytes, status.SlotsSourceInvalid, status.SlotsInsideTick);
        const auto budget{ m_PuppetStatusStore.GetBudget() };
        const std::string table{ budget.HasTable ? std::format("{} / {}", budget.TableUsed, budget.TableCapacity) : std::string{ "-" } };
        const std::string pool{ budget.HasPool ? std::format("{} bytes (last puppet took {} with weapon, kept {})", budget.PoolFree, budget.PoolDeltaCreated, budget.PoolDeltaKept)
            : std::string{ "-" } };
        const std::string havok{ budget.HasHavok ? std::format("{} / {}", budget.HavokUsed, budget.HavokCapacity) : std::string{ "-" } };
        ImGui::TextDisabled("budget: object table %s, pool free %s, Havok %s", table.c_str(), pool.c_str(), havok.c_str());
        if (budget.Failure != PuppetFailure::None)
        {
            const std::string_view failure{ DescribeFailure(budget.Failure) };
            ImGui::TextDisabled("last failure: %.*s", static_cast<int>(failure.size()), failure.data());
        }

        ImGui::TextDisabled("appearance blocks copied %llu, skipped %llu", status.AppearanceCopied, status.AppearanceSkipped);
        ImGui::TextDisabled("update held for %u puppets, set again by the engine %llu times", status.FrozenPuppets, status.FreezeRestored);

        // RE-G1c: what the thread that draws reads, with or without puppets (the baseline of the map). -1 is a value that could not be read.
        const auto render{ m_RenderProbeStore.Get() };
        ImGui::TextDisabled("render context %s: state %u %u %u (render) / %u %u %u (game), table %llX / %llX", RelationName(render.Relation),
            render.Render.State[0], render.Render.State[1], render.Render.State[2], render.Game.State[0], render.Game.State[1], render.Game.State[2],
            static_cast<unsigned long long>(render.Render.Table), static_cast<unsigned long long>(render.Game.Table));
        ImGui::TextDisabled("pose interpolation %u, skinning stamp %u, interpolation buffer %s", render.Globals.PoseInterpolation, render.Globals.SkinningStamp,
            render.Globals.HasInterpolationBuffer ? "yes" : "no");
        ImGui::TextDisabled("first puppet %08X: flags %08X %08X, slot owners %08X %08X %08X %08X", render.Puppet.Handle, render.Puppet.Flags, render.Puppet.FlagsSecond,
            render.Puppet.Owner[0], render.Puppet.Owner[1], render.Puppet.Owner[2], render.Puppet.Owner[3]);
        const auto& interpolation{ render.Interpolation };
        ImGui::TextDisabled("render would interpolate %u of %u puppets%s", interpolation.Counts[static_cast<std::size_t>(InterpolationBlock::None)], interpolation.Puppets,
            interpolation.IsRead ? "" : " (not read)");
        for (std::size_t block{ 1 }; block < k_InterpolationBlockCount; ++block)
        {
            if (interpolation.Counts[block] != 0)
            {
                const std::string_view name{ DescribeInterpolationBlock(static_cast<InterpolationBlock>(block)) };
                ImGui::TextDisabled("  not interpolated, %.*s: %u", static_cast<int>(name.size()), name.data(), interpolation.Counts[block]);
            }
        }

        if (interpolation.HasVectors)
        {
            const auto& own{ interpolation.PuppetVectors };
            const auto& from{ interpolation.SourceVectors };
            for (std::size_t vector{ 0 }; vector < own.size(); ++vector)
            {
                ImGui::TextDisabled("  slot vec3 %zu: puppet (%.2f %.2f %.2f), source (%.2f %.2f %.2f)", vector, own[vector].X, own[vector].Y, own[vector].Z,
                    from[vector].X, from[vector].Y, from[vector].Z);
            }
        }

        const auto& mirror{ render.Mirror };
        ImGui::TextDisabled("mirror first node %s (%.2f %.2f %.2f), game %s (%.2f %.2f %.2f), source %s (%.2f %.2f %.2f)", mirror.Mirror.IsRead ? "read" : "none",
            mirror.Mirror.First.X, mirror.Mirror.First.Y, mirror.Mirror.First.Z, mirror.Game.IsRead ? "read" : "none", mirror.Game.First.X, mirror.Game.First.Y, mirror.Game.First.Z,
            mirror.Source.IsRead ? "read" : "none", mirror.Source.First.X, mirror.Source.First.Y, mirror.Source.First.Z);
        ImGui::TextDisabled("mirror head node (%.2f %.2f %.2f), game (%.2f %.2f %.2f), source (%.2f %.2f %.2f), delta (%.2f %.2f %.2f)", mirror.Mirror.Head.X, mirror.Mirror.Head.Y,
            mirror.Mirror.Head.Z, mirror.Game.Head.X, mirror.Game.Head.Y, mirror.Game.Head.Z, mirror.Source.Head.X, mirror.Source.Head.Y, mirror.Source.Head.Z,
            mirror.Delta.X, mirror.Delta.Y, mirror.Delta.Z);
        ImGui::TextDisabled("mirror to game: first %.3f, head %.3f. game to source + delta: first %.3f, head %.3f", mirror.Distances.MirrorGameFirst, mirror.Distances.MirrorGameHead,
            mirror.Distances.GameExpectedFirst, mirror.Distances.GameExpectedHead);
        ImGui::TextDisabled("frame cache used: last %d (scene %lld, present %lld), max of %zu frames %d, near the limit %zu, list full %zu", render.Last.Used,
            UsedOf(render.Scene), UsedOf(render.Present), render.Window.Frames, render.Window.MaxUsed, render.Window.NearLimitFrames, render.Window.ListFullFrames);
        ImGui::TextDisabled("objects to draw: last %d of %d, max %d", render.Last.ObjectCount, render.Present.ObjectCapacity, render.Window.MaxObjects);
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