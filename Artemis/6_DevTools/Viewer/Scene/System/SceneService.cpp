module DevTools.Viewer.Scene.System;

import Common.Engine.Type;
import Common.Math.System;
import Engine.Base.Pov.System;
import Engine.Control.Simulation.Type;
import Engine.Render.DrawCapture.Type;
import Blam.MapModel.Definitions.Type;
import Blam.MapModel.World.Type;
import Perception.Entities.Type;
import Perception.ObjectGraph.Type;
import Perception.Players.Type;
import Views.View.System;
import DevTools.Viewer.Camera.Type;
import DevTools.Viewer.Collidable.Type;
import DevTools.Viewer.Director.Type;
import DevTools.Viewer.Options.Type;
import DevTools.Viewer.Roster.Type;
import DevTools.Viewer.Roster.System;
import DevTools.Viewer.Selection.State;
import DevTools.Viewer.Theater.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::ActorMotion;
    using DevTools::Viewer::Camera::Type::Mode;
    using DevTools::Viewer::Director::Type::CameraPose;
    using DevTools::Viewer::Director::Type::DirectorFile;
    using DevTools::Viewer::Director::Type::DirectorInput;
    using DevTools::Viewer::Director::Type::KeyRequest;
    using DevTools::Viewer::Director::Type::Shot;
    using DevTools::Viewer::Director::Type::ShotKind;
    using DevTools::Viewer::Director::Type::StageActor;
    using DevTools::Viewer::Theater::Type::LoadedRuns;
    using DevTools::Viewer::Theater::Type::TheaterShownClock;
    using DevTools::Viewer::Options::Type::DecideAllViewsWanted;
    using DevTools::Viewer::Options::Type::DecideScenePasses;
    using DevTools::Viewer::Options::Type::Flag;
    using DevTools::Viewer::Options::Type::Layer;
    using DevTools::Viewer::Options::Type::Scalar;
    using Blam::MapModel::Definitions::Type::Object::ObjectKind;
    using Engine::Base::Pov::System::IsPovOnOtherPlayer;
    using Perception::ObjectGraph::Type::ObjectNode;
    using Perception::Players::Type::Player;
    using Perception::ObjectGraph::Type::k_MaxParentDepth;

    using Views::View::System::FindObservedView;
    using Views::View::System::ObservedPlayerOf;
    using Views::View::System::ViewPositionOf;

    using DevTools::Viewer::Collidable::Type::ShareObjects;
    using DevTools::Viewer::Director::System::AddShot;
    using DevTools::Viewer::Director::System::BuildFollowSubjects;
    using DevTools::Viewer::Director::System::DefaultShotName;
    using DevTools::Viewer::Director::System::FindShotIndex;
    using DevTools::Viewer::Director::System::LivePlayerOf;
    using DevTools::Viewer::Director::System::MakeFixedShot;
    using DevTools::Viewer::Director::System::OrbitFromPose;
    using DevTools::Viewer::Director::System::PutKey;
    using DevTools::Viewer::Director::System::SanitizeName;
    using DevTools::Viewer::Roster::System::AgentRowsOf;
    using DevTools::Viewer::Roster::System::IndexOfPlayer;
    using DevTools::Viewer::Roster::System::KeepAgents;
    using DevTools::Viewer::Roster::System::PickPovAnchor;
    using DevTools::Viewer::Roster::System::ShownRowsOf;
    using DevTools::Viewer::Roster::System::SortRoster;
    using DevTools::Viewer::Roster::System::StepFrom;
    using DevTools::Viewer::Roster::Type::RosterEntry;

    using Common::Engine::Type::k_HandleIndexMask;
    using Common::Engine::Type::k_NoHandle;
    using Common::Math::Type::k_RadiansPerDegree;

    // return: The first biped on the chain of parents of the object (the object itself included) in the graph of the tick, none when there is
    // none (a vehicle or a turret is not hidden), or the object as it is when the tick has no graph or no entities. The game may answer the first
    // person test for a weapon before its unit.
    auto UnitOf(const Bridge::Codec::Tick::Type::Tick& tick, std::uint32_t handle) -> std::uint32_t
    {
        if (!tick.ObjectGraph || !tick.Entities) return handle;

        std::uint32_t current{ handle };
        for (int depth{ 0 }; depth < k_MaxParentDepth; ++depth)
        {
            const auto* entity{ tick.Entities->Find(current) };
            if (entity && entity->Kind == ObjectKind::Biped) return current;

            const ObjectNode* node{ tick.ObjectGraph->Find(current) };
            if (!node || node->ParentHandle == k_NoHandle || node->ParentHandle == current) break;

            current = node->ParentHandle;
        }

        return k_NoHandle;
    }
}

namespace DevTools::Viewer::Scene::System
{
    auto SceneService::IsActive() const -> bool
    {
        return m_CameraStore.IsActive();
    }

    auto SceneService::GetObservedView(const Tick& tick) const -> const View*
    {
        return tick.Views ? FindObservedView(*tick.Views, m_ObservedStore.Get()) : nullptr;
    }

    auto SceneService::GetShownRows() const -> const std::vector<std::size_t>&
    {
        return m_ShownRows;
    }

    auto SceneService::GetObsRows() const -> const std::vector<std::size_t>&
    {
        return m_ObsRows;
    }

    auto SceneService::GetAgentRows() const -> const std::vector<std::size_t>&
    {
        return m_AgentRows;
    }

    auto SceneService::ResolveShownRows(const std::shared_ptr<const Tick>& tick, std::uint32_t focusHandle) -> void
    {
        m_ShownRows.clear();
        m_ObsRows.clear();
        m_AgentRows.clear();
        if (!tick || !tick->Players) return;

        m_AgentRows = AgentRowsOf(m_Roster, *tick->Players);
        const std::vector<std::size_t>& agentRows{ m_AgentRows };

        // The row of a Player is the row of its View. The focus is the selected player, and that is also the player the POV watches on purpose (DA0385, DA0387):
        // Watch POV and the POV shots of the director follow the selection, so the one seen in POV is the focus and only its layers are drawn.
        std::optional<std::size_t> focusRow{};
        if (focusHandle != k_NoHandle)
        {
            const auto& rows{ tick->Players->Rows };
            const auto found{ std::ranges::find(rows, focusHandle, &Player::Handle) };
            if (found != rows.end()) focusRow = static_cast<std::size_t>(found - rows.begin());
        }

        // The local player of a match without bots: the View that no handle asks for.
        std::optional<std::size_t> fallbackRow{};
        if (tick->Views)
        {
            const View* local{ FindObservedView(*tick->Views, k_NoHandle) };
            if (local) fallbackRow = static_cast<std::size_t>(local - tick->Views->data());
        }

        m_ShownRows = ShownRowsOf(agentRows, focusRow, fallbackRow);

        std::ranges::copy_if(m_ShownRows, std::back_inserter(m_ObsRows), [&agentRows](std::size_t row) { return std::ranges::contains(agentRows, row); });
    }

    auto SceneService::GetHiddenHandles() const -> const std::unordered_set<std::uint32_t>&
    {
        return m_Hidden;
    }

    auto SceneService::GetEyeDistance(const Tick& tick) const -> std::optional<float>
    {
        const std::optional<GameCamera>& camera{ m_CameraService.GetGameCamera() };
        const std::optional<Vec3> eye{ this->GetLocalEye(tick) };
        if (!camera || !eye) return std::nullopt;

        return static_cast<float>(Common::Math::System::Distance(camera->Position, *eye));
    }

    auto SceneService::GetLocalEye(const Tick& tick) const -> std::optional<Vec3>
    {
        const View* view{ tick.Views ? FindObservedView(*tick.Views, k_NoHandle) : nullptr };
        if (!view || !view->Head.HasBody) return std::nullopt;

        return ViewPositionOf(*view);
    }

    auto SceneService::GetLocalVehicleHandle(const Tick& tick) const -> std::uint32_t
    {
        const View* view{ tick.Views ? FindObservedView(*tick.Views, k_NoHandle) : nullptr };
        if (!view || view->Head.BipedHandle == k_NoHandle || !tick.ObjectGraph) return k_NoHandle;

        const ObjectNode* node{ tick.ObjectGraph->Find(view->Head.BipedHandle) };
        return node ? node->ParentHandle : k_NoHandle;
    }

    auto SceneService::GetLocalVehiclePosition(const Tick& tick) const -> std::optional<Vec3>
    {
        const std::uint32_t handle{ this->GetLocalVehicleHandle(tick) };
        if (handle == k_NoHandle || !tick.ObjectTable) return std::nullopt;

        const auto parent{ tick.ObjectTable->find(handle) };
        if (parent == tick.ObjectTable->end()) return std::nullopt;

        return parent->second.WorldOrigin;
    }

    auto SceneService::GetLocalEyeRender(const Tick& tick) const -> std::optional<Vec3>
    {
        const std::optional<Vec3> eye{ this->GetLocalEye(tick) };
        const View* view{ tick.Views ? FindObservedView(*tick.Views, k_NoHandle) : nullptr };
        if (!eye || !view) return std::nullopt;

        return Common::Math::System::Add(*eye, m_FramePoses.OffsetOf(view->Head.BipedHandle));
    }

    auto SceneService::GetLocalVehicleRender(const Tick& tick) const -> std::optional<Vec3>
    {
        const std::optional<Vec3> position{ this->GetLocalVehiclePosition(tick) };
        if (!position) return std::nullopt;

        return Common::Math::System::Add(*position, m_FramePoses.OffsetOf(this->GetLocalVehicleHandle(tick)));
    }

    auto SceneService::SetFramePoses(const FramePoses& poses) -> void
    {
        m_FramePoses = poses;
    }

    auto SceneService::GetFramePoses() const -> const FramePoses&
    {
        return m_FramePoses;
    }

    auto SceneService::SetFrameTick(std::optional<std::uint32_t> tick) -> void
    {
        m_FrameTick = tick;
    }

    auto SceneService::GetFrameTick() const -> std::optional<std::uint32_t>
    {
        return m_FrameTick;
    }

    auto SceneService::IsBot(std::uint32_t handle) const -> bool
    {
        const std::optional<std::size_t> index{ IndexOfPlayer(m_Roster, handle) };
        return index && m_Roster[*index].BotNumber.has_value();
    }

    auto SceneService::SetLocalOut(bool isLocalOut) -> void
    {
        m_IsLocalOut = isLocalOut;
    }

    auto SceneService::GetPovAnchor() const -> std::uint32_t
    {
        return m_AnchorPlayer;
    }

    auto SceneService::SetPovAnchored(bool isAnchored) -> void
    {
        m_IsPovAnchored = isAnchored;
    }

    auto SceneService::IsPovAnchored() const -> bool
    {
        return m_IsPovAnchored;
    }

    auto SceneService::IsGameMode() const -> bool
    {
        return m_CameraStore.GetMode() == Mode::Game;
    }

    auto SceneService::HiddenHandlesOf(const Tick& tick) const -> std::unordered_set<std::uint32_t>
    {
        std::unordered_set<std::uint32_t> hidden{};
        if (!tick.Views) return hidden;

        // note: Only the Game mode hides the unit, and only when the unit hook says the game hid it: the object it answered true for, which is the
        // biped of the local player or, with the POV, the one of the watched player. Without the hook nothing is hidden (no fallback). The free camera
        // hides nothing: the game draws the body.
        if (m_CameraStore.GetMode() != Mode::Game || !m_RenderStore.IsFirstPersonUnitHooked() || !m_RenderStore.WasFirstPersonUnitLastFrame()) return hidden;

        // The unit above the answered object, so a weapon that answered first still hides the body that holds it.
        const std::uint32_t answered{ m_RenderStore.GetFirstPersonUnitObjectLastFrame() };
        if (answered == k_NoHandle) return hidden;

        const std::uint32_t unit{ UnitOf(tick, answered) };
        if (unit == k_NoHandle) return hidden;

        hidden.insert(unit);

        const ObjectNode* node{ tick.ObjectGraph ? tick.ObjectGraph->Find(unit) : nullptr };
        if (node)
        {
            for (const std::uint32_t child : tick.ObjectGraph->ChildrenOf(*node)) hidden.insert(child);
        }

        return hidden;
    }

    auto SceneService::Deactivate() -> void
    {
        m_Scene.reset();
        m_Roster.clear();
        m_FollowSubjects.clear();
        m_ShownRows.clear();
        m_ObsRows.clear();
        m_FramePoses = FramePoses{};
        m_FrameTick.reset();
        m_ObservedStore.Set(k_NoHandle);
        m_ObservedStore.SetAllViewsWanted(false);
        m_PovRequestStore.Clear();
        m_PossessRequestStore.Clear();
        m_AnchorPlayer = k_NoHandle;
        m_LastDirectedPlayer = k_NoHandle;
        m_IsPovAnchored = false;
        m_DirectorService.Stop();
        m_TheaterStore.SetHold(std::nullopt);
        this->ReleaseDirectedSelection();
        m_CameraService.Deactivate();
    }

    auto SceneService::GetFrameScene(const CollidableStore& store) const -> std::shared_ptr<const CollidableScene>
    {
        return m_Scene ? m_Scene : store.Acquire();
    }

    auto SceneService::Update(const std::shared_ptr<const CollidableScene>& scene, const Viewport& viewport) -> void
    {
        m_Scene = scene;
        const std::shared_ptr<const Tick> tick{ scene ? scene->Tick : nullptr };

        // The roster goes first: the director picks the agent of a POV shot from it, and the camera takes the pose the director gives.
        m_Roster = tick ? this->BuildRoster(*tick) : std::vector<RosterEntry>{};
        const DirectorFrame directed{ this->RunDirector(tick) };

        // A frame without a tick keeps the anchor.
        const std::uint32_t previousObserved{ m_ObservedStore.Get() };
        const std::uint32_t directedPlayer{ directed.PovPlayer != k_NoHandle ? directed.PovPlayer : LivePlayerOf(directed.Followed) };
        if (directedPlayer != k_NoHandle) m_LastDirectedPlayer = directedPlayer;
        if (!m_IsLocalOut) m_AnchorPlayer = k_NoHandle;
        else if (tick) m_AnchorPlayer = PickPovAnchor(m_Roster, m_AnchorPlayer, m_LastDirectedPlayer, previousObserved);

        m_CameraService.Update(viewport);

        // The steps go before the follow, so the same frame already watches the new player. The player of a POV or Follow shot wins over the arrows.
        const int steps{ m_SelectionService.ConsumeStep() };
        if (directedPlayer != k_NoHandle)
        {
            this->FollowDirectedPlayer(directedPlayer);
        }
        else
        {
            this->ReleaseDirectedSelection();
            this->StepSelection(steps, tick);
        }

        // note: The watched player is the one the selection follows, else the local player.
        const std::uint32_t focus{ this->FollowSelectedPlayer(tick) };
        m_ObservedStore.Set(focus);
        this->ResolveShownRows(tick, focus);

        // note: With no focus the layers draw every agent (DA0385), so the AI thread computes the Views of all the players while the Viewer is active (it only
        // does so without a Python client, which keeps the instance).
        m_ObservedStore.SetAllViewsWanted(DecideAllViewsWanted(true, focus != k_NoHandle, m_OptionsStore.GetLevel(Layer::Perception)));

        m_Hidden = tick ? this->HiddenHandlesOf(*tick) : std::unordered_set<std::uint32_t>{};

        m_PaletteService.Build(tick);

        m_SelectionService.Update(m_CameraService.GetCenterRay(), ShareObjects(scene));

        this->AddDirectorShots();

        m_IsFrameUpdated = m_CameraService.HasRenderPose();
    }

    auto SceneService::TakeStage() -> void
    {
        const std::uint64_t revision{ m_AnimatorStore.GetRevision() };
        if (revision == m_StageRevision) return;

        m_StageRevision = revision;
        m_StageActors.clear();
        if (!m_AnimatorStore.IsOnStage()) return;

        for (const auto& actor : m_AnimatorStore.CopyScene().Actors)
        {
            m_StageActors.push_back(StageActor{ .Name = SanitizeName(actor.Name), .Position = actor.Position, .YawDegrees = actor.YawDegrees, .Id = actor.Id,
                .Clip = actor.IsVisible && actor.Motion == ActorMotion::Clip ? actor.Clip : std::string{} });
        }
    }

    auto SceneService::RunDirector(const std::shared_ptr<const Tick>& tick) -> DirectorFrame
    {
        m_FollowSubjects = tick && tick->Players ? BuildFollowSubjects(m_Roster, *tick->Players, m_FramePoses, tick->ObjectiveDetails.get(), tick->Entities.get()) : FollowSubjectList{};

        this->TakeStage();

        // note: The pose given here is seen in the next frame of the game, so the clock is the one of the ghosts of that frame.
        // The runs of another load than the one of the clock are not the ones on screen.
        const TheaterShownClock clock{ m_TheaterService.GetShownClock() };
        const LoadedRuns loaded{ m_TheaterStore.GetRuns() };
        const DirectorInput input{ .Now = std::chrono::steady_clock::now(), .Theater = clock, .Runs = loaded.Load == clock.Load ? loaded.Runs : nullptr,
            .Panel = m_TheaterStore.GetControls(), .HasRoster = tick != nullptr, .Roster = m_Roster,
            .Round = tick && tick->Match ? std::optional<std::int16_t>{ tick->Match->RoundIndex } : std::nullopt, .Subjects = m_FollowSubjects,
            .Actors = m_StageActors, .IsFovIgnored = m_CameraService.IsFovIgnored(),
            .Wall = m_DirectorStore.GetWallResult() };

        const DirectorFrame frame{ m_DirectorService.Update(input) };
        m_TheaterStore.SetHold(frame.Hold);

        // note: The wall ray goes out every frame a follow shot plays, also the one that has no pose yet (its answer starts the shot), and the AI thread
        // answers it in its next tick.
        if (frame.IsPlaying && frame.Wall) m_DirectorStore.SetWallRequest(*frame.Wall);

        if (!frame.IsPlaying || (!frame.HasShot && !frame.IsKept)) return frame;

        // note: A POV shot watches from the game camera, the others ask the game for their pose. The saved options (Watch POV, layers) are not touched: the director
        // wins while it plays and the options rule again when it stops.
        if (frame.Kind == ShotKind::Pov)
        {
            m_CameraStore.SetMode(Mode::Game);
        }
        else
        {
            m_CameraStore.SetMode(Mode::Free);
            m_CameraService.SetScriptedPose(frame.Eye, frame.Yaw, frame.Pitch,
                frame.FovDegrees ? std::optional<float>{ *frame.FovDegrees * k_RadiansPerDegree } : std::nullopt);
        }

        return frame;
    }

    auto SceneService::PreRoll(const Viewport& viewport) -> void
    {
        if (!m_DirectorStore.IsPlaying()) return;

        // note: No scene yet, so no Tick: the roster is empty and a Fixed or Orbit shot already gives the camera its pose. The frame is not drawn.
        m_Scene.reset();
        m_Roster.clear();
        m_FollowSubjects.clear();
        const DirectorFrame directed{ this->RunDirector(nullptr) };

        // note: Only a shot with a pose of its own (Fixed, Orbit or a Follow that already has one), or the pose kept from the one before, takes the camera. A shot that is not there yet (a POV or
        // Follow first, an empty or holding playlist) leaves the camera alone.
        if (directed.IsPlaying && (directed.HasShot || directed.IsKept) && directed.Kind != ShotKind::Pov)
        {
            m_CameraService.Update(viewport);
        }
    }

    auto SceneService::FollowDirectedPlayer(std::uint32_t playerHandle) -> void
    {
        const std::optional<std::size_t> index{ IndexOfPlayer(m_Roster, playerHandle) };
        if (!index) return;

        m_SelectionService.Follow(m_Roster[*index].Handle, m_Roster[*index].BipedHandle);
        m_DirectedPlayer = playerHandle;
    }

    auto SceneService::ReleaseDirectedSelection() -> void
    {
        if (m_DirectedPlayer == k_NoHandle) return;

        if (m_SelectionService.GetSelectedPlayer() == m_DirectedPlayer) m_SelectionService.Clear();
        m_DirectedPlayer = k_NoHandle;
    }

    auto SceneService::GetScenePasses() const -> ScenePasses
    {
        return DecideScenePasses(m_OptionsStore.IsEnabled(Flag::DrawOverlay));
    }

    auto SceneService::AddDirectorShots() -> void
    {
        const bool isAddFixed{ m_DirectorStore.ConsumeAddFixed() };
        const bool isAddOrbit{ m_DirectorStore.ConsumeAddOrbit() };
        const std::optional<KeyRequest> key{ m_DirectorStore.ConsumeKey() };

        // note: Only the free camera has a pose to save, the one that is seen (the camera of the game read this frame).
        if ((!isAddFixed && !isAddOrbit && !key) || m_CameraStore.GetMode() != Mode::Free || !m_CameraService.HasRenderPose()) return;

        if (key)
        {
            const CameraPose pose{ .Eye = m_CameraService.GetEye(), .Yaw = m_CameraService.GetYaw(), .Pitch = m_CameraService.GetPitch() };
            m_DirectorStore.Edit([&key, &pose](DirectorFile& file) {
                const std::optional<std::size_t> index{ FindShotIndex(file, key->ShotId) };
                return index && PutKey(file.Shots[*index], key->Index, pose);
            });
        }

        if (isAddFixed)
        {
            Shot shot{ MakeFixedShot(DefaultShotName(m_DirectorStore.CopyFile().Shots, ShotKind::Fixed), m_CameraService.GetEye(), m_CameraService.GetYaw(),
                m_CameraService.GetPitch()) };
            shot.Id = m_DirectorStore.AllocateShotId();

            m_DirectorStore.Edit([&shot](DirectorFile& file) {
                AddShot(file, std::move(shot));
                return true;
            });
        }

        if (isAddOrbit)
        {
            const auto ray{ m_CameraService.GetCenterRay() };
            const std::optional<float> distance{ m_SelectionService.Cast(ray) };
            const std::optional<Vec3> hit{ distance ? std::optional<Vec3>{ Common::Math::System::Add(ray.Origin, Common::Math::System::Scale(ray.Direction, *distance)) }
                : std::nullopt };

            Shot shot{ OrbitFromPose(ray.Origin, ray.Direction, hit) };
            shot.Id = m_DirectorStore.AllocateShotId();
            shot.Name = DefaultShotName(m_DirectorStore.CopyFile().Shots, ShotKind::Orbit);
            shot.DegreesPerSecond = m_OptionsStore.GetScalar(Scalar::DirectorDegreesPerSecond);

            m_DirectorStore.Edit([&shot](DirectorFile& file) {
                AddShot(file, std::move(shot));
                return true;
            });
        }
    }

    auto SceneService::BuildRoster(const Tick& tick) -> std::vector<RosterEntry>
    {
        std::vector<RosterEntry> roster{};
        if (!tick.Players) return roster;

        m_BotStore.CopyBots(m_Bots);
        roster.reserve(tick.Players->Rows.size());

        for (const Player& player : tick.Players->Rows)
        {
            const std::size_t index{ player.Handle & k_HandleIndexMask };
            const auto bot{ std::ranges::find(m_Bots, index, &Bot::PlayerIndex) };

            roster.push_back(RosterEntry{
                .Handle = player.Handle,
                .BipedHandle = player.BipedHandle,
                .Name = player.Name,
                .Team = player.Team,
                .BotNumber = bot != m_Bots.end() ? std::optional<std::size_t>{ bot->Number } : std::nullopt,
                .IsAlive = player.IsAlive() });
        }

        SortRoster(roster);
        if (m_OptionsStore.IsEnabled(Flag::RosterAgentsOnly)) KeepAgents(roster);
        return roster;
    }

    auto SceneService::StepSelection(int delta, const std::shared_ptr<const Tick>& tick) -> void
    {
        if (delta == 0 || m_Roster.empty() || !tick || !tick->Players) return;

        // The player of the selection, found by its biped when the selection came from a pick. A selection that is not a player starts at the end.
        std::uint32_t current{ m_SelectionService.GetSelectedPlayer() };
        if (current == k_NoHandle) current = ObservedPlayerOf(*tick->Players, m_SelectionService.GetSelected());

        const std::optional<std::size_t> next{ StepFrom(m_Roster.size(), IndexOfPlayer(m_Roster, current), delta) };
        if (!next) return;

        m_SelectionService.Follow(m_Roster[*next].Handle, m_Roster[*next].BipedHandle);
    }

    auto SceneService::GetRoster() const -> const std::vector<RosterEntry>&
    {
        return m_Roster;
    }

    auto SceneService::FollowSelectedPlayer(const std::shared_ptr<const Tick>& tick) -> std::uint32_t
    {
        if (!tick || !tick->Players) return k_NoHandle;

        // A new pick holds only the object: its player is found by its current biped.
        std::uint32_t playerHandle{ m_SelectionService.GetSelectedPlayer() };
        if (playerHandle == k_NoHandle) playerHandle = ObservedPlayerOf(*tick->Players, m_SelectionService.GetSelected());
        if (playerHandle == k_NoHandle) return k_NoHandle;

        // A player that left the table ends the selection. A player without a biped keeps it.
        const Player* player{ tick->Players->Find(playerHandle) };
        if (!player)
        {
            m_SelectionService.Clear();
            return k_NoHandle;
        }

        m_SelectionService.Follow(playerHandle, player->BipedHandle);
        return playerHandle;
    }

    auto SceneService::IsPovPlayerDead(const Engine::Base::Pov::Type::PovStatus& status) const -> bool
    {
        if (!IsPovOnOtherPlayer(status) || !m_Scene || !m_Scene->Tick || !m_Scene->Tick->Players) return false;

        const Player* player{ m_Scene->Tick->Players->Find(status.RequestedHandle) };
        return player != nullptr && !player->Body;
    }

    auto SceneService::HasFrameUpdate() const -> bool
    {
        return m_IsFrameUpdated;
    }

    auto SceneService::EndFrame() -> void
    {
        m_IsFrameUpdated = false;
    }

    auto SceneService::ClearSelection() -> void
    {
        m_SelectionService.Clear();
    }

    auto SceneService::Reset() -> void
    {
        m_Scene.reset();
        m_Roster.clear();
        m_IsFrameUpdated = false;
        m_FramePoses = FramePoses{};
        m_FrameTick.reset();
        m_ObservedStore.Set(k_NoHandle);
        m_PaletteService.Reset();
        m_SelectionService.Reset();
    }

    auto SceneService::GetViewProjection() const -> const Matrix&
    {
        return m_CameraService.GetViewProjection();
    }

    auto SceneService::GetCameraFrame() const -> CameraFrame
    {
        return m_CameraService.GetFrame();
    }

    auto SceneService::IsOverrideActive() const -> bool
    {
        return m_CameraService.IsOverrideActive();
    }

    auto SceneService::GetOverrideFaults() const -> std::uint32_t
    {
        return m_CameraService.GetOverrideFaults();
    }

    auto SceneService::SetGameDepth(bool isGameDepth) -> void
    {
        m_CameraService.SetGameDepth(isGameDepth);
    }

    auto SceneService::IsGameZ() const -> bool
    {
        return m_CameraService.IsGameZ();
    }

    auto SceneService::GetGameCamera() const -> const std::optional<GameCamera>&
    {
        return m_CameraService.GetGameCamera();
    }

    auto SceneService::GetSelected() const -> std::uint32_t
    {
        return m_SelectionService.GetSelected();
    }

    auto SceneService::GetPalette() const -> const PaletteService&
    {
        return m_PaletteService;
    }
}