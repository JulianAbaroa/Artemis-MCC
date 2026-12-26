module DevTools.Viewer.Director.System;
import :Shots;
import :Library;
import :Tracks;
import :Ghosts;
import :SceneClock;

import Common.Engine.Type;
import Common.Math.Type;
import Common.Math.System;
import Blam.Runtime.Theater.Type;
import DevTools.Viewer.Roster.Type;
import DevTools.Viewer.Director.Type;
import DevTools.Viewer.Director.State;
import DevTools.Viewer.Theater.Type;
import std;

namespace
{
    namespace VecMath = Common::Math::System;

    using std::chrono::duration;
    using std::chrono::steady_clock;

    using DevTools::Viewer::Director::Type::AdvanceInput;
    using DevTools::Viewer::Director::Type::CameraPose;
    using DevTools::Viewer::Director::Type::CuePhase;
    using DevTools::Viewer::Director::Type::DirectorFileInfo;
    using DevTools::Viewer::Director::Type::DirectorStatus;
    using DevTools::Viewer::Director::Type::FollowAim;
    using DevTools::Viewer::Director::Type::FollowSubject;
    using DevTools::Viewer::Director::Type::FollowFrame;
    using DevTools::Viewer::Director::Type::FollowMotionState;
    using DevTools::Viewer::Director::Type::DirectorInput;
    using DevTools::Viewer::Director::Type::FollowView;
    using DevTools::Viewer::Director::Type::GhostPhase;
    using DevTools::Viewer::Director::Type::GhostPick;
    using DevTools::Viewer::Director::Type::GhostStatus;
    using DevTools::Viewer::Director::Type::SubjectSource;
    using DevTools::Viewer::Director::Type::SubjectTrack;
    using DevTools::Viewer::Director::Type::TrackPhase;
    using DevTools::Viewer::Director::Type::TrackUser;
    using DevTools::Viewer::Director::Type::WallRequest;
    using DevTools::Viewer::Director::Type::WallResult;
    using DevTools::Viewer::Director::Type::MoverLibrary;
    using DevTools::Viewer::Director::Type::ParsedDirector;
    using DevTools::Viewer::Director::Type::PathLibrary;
    using DevTools::Viewer::Director::Type::PathSpace;
    using DevTools::Viewer::Director::Type::RoundKey;
    using DevTools::Viewer::Director::Type::Shot;
    using DevTools::Viewer::Director::Type::ShotEndKind;
    using DevTools::Viewer::Director::Type::ShotKind;
    using DevTools::Viewer::Director::Type::ShotPose;
    using DevTools::Viewer::Director::Type::ShotSubject;
    using DevTools::Viewer::Director::Type::ShotYawPitch;
    using DevTools::Viewer::Director::Type::StageActor;
    using DevTools::Viewer::Director::Type::SubjectKey;
    using DevTools::Viewer::Roster::Type::RosterEntry;
    using DevTools::Viewer::Theater::Type::TheaterHold;

    using Common::Engine::Type::k_NoHandle;
    using Common::Engine::Type::k_TicksPerSecond;
    using Common::Math::Type::Vec3;
    using Common::Math::Type::k_WorldUp;
    using DevTools::Viewer::Director::Type::k_FollowCraneHeight;
    using DevTools::Viewer::Director::Type::k_FollowSnapDistance;
    using DevTools::Viewer::Director::Type::k_FollowCraneRiseFactor;
    using DevTools::Viewer::Director::Type::k_FollowWallLengthSlack;
    using DevTools::Viewer::Director::Type::k_CueStillSeconds;
    using DevTools::Viewer::Director::Type::k_DirectorFolder;
    using DevTools::Viewer::Director::Type::k_PathWaitSeconds;
    using DevTools::Viewer::Director::Type::k_LongCueSeconds;
    using DevTools::Viewer::Director::Type::k_LoopMarginSeconds;
    using DevTools::Viewer::Director::Type::k_MaxCarrySeconds;
    using DevTools::Viewer::Director::Type::k_GhostEndSeconds;
    using DevTools::Viewer::Director::Type::k_GhostScrubSteps;
    using DevTools::Viewer::Director::Type::k_GhostStepsPerSecond;
    using DevTools::Viewer::Director::Type::k_MaxGhostSteps;
    using DevTools::Viewer::Director::Type::k_RetrySeconds;
    using DevTools::Viewer::Director::Type::k_TracksAhead;

    constexpr std::string_view k_FileExtension{ ".txt" };
    constexpr std::string_view k_FirstBackupExtension{ ".v1.bak" };
    constexpr std::string_view k_SecondBackupExtension{ ".v2.bak" };

    // What the header of a file says since it may have the marks of the shots. A file without it is of an Artemis that had none.
    constexpr std::string_view k_MarksHeader{ "#   ghost|" };

    // The same for the paths of the camera, and what the copy of a file without it is called.
    constexpr std::string_view k_MovesHeader{ "#   path|" };
    constexpr std::string_view k_MovesBackupExtension{ ".cam.bak" };

    // return: The file of the map inside the Artemis folder.
    auto FileOf(const std::string& directory, const std::string& key) -> std::filesystem::path
    {
        return std::filesystem::path{ directory } / k_DirectorFolder / (key + std::string{ k_FileExtension });
    }

    // return: The words for the panel after a load.
    auto LoadedMessage(const ParsedDirector& parsed) -> std::string
    {
        std::string message{ std::format("loaded {} shot(s), {} sequence(s)", parsed.File.Shots.size(), parsed.File.Sequences.size()) };
        if (parsed.Skipped > 0) message += std::format(", {} invalid line(s) skipped", parsed.Skipped);
        if (parsed.DroppedIds > 0) message += std::format(", {} unknown shot id(s) dropped", parsed.DroppedIds);
        if (parsed.IsMigrated) message += ", migrated from the first version (saved as the new one at the next edit)";
        return message;
    }

    // return: The time point that is the given real seconds after the start.
    auto After(steady_clock::time_point start, double seconds) -> steady_clock::time_point
    {
        return start + std::chrono::duration_cast<steady_clock::duration>(duration<double>(seconds));
    }

    // return: Whether a shot in turn with no mark starts at the very end of a clock that loops.
    auto IsLoopDue(const Shot& shot, const DirectorInput& input, double clock) -> bool
    {
        return !shot.Mark.StartSeconds && input.Panel.IsLoop && input.Theater.Length > 0.0 && clock >= input.Theater.Length;
    }
}

namespace DevTools::Viewer::Director::System
{
    auto DirectorService::Persist(const std::string& directory) -> void
    {
        const std::string key{ SanitizeMapKey(m_Store.GetFileMapName()) };

        if (!m_IsLoaded || key != m_LoadedKey || directory != m_LoadedDirectory)
        {
            // note: An edit of this very frame goes to the file it was made on, before the other one takes its place.
            if (m_IsLoaded && m_Store.GetRevision() != m_SavedRevision) this->Save(m_LoadedDirectory, m_LoadedKey);

            m_IsLoaded = true;
            m_LoadedKey = key;
            m_LoadedDirectory = directory;

            this->Load(directory, key);
            return;
        }

        if (m_Store.GetRevision() != m_SavedRevision) this->Save(directory, key);
    }

    auto DirectorService::Load(const std::string& directory, const std::string& key) -> void
    {
        DirectorFileInfo info{ .MapKey = key };
        m_IsFirstVersionOnDisk = false;
        m_IsBeforeMarksOnDisk = false;
        m_IsBeforeMovesOnDisk = false;

        if (directory.empty())
        {
            m_Store.SetFile(DirectorFile{});
            info.Message = "no Artemis folder (AppData is off): the shots are not saved";
        }
        else
        {
            const std::filesystem::path path{ FileOf(directory, key) };
            info.Path = path.string();

            std::ifstream file{ path, std::ios::binary };
            if (!file)
            {
                m_Store.SetFile(DirectorFile{});
                info.Message = "no file yet";
            }
            else
            {
                const std::string text{ std::istreambuf_iterator<char>{ file }, std::istreambuf_iterator<char>{} };
                ParsedDirector parsed{ ParseDirectorFile(text) };

                info.Message = LoadedMessage(parsed);
                m_IsFirstVersionOnDisk = parsed.IsMigrated;
                m_IsBeforeMarksOnDisk = !parsed.IsMigrated && !text.contains(k_MarksHeader);
                m_IsBeforeMovesOnDisk = !parsed.IsMigrated && !m_IsBeforeMarksOnDisk && !text.contains(k_MovesHeader);
                m_Store.SetFile(std::move(parsed.File));
            }
        }

        m_SavedRevision = m_Store.GetRevision();
        m_Store.SetFileInfo(std::move(info));
    }

    auto DirectorService::Save(const std::string& directory, const std::string& key) -> void
    {
        // The revision is taken first: an edit that lands while the file is written is saved by the next pass.
        m_SavedRevision = m_Store.GetRevision();

        DirectorFileInfo info{ .MapKey = key };
        if (directory.empty())
        {
            info.Message = "no Artemis folder (AppData is off): the shots are not saved";
            m_Store.SetFileInfo(std::move(info));
            return;
        }

        const DirectorFile file{ m_Store.CopyFile() };
        const std::filesystem::path path{ FileOf(directory, key) };
        info.Path = path.string();

        std::error_code error{};
        std::filesystem::create_directories(path.parent_path(), error);

        // note: The first save over a file of the first version, or of an Artemis that had no marks or no paths, keeps that text aside once, so it can be undone by hand.
        if ((m_IsFirstVersionOnDisk || m_IsBeforeMarksOnDisk || m_IsBeforeMovesOnDisk) && !error)
        {
            std::filesystem::path backup{ path };
            backup += m_IsFirstVersionOnDisk ? k_FirstBackupExtension : m_IsBeforeMarksOnDisk ? k_SecondBackupExtension : k_MovesBackupExtension;

            // note: One of a file from before the marks that has its copy already (an older Artemis wrote over it later) gets the other name.
            std::error_code backupError{};
            if (!m_IsFirstVersionOnDisk && m_IsBeforeMarksOnDisk && std::filesystem::exists(backup, backupError))
            {
                backup = path;
                backup += k_MovesBackupExtension;
            }
            if (!std::filesystem::exists(backup, backupError) && !backupError) std::filesystem::copy_file(path, backup, backupError);

            // note: The save goes on (the migration is not worth losing the edit), but the user is told once, because it is the only copy of the old text.
            if (backupError) m_Log.Message("[DirectorService] WARNING: Failed to keep the file as it was as {} ({}), it is saved anyway.", backup.string(), backupError.message());
        }

        // note: Written aside and renamed over the file, so a crash never leaves half a file.
        std::filesystem::path temporary{ path };
        temporary += ".tmp";

        bool isWritten{ false };
        if (!error)
        {
            std::ofstream stream{ temporary, std::ios::binary | std::ios::trunc };
            stream << FormatDirectorFile(file);
            stream.flush();
            isWritten = static_cast<bool>(stream);
        }

        if (isWritten) std::filesystem::rename(temporary, path, error);

        const bool isSaved{ isWritten && !error };
        if (!isSaved) m_Log.Message("[DirectorService] WARNING: The shots could not be saved to {}.", path.string());
        const bool isMigration{ isSaved && m_IsFirstVersionOnDisk };
        if (isSaved)
        {
            m_IsFirstVersionOnDisk = false;
            m_IsBeforeMarksOnDisk = false;
            m_IsBeforeMovesOnDisk = false;
        }

        // note: The save that writes the migration says so, because it replaces the "migrated" message of the load, which is the one place the user reads it.
        info.Message = !isSaved ? "save failed" : std::format("saved {} shot(s), {} sequence(s){}", file.Shots.size(), file.Sequences.size(),
            isMigration ? ", migrated from the first version (the old text is in the .v1.bak file)" : "");
        m_Store.SetFileInfo(std::move(info));
    }

    auto DirectorService::Observe(std::uint64_t matchId, bool isAutoPlay) -> bool
    {
        if (m_ObservedMatch && *m_ObservedMatch == matchId) return false;

        m_ObservedMatch = matchId;
        if (matchId == 0) return false;

        const std::optional<std::string> request{ m_Store.TakeLoadRequest(matchId) };
        if (!isAutoPlay && !request) return false;

        m_Store.RequestPlayFromStart(request.value_or(std::string{}));
        return true;
    }

    auto DirectorService::Stop() -> void
    {
        m_Store.SetPlaying(false);
        m_Store.ClearRequests();
        m_Store.SetStatus(DirectorStatus{});
        m_IsRunning = false;
        m_IsHolding = false;
        this->DropTracks();
        this->ClearCue();
        this->ClearRequestedSequence();
    }

    auto DirectorService::ClearRequestedSequence() -> void
    {
        if (m_RequestedSequence.empty()) return;

        m_RequestedSequence.clear();
        m_IsCacheDirty = true;
    }

    auto DirectorService::Refresh() -> bool
    {
        const std::uint64_t serial{ m_Store.GetLoadSerial() };
        const std::uint64_t revision{ m_Store.GetRevision() };
        const bool isLoaded{ serial != m_CacheLoadSerial };

        if (!isLoaded && revision == m_CacheRevision && !m_IsCacheDirty) return false;

        m_CacheLoadSerial = serial;
        m_CacheRevision = revision;
        m_IsCacheDirty = false;
        m_IsWantDue = true;
        // The ids are of another file.
        if (isLoaded)
        {
            m_TakenGhosts.clear();
            m_Scene.Forget();
        }
        m_File = m_Store.CopyFile();

        // note: The sequence the bench asked for replaces the active one while it plays, without touching the file of the user. One that does not exist
        // is said once and the active one plays.
        if (!m_RequestedSequence.empty())
        {
            if (FindSequence(m_File, m_RequestedSequence))
            {
                m_File.ActiveSequence = m_RequestedSequence;
            }
            else if (m_WarnedSequence != m_RequestedSequence)
            {
                m_WarnedSequence = m_RequestedSequence;
                m_Log.Message("[DirectorService] WARNING: The sequence \"{}\" does not exist in the file of this map, so the active one plays.", m_RequestedSequence);
            }
        }

        m_Playlist = Playlist(m_File);

        // note: A retake plays any shot of the library. One the playlist does not have (it is off, or not in the sequence) is a playlist of its own.
        if (m_IsRetake && m_RetakeId != 0)
        {
            const std::optional<std::size_t> index{ FindShotIndex(m_File, m_RetakeId) };
            if (index && std::ranges::find(m_Playlist, *index) == m_Playlist.end()) m_Playlist.assign(1, *index);
        }
        return isLoaded;
    }

    auto DirectorService::LocateCurrent() -> std::optional<std::size_t>
    {
        const auto isCurrent{ [this](std::size_t position) { return m_Playlist[position] < m_File.Shots.size() && m_File.Shots[m_Playlist[position]].Id == m_ShotId; } };

        if (m_Index < m_Playlist.size() && isCurrent(m_Index)) return m_Index;

        for (std::size_t position{ 0 }; position < m_Playlist.size(); ++position)
        {
            if (!isCurrent(position)) continue;

            m_Index = position;
            return position;
        }

        return std::nullopt;
    }

    auto DirectorService::TakeClock(const DirectorInput& input) -> bool
    {
        m_LastTheaterSeconds = std::exchange(m_TheaterSeconds, input.Theater.Seconds);
        if (input.Theater.Load == m_ClockLoad) return false;

        m_IsWantDue = true;
        m_RetakeStart.reset();
        m_ClockLoad = input.Theater.Load;
        m_ShotStart = After(input.Now, -m_Elapsed);
        m_ShotStartSeconds = input.Theater.Seconds - m_Elapsed;
        m_LoopedSeconds = 0.0;
        m_GhostStep.reset();
        return true;
    }

    auto DirectorService::IsOffTheater(const Shot& shot) const -> bool
    {
        return m_ClockLoad == 0 || (shot.Kind == ShotKind::Orbit && shot.Mark.IsRealClock) || (shot.Id == m_ShotId && (m_Scene.IsOn() || m_Scene.IsWaiting()));
    }

    auto DirectorService::ElapsedOf(const Shot& shot, const DirectorInput& input) const -> double
    {
        if (m_Cue == CuePhase::Jumping || m_Cue == CuePhase::Still || m_Scene.IsWaiting()) return 0.0;
        if (m_Cue == CuePhase::Done) return m_Elapsed;
        if (m_Scene.IsOn()) return m_Scene.GetElapsed();
        if (!this->IsOffTheater(shot)) return input.Theater.Seconds - m_ShotStartSeconds;

        return (std::max)(0.0, duration<double>(input.Now - m_ShotStart).count());
    }

    auto DirectorService::StartCue(const Shot& shot, const DirectorInput& input) -> void
    {
        const bool isMarked{ m_ClockLoad != 0 && shot.Mark.StartSeconds.has_value() };
        m_Cue = CuePhase::None;
        m_Elapsed = 0.0;

        // It starts when its actor is there.
        if (m_Scene.IsWaiting()) return;
        if (m_Scene.IsOn())
        {
            const std::optional<double> start{ m_Scene.FindStart(shot, m_IsRetake) };
            if (!start)
            {
                m_Scene.Start(shot.Id, input.Now);
                return;
            }

            m_CueStart = *start;
            m_Cue = CuePhase::Still;
            m_StillUntil = After(input.Now, k_CueStillSeconds);
            return;
        }

        // A shot that chooses its ghost starts where the run plays, which its mark counts from.
        if (m_ClockLoad != 0 && IsGhostChosen(shot))
        {
            if (!input.Runs || !m_FollowRun) return;

            const double clock{ m_IsRetake ? m_RetakeStart.value_or(input.Theater.Seconds) : input.Theater.Seconds };
            const auto scope{ GhostScopeOf(shot, input.Panel, clock) };
            const auto start{ StartOfGhost(*input.Runs, *m_FollowRun, shot, scope) };
            if (m_GhostStatus) m_GhostStatus->IsStartMoved = isMarked && start.IsMoved;

            // note: Only a ghost that is seen there right now needs no cue. The cue waits for its track and looks for a second with a body.
            const std::shared_ptr<const SubjectTrack> track{ m_TrackStore.Find(m_FollowKey) };
            const bool isSeen{ track && SubjectAt(*track, start.Seconds - GhostStartSeconds(*input.Runs, *m_FollowRun, scope.IsRealTime)) };
            const bool isUnreadable{ m_TrackStore.GetPhase(m_FollowKey) == TrackPhase::Failed };
            if (!isMarked && !m_IsRetake && !start.IsMoved && (isSeen || isUnreadable)) return;

            m_CueStart = start.Seconds;
            this->JumpToStart();
            return;
        }
        if (!isMarked && !m_IsRetake) return;

        if (m_ClockLoad == 0)
        {
            m_Cue = CuePhase::Still;
            m_StillUntil = After(input.Now, k_CueStillSeconds);
            return;
        }

        m_CueStart = isMarked ? *shot.Mark.StartSeconds : m_RetakeStart.value_or(input.Theater.Seconds);
        if (shot.Kind == ShotKind::Follow && IsLoopDue(shot, input, m_CueStart)) m_CueStart = 0.0;
        this->JumpToStart();
    }

    auto DirectorService::StartOfShot() const -> double
    {
        if (m_Cue != CuePhase::None) return m_CueStart;

        // note: Before 0 only in a shot that had played before its runs were loaded.
        return (std::max)(m_ShotStartSeconds + m_LoopedSeconds, 0.0);
    }

    auto DirectorService::JumpToStart() -> void
    {
        ++m_HoldSerial;
        m_Cue = CuePhase::Jumping;
        m_JumpSince.reset();
        m_GhostStep.reset();
    }

    auto DirectorService::StepCue(const Shot& shot, const DirectorInput& input) -> void
    {
        if (m_Cue == CuePhase::Jumping)
        {
            const bool isClockDue{ input.Theater.HoldSerial != m_HoldSerial };
            const bool isTrackDue{ this->IsTrackDue() };
            if (isClockDue || input.Theater.IsWaitingForPoses || isTrackDue)
            {
                // note: The clock and the camera are still meanwhile, which looks like a game that hangs, so a long wait says once what it is for.
                if (!m_JumpSince)
                {
                    m_JumpSince = input.Now;
                    m_IsJumpLogged = false;
                }
                if (!m_IsJumpLogged && duration<double>(input.Now - *m_JumpSince).count() >= k_LongCueSeconds)
                {
                    m_IsJumpLogged = true;
                    m_Log.Message("[DirectorService] WARNING: The shot \"{}\" has waited {:.0f} s to start, for {}.", shot.Name, k_LongCueSeconds,
                        isClockDue ? "the clock of the theater" : isTrackDue ? "the run of its ghost" : "the poses of the theater");
                }
                return;
            }

            // The ghost has no body at the start (a hole of the recording): the first second after it with one.
            if (IsGhostChosen(shot) && input.Runs && m_FollowRun)
            {
                const std::shared_ptr<const SubjectTrack> track{ m_TrackStore.Find(m_FollowKey) };
                const double first{ GhostStartSeconds(*input.Runs, *m_FollowRun, input.Theater.IsRealTime) };
                const std::optional<double> seconds{ track ? FirstBodySeconds(*track, input.Theater.Seconds - first) : std::nullopt };
                if (seconds && *seconds != input.Theater.Seconds - first)
                {
                    m_CueStart = first + *seconds;
                    this->JumpToStart();
                    return;
                }
            }

            // note: The clock says where it is: a start past the end of the runs is the end.
            m_ShotStartSeconds = input.Theater.Seconds;
            m_StillUntil = After(input.Now, k_CueStillSeconds);
            m_Cue = CuePhase::Still;
        }
        else if (m_Cue == CuePhase::Still && input.Now >= m_StillUntil)
        {
            m_ShotStart = input.Now;
            m_Cue = CuePhase::Running;
            if (m_Scene.IsOn()) m_Scene.Start(shot.Id, input.Now);
        }
    }

    auto DirectorService::IsClockOver(const Shot& shot, const DirectorInput& input) const -> bool
    {
        if (shot.End.Kind != ShotEndKind::Seconds || this->IsOffTheater(shot)) return false;

        // note: The end of the clock is the end of the longest run, and a ghost has its own (IsRunOver).
        const bool isAtEnd{ input.Theater.Seconds >= input.Theater.Length && !m_FollowRun };
        if (m_Cue == CuePhase::None)
        {
            if (!isAtEnd || input.Theater.IsLoop) return false;

            return m_ShotStartSeconds < input.Theater.Length || duration<double>(input.Now - m_ShotStart).count() >= static_cast<double>(shot.End.Value);
        }
        if (m_Cue != CuePhase::Running) return false;
        if (isAtEnd) return true;

        // note: The same sum the hold has, because the seconds since the start may round to a little less than the end.
        return m_IsRetake && input.Theater.Seconds >= m_ShotStartSeconds + static_cast<double>(shot.End.Value);
    }

    auto DirectorService::RunOverSeconds(const Shot& shot, const DirectorInput& input) const -> std::optional<double>
    {
        if (m_ClockLoad == 0 || !input.Runs || !m_FollowRun || shot.End.Kind == ShotEndKind::Hold) return std::nullopt;
        if (m_IsLoopDue && input.Panel.IsLoop) return std::nullopt;

        return GhostEndSeconds(*input.Runs, *m_FollowRun, input.Theater.IsRealTime) + k_GhostEndSeconds;
    }

    auto DirectorService::IsRunOver(const Shot& shot, const DirectorInput& input) -> bool
    {
        const std::optional<double> over{ this->RunOverSeconds(shot, input) };
        if (!over || input.Theater.Seconds < GhostEndSeconds(*input.Runs, *m_FollowRun, input.Theater.IsRealTime))
        {
            m_RunEndedAt.reset();
            return false;
        }

        // note: The pause of the user stops this second too. A mark and a retake play over it.
        const bool isPaused{ input.Panel.IsPaused && !m_IsRetake && !shot.Mark.StartSeconds };
        if (!m_RunEndedAt || isPaused) m_RunEndedAt = input.Now;
        if (input.Theater.Seconds >= *over) return true;

        return input.Theater.Seconds >= input.Theater.Length && duration<double>(input.Now - *m_RunEndedAt).count() >= k_GhostEndSeconds;
    }

    auto DirectorService::MakeHold(const Shot& shot, const DirectorInput& input) const -> std::optional<TheaterHold>
    {
        if (m_ClockLoad == 0 || m_Scene.IsOn() || m_Scene.IsWaiting()) return std::nullopt;

        const std::optional<double> over{ this->RunOverSeconds(shot, input) };
        if (m_Cue == CuePhase::None)
        {
            // note: Only so the clock stays at its end while the camera is still, instead of going back to 0. A serial the clock did not see would move it.
            return over && input.Theater.HoldSerial == m_HoldSerial ? std::optional<TheaterHold>{ TheaterHold{ .Serial = m_HoldSerial } } : std::nullopt;
        }

        TheaterHold hold{ .Serial = m_HoldSerial, .StartSeconds = m_CueStart, .IsStill = m_Cue != CuePhase::Running };
        if (shot.Mark.StartSeconds)
        {
            hold.Speed = shot.Mark.Speed;
            hold.IsRealTime = shot.Mark.IsRealTime;
            hold.Updates = shot.Mark.Updates;
        }
        else
        {
            // note: Paused, a shot in the clock of the theater would never end. One in the real clock turns around the frozen ghosts.
            hold.IsUnpaused = m_IsRetake && !this->IsOffTheater(shot);
        }

        // note: The player is some frames ahead of what is seen, so it is told where to stop and does not go past the last frame of the retake.
        const bool isStarted{ m_Cue == CuePhase::Still || m_Cue == CuePhase::Running };
        if (m_IsRetake && isStarted && shot.End.Kind == ShotEndKind::Seconds && !this->IsOffTheater(shot))
        {
            hold.StopSeconds = m_ShotStartSeconds + static_cast<double>(shot.End.Value);
        }
        if (m_IsRetake && isStarted && over) hold.StopSeconds = (std::min)(hold.StopSeconds.value_or(*over), *over);

        return hold;
    }

    auto DirectorService::ClearCue() -> void
    {
        m_Scene.Reset();
        m_Cue = CuePhase::None;
        if (!m_IsRetake) return;

        m_IsRetake = false;
        m_RetakeId = 0;
        m_RetakeStart.reset();
        m_IsCacheDirty = true;
    }

    auto DirectorService::PickRun(const Shot& shot, const DirectorInput& input, double clock, const SubjectKey& kept, const SubjectKey& last) const -> std::optional<std::size_t>
    {
        if (!input.Runs) return std::nullopt;

        auto scope{ GhostScopeOf(shot, input.Panel, clock, m_TrackStore.GetMapId()) };
        // The clock is about to go back to 0, and the runs that play there are the ones to choose from.
        if (IsLoopDue(shot, input, clock)) scope.Seconds = 0.0;
        if (shot.Ghost.Pick == GhostPick::Turn)
        {
            const std::optional<std::size_t> run{ FindGhost(*input.Runs, kept) };
            if (run && CanPickGhost(*input.Runs, *run, shot.Ghost, scope)) return run;
        }

        return PickGhost(*input.Runs, shot.Ghost, scope, last);
    }

    auto DirectorService::TakeSubject(const Shot& shot, const DirectorInput& input) -> void
    {
        const SubjectKey before{ std::exchange(m_FollowKey, SubjectKey{}) };
        m_FollowRun.reset();
        m_GhostStatus.reset();
        m_RunEndedAt.reset();
        m_IsLoopDue = false;
        m_IsWantDue = true;

        if (m_ClockLoad != 0)
        {
            const auto taken{ m_TakenGhosts.find(shot.Id) };
            const bool isRepeated{ before.Source != SubjectSource::Ghost && m_IsRetake && taken != m_TakenGhosts.end() };
            const double clock{ m_IsRetake ? m_RetakeStart.value_or(input.Theater.Seconds) : input.Theater.Seconds };
            m_FollowRun = this->PickRun(shot, input, clock, isRepeated ? taken->second : before, m_LastGhost);
            if (m_FollowRun)
            {
                const auto& run{ input.Runs->Runs[*m_FollowRun].Entry };
                m_FollowKey = GhostSubject(run);
                m_GhostStatus = GhostStatus{ .Episode = run.Episode, .Update = run.Update, .Return = run.Return };
                m_TakenGhosts[shot.Id] = m_FollowKey;
                if (shot.Ghost.Pick == GhostPick::Turn) m_LastGhost = m_FollowKey;
                m_IsLoopDue = !IsGhostChosen(shot) && !m_IsRetake && IsLoopDue(shot, input, input.Theater.Seconds);
            }
        }
        else if (const std::optional<std::uint32_t> agent{ input.HasRoster ? PickPovAgent(input.Roster, m_LastPovAgent) : std::nullopt })
        {
            m_FollowKey = LiveSubject(*agent);
            m_LastPovAgent = *agent;
        }

        if (m_FollowKey != before) this->ResetFollow();
    }

    auto DirectorService::IsAgentGone(const Shot& shot, const DirectorInput& input) const -> bool
    {
        if (!DoesShotNeedAgent(shot.Kind)) return false;
        if (m_ClockLoad != 0)
        {
            if (shot.Kind == ShotKind::Pov) return true;
            if (!input.Runs) return false;

            // note: The map may be known after the ghost was chosen, and one of another map is never seen.
            const std::uint32_t mapId{ m_TrackStore.GetMapId() };
            const std::uint32_t own{ m_FollowRun && *m_FollowRun < input.Runs->Runs.size() ? input.Runs->Runs[*m_FollowRun].MapId : 0 };
            return m_FollowKey == SubjectKey{} || (mapId != 0 && own != 0 && own != mapId);
        }

        const std::uint32_t agent{ shot.Kind == ShotKind::Follow ? LivePlayerOf(m_FollowKey) : m_PovHandle };
        return input.HasRoster && !std::ranges::contains(input.Roster, agent, &RosterEntry::Handle);
    }

    auto DirectorService::IsTrackDue() const -> bool
    {
        if (m_FollowKey.Source != SubjectSource::Ghost) return false;

        const std::optional<TrackPhase> phase{ m_TrackStore.GetPhase(m_FollowKey) };
        return phase != TrackPhase::Ready && phase != TrackPhase::Failed;
    }

    auto DirectorService::WantTracks(const DirectorInput& input) -> void
    {
        // note: Without the runs of the clock nothing can be chosen yet, so it stays due.
        if (m_IsWantDue && (m_ClockLoad == 0 || input.Runs))
        {
            m_IsWantDue = false;
            m_WantedGhosts.clear();
            if (m_FollowKey.Source == SubjectSource::Ghost) m_WantedGhosts.push_back(m_FollowKey);

            SubjectKey last{ m_LastGhost };
            const std::size_t count{ m_ClockLoad == 0 || m_IsRetake ? 0 : m_Playlist.size() };

            // The clock the next shots will find, as far as the ends of the ones before say it.
            const auto endOf{ [this, &input](const Shot& shot, double start)
            {
                const double end{ shot.End.Kind == ShotEndKind::Seconds && !this->IsOffTheater(shot) ? start + static_cast<double>(shot.End.Value) : start };
                return input.Panel.IsLoop && input.Theater.Length > 0.0 ? std::fmod(end, input.Theater.Length) : end;
            } };
            double clock{ input.Theater.Seconds };
            if (!m_IsHolding && m_Index < count) clock = endOf(m_File.Shots[m_Playlist[m_Index]], m_Cue == CuePhase::Jumping ? m_CueStart : m_ShotStartSeconds);
            for (std::size_t offset{ m_IsHolding ? std::size_t{ 0 } : std::size_t{ 1 } }; offset < count && m_WantedGhosts.size() < k_TracksAhead; ++offset)
            {
                const Shot& shot{ m_File.Shots[m_Playlist[(m_Index + offset) % count]] };
                const std::optional<std::size_t> run{ shot.Kind == ShotKind::Follow ? this->PickRun(shot, input, clock, SubjectKey{}, last) : std::nullopt };
                const double start{ run && IsGhostChosen(shot) ? StartOfGhost(*input.Runs, *run, shot, GhostScopeOf(shot, input.Panel, clock)).Seconds
                    : shot.Mark.StartSeconds.value_or(clock) };
                if (run || !DoesShotNeedAgent(shot.Kind)) clock = endOf(shot, start);
                if (!run) continue;

                const SubjectKey key{ GhostSubject(input.Runs->Runs[*run].Entry) };
                if (shot.Ghost.Pick == GhostPick::Turn) last = key;
                if (!std::ranges::contains(m_WantedGhosts, key)) m_WantedGhosts.push_back(key);
            }
        }

        // note: Asked every frame: the store forgets who wants what with each load, which may reach it after this.
        m_TrackStore.Want(TrackUser::Director, m_WantedGhosts);
    }

    auto DirectorService::DropTracks() -> void
    {
        m_WantedGhosts.clear();
        m_IsWantDue = true;
        m_TrackStore.Want(TrackUser::Director, m_WantedGhosts);
    }

    auto DirectorService::DescribePhase(const Shot& shot, std::optional<double> seconds) -> void
    {
        if (!m_GhostStatus) return;

        const std::shared_ptr<const SubjectTrack> track{ m_TrackStore.Find(m_FollowKey) };
        m_GhostStatus->IsFlagUnknown = track && !track->OwnFlag && DoesShotNeedFlags(shot);
        if (!track)
        {
            m_GhostStatus->Phase = this->IsTrackDue() ? GhostPhase::Reading : GhostPhase::Unreadable;
            return;
        }
        if (!seconds)
        {
            m_GhostStatus->Phase = GhostPhase::NotStarted;
            return;
        }

        const bool isOver{ *seconds * static_cast<double>(k_TicksPerSecond) > static_cast<double>(track->TickEnd - track->Key.TickStart) };
        m_GhostStatus->Phase = SubjectAt(*track, *seconds) ? GhostPhase::Playing : isOver ? GhostPhase::Ended : GhostPhase::NoBody;
    }

    auto DirectorService::ResetFollow() -> void
    {
        m_FollowView.reset();
        m_GhostStep.reset();
        m_FollowAim.reset();
        m_FollowHorizontal.reset();
        m_FrameYaw.reset();
        m_MotionState = FollowMotionState{};
        m_FollowPivot.reset();
        m_FollowTime.reset();
        m_WallRequest.reset();
        m_FollowKeptDistance.reset();
        m_FollowLift.reset();
    }

    auto DirectorService::IsPathDue(const Shot& shot, const DirectorInput& input) -> bool
    {
        const ShotSubject* const subject{ SubjectOf(shot) };
        std::string name{ shot.Path ? shot.Path->File : subject ? MoverKeyOf(*subject, shot.Eye) : std::string{} };
        if (m_PathName != name)
        {
            m_PathName = std::move(name);
            m_Path.reset();
            m_Mover.reset();
            m_HeldActor.reset();
            m_PathSince = input.Now;

            // note: The name of the way of an object has the place of the camera too, and an edit of only that keeps the second.
            const ShotSubject taken{ subject ? *subject : ShotSubject{} };
            if (taken.Kind != m_Subject.Kind || taken.Name != m_Subject.Name || taken.Node != m_Subject.Node) m_HeldSecond.reset();
            m_Subject = taken;
        }
        if ((!shot.Path && !subject) || m_Path || m_Mover)
        {
            // note: Also for a shot that has nothing to wait for any more, because it was changed while it waited.
            m_IsPathStarting = false;
            return false;
        }

        // note: One that could not be read is taken as soon as it can, also in the middle of the shot.
        const bool canWait{ m_IsPathStarting && duration<double>(input.Now - m_PathSince).count() < k_PathWaitSeconds };
        if (canWait && m_PathStore.GetAnswered() < m_PathQuestion) return true;

        const std::shared_ptr<const PathLibrary> library{ m_PathStore.Share() };
        const std::shared_ptr<const MoverLibrary> movers{ m_PathStore.ShareMovers() };
        const auto file{ shot.Path ? library->Files.find(m_PathName) : library->Files.end() };
        const auto mover{ subject ? movers->Files.find(m_PathName) : movers->Files.end() };
        if (file == library->Files.end() && mover == movers->Files.end() && canWait) return true;

        m_IsPathStarting = false;
        if (file != library->Files.end()) m_Path = file->second.Path;
        if (mover != movers->Files.end()) m_Mover = mover->second.Track;
        return false;
    }

    auto DirectorService::TakeReference(const DirectorInput& input) -> void
    {
        const std::optional<std::uint32_t> id{ m_Store.ConsumeReference() };
        if (!id) return;

        const std::shared_ptr<const MoverLibrary> library{ m_PathStore.ShareMovers() };
        m_Store.Edit([&](DirectorFile& file) {
            const std::optional<std::size_t> index{ FindShotIndex(file, *id) };
            if (!index || !file.Shots[*index].Rail) return false;

            Shot& shot{ file.Shots[*index] };
            const std::string name{ MoverKeyOf(shot.Rail->Subject, shot.Eye) };
            const auto mover{ library->Files.find(name) };

            // note: A retake that ended shows its subject at the second it stays with, and that is where it is now for who looks at it.
            const bool isHeld{ m_Cue == CuePhase::Done && *id == m_ShotId && name == m_PathName && m_Mover && m_HeldSecond };
            if (!isHeld && (mover == library->Files.end() || !mover->second.Track)) return false;

            const MoverTrack& track{ isHeld ? *m_Mover : *mover->second.Track };
            const std::optional<double> seconds{ isHeld ? m_HeldSecond : this->SecondOf(track, input) };
            if (!seconds)
            {
                m_Log.Message("[DirectorService] WARNING: The reference of \"{}\" is not taken: {} is not drawn, so where it is now is not known.", shot.Name, shot.Rail->Subject.Name);
                return false;
            }

            shot.Rail->Reference = MoverAt(track, *seconds, static_cast<double>(shot.Rail->Smooth));
            return true;
        });
    }

    auto DirectorService::SecondOf(const MoverTrack& track, const DirectorInput& input) const -> std::optional<double>
    {
        if (track.Clock == 0) return 0.0;

        const auto actor{ std::ranges::find(input.Actors, track.Clock, &StageActor::Id) };
        const auto clock{ actor != input.Actors.end() && !actor->Clip.empty() ? m_ClockStore.GetClock(track.Clock) : std::nullopt };

        // note: It goes on after the end of a clip that is not a loop, as what was thrown near it does.
        return clock ? std::optional<double>{ clock->Elapsed } : std::nullopt;
    }

    auto DirectorService::MoverPose(const Shot& shot, const DirectorInput& input) -> std::optional<CameraPose>
    {
        const std::string& name{ SubjectOf(shot)->Name };
        const std::shared_ptr<const MoverLibrary> library{ m_PathStore.ShareMovers() };
        const auto file{ library->Files.find(m_PathName) };
        if (file != library->Files.end()) m_MoveProblem = file->second.Problem;

        // note: The scene of the Animator may change under the shot: the camera goes on with the new way. A retake that ended stays as it was, so it has neither
        // the new way nor the second the actor is at now, and one that waits for the reader does not start with the way there was.
        const bool isOver{ m_Cue == CuePhase::Done };
        if (!isOver && !m_IsPathStarting && file != library->Files.end() && file->second.Track) m_Mover = file->second.Track;
        if (m_MoveProblem.empty() && !m_Mover) m_MoveProblem = std::format("the way of {} is being worked out", name);
        if (!m_Mover) return std::nullopt;

        std::optional<double> seconds{ isOver ? m_HeldSecond : std::nullopt };
        if (!seconds) seconds = this->SecondOf(*m_Mover, input);
        if (!seconds)
        {
            m_MoveProblem = std::format("{} is not drawn, so its time is not known", name);
            return std::nullopt;
        }
        m_HeldSecond = seconds;
        return shot.Rail ? RailPose(shot, *m_Mover, *seconds) : ChasePose(shot, *m_Mover, *seconds);
    }

    auto DirectorService::FixedPose(const Shot& shot, const DirectorInput& input, double elapsed) -> std::optional<CameraPose>
    {
        m_MoveProblem.clear();
        if (SubjectOf(shot)) return this->MoverPose(shot, input);
        if (!shot.Path) return SampleKeys(shot, elapsed);

        const std::shared_ptr<const PathLibrary> library{ m_PathStore.Share() };
        const auto file{ library->Files.find(shot.Path->File) };
        if (file != library->Files.end() && !file->second.Problem.empty()) m_MoveProblem = std::format("the file {}: {}", shot.Path->File, file->second.Problem);
        else if (!m_Path) m_MoveProblem = std::format("the file {} is being read", shot.Path->File);
        if (!m_Path) return std::nullopt;

        const CameraPose pose{ SamplePath(*m_Path, shot.Path->FromSeconds + elapsed) };
        if (m_Path->Space == PathSpace::World) return pose;

        const std::string& name{ shot.Path->Actor.empty() ? m_Path->Actor : shot.Path->Actor };

        // note: The camera of a retake that ended stays, wherever its actor is moved to.
        if (m_Cue == CuePhase::Done && m_HeldActor && m_HeldActor->Name == name) return PlaceAtActor(pose, *m_HeldActor);

        const StageActor* const actor{ FindStageActor(input.Actors, name) };
        if (actor == nullptr)
        {
            m_MoveProblem = name.empty() ? std::format("the file {} is relative to an actor and nothing says which one", shot.Path->File)
                : std::format("the actor {} is not in the scene of the Animator", name);
            return std::nullopt;
        }
        if (m_MoveProblem.empty() && std::ranges::count(input.Actors, name, &StageActor::Name) > 1)
        {
            m_MoveProblem = std::format("the scene has more than one actor {}: the first one is used", name);
        }
        m_HeldActor = *actor;
        return PlaceAtActor(pose, *actor);
    }

    auto DirectorService::Begin(std::size_t first, int direction, const DirectorInput& input) -> void
    {
        const bool hasRuns{ m_ClockLoad != 0 };
        const bool isAgentKnown{ hasRuns ? input.Runs && m_TrackStore.HasHeads() : input.HasRoster };
        const std::optional<std::uint32_t> agent{ !hasRuns && input.HasRoster ? PickPovAgent(input.Roster, m_LastPovAgent) : std::nullopt };
        const double clock{ m_IsRetake ? m_RetakeStart.value_or(input.Theater.Seconds) : input.Theater.Seconds };
        const auto hasAgent{ [&](const Shot& shot)
        {
            return hasRuns ? shot.Kind == ShotKind::Follow && this->PickRun(shot, input, clock, SubjectKey{}, m_LastGhost).has_value() : agent.has_value();
        } };

        // note: Without a Tick the roster is not known yet. A POV shot that comes first waits for it instead of being skipped, so the playlist starts in
        // its order. The same with the runs of the theater and with the map of the match, which says which of them can be followed.
        const bool isWaitingForAgent{ !isAgentKnown && first < m_Playlist.size() && m_Playlist[first] < m_File.Shots.size() &&
            DoesShotNeedAgent(m_File.Shots[m_Playlist[first]].Kind) && IsShotValid(m_File.Shots[m_Playlist[first]]) };

        std::optional<std::size_t> position{ isWaitingForAgent ? std::nullopt : NextPlayableShot(m_File.Shots, m_Playlist, first, direction, hasAgent) };

        // note: A retake waits for its shot and never takes another one instead.
        if (m_IsRetake && m_RetakeId != 0 && position != first) position.reset();
        m_Cue = CuePhase::None;
        m_Scene.Reset();

        m_PovHandle = k_NoHandle;
        m_FollowKey = SubjectKey{};
        m_FollowRun.reset();
        m_GhostStatus.reset();
        m_RunEndedAt.reset();
        m_IsLoopDue = false;
        m_IsWantDue = true;
        this->ResetFollow();

        if (!position)
        {
            m_IsHolding = true;
            m_RetryAt = After(input.Now, isAgentKnown ? k_RetrySeconds : 0.0);
            return;
        }

        const Shot& shot{ m_File.Shots[m_Playlist[*position]] };

        m_IsHolding = false;
        m_Index = *position;
        m_ShotId = shot.Id;
        m_RoundChanges = 0;
        m_ShotStart = input.Now;
        m_ShotStartSeconds = input.Theater.Seconds;
        m_LoopedSeconds = 0.0;
        m_Elapsed = 0.0;
        m_PathName.clear();
        m_Path.reset();
        m_Mover.reset();
        m_HeldSecond.reset();
        m_HeldActor.reset();
        m_IsPathStarting = shot.Path || SubjectOf(shot);
        this->IsPathDue(shot, input);
        m_Scene.Ask(shot, input);

        if (shot.Kind == ShotKind::Pov)
        {
            m_PovHandle = *agent;
            m_LastPovAgent = *agent;
        }
        else if (shot.Kind == ShotKind::Follow)
        {
            this->TakeSubject(shot, input);
        }

        this->StartCue(shot, input);
    }

    auto DirectorService::Start(const DirectorInput& input, const std::optional<RoundKey>& round, bool isForNewMatch) -> bool
    {
        if (m_Playlist.empty() && !isForNewMatch) return false;

        m_IsRunning = true;

        // The round the playback starts in is the baseline, so it is not a change.
        m_LastRound = round;

        m_PathQuestion = m_PathStore.Ask();
        this->Begin(0, 1, input);
        return true;
    }

    auto DirectorService::Update(const DirectorInput& input) -> DirectorFrame
    {
        if (m_Store.ConsumeTogglePlay()) m_Store.SetPlaying(!m_Store.IsPlaying());
        this->TakeReference(input);

        const int steps{ m_Store.ConsumeStep() };
        const std::optional<std::string> fromStart{ m_Store.ConsumePlayFromStart() };
        const std::optional<std::uint32_t> retake{ m_Store.ConsumeRetake() };

        // note: A new match forgets what the last one asked for: the warning of an unknown sequence is said once per match, and the sequence of the bench
        // does not stay for a match that did not ask for it (the request of this match, if any, comes with fromStart and sets it again). The last pose and the
        // last bot are of the other match too.
        if (const std::uint64_t matchId{ m_Store.GetMatchId() }; matchId != m_UpdateMatchId)
        {
            m_UpdateMatchId = matchId;
            m_WarnedSequence.clear();
            m_KeptFrame.reset();
            if (!fromStart) this->ClearRequestedSequence();
        }

        if (retake) m_Store.SetPlaying(true);

        if (!m_Store.IsPlaying())
        {
            m_IsRunning = false;
            m_IsHolding = false;
            this->DropTracks();
            this->ClearCue();
            this->ClearRequestedSequence();
            m_KeptFrame.reset();
            m_Store.SetStatus(DirectorStatus{});
            return DirectorFrame{};
        }

        if (fromStart)
        {
            m_RequestedSequence = *fromStart;
            m_IsCacheDirty = true;
            m_IsRunning = false;
        }

        // A step and a match that starts leave the retake, and the playlist goes on.
        if (fromStart || steps != 0) this->ClearCue();
        if (retake)
        {
            // The last shot that played is of another file after a load.
            const bool isSameFile{ m_Store.GetLoadSerial() == m_CacheLoadSerial };
            if (!m_IsRetake) m_ReturnIndex = isSameFile ? std::optional<std::size_t>{ m_Index } : std::nullopt;
            m_IsRetake = true;
            m_RetakeId = *retake != 0 ? *retake : isSameFile ? m_ShotId : 0;

            // The shot that plays, or a retake that ended, is repeated from its own start and not from where the clock got to.
            const bool isRepeated{ m_IsRunning && !m_IsHolding && isSameFile && m_RetakeId == m_ShotId && m_ClockLoad != 0 && m_ClockLoad == input.Theater.Load && !m_Scene.IsOn() };
            m_RetakeStart = isRepeated ? std::optional<double>{ this->StartOfShot() } : std::nullopt;
            m_IsCacheDirty = true;
        }

        const bool isLoaded{ this->Refresh() };
        // note: A pose of another map or of the match before is not one to stay at.
        if (isLoaded || !m_IsRunning) m_KeptFrame.reset();
        const bool isClockChanged{ this->TakeClock(input) };

        const std::optional<RoundKey> round{ input.Round ? std::optional<RoundKey>{ RoundKey{ .MatchId = m_Store.GetMatchId(), .Round = *input.Round } } : std::nullopt };

        if (retake)
        {
            if (!FindShotIndex(m_File, m_RetakeId)) m_RetakeId = 0;
            if (m_RetakeId != 0) m_ShotId = m_RetakeId;

            const std::optional<std::size_t> position{ m_RetakeId != 0 ? this->LocateCurrent() : m_Playlist.empty() ? std::nullopt : std::optional<std::size_t>{ 0 } };
            if (!position) return this->EndPlayback();

            m_IsRunning = true;
            m_LastRound = round;
            m_PathQuestion = m_PathStore.Ask();
            this->Begin(*position, 1, input);
            if (!m_IsHolding) m_RetakeId = m_ShotId;
            return this->Publish(input);
        }

        if (!m_IsRunning)
        {
            if (!this->Start(input, round, fromStart.has_value()))
            {
                return this->EndPlayback();
            }

            return this->Publish(input);
        }

        const bool isRoundChanged{ round.has_value() && IsRoundChange(m_LastRound, *round) };
        if (round) m_LastRound = round;

        const std::size_t count{ m_Playlist.size() };

        if (isLoaded)
        {
            // Another map: its own file, from the first shot.
            if (m_IsRetake) return this->EndPlayback();
            this->Begin(0, 1, input);
        }
        else if (steps != 0)
        {
            // note: The place of the shot is looked for again: a retake may have had a playlist of its own.
            if (!this->LocateCurrent() && m_ReturnIndex) m_Index = *m_ReturnIndex;
            m_ReturnIndex.reset();
            const std::ptrdiff_t size{ static_cast<std::ptrdiff_t>(count) };
            const std::ptrdiff_t target{ size == 0 ? 0 : ((static_cast<std::ptrdiff_t>(m_Index) + steps) % size + size) % size };
            this->Begin(static_cast<std::size_t>(target), steps > 0 ? 1 : -1, input);
        }
        else if (m_IsHolding)
        {
            if (input.Now >= m_RetryAt) this->Begin(m_IsRetake && m_RetakeId != 0 ? this->LocateCurrent().value_or(0) : 0, 1, input);
        }
        else if (const std::optional<std::size_t> position{ this->LocateCurrent() }; !position)
        {
            // An edit took the shot that was playing out of the playlist: the one that took its place goes on. A retake has no other.
            if (m_IsRetake) return this->EndPlayback();
            this->Begin(m_Index < count ? m_Index : 0, 1, input);
        }
        else
        {
            const Shot& shot{ m_File.Shots[m_Playlist[*position]] };

            // Runs that are loaded, replaced or unloaded change who a Follow shot follows: a ghost with them, a bot without them.
            const bool isSubjectDue{ isClockChanged || m_FollowKey == SubjectKey{} };
            bool isChosen{ false };
            if (shot.Kind == ShotKind::Follow && m_Cue != CuePhase::Done && isSubjectDue)
            {
                this->TakeSubject(shot, input);
                isChosen = IsGhostChosen(shot) && m_FollowRun;
            }

            // The actor whose clip is the clock came, went or plays another clip: the shot starts again by the clock it has now. A retake that ended stays as it is.
            const bool isSceneChanged{ m_Cue != CuePhase::Done && m_Scene.Ask(shot, input) };
            if (isSceneChanged)
            {
                m_ShotStart = input.Now;
                m_ShotStartSeconds = input.Theater.Seconds;
                m_LoopedSeconds = 0.0;
            }

            // The reader looked for the way before the actor was there, so it is asked again.
            if (isSceneChanged && m_Scene.IsOn() && SubjectOf(shot))
            {
                m_PathQuestion = m_PathStore.Ask();
                m_PathSince = input.Now;
                m_IsPathStarting = true;
                m_Mover.reset();
            }

            // Runs that are loaded, replaced or unloaded under a shot with a cue start it again, but for one that goes by an actor.
            const bool isByScene{ m_Scene.IsOn() || m_Scene.IsWaiting() };
            const bool isCueDue{ !isByScene && isClockChanged && m_Cue != CuePhase::Done && (m_IsRetake || (m_ClockLoad != 0 && shot.Mark.StartSeconds)) };
            if (isSceneChanged || isCueDue || isChosen) this->StartCue(shot, input);
            else if (!isByScene && isClockChanged && m_ClockLoad == 0 && m_Cue != CuePhase::Done) m_Cue = CuePhase::None;

            if (m_Scene.IsWaiting()) return this->Publish(input);

            // The file of a path is on its way: the shot is at its start until it comes.
            // note: Without a cue it starts in the frame it comes in. With one the clock of the theater is held at the start, and the still second is the one after it.
            const bool wasStarting{ m_IsPathStarting };
            const bool isPathDue{ this->IsPathDue(shot, input) };
            if (wasStarting && m_Cue == CuePhase::None)
            {
                m_ShotStart = input.Now;
                m_ShotStartSeconds = input.Theater.Seconds;
                m_LoopedSeconds = 0.0;
                if (m_Scene.IsOn()) m_Scene.Start(shot.Id, input.Now);
            }
            if (wasStarting && m_Cue == CuePhase::Still) m_StillUntil = After(input.Now, k_CueStillSeconds);
            if (isPathDue) return this->Publish(input);

            this->StepCue(shot, input);
            if (m_Cue != CuePhase::None && m_Cue != CuePhase::Running) return this->Publish(input);

            // A POV or Follow agent that left the table ends its shot. Without a Tick nothing is known, so nothing ends.
            const bool isAgentGone{ this->IsAgentGone(shot, input) };

            // The loop of the theater: a shot with no cue goes on over it, so one longer than what was left, or than all the runs, still ends.
            // note: Not seen by the seconds since the start, which are not negative after it for a shot that started at 0.
            const bool isLooped{ input.Theater.IsLoop && !isClockChanged && m_TheaterSeconds < m_LastTheaterSeconds && m_TheaterSeconds < k_LoopMarginSeconds &&
                m_LastTheaterSeconds > input.Theater.Length - k_LoopMarginSeconds };
            if (isLooped && m_Cue == CuePhase::None)
            {
                m_ShotStartSeconds -= input.Theater.Length;
                m_LoopedSeconds += input.Theater.Length;
                if (std::exchange(m_IsLoopDue, false)) m_GhostStep.reset();
            }

            if (m_Scene.IsOn()) m_Scene.Step(input.Now);
            double elapsed{ this->ElapsedOf(shot, input) };
            if (elapsed < 0.0 && m_Cue == CuePhase::Running)
            {
                // With a cue it starts again with it.
                this->JumpToStart();
                return this->Publish(input);
            }
            if (elapsed < 0.0)
            {
                // A scrub or the loop took the clock of the theater before the start of the shot: it starts again there, with the same agent.
                m_ShotStartSeconds = input.Theater.Seconds;
                m_LoopedSeconds = 0.0;
                m_IsLoopDue = false;
                m_GhostStep.reset();
                elapsed = 0.0;

                // A chosen ghost may not play there, and then the clock goes to its run.
                if (IsGhostChosen(shot)) this->StartCue(shot, input);
                if (m_Cue != CuePhase::None) return this->Publish(input);
            }

            // note: With ghosts on screen the rounds are the ones of the match behind them, so they end nothing.
            m_RoundChanges = m_ClockLoad != 0 ? 0 : AddRoundChange(m_RoundChanges, isRoundChanged, elapsed);

            const std::optional<std::size_t> next{ Advance(AdvanceInput{ .Count = count, .Index = *position, .ElapsedSeconds = elapsed, .End = shot.End,
                .RoundChanges = m_RoundChanges }) };

            const bool isRunOver{ this->IsRunOver(shot, input) };
            const bool isOver{ next.has_value() || isAgentGone || isRunOver || this->IsClockOver(shot, input) };
            if (isOver && m_IsRetake)
            {
                // The camera of a ghost goes to that end too, which the frame before did not see.
                if (m_FollowRun) this->UpdateFollow(shot, input);

                // The last frame of a retake is its end, whatever the frame that saw it.
                m_Elapsed = shot.End.Kind == ShotEndKind::Seconds ? (std::min)(elapsed, static_cast<double>(shot.End.Value)) : elapsed;
                m_Cue = CuePhase::Done;

                // The actor stays with the camera, at the very second of the end.
                if (m_Scene.IsOn())
                {
                    const double held{ m_Scene.HoldAt(m_Elapsed) };
                    if (m_Mover && m_Mover->Clock == m_Scene.GetActor()) m_HeldSecond = held;
                }
            }
            else if (isOver)
            {
                // note: In the theater the next shot starts where this one ended and not at the first frame after it, so the cameras of a sequence are the same
                // at any frame rate. A scrub past the end is not that.
                const std::optional<double> over{ isRunOver && !next ? this->RunOverSeconds(shot, input) : std::nullopt };
                const double end{ over.value_or(m_ShotStartSeconds + static_cast<double>(shot.End.Value)) };
                const bool isEndKnown{ over || (next && shot.End.Kind == ShotEndKind::Seconds) };
                const double late{ input.Theater.Seconds - end };
                const bool isCarried{ !this->IsOffTheater(shot) && isEndKnown && late >= -1e-6 && late <= k_MaxCarrySeconds };

                // note: The same between two shots that go by the same actor, in seconds of its clip.
                const std::uint32_t actor{ m_Scene.IsOn() && isEndKnown ? m_Scene.GetActor() : 0 };
                const double lateInClip{ elapsed - static_cast<double>(shot.End.Value) };

                this->Begin(next.value_or((*position + 1) % count), 1, input);
                if (isCarried && !m_IsHolding) m_ShotStartSeconds = end;
                if (actor != 0 && lateInClip <= k_MaxCarrySeconds && m_Scene.IsOn() && m_Scene.GetActor() == actor && m_Cue == CuePhase::None) m_Scene.Start(m_ShotId, input.Now, lateInClip);
            }
        }

        return this->Publish(input);
    }

    auto DirectorService::EndPlayback() -> DirectorFrame
    {
        m_Store.SetPlaying(false);
        m_Store.SetStatus(DirectorStatus{});
        m_IsRunning = false;
        m_IsHolding = false;
        this->DropTracks();
        this->ClearCue();
        m_KeptFrame.reset();
        return DirectorFrame{};
    }

    auto DirectorService::WaitingFrame(const DirectorInput& input) const -> DirectorFrame
    {
        DirectorFrame waiting{ m_KeptFrame.value_or(DirectorFrame{ .IsPlaying = true }) };

        // note: With runs loaded the bots are hidden. Without a Tick nothing is known, so the bot stays.
        const bool isBotGone{ input.HasRoster && !std::ranges::contains(input.Roster, waiting.PovPlayer, &RosterEntry::Handle) };
        if (m_ClockLoad != 0 || isBotGone) waiting.PovPlayer = k_NoHandle;
        return waiting;
    }

    auto DirectorService::Publish(const DirectorInput& input) -> DirectorFrame
    {
        this->WantTracks(input);

        const std::size_t count{ m_Playlist.size() };
        const bool isShotThere{ !m_IsHolding && m_Index < count && m_Playlist[m_Index] < m_File.Shots.size() };
        const Shot* shot{ isShotThere ? &m_File.Shots[m_Playlist[m_Index]] : nullptr };

        DirectorStatus status{ .IsPlaying = true, .IsHolding = true, .Index = m_Index, .Count = count, .IsRetake = m_IsRetake, .SequenceName = m_File.ActiveSequence };

        if (!shot || !IsShotValid(*shot))
        {
            const DirectorFrame waiting{ this->WaitingFrame(input) };
            status.PovPlayer = waiting.PovPlayer;
            m_Store.SetStatus(std::move(status));
            return waiting;
        }

        // note: Every frame of the still second, also while the file of the path is waited for, so nothing is left held if the playback stops there.
        if (m_Scene.IsOn() && m_Cue == CuePhase::Still) m_Scene.PutAt(m_CueStart);

        const std::optional<TheaterHold> hold{ this->MakeHold(*shot, input) };
        status.Cue = m_Cue;
        status.MoveProblem = m_Scene.GetProblem();
        if (m_Scene.IsOn() && shot->Scene) status.SceneActor = shot->Scene->Actor;

        if (shot->Kind == ShotKind::Follow)
        {
            // note: The camera of a retake that ended stays, whatever its agent does.
            if (m_Cue != CuePhase::Done || !m_FollowView) this->UpdateFollow(*shot, input);
            status.Ghost = m_GhostStatus;

            // note: Without a pose yet (no body seen since the shot started) the camera stays where the shot before left it. The first one leaves it as it is, like a POV shot that waits for its roster.
            if (!m_FollowView)
            {
                DirectorFrame waiting{ this->WaitingFrame(input) };
                status.PovPlayer = waiting.PovPlayer;
                m_Store.SetStatus(std::move(status));

                // note: The ray goes out even without a pose: the answer is what starts the shot (A3).
                waiting.Hold = hold;
                waiting.Wall = m_WallRequest;
                return waiting;
            }
        }

        const double elapsed{ (std::max)(0.0, this->ElapsedOf(*shot, input)) };
        m_Elapsed = elapsed;
        status.ElapsedSeconds = static_cast<float>(elapsed);
        status.End = shot->End;

        DirectorFrame frame{ .IsPlaying = true, .HasShot = true, .Kind = shot->Kind, .Hold = hold, .FovDegrees = shot->FovDegrees };

        if (shot->Kind == ShotKind::Fixed)
        {
            const std::optional<CameraPose> pose{ this->FixedPose(*shot, input, elapsed) };
            if (!m_MoveProblem.empty()) status.MoveProblem += (status.MoveProblem.empty() ? "" : "\n") + m_MoveProblem;

            // note: Nothing is made up in its place: the camera stays where it was, and the time of the shot goes on.
            if (!pose)
            {
                DirectorFrame waiting{ this->WaitingFrame(input) };
                waiting.Hold = hold;
                status.ShotName = shot->Name;
                status.PovPlayer = waiting.PovPlayer;
                m_Store.SetStatus(std::move(status));
                return waiting;
            }

            frame.Eye = pose->Eye;
            frame.Yaw = pose->Yaw;
            frame.Pitch = pose->Pitch;
            // note: The points start from the one of the shot, and one of the shot wins over the one of a file.
            if (!shot->Path || !frame.FovDegrees) frame.FovDegrees = pose->FovDegrees;
        }
        else if (shot->Kind == ShotKind::Orbit)
        {
            const ShotPose pose{ OrbitPose(*shot, elapsed) };
            const ShotYawPitch angles{ YawPitchOf(pose.Forward) };

            frame.Eye = pose.Eye;
            frame.Yaw = angles.Yaw;
            frame.Pitch = angles.Pitch;
        }
        else if (shot->Kind == ShotKind::Follow)
        {
            const ShotYawPitch angles{ FollowYawPitch(*shot, FollowAim{ .Eye = m_FollowView->Eye, .Look = m_FollowView->Look }, m_FollowView->Forward) };

            frame.Eye = m_FollowView->Eye;
            frame.Yaw = angles.Yaw;
            frame.Pitch = angles.Pitch;
            frame.Followed = m_FollowKey;
            frame.Wall = m_WallRequest;
        }
        else
        {
            frame.PovPlayer = m_PovHandle;
        }

        // note: The sway is last, over whatever the shot does. What a Follow shot chases with does not have it.
        if (shot->Float && shot->Kind != ShotKind::Pov)
        {
            const CameraPose swayed{ AddFloat(CameraPose{ .Eye = frame.Eye, .Yaw = frame.Yaw, .Pitch = frame.Pitch }, *shot->Float, elapsed) };
            frame.Eye = swayed.Eye;
            frame.Yaw = swayed.Yaw;
            frame.Pitch = swayed.Pitch;
        }

        // note: A POV shot has no pose, only who the game shows.
        m_KeptFrame = DirectorFrame{ .IsPlaying = true, .IsKept = shot->Kind != ShotKind::Pov, .Eye = frame.Eye, .Yaw = frame.Yaw, .Pitch = frame.Pitch,
            .FovDegrees = frame.FovDegrees, .PovPlayer = frame.PovPlayer };

        status.IsHolding = false;
        status.IsTheaterClock = !this->IsOffTheater(*shot);
        status.RoundChanges = m_RoundChanges;
        status.ShotId = shot->Id;
        status.Kind = shot->Kind;
        status.ShotName = shot->Name;
        status.PovPlayer = frame.PovPlayer;
        status.Followed = frame.Followed;
        status.FovDegrees = frame.FovDegrees;
        status.IsFovIgnored = frame.FovDegrees && input.IsFovIgnored;

        m_Store.SetStatus(std::move(status));
        return frame;
    }

    auto DirectorService::ViewOfPose() const -> FollowView
    {
        if (!m_FollowAim) return FollowView{};

        // note: The crane lifts the eye over the clamped pose and the look point stays, so it looks down over the head (A4).
        return FollowView{ .Eye = VecMath::Add(m_FollowAim->Eye, VecMath::Scale(k_WorldUp, m_FollowLift.value_or(0.0f))), .Look = m_FollowAim->Look, .Forward = m_FollowForward };
    }

    auto DirectorService::UpdateFollow(const Shot& shot, const DirectorInput& input) -> void
    {
        if (m_FollowKey.Source == SubjectSource::Ghost) return this->UpdateGhost(shot, input);

        m_WallRequest.reset();
        const auto agent{ std::ranges::find(input.Subjects, m_FollowKey, &FollowSubject::Key) };
        if (agent == input.Subjects.end()) return;

        const double dt{ m_FollowTime ? duration<double>(input.Now - *m_FollowTime).count() : 0.0 };
        this->StepFollow(shot, *agent, input, (std::max)(0.0, this->ElapsedOf(shot, input)), dt);
        if (m_FollowAim) m_FollowView = this->ViewOfPose();
    }

    auto DirectorService::UpdateGhost(const Shot& shot, const DirectorInput& input) -> void
    {
        if (!input.Runs || !m_FollowRun) return;

        // note: While the clock is on its way the camera is already at the start.
        const bool isJumping{ m_Cue == CuePhase::Jumping };
        const bool isRealTime{ isJumping ? GhostScopeOf(shot, input.Panel, m_CueStart).IsRealTime : input.Theater.IsRealTime };
        const double start{ isJumping ? m_CueStart : m_ShotStartSeconds };
        const double clock{ isJumping ? m_CueStart : input.Theater.Seconds };
        this->DescribePhase(shot, GhostSecondsAt(*input.Runs, *m_FollowRun, clock, isRealTime));

        const std::shared_ptr<const SubjectTrack> track{ m_TrackStore.Find(m_FollowKey) };
        if (!track)
        {
            m_WallRequest.reset();
            return;
        }

        // note: The margin is for a clock that rounds to a little more than a step.
        const double place{ (std::max)(0.0, clock - start) * k_GhostStepsPerSecond };
        const std::int64_t needed{ static_cast<std::int64_t>(std::ceil(place - 1e-6)) };
        const auto step{ [&](std::int64_t index, double dt)
        {
            const double at{ static_cast<double>(index) / k_GhostStepsPerSecond };
            const std::optional<double> seconds{ GhostSecondsAt(*input.Runs, *m_FollowRun, start + at, isRealTime) };
            const std::optional<FollowSubject> agent{ seconds ? SubjectAt(*track, *seconds) : std::nullopt };
            m_WallRequest.reset();
            if (agent) this->StepFollow(shot, *agent, input, at, dt);
        } };

        const bool isFar{ m_GhostStep && (place < static_cast<double>(*m_GhostStep - 1) - 1e-6 || needed - *m_GhostStep > k_MaxGhostSteps) };
        const bool isRestart{ !m_GhostStep || isFar || m_IsGhostStepRealTime != isRealTime };
        if (!isRestart && needed - *m_GhostStep > k_GhostScrubSteps)
        {
            m_IsGhostWalled = false;
            m_GhostSince = input.Now;
            m_FollowKeptDistance.reset();
        }
        const bool wasShown{ !isRestart && m_IsGhostWalled };
        if (isRestart)
        {
            // note: The last view stays on screen until the new one has the answer of its walls.
            const std::optional<FollowView> shown{ m_FollowView };
            this->ResetFollow();
            m_FollowView = shown;
            m_IsGhostWalled = false;
            m_GhostSince = input.Now;
            m_IsGhostStepRealTime = isRealTime;
            m_GhostStep = needed <= k_MaxGhostSteps ? 0 : needed;
            step(*m_GhostStep, 0.0);
            m_GhostViewBefore = this->ViewOfPose();
        }
        else if (*m_GhostStep >= needed && !m_IsGhostWalled)
        {
            // The clock stands still and the answer of the walls may have come.
            step(*m_GhostStep, 0.0);
        }

        while (*m_GhostStep < needed)
        {
            m_GhostViewBefore = this->ViewOfPose();
            ++*m_GhostStep;
            step(*m_GhostStep, 1.0 / k_GhostStepsPerSecond);
        }
        if (m_WallRequest) m_WallRequest->Stamp = input.Now;
        if (!m_FollowAim || !m_IsGhostWalled) return;

        const FollowView view{ this->ViewOfPose() };
        if (!wasShown) m_GhostViewBefore = view;

        // note: A jump of the ghost is a cut and not a flight.
        const float fraction{ static_cast<float>(std::clamp(place - static_cast<double>(*m_GhostStep - 1), 0.0, 1.0)) };
        const bool isCut{ VecMath::Distance(m_GhostViewBefore.Look, view.Look) > k_FollowSnapDistance };
        const auto blend{ [fraction, isCut](const Vec3& from, const Vec3& to)
        {
            return isCut ? (fraction < 1.0f ? from : to) : VecMath::Add(from, VecMath::Scale(VecMath::Subtract(to, from), fraction));
        } };
        m_FollowView = FollowView{ .Eye = blend(m_GhostViewBefore.Eye, view.Eye), .Look = blend(m_GhostViewBefore.Look, view.Look),
            .Forward = VecMath::Normalize(blend(m_GhostViewBefore.Forward, view.Forward), view.Forward) };
    }

    auto DirectorService::StepFollow(const Shot& shot, const FollowSubject& agent, const DirectorInput& input, double elapsed, double dt) -> void
    {

        // note: The subjects are roles resolved every frame (DA0419), never handles of objects, so they survive the engine recreating a flag. A role that is not
        // there this frame (no objectives, a team with no side, a flag being recreated) leaves the camera still, like an agent that is dead. A second subject that
        // is not there leaves the shot of the first one alone.
        const std::optional<FollowSubject> primary{ FollowRoleSubject(agent, shot.FollowSubjectRole) };
        if (!primary) return;

        const bool isGhost{ m_FollowKey.Source == SubjectSource::Ghost };
        const FollowSubject* const subject{ &*primary };
        const std::optional<FollowSubject> secondSubject{ shot.FollowSecond ? FollowRoleSubject(agent, *shot.FollowSecond) : std::nullopt };

        // note: The forward of the frame of the shot (DA0419): the last one that had a heading when this frame has none (a vertical aim, a standing agent), at the
        // start the one of the aim and then +X.
        const std::optional<Vec3> frameForward{ shot.FollowFrameKind == FollowFrame::Motion ? MotionHeading(m_MotionState, subject->Velocity, dt)
            : FollowForwardOf(shot.FollowFrameKind, *subject) };
        if (frameForward) m_FollowHorizontal = frameForward;
        Vec3 rawForward{ m_FollowHorizontal.value_or(FollowHorizontalOf(subject->Aim).value_or(Vec3{ 1.0f, 0.0f, 0.0f })) };

        // note: With a second subject the frame is the line from the first to the second (DA0419), the one of the first when they are on top of each other.
        if (secondSubject)
        {
            if (const std::optional<Vec3> line{ FollowHorizontalOf(VecMath::Subtract(secondSubject->Eye, subject->Eye)) }) rawForward = *line;
        }

        // note: The forward goes through its own spring, so a heading that jumps or oscillates (an aim that sways, a velocity that flips against a corner) does
        // not throw the camera around the subject. A jump of the pivot is a respawn: no spring from the old forward. A frame lag of zero is no spring.
        if (m_FollowPivot && VecMath::Distance(*m_FollowPivot, subject->Eye) > k_FollowSnapDistance) m_FrameYaw.reset();
        m_FollowPivot = subject->Eye;

        const float targetYaw{ std::atan2(rawForward.Y, rawForward.X) };
        const float yaw{ SmoothAngle(m_FrameYaw, targetYaw, dt, shot.FollowFrameLagSeconds) };
        m_FrameYaw = yaw;
        m_FollowForward = Vec3{ std::cos(yaw), std::sin(yaw), 0.0f };

        const FollowAim desired{ FollowPose(shot, *subject, m_FollowForward, elapsed,
            secondSubject ? std::optional<Vec3>{ secondSubject->Eye } : std::nullopt) };

        FollowAim smoothed{ SmoothFollow(m_FollowAim, desired, dt, shot.FollowLagSeconds) };

        // note: The walls come from the AI thread (DA0418). The ray of this frame goes along the WANTED pose (before the spring and the wall), so it never
        // depends on what the wall did to the camera (A3: asking from the clamped eye made the ray shorter than the wall and the camera flip). The answer to
        // the ray of an earlier frame, if it is for this agent, a direction close to the one of the camera now and covers its distance, cuts the eye after the
        // spring (the camera comes in at once and goes out with the spring). Without a valid answer the eye may not go farther from the head than it was kept
        // the frame before, so it does not pop out of a wall.
        // note: The DIRECTION of the ray is the one of the eye after the spring (the one the answer is checked against next frame: along the wanted pose it
        // drifted past the cosine in a turn, the answer was dropped, the eye held still and then jumped), and its LENGTH the one of the wanted pose (so it
        // never gets shorter than the wall).
        const Vec3 wanted{ VecMath::Subtract(desired.Eye, subject->Eye) };
        const float wantedLength{ VecMath::Length(wanted) };
        const Vec3 sprung{ VecMath::Subtract(smoothed.Eye, subject->Eye) };
        const float sprungLength{ VecMath::Length(sprung) };
        const Vec3 rayDirection{ sprungLength > 1e-3f ? VecMath::Scale(sprung, 1.0f / sprungLength) : VecMath::Scale(wanted, 1.0f / (std::max)(wantedLength, 1e-3f)) };

        if (wantedLength > 1e-3f)
        {
            m_WallRequest = WallRequest{ .Subject = m_FollowKey, .Origin = VecMath::Subtract(subject->Eye, subject->RenderOffset),
                .Direction = rayDirection, .Length = (std::max)(wantedLength, sprungLength) * k_FollowWallLengthSlack,
                .UpLength = k_FollowCraneHeight * k_FollowWallLengthSlack, .Stamp = input.Now };

            // note: The first frame of a shot does not show the wanted pose without an answer for the wall (it would be a frame behind it, the cut between
            // shots): the camera stays where it was, the ray goes out, and the shot starts with the answer, already cut.
            const std::optional<WallResult> answer{ PickWallResult(input.Wall, m_FollowKey, m_WallRequest->Direction, wantedLength, input.Now) };
            if (!isGhost && !m_FollowAim && !answer) return;

            // note: The steps of a ghost go on without it, so the camera does not depend on when the answer comes.
            if (isGhost && !m_IsGhostWalled && answer && answer->Stamp >= m_GhostSince) m_IsGhostWalled = true;
        }
        else if (isGhost)
        {
            m_IsGhostWalled = true;
        }
        if (isGhost && !m_IsGhostWalled)
        {
            m_FollowAim = smoothed;
            return;
        }

        const Vec3 offset{ VecMath::Subtract(smoothed.Eye, subject->Eye) };
        const float length{ VecMath::Length(offset) };

        if (length > 1e-3f)
        {
            const Vec3 direction{ VecMath::Scale(offset, 1.0f / length) };

            if (const std::optional<WallResult> wall{ PickWallResult(input.Wall, m_FollowKey, direction, length, input.Now) })
            {
                smoothed.Eye = ClampToWall(subject->Eye, smoothed.Eye, wall->Hit);

                // note: The free distance below the minimum lifts the eye instead of leaving it in the body: the lift goes through the spring and is cut at the
                // ceiling at once. Without a valid answer the lift stays as it is.
                const Vec3 clamped{ VecMath::Subtract(smoothed.Eye, subject->Eye) };

                // note: The crane only works from a camera above the horizon (DA0419): from below (elevation under zero) the wall only cuts.
                if (shot.FollowElevation < 0.0f)
                {
                    m_FollowLift.reset();
                }
                else
                {
                    // note: The crane rises faster than it goes down (k_FollowCraneRiseFactor of the lag): a wall that appears at once would otherwise leave the
                    // camera inside the body of the agent for several frames.
                    const float target{ CraneTarget(VecMath::Length(clamped)) };
                    const bool isRising{ target > m_FollowLift.value_or(0.0f) };
                    const float lift{ SmoothScalar(m_FollowLift, target, dt, isRising ? shot.FollowLagSeconds * k_FollowCraneRiseFactor : shot.FollowLagSeconds) };
                    m_FollowLift = (std::min)(lift, CraneCeiling(wall->UpHit, clamped.Z));
                }
            }
            else if (m_FollowKeptDistance)
            {
                smoothed.Eye = LimitEyeDistance(subject->Eye, smoothed.Eye, *m_FollowKeptDistance);
            }
        }

        m_FollowKeptDistance = VecMath::Distance(subject->Eye, smoothed.Eye);

        m_FollowAim = smoothed;
        m_FollowTime = input.Now;
    }
}