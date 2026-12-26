module;

#include "External/imgui/imgui.h"

module DevTools.Workbench.Director.System;

import Common.Math.Type;
import DevTools.Gui.Widget.System;
import DevTools.Viewer.Options.Type;
import DevTools.Viewer.Camera.Type;
import DevTools.Viewer.Director.System;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Theater.System;
import DevTools.Workbench.Options.System;
import std;

namespace
{
    using DevTools::Gui::Widget::System::StatusGuiService;
    using DevTools::Viewer::Options::Type::Flag;
    using DevTools::Viewer::Options::Type::Group;
    using DevTools::Viewer::Options::Type::Layer;
    using DevTools::Viewer::Options::Type::Scalar;
    using DevTools::Viewer::Camera::Type::Mode;
    using DevTools::Viewer::Director::Type::CuePhase;
    using DevTools::Viewer::Director::Type::DirectorFile;
    using DevTools::Viewer::Director::Type::DirectorFileInfo;
    using DevTools::Viewer::Director::Type::DirectorStatus;
    using DevTools::Viewer::Director::Type::FollowFrame;
    using DevTools::Viewer::Director::Type::GhostChoice;
    using DevTools::Viewer::Director::Type::GhostPhase;
    using DevTools::Viewer::Director::Type::GhostPick;
    using DevTools::Viewer::Director::Type::ImportCount;
    using DevTools::Viewer::Director::Type::KeyPace;
    using DevTools::Viewer::Director::Type::KeyRequest;
    using DevTools::Viewer::Director::Type::MoverKind;
    using DevTools::Viewer::Director::Type::MoverLibrary;
    using DevTools::Viewer::Director::Type::PathFile;
    using DevTools::Viewer::Director::Type::PathLibrary;
    using DevTools::Viewer::Director::Type::PathSpace;
    using DevTools::Viewer::Director::Type::FollowPreset;
    using DevTools::Viewer::Director::Type::FollowRole;
    using DevTools::Viewer::Director::Type::Sequence;
    using DevTools::Viewer::Director::Type::Shot;
    using DevTools::Viewer::Director::Type::ShotEnd;
    using DevTools::Viewer::Director::Type::ShotChase;
    using DevTools::Viewer::Director::Type::ShotEndKind;
    using DevTools::Viewer::Director::Type::ShotFloat;
    using DevTools::Viewer::Director::Type::ShotKey;
    using DevTools::Viewer::Director::Type::ShotKind;
    using DevTools::Viewer::Director::Type::ShotMark;
    using DevTools::Viewer::Director::Type::ShotPath;
    using DevTools::Viewer::Director::Type::ShotRail;
    using DevTools::Viewer::Director::Type::ShotScene;
    using DevTools::Viewer::Director::Type::ShotSubject;
    using DevTools::Viewer::Director::Type::SubjectKey;
    using DevTools::Viewer::Director::Type::SubjectTrack;
    using DevTools::Viewer::Director::Type::TrackStatus;
    using DevTools::Viewer::Director::Type::TrackUser;
    using DevTools::Viewer::Director::State::DirectorStore;
    using DevTools::Viewer::Director::State::TrackStore;
    using DevTools::Viewer::Director::System::AddShot;
    using DevTools::Viewer::Director::System::AddToSequence;
    using DevTools::Viewer::Director::System::ApplyFollowPreset;
    using DevTools::Viewer::Director::System::DefaultShotName;
    using DevTools::Viewer::Director::System::DeleteSequence;
    using DevTools::Viewer::Director::System::DescribeGhost;
    using DevTools::Viewer::Director::System::DescribeShotProgress;
    using DevTools::Viewer::Director::System::DoesShotNeedAgent;
    using DevTools::Viewer::Director::System::DoesShotNeedFlags;
    using DevTools::Viewer::Director::System::FindSequence;
    using DevTools::Viewer::Director::System::FitGhostChoice;
    using DevTools::Viewer::Director::System::FitMark;
    using DevTools::Viewer::Director::System::GhostEndSeconds;
    using DevTools::Viewer::Director::System::GhostPickName;
    using DevTools::Viewer::Director::System::GhostScopeOf;
    using DevTools::Viewer::Director::System::GhostStartSeconds;
    using DevTools::Viewer::Director::System::GhostSubject;
    using DevTools::Viewer::Director::System::IsGhostChosen;
    using DevTools::Viewer::Director::System::ImportSequence;
    using DevTools::Viewer::Director::System::ImportShots;
    using DevTools::Viewer::Director::System::ListDirectorMaps;
    using DevTools::Viewer::Director::System::PickGhost;
    using DevTools::Viewer::Director::System::ReadDirectorMap;
    using DevTools::Viewer::Theater::System::ApplyHold;
    using DevTools::Viewer::Theater::Type::k_MaxSpeed;
    using DevTools::Viewer::Theater::Type::k_MinSpeed;
    using DevTools::Viewer::Theater::Type::LoadedRuns;
    using DevTools::Viewer::Theater::Type::TheaterControls;
    using DevTools::Viewer::Theater::Type::TheaterHold;
    using DevTools::Viewer::Theater::Type::TheaterPlayback;
    using DevTools::Viewer::Theater::Type::UpdateRange;
    using DevTools::Viewer::Director::System::FindShotIndex;
    using DevTools::Viewer::Director::System::MakeTopDownShot;
    using DevTools::Viewer::Director::System::MoveInSequence;
    using DevTools::Viewer::Director::System::MoveShot;
    using DevTools::Viewer::Director::System::NewSequence;
    using DevTools::Viewer::Director::System::PutSoloShot;
    using DevTools::Viewer::Director::System::RemoveFromSequence;
    using DevTools::Viewer::Director::System::RemoveShot;
    using DevTools::Viewer::Director::System::RenameSequence;
    using DevTools::Viewer::Director::System::SanitizeName;
    using DevTools::Viewer::Director::System::PathLength;
    using DevTools::Viewer::Director::System::MoverKeyOf;
    using DevTools::Viewer::Director::System::MoverKindName;
    using DevTools::Viewer::Director::System::ShotTypeName;
    using DevTools::Viewer::Director::System::SubjectOf;
    using DevTools::Workbench::Options::System::OptionsUIService;

    using Common::Math::Type::k_DegreesPerRadian;
    using DevTools::Viewer::Director::Type::k_DefaultMapKey;
    using DevTools::Viewer::Director::Type::k_DefaultShotRounds;
    using DevTools::Viewer::Director::Type::k_DefaultShotSeconds;
    using DevTools::Viewer::Director::Type::k_FollowMaxElevation;
    using DevTools::Viewer::Director::Type::k_FollowPresets;
    using DevTools::Viewer::Director::Type::k_MaxChaseDistance;
    using DevTools::Viewer::Director::Type::k_MaxChaseLag;
    using DevTools::Viewer::Director::Type::k_MaxFloatDegrees;
    using DevTools::Viewer::Director::Type::k_MaxFloatDistance;
    using DevTools::Viewer::Director::Type::k_MaxFloatSeconds;
    using DevTools::Viewer::Director::Type::k_MaxFovDegrees;
    using DevTools::Viewer::Director::Type::k_MaxKeySeconds;
    using DevTools::Viewer::Director::Type::k_MaxRailDistance;
    using DevTools::Viewer::Director::Type::k_MaxRailSmooth;
    using DevTools::Viewer::Director::Type::k_MaxSceneSeconds;
    using DevTools::Viewer::Director::Type::k_MaxShotKeys;
    using DevTools::Viewer::Director::Type::k_MinChaseDistance;
    using DevTools::Viewer::Director::Type::k_MinFloatSeconds;
    using DevTools::Viewer::Director::Type::k_MinFovDegrees;
    using DevTools::Viewer::Director::Type::k_MinKeyGapSeconds;
    using DevTools::Viewer::Director::Type::k_ForgeWorldMax;
    using DevTools::Viewer::Director::Type::k_ForgeWorldMin;
    using DevTools::Viewer::Director::Type::k_MinRailSmooth;

    constexpr std::size_t k_NameBufferSize{ 64 };
    constexpr float k_MaxShotSeconds{ 600.0f };
    constexpr int k_MaxShotRounds{ 20 };
    constexpr float k_MaxPathSeconds{ 100000.0f };

    // The field of view a shot gets when the one of the game is not known, near the default of the game.
    constexpr float k_DefaultFovDegrees{ 49.0f };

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

    // What a row of the library carries while it is dragged.
    struct DragShot
    {
        std::uint32_t Id{ 0 };
        std::size_t Index{ 0 };
    };

    // return: What the panel says of the cue of the shot that plays, empty without one.
    auto CueText(const DirectorStatus& status) -> std::string_view
    {
        switch (status.Cue)
        {
        case CuePhase::None: return "";
        case CuePhase::Jumping: return "going to its start, waiting for the poses";
        case CuePhase::Still: return "still, about to run";
        case CuePhase::Running: return "running from its start";
        case CuePhase::Done: return "retake done: F8 repeats it, F7 lets the camera and the clock go";
        }

        return "";
    }

    // return: What the reader of the tracks of the ghosts is at, empty with every track read or none wanted.
    auto TrackText(const TrackStatus& status) -> std::string
    {
        const std::size_t done{ status.Ready + status.Failed + status.WaitingForMap };
        if (status.Wanted > done) return std::format("reading the ghosts to follow: {} of {}", status.Ready, status.Wanted);
        if (status.WaitingForMap > 0) return std::format("{} ghosts to follow wait for the map they were recorded on", status.WaitingForMap);
        if (status.Failed > 0) return std::format("{} ghosts cannot be followed: {}", status.Failed, status.Reason);

        return {};
    }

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
}

namespace DevTools::Workbench::Director::System
{
    DirectorUIService::DirectorUIService(OptionsStore& optionsStore, CameraStore& cameraStore, DirectorStore& directorStore, const TheaterStore& theaterStore,
        const TrackStore& trackStore, const PathStore& pathStore, const AnimatorStore& animatorStore, const ClockStore& clockStore) :
        m_OptionsStore(optionsStore), m_CameraStore(cameraStore), m_DirectorStore(directorStore), m_TheaterStore(theaterStore), m_TrackStore(trackStore),
        m_PathStore(pathStore), m_AnimatorStore(animatorStore), m_ClockStore(clockStore)
    {
    }

    auto DirectorUIService::Draw() -> void
    {
        if (ImGui::BeginChild("DirectorScroll", ImVec2(0, 0), false))
        {
            const DirectorStatus status{ m_DirectorStore.GetStatus() };
            this->DrawPlayback(status);

            OptionsUIService::DrawFlag(m_OptionsStore, Flag::DirectorAutoPlay);
            OptionsUIService::DrawScalars(m_OptionsStore, Group::Director, Layer::Count);

            const DirectorFile file{ m_DirectorStore.CopyFile() };
            this->DrawAddButtons(file);
            this->DrawSequences(file, status);
            this->DrawLibrary(file, status);
            this->DrawImport(file);
        }

        ImGui::EndChild();
    }

    auto DirectorUIService::DrawPlayback(const DirectorStatus& status) -> void
    {
        const bool isActive{ m_CameraStore.IsActive() };
        const DirectorFileInfo info{ m_DirectorStore.GetFileInfo() };

        // Playing needs the Viewer: a stop is always possible.
        ImGui::BeginDisabled(!isActive && !status.IsPlaying);
        if (ImGui::Button(status.IsPlaying ? "Stop (F7)" : "Play (F7)")) m_DirectorStore.RequestTogglePlay();
        ImGui::EndDisabled();

        ImGui::SameLine();
        if (ImGui::Button("Retake (F8)")) this->Retake(0);
        StatusGuiService::ShowTooltip("Plays the shot that plays, or the last one, again: the camera in its place, the clock of the theater at the start of the shot "
            "(its mark, else where it started if it is playing, else where the clock is), the poses there, one second still, and it runs. It stays at the last frame until F8 again, an arrow (goes on with "
            "the sequence) or F7. Meanwhile the pause, the speed, the loop and the real time of the theater are the director's, and then yours again. With no "
            "runs loaded it does the same in real time. Turns the Viewer on.");
        ImGui::SameLine();

        const std::string playing{ status.SequenceName.empty() ? std::string{ "all shots" } : status.SequenceName };

        const ImVec4 warningColor{ 1.0f, 0.6f, 0.0f, 1.0f };
        if (!status.IsPlaying) ImGui::TextDisabled(isActive ? "stopped" : "activate the Viewer (F4) to play");
        else if (status.IsHolding && status.Ghost) ImGui::TextColored(warningColor, "%s: waiting for its ghost", playing.c_str());
        else if (status.IsHolding && !status.MoveProblem.empty()) ImGui::TextColored(warningColor, "%s: shot %zu/%zu has no picture", playing.c_str(), status.Index + 1, status.Count);
        else if (status.IsHolding) ImGui::TextColored(warningColor, "%s: waiting for a shot it can play", playing.c_str());
        else ImGui::Text("%s: shot %zu/%zu, %s", playing.c_str(), status.Index + 1, status.Count,
            DescribeShotProgress(status.End, static_cast<double>(status.ElapsedSeconds), status.RoundChanges).c_str());

        if (!status.MoveProblem.empty())
        {
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextColored(warningColor, "%s", status.MoveProblem.c_str());
            ImGui::PopTextWrapPos();
        }
        if (status.FovDegrees)
        {
            const std::optional<float> seen{ m_CameraStore.GetGameFov() };
            const std::string drawn{ seen ? std::format("{:.1f}", *seen * k_DegreesPerRadian) : std::string{ "?" } };
            if (status.IsFovIgnored) ImGui::TextColored(warningColor, "field of view: %.1f asked, the game ignores it (%s)", *status.FovDegrees, drawn.c_str());
            else ImGui::TextDisabled("field of view: %.1f asked, %s seen", *status.FovDegrees, drawn.c_str());
        }

        if (status.IsTheaterClock) ImGui::TextDisabled("clock: the theater");
        if (!status.SceneActor.empty()) ImGui::TextDisabled("clock: the clip of %s", status.SceneActor.c_str());
        if (status.Ghost)
        {
            const bool isSeen{ status.Ghost->Phase == GhostPhase::Playing && !status.Ghost->IsFlagUnknown };
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextColored(isSeen ? ImGui::GetStyleColorVec4(ImGuiCol_Text) : warningColor, "%s", DescribeGhost(*status.Ghost).c_str());
            ImGui::PopTextWrapPos();
        }
        if (status.IsPlaying && status.End.Kind == ShotEndKind::Rounds && m_TheaterStore.GetPlayback().Length > 0.0)
        {
            ImGui::TextColored(warningColor, "rounds do not end a shot with ghosts loaded, use the arrows");
        }
        if (const std::string tracks{ TrackText(m_TrackStore.GetStatus(TrackUser::Director)) }; !tracks.empty()) ImGui::TextColored(warningColor, "%s", tracks.c_str());
        if (const std::string_view cue{ CueText(status) }; !cue.empty()) ImGui::TextUnformatted(cue.data(), cue.data() + cue.size());

        StatusGuiService::ShowTooltip("Plays the sequence of this map (or all its enabled shots when none is active) one shot after the other, in real time, or by the clock "
            "of the theater while it has runs loaded: its speed, pause, time slider and loop move the shots too. "
            "Each shot is a pose of the free camera, an orbit or the first person view of the next Artemis bot, and ends by seconds, by rounds or never (hold). "
            "Stopping leaves the free camera where it was, or the game camera after a POV shot. Left and right arrows go to the previous and next shot while "
            "it plays (otherwise they change the player). Deactivating the Viewer (F4) stops it.");

        ImGui::Text("Map: %s", info.MapKey.empty() ? "?" : info.MapKey.c_str());
        ImGui::TextDisabled("%s", info.Path.empty() ? "(no file)" : info.Path.c_str());
        ImGui::TextDisabled("%s", info.Message.c_str());
    }

    auto DirectorUIService::DrawAddButtons(const DirectorFile& file) -> void
    {
        const bool isFree{ m_CameraStore.GetMode() == Mode::Free };

        ImGui::BeginDisabled(!isFree);
        if (ImGui::Button("Add Fixed")) m_DirectorStore.RequestAddFixed();
        StatusGuiService::ShowTooltip("Saves the pose of the free camera as a shot. Same as the Insert key. Only in Free mode.");

        ImGui::SameLine();
        if (ImGui::Button("Add Orbit")) m_DirectorStore.RequestAddOrbit();
        StatusGuiService::ShowTooltip("Saves an orbit that starts where the free camera is and turns around the point it looks at, at the speed above. Only in Free mode.");
        ImGui::EndDisabled();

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
            "It is skipped while there is no live bot, and while the theater has runs loaded.");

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
            "With runs loaded in the theater it follows a ghost, the one its row says, and never a bot. It is skipped while there is nobody to follow, and the camera "
            "does not go through the walls of the map.");

        ImGui::SameLine();

        // note: Without the name of the map the file is the one every map without a name shares, and it is of the user.
        const std::string mapKey{ m_DirectorStore.GetFileInfo().MapKey };
        ImGui::BeginDisabled(mapKey.empty() || mapKey == k_DefaultMapKey);
        if (ImGui::Button("Add top-down"))
        {
            const std::uint32_t id{ m_DirectorStore.AllocateShotId() };
            const float fov{ m_OptionsStore.GetScalar(Scalar::TopDownFov) };

            m_DirectorStore.Edit([id, fov](DirectorFile& edited) {
                PutSoloShot(edited, MakeTopDownShot(k_ForgeWorldMin, k_ForgeWorldMax, fov), id);
                return true;
            });
        }

        ImGui::EndDisabled();
        StatusGuiService::ShowTooltip("Adds the shot of the match recap: all of Forge World from straight above, the same in every map variant, with the field of view above. It makes "
            "the sequence Top-down with only that shot and turns it on, so F7 plays it. Again, it puts the same shot back in its place. Not for a map without a name.");
    }

    auto DirectorUIService::DrawSequences(const DirectorFile& file, const DirectorStatus& status) -> void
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

            const std::string label{ shot ? std::format("{} {} {}{}", isCurrent ? ">" : "-", ShotTypeName(*shot), shot->Name, shot->IsEnabled ? "" : " (off)")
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

    auto DirectorUIService::AcceptIntoSequence(const std::string& sequenceName, std::size_t slot) -> void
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

    auto DirectorUIService::DrawLibrary(const DirectorFile& file, const DirectorStatus& status) -> void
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
            ImGui::TextUnformatted(std::string{ ShotTypeName(shot) }.c_str());
            if (DoesShotNeedAgent(shot.Kind))
            {
                StatusGuiService::ShowTooltip(shot.Kind == ShotKind::Follow ? "Follows the next living bot in turn, or a ghost with runs loaded; the selected agent is not stored."
                    : "Shows the next living bot in turn; the selected agent is not stored. Skipped with runs loaded.");
            }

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
            if (ImGui::SmallButton("Retake")) this->Retake(id);
            StatusGuiService::ShowTooltip("Plays only this shot from its start and stays at its last frame, also when it is off or not in the sequence.");

            ImGui::SameLine();
            if (ImGui::SmallButton("Del")) m_DirectorStore.Edit([id](DirectorFile& edited) { return RemoveShot(edited, id); });
            StatusGuiService::ShowTooltip("Deletes the shot from the library and from every sequence.");

            ImGui::PopID();
        }

        ImGui::EndTable();
    }

    auto DirectorUIService::DrawShotEnd(const Shot& shot) -> void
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

        StatusGuiService::ShowTooltip("Seconds: ends after that much time, real or of the theater with runs loaded (rounds do not cut it). Rounds: ends at the N-th round change since it started "
            "(a change in its first 3 seconds does not count, and with runs loaded in the theater none does). Hold: never ends by itself, use the arrow keys.");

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

        if (shot.Kind == ShotKind::Follow)
        {
            this->DrawFollowFields(id, shot);
            this->DrawGhost(shot);
        }
        this->DrawMove(shot);
        this->DrawMark(shot);
    }

    auto DirectorUIService::DrawMove(const Shot& shot) -> void
    {
        if (shot.Kind == ShotKind::Pov) return;

        const std::uint32_t id{ shot.Id };
        const std::string fov{ shot.FovDegrees ? std::format(", field of view {:.1f}", *shot.FovDegrees) : std::string{} };
        const std::string label{ std::format("Camera: {}{}###move", shot.Path ? std::format("path {}", shot.Path->File)
            : !shot.Keys.empty() ? std::format("{} point(s)", shot.Keys.size())
            : SubjectOf(shot) ? std::format("{} with {}", ShotTypeName(shot), SubjectOf(shot)->Name) : std::string{ "as its type" }, shot.Scene ? std::format("{}, time of {}", fov, shot.Scene->Actor) : fov) };
        if (!ImGui::TreeNode(label.c_str())) return;

        if (shot.Kind == ShotKind::Fixed)
        {
            constexpr std::array<const char*, 4> k_MoveLabels{ "Stays or points", "Path of a file", "Rail", "Chase" };
            const std::shared_ptr<const PathLibrary> library{ m_PathStore.Share() };
            const int now{ shot.Path ? 1 : shot.Rail ? 2 : shot.Chase ? 3 : 0 };

            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
            ImGui::BeginDisabled(!shot.Keys.empty());
            if (ImGui::BeginCombo("##move", k_MoveLabels[static_cast<std::size_t>(now)]))
            {
                // note: One without a name cannot be found again, so it is not offered.
                const auto scene{ m_AnimatorStore.CopyScene() };
                const auto isNamed{ [](const auto& item) { return !SanitizeName(item.Name).empty(); } };
                const auto actor{ std::ranges::find_if(scene.Actors, isNamed) };
                const auto prop{ std::ranges::find_if(scene.Props, isNamed) };
                const bool hasSubject{ SubjectOf(shot) || actor != scene.Actors.end() || prop != scene.Props.end() };
                for (int move{ 0 }; move < static_cast<int>(k_MoveLabels.size()); ++move)
                {
                    const bool canMove{ move == 0 || (move == 1 ? !library->Names.empty() : hasSubject) };
                    if (!ImGui::Selectable(k_MoveLabels[static_cast<std::size_t>(move)], move == now, canMove ? ImGuiSelectableFlags_None : ImGuiSelectableFlags_Disabled) || move == now) continue;

                    // note: The one it had goes to the other of the two, so trying both does not lose who it goes with.
                    ShotSubject subject{};
                    if (const ShotSubject* const had{ SubjectOf(shot) }) subject = *had;
                    else if (actor != scene.Actors.end()) subject.Name = SanitizeName(actor->Name);
                    else if (prop != scene.Props.end()) subject = ShotSubject{ .Kind = MoverKind::Object, .Name = SanitizeName(prop->Name) };
                    EditShot(m_DirectorStore, id, [move, &library, &subject](Shot& edited) {
                        edited.Path.reset();
                        edited.Rail.reset();
                        edited.Chase.reset();
                        if (move == 1) edited.Path = ShotPath{ .File = library->Names.front() };
                        else if (move == 2) edited.Rail = ShotRail{ .Subject = subject };
                        else if (move == 3) edited.Chase = ShotChase{ .Subject = subject };
                    });
                }
                ImGui::EndCombo();
            }
            ImGui::EndDisabled();
            StatusGuiService::ShowTooltip("Stays or points: the pose saved, and from it to the points there are. A shot with points cannot move in another way: delete them first.\nPath of a file: the camera goes along a file of the folder Director\\Paths, the same in every take.\nRail: the pose saved, moved a little with an actor or an object.\nChase: behind an actor or an object, on the side the pose saved sees it from.\nChanging it drops the numbers of the one before.");

            if (shot.Path) this->DrawPath(id, *shot.Path);
            else if (shot.Rail) this->DrawRail(shot);
            else if (shot.Chase) this->DrawChase(shot);
            else this->DrawKeys(shot);
        }

        bool isOwnFov{ shot.FovDegrees.has_value() };
        if (ImGui::Checkbox("Own field of view", &isOwnFov))
        {
            const float seen{ std::clamp(m_CameraStore.GetGameFov().value_or(k_DefaultFovDegrees / k_DegreesPerRadian) * k_DegreesPerRadian, k_MinFovDegrees, k_MaxFovDegrees) };
            EditShot(m_DirectorStore, id, [isOwnFov, seen](Shot& edited) { edited.FovDegrees = isOwnFov ? std::optional<float>{ seen } : std::nullopt; });
        }
        StatusGuiService::ShowTooltip("The vertical field of view of the picture in degrees while the shot plays. Off: the one of the file of the path, else the one of the settings of the game.");
        if (shot.FovDegrees)
        {
            float degrees{ *shot.FovDegrees };
            ImGui::SameLine();
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6.0f);
            if (ImGui::DragFloat("##fov", &degrees, 0.1f, k_MinFovDegrees, k_MaxFovDegrees, "%.1f deg", ImGuiSliderFlags_AlwaysClamp))
            {
                EditShot(m_DirectorStore, id, [degrees](Shot& edited) { edited.FovDegrees = degrees; });
            }
        }

        this->DrawFloat(shot);
        this->DrawScene(shot);
        ImGui::TreePop();
    }

    auto DirectorUIService::DrawSubject(std::uint32_t id, const ShotSubject& subject) -> void
    {
        const auto change{ [this, id](const std::function<void(ShotSubject&)>& edit)
        {
            EditShot(m_DirectorStore, id, [&edit](Shot& edited) {
                if (edited.Rail) edit(edited.Rail->Subject);
                else if (edited.Chase) edit(edited.Chase->Subject);
            });
        } };

        const std::string shown{ std::format("{} {}", MoverKindName(subject.Kind), subject.Name) };
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
        if (ImGui::BeginCombo("with", shown.c_str()))
        {
            const auto scene{ m_AnimatorStore.CopyScene() };
            const auto offer{ [&change, &subject](MoverKind kind, const std::string& name, std::uint32_t item)
            {
                if (SanitizeName(name).empty()) return;

                const std::string label{ std::format("{} {}##{}", MoverKindName(kind), name, item) };
                if (!ImGui::Selectable(label.c_str(), kind == subject.Kind && SanitizeName(name) == subject.Name)) return;

                change([kind, &name](ShotSubject& edited) { edited = ShotSubject{ .Kind = kind, .Name = SanitizeName(name) }; });
            } };
            for (const auto& actor : scene.Actors) offer(MoverKind::Actor, actor.Name, actor.Id);
            for (const auto& prop : scene.Props) offer(MoverKind::Object, prop.Name, prop.Id);
            ImGui::EndCombo();
        }
        StatusGuiService::ShowTooltip("An actor or an object of the scene of the Animator, found by its name. The camera knows its whole way before the shot starts.\nAn actor needs an object of the scene that goes with its clip. Gestures are not followed.");

        const std::shared_ptr<const MoverLibrary> library{ m_PathStore.ShareMovers() };
        if (subject.Kind == MoverKind::Actor)
        {
            const auto nodes{ library->Nodes.find(subject.Name) };
            ImGui::SameLine();
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);
            if (ImGui::BeginCombo("node", subject.Node.empty() ? "hips" : subject.Node.c_str()))
            {
                if (ImGui::Selectable("hips", subject.Node.empty())) change([](ShotSubject& edited) { edited.Node.clear(); });
                if (nodes != library->Nodes.end())
                {
                    for (std::size_t index{ 0 }; index < nodes->second.size(); ++index)
                    {
                        const std::string& node{ nodes->second[index] };
                        if (ImGui::Selectable(std::format("{}##{}", node, index).c_str(), node == subject.Node)) change([&node](ShotSubject& edited) { edited.Node = SanitizeName(node); });
                    }
                }
                ImGui::EndCombo();
            }
        }
    }

    auto DirectorUIService::DrawRail(const Shot& shot) -> void
    {
        const std::uint32_t id{ shot.Id };
        const ShotRail& rail{ *shot.Rail };
        this->DrawSubject(id, rail.Subject);

        const std::shared_ptr<const MoverLibrary> library{ m_PathStore.ShareMovers() };
        const auto file{ library->Files.find(MoverKeyOf(rail.Subject, shot.Eye)) };
        if (file != library->Files.end() && !file->second.Problem.empty()) ImGui::TextColored(ImVec4{ 1.0f, 0.6f, 0.0f, 1.0f }, "%s", file->second.Problem.c_str());

        const auto change{ [this, id](const std::function<void(ShotRail&)>& edit)
        {
            EditShot(m_DirectorStore, id, [&edit](Shot& edited) {
                if (edited.Rail) edit(*edited.Rail);
            });
        } };
        const auto drag{ [&change, &rail](const char* label, float ShotRail::* field, float speed, float low, float high, const char* format, const char* tip)
        {
            float value{ rail.*field };
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.0f);
            if (ImGui::DragFloat(label, &value, speed, low, high, format, ImGuiSliderFlags_AlwaysClamp)) change([field, value](ShotRail& edited) { edited.*field = value; });
            StatusGuiService::ShowTooltip(tip);
        } };
        drag("back", &ShotRail::Back, 0.01f, 0.0f, k_MaxRailDistance, "%.2f wu", "The farthest the camera goes back when the subject comes. 1 wu is 3 m. It brakes into it.");
        ImGui::SameLine();
        drag("ahead", &ShotRail::Ahead, 0.01f, 0.0f, k_MaxRailDistance, "%.2f wu", "The farthest the camera goes ahead when the subject goes away.");
        ImGui::SameLine();
        drag("smooth", &ShotRail::Smooth, 0.01f, k_MinRailSmooth, k_MaxRailSmooth, "%.2f s", "How much of the way is taken together: more is a calmer camera. It is never late.");
        drag("side", &ShotRail::SideShare, 0.005f, 0.0f, 1.0f, "%.2f", "How much of what the subject moves to a side the camera moves too, from 0 to 1.");
        ImGui::SameLine();
        drag("most side", &ShotRail::MaxSide, 0.005f, 0.0f, k_MaxRailDistance, "%.2f wu", "The farthest the camera goes to a side.");
        drag("up", &ShotRail::UpShare, 0.005f, 0.0f, 1.0f, "%.2f", "How much of what the subject rises the camera rises too, from 0 to 1.");
        ImGui::SameLine();
        drag("most up", &ShotRail::MaxUp, 0.005f, 0.0f, k_MaxRailDistance, "%.2f wu", "The farthest the camera rises.");

        ImGui::BeginDisabled(file == library->Files.end() || !file->second.Track);
        if (ImGui::Button("Reference: where it is now")) m_DirectorStore.RequestReference(id);
        ImGui::EndDisabled();
        StatusGuiService::ShowTooltip("With the subject at the reference the camera is just in the pose saved. Take it with the subject where it was when the pose was framed. It needs the subject drawn.");
        ImGui::SameLine();
        ImGui::BeginDisabled(!rail.Reference);
        if (ImGui::Button("The middle of its way")) change([](ShotRail& edited) { edited.Reference.reset(); });
        ImGui::EndDisabled();
        if (rail.Reference) ImGui::TextDisabled("reference: %.2f %.2f %.2f", rail.Reference->X, rail.Reference->Y, rail.Reference->Z);
        else ImGui::TextDisabled("reference: the middle of its way");
    }

    auto DirectorUIService::DrawChase(const Shot& shot) -> void
    {
        const std::uint32_t id{ shot.Id };
        this->DrawSubject(id, shot.Chase->Subject);

        const std::shared_ptr<const MoverLibrary> library{ m_PathStore.ShareMovers() };
        const auto file{ library->Files.find(MoverKeyOf(shot.Chase->Subject, shot.Eye)) };
        if (file != library->Files.end() && !file->second.Problem.empty()) ImGui::TextColored(ImVec4{ 1.0f, 0.6f, 0.0f, 1.0f }, "%s", file->second.Problem.c_str());

        float distance{ shot.Chase->Distance };
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.0f);
        if (ImGui::DragFloat("distance", &distance, 0.01f, k_MinChaseDistance, k_MaxChaseDistance, "%.2f wu", ImGuiSliderFlags_AlwaysClamp))
        {
            EditShot(m_DirectorStore, id, [distance](Shot& edited) {
                if (edited.Chase) edited.Chase->Distance = distance;
            });
        }
        StatusGuiService::ShowTooltip("How far behind the subject the camera is. 1 wu is 3 m.");

        float lag{ shot.Chase->Lag };
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.0f);
        if (ImGui::DragFloat("late", &lag, 0.005f, 0.0f, k_MaxChaseLag, "%.2f s", ImGuiSliderFlags_AlwaysClamp))
        {
            EditShot(m_DirectorStore, id, [lag](Shot& edited) {
                if (edited.Chase) edited.Chase->Lag = lag;
            });
        }
        StatusGuiService::ShowTooltip("The camera goes where the subject was these seconds before, and looks at where it is.");
    }

    auto DirectorUIService::DrawFloat(const Shot& shot) -> void
    {
        const std::uint32_t id{ shot.Id };
        bool isOn{ shot.Float.has_value() };
        if (ImGui::Checkbox("Float", &isOn)) EditShot(m_DirectorStore, id, [isOn](Shot& edited) { edited.Float = isOn ? std::optional<ShotFloat>{ ShotFloat{} } : std::nullopt; });
        StatusGuiService::ShowTooltip("A slow sway on top of the camera, as if someone held it. The same in every take.");
        if (!shot.Float) return;

        const auto change{ [this, id](const std::function<void(ShotFloat&)>& edit)
        {
            EditShot(m_DirectorStore, id, [&edit](Shot& edited) {
                if (edited.Float) edit(*edited.Float);
            });
        } };
        const auto drag{ [](const char* label, float& value, float speed, float low, float high, const char* format)
        {
            ImGui::SameLine();
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.0f);
            return ImGui::DragFloat(label, &value, speed, low, high, format, ImGuiSliderFlags_AlwaysClamp);
        } };

        ShotFloat sway{ *shot.Float };
        if (drag("##distance", sway.Distance, 0.001f, 0.0f, k_MaxFloatDistance, "%.3f wu")) change([&sway](ShotFloat& edited) { edited.Distance = sway.Distance; });
        StatusGuiService::ShowTooltip("The farthest it moves from its place. 1 wu is 3 m.");
        if (drag("##degrees", sway.Degrees, 0.01f, 0.0f, k_MaxFloatDegrees, "%.2f deg")) change([&sway](ShotFloat& edited) { edited.Degrees = sway.Degrees; });
        StatusGuiService::ShowTooltip("The farthest it turns from where it looks.");
        if (drag("##seconds", sway.Seconds, 0.05f, k_MinFloatSeconds, k_MaxFloatSeconds, "%.1f s")) change([&sway](ShotFloat& edited) { edited.Seconds = sway.Seconds; });
        StatusGuiService::ShowTooltip("How long the slowest sway takes to go and come back.");

        ImGui::SameLine();
        if (ImGui::SmallButton("Another")) change([](ShotFloat& edited) { ++edited.Seed; });
        StatusGuiService::ShowTooltip("Another sway with the same numbers.");
    }

    auto DirectorUIService::DrawScene(const Shot& shot) -> void
    {
        if (shot.Kind != ShotKind::Fixed && shot.Kind != ShotKind::Orbit) return;

        const std::uint32_t id{ shot.Id };
        const auto scene{ m_AnimatorStore.CopyScene() };

        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 9.0f);
        if (ImGui::BeginCombo("time##scene", shot.Scene ? shot.Scene->Actor.c_str() : "its own"))
        {
            if (ImGui::Selectable("its own", !shot.Scene)) EditShot(m_DirectorStore, id, [](Shot& edited) { edited.Scene.reset(); });
            for (const auto& actor : scene.Actors)
            {
                const std::string name{ SanitizeName(actor.Name) };
                if (name.empty()) continue;

                ImGui::PushID(static_cast<int>(actor.Id));
                if (ImGui::Selectable(std::format("the clip of {}", name).c_str(), shot.Scene && name == shot.Scene->Actor))
                {
                    EditShot(m_DirectorStore, id, [&name](Shot& edited) { edited.Scene = ShotScene{ .Actor = name, .StartSeconds = edited.Scene ? edited.Scene->StartSeconds : std::optional<double>{ 0.0 } }; });
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        StatusGuiService::ShowTooltip("Its own: real time, or the clock of the theater while it has runs loaded.\nThe clip of an actor: the camera, the actor and its objects go by one time, so every take is the same. The seconds of the shot are the ones of the clip, so its speed and its pause count, and the start in the theater is not used.");
        if (!shot.Scene) return;

        const auto change{ [this, id](std::optional<double> start)
        {
            EditShot(m_DirectorStore, id, [start](Shot& edited) {
                if (edited.Scene) edited.Scene->StartSeconds = start;
            });
        } };
        const auto actor{ std::ranges::find_if(scene.Actors, [&shot](const auto& other) { return SanitizeName(other.Name) == shot.Scene->Actor; }) };
        const auto clock{ actor != scene.Actors.end() ? m_ClockStore.GetClock(actor->Id) : std::nullopt };
        const std::optional<double> now{ clock ? std::optional<double>{ std::clamp(clock->Seconds, 0.0, k_MaxSceneSeconds) } : std::nullopt };

        bool isPut{ shot.Scene->StartSeconds.has_value() };
        ImGui::SameLine();
        if (ImGui::Checkbox("from##scene", &isPut)) change(isPut ? std::optional<double>{ now.value_or(0.0) } : std::nullopt);
        StatusGuiService::ShowTooltip("On: the actor is put at this second of its clip, still for one second, and the shot runs from there.\nOff: the shot goes on from where the actor is, without a stop, as the next shots of a dance do. Its retake goes back to where it started the last time.");
        if (isPut && shot.Scene->StartSeconds)
        {
            float start{ static_cast<float>(*shot.Scene->StartSeconds) };
            ImGui::SameLine();
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.0f);
            if (ImGui::DragFloat("##sceneStart", &start, 0.05f, 0.0f, static_cast<float>(k_MaxSceneSeconds), "%.2f s", ImGuiSliderFlags_AlwaysClamp)) change(static_cast<double>(start));
        }

        ImGui::BeginDisabled(!now);
        if (ImGui::SmallButton("Set start here##scene")) change(now);
        ImGui::EndDisabled();
        StatusGuiService::ShowTooltip("The shot starts at the second the actor is at now. Stop it in the Animator tab to choose it with care.");
        ImGui::SameLine();
        if (now) ImGui::TextDisabled("%s is at %.2f s", shot.Scene->Actor.c_str(), *now);
        else ImGui::TextDisabled(actor != scene.Actors.end() ? "%s was not drawn yet" : "%s is not in the scene", shot.Scene->Actor.c_str());
    }

    auto DirectorUIService::DrawKeys(const Shot& shot) -> void
    {
        const std::uint32_t id{ shot.Id };
        const bool canTake{ m_CameraStore.GetMode() == Mode::Free };
        for (std::size_t index{ 0 }; index < shot.Keys.size(); ++index)
        {
            const ShotKey& key{ shot.Keys[index] };
            const auto change{ [this, id, index](const std::function<void(ShotKey&)>& edit)
            {
                EditShot(m_DirectorStore, id, [index, &edit](Shot& edited) {
                    if (index < edited.Keys.size()) edit(edited.Keys[index]);
                });
            } };

            ImGui::PushID(static_cast<int>(index));
            ImGui::AlignTextToFramePadding();
            ImGui::Text("%zu", index + 1);

            // note: A point stays between its neighbors, so the order never changes under the mouse.
            const double low{ (index > 0 ? shot.Keys[index - 1].Seconds : 0.0) + k_MinKeyGapSeconds };
            const double high{ index + 1 < shot.Keys.size() ? shot.Keys[index + 1].Seconds - k_MinKeyGapSeconds : k_MaxKeySeconds };
            float seconds{ static_cast<float>(key.Seconds) };
            ImGui::SameLine();
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.0f);
            if (ImGui::DragFloat("##second", &seconds, 0.05f, static_cast<float>(low), static_cast<float>(high), "%.2f s", ImGuiSliderFlags_AlwaysClamp))
            {
                change([seconds, low, high](ShotKey& edited) { edited.Seconds = std::clamp(static_cast<double>(seconds), low, (std::max)(low, high)); });
            }
            StatusGuiService::ShowTooltip("The second of the shot the camera is at this point. The pose of the shot is second 0.");

            constexpr std::array<const char*, 2> k_PaceLabels{ "Stops", "Goes on" };
            int pace{ static_cast<int>(key.Pace) };
            ImGui::SameLine();
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.5f);
            if (ImGui::Combo("##pace", &pace, k_PaceLabels.data(), static_cast<int>(k_PaceLabels.size())))
            {
                change([pace](ShotKey& edited) { edited.Pace = static_cast<KeyPace>(pace); });
            }
            StatusGuiService::ShowTooltip("Stops: the camera brakes into the point and starts softly from it. Goes on: it passes without braking. The start of the shot is as its first point, so one point with Goes on is an even speed.");

            float degrees{ key.Pose.FovDegrees.value_or(0.0f) };
            ImGui::SameLine();
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.0f);
            if (ImGui::DragFloat("##fov", &degrees, 0.1f, 0.0f, k_MaxFovDegrees, key.Pose.FovDegrees ? "%.1f deg" : "same fov", ImGuiSliderFlags_AlwaysClamp))
            {
                change([degrees](ShotKey& edited) { edited.Pose.FovDegrees = degrees >= k_MinFovDegrees ? std::optional<float>{ degrees } : std::nullopt; });
            }
            StatusGuiService::ShowTooltip("The vertical field of view at this point, from 5. Under 5: the one of the point before. Ctrl and click to write it.");

            ImGui::SameLine();
            ImGui::BeginDisabled(!canTake);
            if (ImGui::SmallButton("Take view")) m_DirectorStore.RequestKey(KeyRequest{ .ShotId = id, .Index = index });
            ImGui::EndDisabled();
            StatusGuiService::ShowTooltip("Moves this point to where the free camera is now.");

            ImGui::SameLine();
            if (ImGui::SmallButton("X"))
            {
                EditShot(m_DirectorStore, id, [index](Shot& edited) {
                    if (index < edited.Keys.size()) edited.Keys.erase(edited.Keys.begin() + static_cast<std::ptrdiff_t>(index));
                });
            }
            StatusGuiService::ShowTooltip("Deletes this point.");
            ImGui::PopID();
        }

        ImGui::BeginDisabled(!canTake || shot.Keys.size() >= k_MaxShotKeys);
        if (ImGui::Button("Add a point from this view")) m_DirectorStore.RequestKey(KeyRequest{ .ShotId = id });
        ImGui::EndDisabled();
        StatusGuiService::ShowTooltip("The camera goes from the pose of the shot to where the free camera is now, 3 s after the last point. Needs the free camera of the Viewer.");

        if (!shot.Keys.empty() && shot.End.Kind == ShotEndKind::Seconds && static_cast<double>(shot.End.Value) < shot.Keys.back().Seconds)
        {
            ImGui::TextColored(ImVec4{ 1.0f, 0.6f, 0.0f, 1.0f }, "the shot ends at %.2f s, before its last point", static_cast<double>(shot.End.Value));
        }
    }

    auto DirectorUIService::DrawPath(std::uint32_t id, const ShotPath& path) -> void
    {
        const auto change{ [this, id](const std::function<void(ShotPath&)>& edit)
        {
            EditShot(m_DirectorStore, id, [&edit](Shot& edited) {
                if (edited.Path) edit(*edited.Path);
            });
        } };

        const std::shared_ptr<const PathLibrary> library{ m_PathStore.Share() };
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
        if (ImGui::BeginCombo("file##path", path.File.c_str()))
        {
            for (const std::string& name : library->Names)
            {
                if (ImGui::Selectable(name.c_str(), name == path.File)) change([&name](ShotPath& edited) { edited.File = name; });
            }
            ImGui::EndCombo();
        }

        const auto file{ library->Files.find(path.File) };
        const PathFile known{ file != library->Files.end() ? file->second : PathFile{} };
        const bool isOfActor{ known.Path && known.Path->Space == PathSpace::Actor };
        if (known.Path)
        {
            ImGui::TextDisabled("%.2f s, %zu poses, %s", PathLength(*known.Path), known.Path->Samples.size(), isOfActor ? "relative to an actor" : "in the world");
        }
        if (!known.Problem.empty()) ImGui::TextColored(ImVec4{ 1.0f, 0.6f, 0.0f, 1.0f }, "%s", known.Problem.c_str());

        if (isOfActor)
        {
            const std::string ofFile{ std::format("the one of the file ({})", known.Path->Actor.empty() ? "none" : known.Path->Actor) };
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
            if (ImGui::BeginCombo("actor##path", path.Actor.empty() ? ofFile.c_str() : path.Actor.c_str()))
            {
                if (ImGui::Selectable(ofFile.c_str(), path.Actor.empty())) change([](ShotPath& edited) { edited.Actor.clear(); });
                for (const auto& actor : m_AnimatorStore.CopyScene().Actors)
                {
                    if (SanitizeName(actor.Name).empty()) continue;

                    ImGui::PushID(static_cast<int>(actor.Id));
                    if (ImGui::Selectable(actor.Name.c_str(), SanitizeName(actor.Name) == path.Actor)) change([&actor](ShotPath& edited) { edited.Actor = SanitizeName(actor.Name); });
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }
            StatusGuiService::ShowTooltip("The actor of the scene of the Animator the path is relative to: its place on the floor and where it faces.");
        }

        float from{ static_cast<float>(path.FromSeconds) };
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6.0f);
        if (ImGui::DragFloat("from##path", &from, 0.05f, 0.0f, k_MaxPathSeconds, "%.2f s", ImGuiSliderFlags_AlwaysClamp))
        {
            change([from](ShotPath& edited) { edited.FromSeconds = static_cast<double>(from); });
        }
        StatusGuiService::ShowTooltip("The second of the file the shot starts at. Past the end of the file the camera stays at its last pose.");
    }

    auto DirectorUIService::DrawImport(const DirectorFile& file) -> void
    {
        if (!ImGui::TreeNode("Import from map")) return;

        const DirectorFileInfo info{ m_DirectorStore.GetFileInfo() };
        if (info.Path.empty())
        {
            ImGui::TextDisabled("No Artemis folder, so there are no files of other maps.");
            ImGui::TreePop();
            return;
        }

        // The file that is open is not one to import from: after a change of map the choice is made again.
        const std::filesystem::path folder{ std::filesystem::path{ info.Path }.parent_path() };
        if (m_ImportKey == info.MapKey) m_ImportKey.clear();

        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14.0f);
        if (ImGui::BeginCombo("##importMap", m_ImportKey.empty() ? "(choose a map)" : m_ImportKey.c_str()))
        {
            if (ImGui::IsWindowAppearing()) m_ImportMaps = ListDirectorMaps(folder, info.MapKey);
            for (const std::string& key : m_ImportMaps)
            {
                if (!ImGui::Selectable(key.c_str(), key == m_ImportKey)) continue;

                m_ImportKey = key;
                m_ImportFile = ReadDirectorMap(folder, key).value_or(DirectorFile{});
                m_ImportMessage.clear();
            }

            ImGui::EndCombo();
        }

        StatusGuiService::ShowTooltip("Copies shots of another map into this one. A shot with the same name and type is updated, so importing again after a change does not "
            "repeat it. Only the file of this map is written. For a split screen the field of view and the resolution must be the same in both recordings.");

        if (!m_ImportKey.empty())
        {
            // note: The import reads the file again, so what is copied is what the other map has now. It may change the lists, so it goes after them.
            std::vector<std::uint32_t> ids{};
            std::string chosen{};

            // What is here with the same name is replaced, so it is said before the click.
            const ImVec4 replaceColor{ 1.0f, 0.6f, 0.0f, 1.0f };
            const auto isHere{ [&file](const Shot& shot)
            {
                return std::ranges::any_of(file.Shots, [&shot](const Shot& own) { return own.Kind == shot.Kind && own.Name == shot.Name; });
            } };

            if (ImGui::SmallButton("All shots"))
            {
                for (const Shot& shot : m_ImportFile.Shots) ids.push_back(shot.Id);
            }
            if (const auto replaced{ std::ranges::count_if(m_ImportFile.Shots, isHere) }; replaced != 0)
            {
                ImGui::SameLine();
                ImGui::TextColored(replaceColor, "%d of %zu replace the ones of this map with the same name", static_cast<int>(replaced), m_ImportFile.Shots.size());
            }

            for (std::size_t i{ 0 }; i < m_ImportFile.Sequences.size(); ++i)
            {
                const Sequence& sequence{ m_ImportFile.Sequences[i] };
                ImGui::PushID(static_cast<int>(i));
                if (ImGui::SmallButton("Import##sequence")) chosen = sequence.Name;
                ImGui::SameLine();
                ImGui::Text("sequence %s (%zu shots)", sequence.Name.c_str(), sequence.ShotIds.size());
                const auto replaced{ std::ranges::count_if(m_ImportFile.Shots, [&](const Shot& shot) { return std::ranges::contains(sequence.ShotIds, shot.Id) && isHere(shot); }) };
                const bool isSequenceHere{ FindSequence(file, sequence.Name) != nullptr };
                if (isSequenceHere || replaced != 0)
                {
                    ImGui::SameLine();
                    ImGui::TextColored(replaceColor, "replaces %s%d shots here", isSequenceHere ? "the sequence and " : "", static_cast<int>(replaced));
                }
                ImGui::PopID();
            }

            for (const Shot& shot : m_ImportFile.Shots)
            {
                ImGui::PushID(static_cast<int>(shot.Id));
                if (ImGui::SmallButton("Import##shot")) ids.push_back(shot.Id);
                ImGui::SameLine();
                ImGui::Text("%s %s", std::string{ ShotTypeName(shot) }.c_str(), shot.Name.c_str());
                if (isHere(shot))
                {
                    ImGui::SameLine();
                    ImGui::TextColored(replaceColor, "replaces the one here");
                }
                ImGui::PopID();
            }

            if (!ids.empty() || !chosen.empty()) this->Import(folder, ids, chosen);
        }

        if (!m_ImportMessage.empty()) ImGui::TextDisabled("%s", m_ImportMessage.c_str());
        if (m_BeforeImport && m_DirectorStore.GetRevision() == m_ImportRevision && m_DirectorStore.GetLoadSerial() == m_ImportLoadSerial)
        {
            if (ImGui::SmallButton("Undo import"))
            {
                m_DirectorStore.Edit([this](DirectorFile& edited) {
                    edited = std::move(*m_BeforeImport);
                    return true;
                });
                m_BeforeImport.reset();
                m_ImportMessage = "import undone";
            }
            StatusGuiService::ShowTooltip("Puts the shots and the sequences of this map as they were before the last import. Until the next change of them.");
        }
        ImGui::TreePop();
    }

    auto DirectorUIService::Import(const std::filesystem::path& folder, const std::vector<std::uint32_t>& ids, const std::string& sequence) -> void
    {
        std::optional<DirectorFile> source{ ReadDirectorMap(folder, m_ImportKey) };
        if (!source)
        {
            m_ImportMessage = std::format("the file of {} cannot be read", m_ImportKey);
            return;
        }

        m_ImportFile = std::move(*source);

        // note: The ids are asked before the edit: the store holds its lock while it runs.
        std::vector<std::uint32_t> newIds{};
        for (std::size_t i{ 0 }; i < m_ImportFile.Shots.size(); ++i) newIds.push_back(m_DirectorStore.AllocateShotId());

        ImportCount count{};
        const bool isChanged{ m_DirectorStore.Edit([&](DirectorFile& edited) {
            DirectorFile before{ edited };
            count = sequence.empty() ? ImportShots(edited, m_ImportFile, ids, newIds) : ImportSequence(edited, m_ImportFile, sequence, newIds);
            // A sequence with no shots changes the file too.
            if (count.Added + count.Updated == 0 && (sequence.empty() || !FindSequence(m_ImportFile, sequence))) return false;

            m_BeforeImport = std::move(before);
            return true;
        }) };
        if (isChanged)
        {
            m_ImportRevision = m_DirectorStore.GetRevision();
            m_ImportLoadSerial = m_DirectorStore.GetLoadSerial();
        }
        m_ImportMessage = std::format("from {}: {} added, {} updated", m_ImportKey, count.Added, count.Updated);
    }

    auto DirectorUIService::Retake(std::uint32_t id) -> void
    {
        m_CameraStore.SetActive(true);
        m_DirectorStore.RequestRetake(id);
    }

    auto DirectorUIService::DrawMark(const Shot& shot) -> void
    {
        const std::uint32_t id{ shot.Id };
        const ShotMark& mark{ shot.Mark };
        const auto change{ [this, id](const std::function<void(ShotMark&)>& edit)
        {
            EditShot(m_DirectorStore, id, [&edit](Shot& edited) {
                edit(edited.Mark);
                edited.Mark = FitMark(edited.Kind, edited.Mark);
            });
        } };

        // A shot that chooses its ghost counts its start from the start of the run, so it is the same for whichever run it takes.
        const bool isOfRun{ IsGhostChosen(shot) };
        const std::string label{ !mark.StartSeconds ? std::format("Theater: no start{}###mark", mark.IsRealClock ? ", real clock" : "")
            : std::format("Theater: {}{:.2f} s, {}, {}{}###mark", isOfRun ? "run +" : "", *mark.StartSeconds, mark.Speed > 0.0f ? std::format("x{:.2f}", mark.Speed) : "frozen",
                mark.IsRealTime ? "real time" : "runs together", mark.IsRealClock ? ", real clock" : "") };
        if (!ImGui::TreeNode(label.c_str())) return;

        const TheaterPlayback playback{ m_TheaterStore.GetPlayback() };
        double here{ playback.Seconds };
        bool isHere{ playback.Length > 0.0 };
        if (isOfRun)
        {
            const std::optional<TheaterHold> hold{ m_TheaterStore.GetHold() };
            const TheaterControls panel{ m_TheaterStore.GetControls() };
            const bool isRealTime{ hold ? ApplyHold(*hold, panel).IsRealTime : panel.IsRealTime };
            const LoadedRuns loaded{ m_TheaterStore.GetRuns() };
            const auto run{ loaded.Runs ? PickGhost(*loaded.Runs, shot.Ghost, GhostScopeOf(shot, panel, here, m_TrackStore.GetMapId()), SubjectKey{}) : std::nullopt };
            isHere = run && here >= GhostStartSeconds(*loaded.Runs, *run, isRealTime) && here <= GhostEndSeconds(*loaded.Runs, *run, isRealTime);
            if (isHere) here -= GhostStartSeconds(*loaded.Runs, *run, isRealTime);
        }
        ImGui::BeginDisabled(!isHere);
        if (ImGui::SmallButton("Set start here"))
        {
            const std::optional<TheaterHold> hold{ m_TheaterStore.GetHold() };
            const TheaterControls panel{ m_TheaterStore.GetControls() };
            const TheaterControls now{ hold ? ApplyHold(*hold, panel) : panel };
            change([&](ShotMark& edited) {
                // A shot that had a start keeps its speed.
                if (!edited.StartSeconds && edited.Speed > 0.0f) edited.Speed = now.Speed;
                edited.IsRealTime = now.IsRealTime;
                // The range of the panel comes too, but a shot with its own keeps it.
                if (!edited.Updates && now.Updates != UpdateRange{}) edited.Updates = now.Updates;
                edited.StartSeconds = here;
            });
        }
        ImGui::EndDisabled();
        StatusGuiService::ShowTooltip(isOfRun ? "The shot starts at the second of its run the theater shows now, with its speed and its Real time, whichever run it takes when it plays. Only while that run plays."
            : "The shot starts at the second the clock of the theater has now, with its speed and its Real time. When it plays, the clock jumps there.");

        if (mark.StartSeconds)
        {
            ImGui::SameLine();
            if (ImGui::SmallButton("Clear")) change([](ShotMark& edited) { edited.StartSeconds.reset(); });
            StatusGuiService::ShowTooltip(isOfRun ? "Without a start the shot goes on from where the clock is if its ghost plays there, else from the start of its run."
                : "Without a start the shot goes on from where the clock is.");

            float start{ static_cast<float>(*mark.StartSeconds) };
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7.0f);
            if (ImGui::DragFloat("##markStart", &start, 0.05f, 0.0f, (std::numeric_limits<float>::max)(), "%.2f s", ImGuiSliderFlags_AlwaysClamp))
            {
                change([start](ShotMark& edited) { edited.StartSeconds = static_cast<double>(start); });
            }

            float speed{ mark.Speed };
            ImGui::SameLine();
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5.0f);
            if (ImGui::DragFloat("##markSpeed", &speed, 0.02f, mark.IsRealClock ? 0.0f : k_MinSpeed, k_MaxSpeed, "x%.2f", ImGuiSliderFlags_AlwaysClamp))
            {
                change([speed](ShotMark& edited) { edited.Speed = speed; });
            }
            StatusGuiService::ShowTooltip("The speed of the ghosts in this shot. With Real clock it may be 0: the ghosts stay frozen and the camera turns.");

            bool isRealTime{ mark.IsRealTime };
            ImGui::SameLine();
            if (ImGui::Checkbox("Real time##mark", &isRealTime)) change([isRealTime](ShotMark& edited) { edited.IsRealTime = isRealTime; });
            StatusGuiService::ShowTooltip("Each run when it started in the training. Off: all together from 0. The start is a second of that clock.");

            bool isOwnUpdates{ mark.Updates.has_value() };
            if (ImGui::Checkbox("Own updates", &isOwnUpdates))
            {
                change([isOwnUpdates, range = m_TheaterStore.GetControls().Updates](ShotMark& edited) {
                    edited.Updates = isOwnUpdates ? std::optional<UpdateRange>{ range } : std::nullopt;
                });
            }
            StatusGuiService::ShowTooltip("While the shot plays only the runs of these updates are shown, of the ones loaded. Off: the updates of the Theater tab.");
            if (mark.Updates)
            {
                std::array<int, 2> updates{ static_cast<int>(mark.Updates->First), static_cast<int>(mark.Updates->Last) };
                ImGui::SameLine();
                ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10.0f);
                if (ImGui::InputInt2("0 = no limit##markUpdates", updates.data()))
                {
                    change([updates](ShotMark& edited) {
                        edited.Updates = UpdateRange{ .First = static_cast<std::uint64_t>((std::max)(updates[0], 0)), .Last = static_cast<std::uint64_t>((std::max)(updates[1], 0)) };
                    });
                }
            }
        }

        if (shot.Kind == ShotKind::Orbit)
        {
            bool isRealClock{ mark.IsRealClock };
            if (ImGui::Checkbox("Real clock", &isRealClock)) change([isRealClock](ShotMark& edited) { edited.IsRealClock = isRealClock; });
            StatusGuiService::ShowTooltip("The turn and the length go in real seconds since the start of the shot, also with the theater paused.");
        }

        ImGui::TreePop();
    }

    auto DirectorUIService::DrawGhost(const Shot& shot) -> void
    {
        const std::uint32_t id{ shot.Id };
        const GhostChoice& choice{ shot.Ghost };
        const auto change{ [this, id](const std::function<void(GhostChoice&)>& edit)
        {
            EditShot(m_DirectorStore, id, [&edit](Shot& edited) {
                edit(edited.Ghost);
                edited.Ghost = FitGhostChoice(edited.Ghost);
            });
        } };

        // note: The ghost in turn is only known when the shot starts, so the row does not say it.
        const LoadedRuns loaded{ m_TheaterStore.GetRuns() };
        const auto scope{ GhostScopeOf(shot, m_TheaterStore.GetControls(), m_TheaterStore.GetPlayback().Seconds, m_TrackStore.GetMapId()) };
        const std::optional<std::size_t> run{ loaded.Runs ? PickGhost(*loaded.Runs, choice, scope, SubjectKey{}) : std::nullopt };

        std::string label{ std::format("Ghost: {}", GhostPickName(choice.Pick)) };
        if (choice.Pick == GhostPick::Random) label += std::format(" {}", choice.Seed);
        if (choice.Updates != UpdateRange{})
        {
            label += choice.Updates.Last != 0 ? std::format(", updates {} to {}", choice.Updates.First, choice.Updates.Last) : std::format(", updates from {}", choice.Updates.First);
        }
        if (run && choice.Pick != GhostPick::Turn)
        {
            const auto& entry{ loaded.Runs->Runs[*run].Entry };
            label += std::format(" (episode {}, update {}, return {:.2f})", entry.Episode, entry.Update, entry.Return);
        }
        const bool isOpen{ ImGui::TreeNode(std::format("{}###ghost", label).c_str()) };
        StatusGuiService::ShowTooltip("Who the shot follows with runs loaded in the theater, chosen when it starts and the same until its end. Without runs it follows the next bot.");

        const ImVec4 warningColor{ 1.0f, 0.6f, 0.0f, 1.0f };
        if (loaded.Runs && !run)
        {
            ImGui::TextColored(warningColor, choice.Pick == GhostPick::Turn ? "no run of these and of this map plays at this second" : choice.Pick == GhostPick::First || choice.Pick == GhostPick::Fastest ? "no loaded run of these and of this map captured"
                : "no loaded run is of these updates and of this map");
        }
        else if (run && choice.Pick != GhostPick::Turn && DoesShotNeedFlags(shot))
        {
            // The recording says it once the run is read, which is when the shot is about to play.
            const std::shared_ptr<const SubjectTrack> track{ m_TrackStore.Find(GhostSubject(loaded.Runs->Runs[*run].Entry)) };
            if (track && !track->OwnFlag) ImGui::TextColored(warningColor, "it is not known which flag is its own: the shot does not go to any");
        }
        if (!isOpen) return;

        constexpr std::array<const char*, 5> k_PickLabels{ "Next in turn", "Best return", "First capture", "Random", "Fastest capture" };
        int pick{ static_cast<int>(choice.Pick) };
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);
        if (ImGui::Combo("##ghostPick", &pick, k_PickLabels.data(), static_cast<int>(k_PickLabels.size())))
        {
            // note: A start in the clock is not one in a run, so it goes to 0 when it changes from one to the other.
            EditShot(m_DirectorStore, id, [pick](Shot& edited) {
                const bool isOfRun{ IsGhostChosen(edited) };
                edited.Ghost.Pick = static_cast<GhostPick>(pick);
                edited.Ghost = FitGhostChoice(edited.Ghost);
                if (edited.Mark.StartSeconds && IsGhostChosen(edited) != isOfRun) edited.Mark.StartSeconds = 0.0;
            });
        }
        StatusGuiService::ShowTooltip("Of the runs that are loaded and shown. Next in turn: the one after the last, of the ones that play when the shot starts. Best return: the highest sum of rewards, which may not be the fastest. "
            "First capture: the first run of the training that captured. Random: one drawn by the number, the same every time. Fastest capture: the capture that took the fewest ticks. All but the first take the clock to their run.");

        if (choice.Pick == GhostPick::Random)
        {
            int seed{ static_cast<int>(choice.Seed) };
            ImGui::SameLine();
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7.0f);
            if (ImGui::InputInt("##ghostSeed", &seed)) change([seed](GhostChoice& edited) { edited.Seed = static_cast<std::uint32_t>((std::max)(seed, 0)); });
            StatusGuiService::ShowTooltip("The number of the draw. Another number is another run.");
        }

        std::array<int, 2> updates{ static_cast<int>(choice.Updates.First), static_cast<int>(choice.Updates.Last) };
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10.0f);
        if (ImGui::InputInt2("updates, 0 = no limit##ghostUpdates", updates.data(), ImGuiInputTextFlags_EnterReturnsTrue))
        {
            change([updates](GhostChoice& edited) {
                edited.Updates = UpdateRange{ .First = static_cast<std::uint64_t>((std::max)(updates[0], 0)), .Last = static_cast<std::uint64_t>((std::max)(updates[1], 0)) };
            });
        }
        StatusGuiService::ShowTooltip("Only the runs of these updates of the training, both included. Press Enter to apply. The same camera with the best of 0 to 300, of 300 to 900 and so on shows how they changed.");

        ImGui::TreePop();
    }

    auto DirectorUIService::DrawFollowFields(std::uint32_t id, const Shot& shot) -> void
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

        // What it frames (DA0419): the subject and, optionally, a second one. With two the camera frames both from behind the first looking at the second.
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
}