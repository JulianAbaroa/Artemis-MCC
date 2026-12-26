#include <gtest/gtest.h>

import Common.Engine.Type;
import Common.Log.Type;
import Common.Log.System;
import Common.Math.Type;
import Common.Math.System;
import Blam.MapModel.Definitions.Type;
import Blam.MapModel.World.System;
import Common.Team.Type;
import Perception.Collidable.Type;
import Perception.Details.Type;
import Perception.Entities.Type;
import Perception.Players.Type;
import Views.Raycast.Type;
import Views.Raycast.System;
import DevTools.Viewer.Animator.State;
import DevTools.Viewer.Interpolation.Type;
import DevTools.Viewer.Roster.Type;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Wall.System;
import DevTools.Viewer.Director.Type;
import DevTools.Viewer.Director.State;
import DevTools.Viewer.Director.System;
import Tests.Support.Log;
import std;

// The director of the Viewer (VW.14, VW.16): the pure library (file format v2, migration from v1, playlist, advance, edits), the store and the playback of
// the service with a fake clock, built from their own sources.

namespace
{
    using std::chrono::steady_clock;

    using Common::Engine::Type::k_NoHandle;
    using Common::Log::System::Log;
    using Common::Log::Type::LogLevel;
    using Common::Math::Type::Vec3;
    using Common::Math::Type::Triangle;
    using Blam::MapModel::Definitions::Type::Coll::CollMesh;
    using Blam::MapModel::World::System::Raycaster;
    using Perception::Collidable::Type::CollidablePart;
    using Perception::Players::Type::Body;
    using Perception::Players::Type::Player;
    using Perception::Players::Type::Players;
    using DevTools::Viewer::Director::State::DirectorStore;
    using DevTools::Viewer::Director::State::PathStore;
    using DevTools::Viewer::Director::State::TrackStore;
    using DevTools::Viewer::Director::System::AddRoundChange;
    using DevTools::Viewer::Director::System::AddShot;
    using DevTools::Viewer::Director::System::AddToSequence;
    using DevTools::Viewer::Director::System::Advance;
    using DevTools::Viewer::Director::System::BuildFollowSubjects;
    using DevTools::Viewer::Director::System::ClampToWall;
    using DevTools::Viewer::Director::System::CraneCeiling;
    using DevTools::Viewer::Director::System::CraneLift;
    using DevTools::Viewer::Director::System::CraneTarget;
    using DevTools::Viewer::Director::System::SmoothScalar;
    using DevTools::Viewer::Director::System::LimitEyeDistance;
    using DevTools::Viewer::Director::System::DecidePovRequest;
    using DevTools::Viewer::Director::System::DeleteSequence;
    using DevTools::Viewer::Director::System::DescribeShotProgress;
    using DevTools::Viewer::Director::System::DirectorService;
    using DevTools::Viewer::Director::System::FindSequence;
    using DevTools::Viewer::Director::System::ApplyFollowPreset;
    using DevTools::Viewer::Director::System::FollowForwardOf;
    using DevTools::Viewer::Director::System::FollowRoleSubject;
    using DevTools::Viewer::Director::System::FollowHorizontalOf;
    using DevTools::Viewer::Director::System::FollowPose;
    using DevTools::Viewer::Director::System::FollowYawPitch;
    using DevTools::Viewer::Director::System::MotionHeading;
    using DevTools::Viewer::Director::System::SmoothAngle;
    using DevTools::Viewer::Director::Type::FollowMotionState;
    using DevTools::Viewer::Director::System::FormatDirectorFile;
    using DevTools::Viewer::Director::System::IsRoundChange;
    using DevTools::Viewer::Director::System::IsSharedMapKey;
    using DevTools::Viewer::Director::System::IsShotValid;
    using DevTools::Viewer::Director::System::MoveInSequence;
    using DevTools::Viewer::Director::System::MakeTopDownShot;
    using DevTools::Viewer::Director::System::MoveShot;
    using DevTools::Viewer::Director::System::LivePlayerOf;
    using DevTools::Viewer::Director::System::LiveSubject;
    using DevTools::Viewer::Director::System::NewSequence;
    using DevTools::Viewer::Director::System::NextPlayableShot;
    using DevTools::Viewer::Director::System::NextShotIdOf;
    using DevTools::Viewer::Director::System::OrbitFromPose;
    using DevTools::Viewer::Director::System::OrbitPose;
    using DevTools::Viewer::Director::System::ParseDirectorFile;
    using DevTools::Viewer::Director::System::PickWallResult;
    using DevTools::Viewer::Director::System::ParseSequenceRequest;
    using DevTools::Viewer::Director::System::PickPovAgent;
    using DevTools::Viewer::Director::System::ResolveMapName;
    using DevTools::Viewer::Director::Type::PovDecision;
    using DevTools::Viewer::Director::System::Playlist;
    using DevTools::Viewer::Director::System::PutSoloShot;
    using DevTools::Viewer::Director::System::RemoveFromSequence;
    using DevTools::Viewer::Director::System::RemoveShot;
    using DevTools::Viewer::Director::System::RenameSequence;
    using DevTools::Viewer::Director::System::SanitizeMapKey;
    using DevTools::Viewer::Director::System::SanitizeName;
    using DevTools::Viewer::Director::System::SmoothFollow;
    using DevTools::Viewer::Director::System::YawPitchOf;
    using DevTools::Viewer::Director::Type::AdvanceInput;
    using DevTools::Viewer::Director::System::FitMark;
    using DevTools::Viewer::Director::System::ImportSequence;
    using DevTools::Viewer::Director::System::ImportShots;
    using DevTools::Viewer::Director::System::ListDirectorMaps;
    using DevTools::Viewer::Director::System::ReadDirectorMap;
    using DevTools::Viewer::Director::Type::ImportCount;
    using DevTools::Viewer::Director::System::IsMarkValid;
    using DevTools::Viewer::Director::Type::CuePhase;
    using DevTools::Viewer::Director::Type::GhostChoice;
    using DevTools::Viewer::Director::Type::ShotMark;
    using DevTools::Viewer::Director::Type::DirectorFile;
    using DevTools::Viewer::Director::Type::DirectorFrame;
    using DevTools::Viewer::Director::Type::DirectorInput;
    using DevTools::Viewer::Director::Type::FollowAim;
    using DevTools::Viewer::Director::Type::FollowFrame;
    using DevTools::Viewer::Director::Type::FollowPreset;
    using DevTools::Viewer::Director::Type::ShotYawPitch;
    using DevTools::Viewer::Director::Type::k_FollowPresets;
    using DevTools::Viewer::Director::Type::FollowSubject;
    using DevTools::Viewer::Director::Type::FollowSubjectList;
    using DevTools::Viewer::Director::Type::FollowObject;
    using DevTools::Viewer::Director::Type::FollowRole;
    using DevTools::Viewer::Director::Type::RoundKey;
    using DevTools::Viewer::Director::Type::SubjectKey;
    using DevTools::Viewer::Director::Type::SubjectSource;
    using DevTools::Viewer::Director::Type::WallRequest;
    using DevTools::Viewer::Director::Type::WallResult;
    using DevTools::Viewer::Director::Type::Sequence;
    using DevTools::Viewer::Director::Type::Shot;
    using DevTools::Viewer::Director::Type::ShotEnd;
    using DevTools::Viewer::Director::Type::ShotEndKind;
    using DevTools::Viewer::Director::Type::ShotIdList;
    using DevTools::Viewer::Director::Type::ShotIndexList;
    using DevTools::Viewer::Director::Type::ShotKind;
    using DevTools::Viewer::Director::Type::ShotList;
    using DevTools::Viewer::Interpolation::Type::FramePoses;
    using DevTools::Viewer::Interpolation::Type::ObjectDelta;
    using DevTools::Viewer::Roster::Type::RosterEntry;
    using DevTools::Viewer::Theater::Type::TheaterHold;
    using DevTools::Viewer::Theater::Type::TheaterShownClock;
    using DevTools::Viewer::Theater::Type::UpdateRange;
    using DevTools::Viewer::Wall::System::CastUpRequest;
    using DevTools::Viewer::Wall::System::CastWallRequest;
    using DevTools::Viewer::Wall::System::GatherWallObjects;
    using Views::Raycast::Type::SceneRef;
    using Views::Raycast::Type::SceneRefs;
    using Views::Raycast::System::ArmFixedScene;
    using Views::Raycast::System::ArmMobileScene;
    using Views::Raycast::Type::RaycastScene;
    using Views::Raycast::Type::SceneObject;
    using Views::Raycast::Type::SceneObjects;
    using Views::Raycast::Type::SelfExclusion;
    using Tests::Support::Log::CollectingSink;

    namespace VecMath = Common::Math::System;

    constexpr float k_Pi{ std::numbers::pi_v<float> };

    // Whether there is a bot for a shot that needs one.
    constexpr auto k_Somebody{ [](const Shot&) { return true; } };
    constexpr auto k_Nobody{ [](const Shot&) { return false; } };

    auto Seconds(float value) -> ShotEnd
    {
        return ShotEnd{ .Kind = ShotEndKind::Seconds, .Value = value };
    }

    auto Rounds(float value) -> ShotEnd
    {
        return ShotEnd{ .Kind = ShotEndKind::Rounds, .Value = value };
    }

    auto Hold() -> ShotEnd
    {
        return ShotEnd{ .Kind = ShotEndKind::Hold, .Value = 0.0f };
    }

    auto FixedShot(std::string name, ShotEnd end, Vec3 eye, float yaw = 0.0f, float pitch = 0.0f) -> Shot
    {
        Shot shot{};
        shot.Kind = ShotKind::Fixed;
        shot.Name = std::move(name);
        shot.End = end;
        shot.Eye = eye;
        shot.Yaw = yaw;
        shot.Pitch = pitch;
        return shot;
    }

    auto OrbitShot(Vec3 center, float radius, float height, float startDegrees, float degreesPerSecond, ShotEnd end = Seconds(20.0f)) -> Shot
    {
        Shot shot{};
        shot.Kind = ShotKind::Orbit;
        shot.Name = "orbit";
        shot.End = end;
        shot.Center = center;
        shot.Radius = radius;
        shot.Height = height;
        shot.StartDegrees = startDegrees;
        shot.DegreesPerSecond = degreesPerSecond;
        return shot;
    }

    auto PovShot(std::string name, ShotEnd end = Seconds(20.0f)) -> Shot
    {
        Shot shot{};
        shot.Kind = ShotKind::Pov;
        shot.Name = std::move(name);
        shot.End = end;
        return shot;
    }

    // A file with the shots in the order given, with the ids 1 to N, and no sequences.
    auto FileOf(std::vector<Shot> shots) -> DirectorFile
    {
        DirectorFile file{};
        std::uint32_t id{ 1 };

        for (Shot& shot : shots)
        {
            shot.Id = id++;
            file.Shots.push_back(std::move(shot));
        }

        return file;
    }

    auto SequenceOf(std::string name, std::vector<std::uint32_t> ids) -> Sequence
    {
        return Sequence{ .Name = std::move(name), .ShotIds = ShotIdList(ids.begin(), ids.end()) };
    }

    // Lists of ids and positions. The containers of the Type module take braces only through these, so the tests spell them the same way.
    auto Ids(const std::vector<std::uint32_t>& ids) -> ShotIdList
    {
        return ShotIdList(ids.begin(), ids.end());
    }

    auto Indices(const std::vector<std::size_t>& indices) -> ShotIndexList
    {
        return ShotIndexList(indices.begin(), indices.end());
    }

    auto Bot(std::uint32_t handle, std::size_t number, bool isAlive = true) -> RosterEntry
    {
        return RosterEntry{ .Handle = handle, .Name = std::format("Mini-Place {}", number), .BotNumber = number, .IsAlive = isAlive };
    }

    auto Human(std::uint32_t handle) -> RosterEntry
    {
        return RosterEntry{ .Handle = handle, .Name = "human", .IsAlive = true };
    }

    // The clock of the tests: a fixed start and seconds after it.
    auto At(double seconds) -> steady_clock::time_point
    {
        return steady_clock::time_point{ std::chrono::seconds{ 1000 } } + std::chrono::duration_cast<steady_clock::duration>(std::chrono::duration<double>(seconds));
    }

    auto Input(double seconds, const std::vector<RosterEntry>& roster, std::int16_t round = 0) -> DirectorInput
    {
        return DirectorInput{ .Now = At(seconds), .HasRoster = true, .Roster = roster, .Round = round };
    }

    // A frame with runs loaded in the theater: real seconds and the seconds of its clock.
    auto Ghosts(double seconds, double clock, const std::vector<RosterEntry>& roster, std::uint64_t load = 1, std::int16_t round = 0) -> DirectorInput
    {
        DirectorInput input{ Input(seconds, roster, round) };
        input.Theater = TheaterShownClock{ .Load = load, .Seconds = clock, .Length = 1000.0 };
        return input;
    }

    // The frame of a game that has no Tick yet (the match just loaded).
    auto NoTick(double seconds) -> DirectorInput
    {
        return DirectorInput{ .Now = At(seconds) };
    }

    auto Play(DirectorStore& store) -> void
    {
        store.RequestTogglePlay();
    }

    auto ExpectNear(const Vec3& a, const Vec3& b, float tolerance = 1e-3f) -> void
    {
        EXPECT_NEAR(a.X, b.X, tolerance);
        EXPECT_NEAR(a.Y, b.Y, tolerance);
        EXPECT_NEAR(a.Z, b.Z, tolerance);
    }

    // The store, the log and the service of a playback test.
    struct Rig
    {
        CollectingSink Sink{};
        Log Logger{ Sink };
        DirectorStore Store{};
        TrackStore Tracks{};
        PathStore Paths{};
        DevTools::Viewer::Animator::State::ClockStore Clocks{};
        DevTools::Viewer::Animator::State::ActorModelStore Models{};
        DirectorService Service{ Store, Tracks, Paths, Clocks, Models, Logger };
    };

    // A theater of the tests as the player is: it takes the hold of the last frame, goes over the switches of the user, and shows its seconds in the next.
    struct Stand
    {
        Rig Director{};
        std::vector<RosterEntry> Roster{ Human(1) };
        double Now{ 0.0 };
        double Clock{ 0.0 };
        double Speed{ 1.0 };
        bool IsPaused{ false };
        double Length{ 1000.0 };
        bool IsLoop{ false };
        std::uint64_t Load{ 1 };
        std::uint64_t Serial{ 0 };
        // The frames the poses of a jump take to come.
        int PoseFrames{ 3 };
        int Waiting{ 0 };
        std::optional<TheaterHold> Hold{};

        auto Frame(double seconds) -> DirectorFrame
        {
            Now += seconds;
            if (Waiting > 0) --Waiting;

            bool isPaused{ IsPaused && !(Hold && Hold->IsUnpaused) };
            double speed{ Speed };
            if (Hold && Load != 0)
            {
                if (Hold->Serial != Serial)
                {
                    Serial = Hold->Serial;
                    Clock = (std::min)(Hold->StartSeconds, Length);
                    Waiting = PoseFrames;
                }
                if (Hold->Speed)
                {
                    isPaused = *Hold->Speed == 0.0f;
                    speed = *Hold->Speed;
                }
                isPaused = isPaused || Hold->IsStill;
            }
            const bool isLoop{ IsLoop && !Hold };
            if (!isPaused && Waiting == 0) Clock += seconds * speed;
            if (Clock > Length) Clock = isLoop ? 0.0 : Length;
            if (Hold && Hold->StopSeconds) Clock = (std::min)(Clock, *Hold->StopSeconds);

            DirectorInput input{ Input(Now, Roster) };
            if (Load != 0) input.Theater = TheaterShownClock{ .Load = Load, .Seconds = Clock, .Length = Length, .IsLoop = isLoop, .HoldSerial = Serial, .IsWaitingForPoses = Waiting > 0 };

            const DirectorFrame frame{ Director.Service.Update(input) };
            Hold = frame.Hold;
            return frame;
        }

        auto Cue() const -> CuePhase
        {
            return Director.Store.GetStatus().Cue;
        }

        // Gives frames until the cue is there. return: The last frame, or an empty one after a minute.
        auto Until(CuePhase phase, double step = 1.0 / 60.0) -> DirectorFrame
        {
            const double limit{ Now + 60.0 };
            while (Now < limit)
            {
                const DirectorFrame frame{ this->Frame(step) };
                if (this->Cue() == phase) return frame;
            }
            ADD_FAILURE() << "the cue never came";
            return DirectorFrame{};
        }
    };

    // return: The shot with a mark at the second.
    auto Marked(Shot shot, double start, float speed = 1.0f, bool isRealClock = false) -> Shot
    {
        shot.Mark = ShotMark{ .StartSeconds = start, .Speed = speed, .IsRealTime = false, .IsRealClock = isRealClock };
        return shot;
    }

    // A folder of the tests that is removed when the test ends.
    struct TempFolder
    {
        std::filesystem::path Path{};

        TempFolder()
        {
            Path = std::filesystem::temp_directory_path() / std::format("artemis_director_test_{}", steady_clock::now().time_since_epoch().count());
            std::filesystem::create_directories(Path);
        }

        ~TempFolder()
        {
            std::error_code error{};
            std::filesystem::remove_all(Path, error);
        }
    };

    auto ReadAll(const std::filesystem::path& path) -> std::string
    {
        std::ifstream file{ path, std::ios::binary };
        return std::string{ std::istreambuf_iterator<char>{ file }, std::istreambuf_iterator<char>{} };
    }
}

// --- The file: format v2, migration, invalid lines ---

TEST(DirectorTests, TheV2FileOfAllThreeKindsGoesAroundAndComesBack)
{
    DirectorFile file{ FileOf({
        FixedShot("Corner", Seconds(12.5f), Vec3{ 1.5f, -2.25f, 3.0f }, 0.5f, -0.25f),
        OrbitShot(Vec3{ 10.0f, 20.0f, 30.0f }, 4.5f, 2.0f, 45.0f, -6.0f, Rounds(2.0f)),
        PovShot("Bot view", Hold()) }) };
    file.Shots[1].IsEnabled = false;
    file.Sequences.push_back(SequenceOf("Cuts", { 3, 1, 3, 2 }));
    file.Sequences.push_back(SequenceOf("Empty", {}));
    file.ActiveSequence = "Cuts";

    const std::string text{ FormatDirectorFile(file) };
    EXPECT_TRUE(text.starts_with("version 2\n"));

    const auto parsed{ ParseDirectorFile(text) };

    EXPECT_EQ(parsed.Skipped, 0u);
    EXPECT_EQ(parsed.DroppedIds, 0u);
    EXPECT_FALSE(parsed.IsMigrated);
    ASSERT_EQ(parsed.File.Shots.size(), 3u);

    const Shot& fixed{ parsed.File.Shots[0] };
    EXPECT_EQ(fixed.Id, 1u);
    EXPECT_EQ(fixed.Kind, ShotKind::Fixed);
    EXPECT_EQ(fixed.Name, "Corner");
    EXPECT_TRUE(fixed.IsEnabled);
    EXPECT_EQ(fixed.End.Kind, ShotEndKind::Seconds);
    EXPECT_FLOAT_EQ(fixed.End.Value, 12.5f);
    ExpectNear(fixed.Eye, Vec3{ 1.5f, -2.25f, 3.0f });
    EXPECT_NEAR(fixed.Yaw, 0.5f, 1e-4f);
    EXPECT_NEAR(fixed.Pitch, -0.25f, 1e-4f);

    const Shot& orbit{ parsed.File.Shots[1] };
    EXPECT_EQ(orbit.Id, 2u);
    EXPECT_EQ(orbit.Kind, ShotKind::Orbit);
    EXPECT_FALSE(orbit.IsEnabled);
    EXPECT_EQ(orbit.End.Kind, ShotEndKind::Rounds);
    EXPECT_FLOAT_EQ(orbit.End.Value, 2.0f);
    ExpectNear(orbit.Center, Vec3{ 10.0f, 20.0f, 30.0f });
    EXPECT_FLOAT_EQ(orbit.Radius, 4.5f);
    EXPECT_FLOAT_EQ(orbit.Height, 2.0f);
    EXPECT_FLOAT_EQ(orbit.StartDegrees, 45.0f);
    EXPECT_FLOAT_EQ(orbit.DegreesPerSecond, -6.0f);

    EXPECT_EQ(parsed.File.Shots[2].Kind, ShotKind::Pov);
    EXPECT_EQ(parsed.File.Shots[2].Name, "Bot view");
    EXPECT_EQ(parsed.File.Shots[2].End.Kind, ShotEndKind::Hold);

    // The sequences keep their order and their repeated ids, and the active one comes back.
    ASSERT_EQ(parsed.File.Sequences.size(), 2u);
    EXPECT_EQ(parsed.File.Sequences[0].Name, "Cuts");
    EXPECT_EQ(parsed.File.Sequences[0].ShotIds, Ids({ 3, 1, 3, 2 }));
    EXPECT_TRUE(parsed.File.Sequences[1].ShotIds.empty());
    EXPECT_EQ(parsed.File.ActiveSequence, "Cuts");

    // Writing what was read gives the same text.
    EXPECT_EQ(FormatDirectorFile(parsed.File), text);
}

TEST(DirectorTests, TheAnglesOfTheFileAreInDegreesAndTheEndsHaveTheirOwnWords)
{
    const auto parsed{ ParseDirectorFile("version 2\nshot|4|fixed|a|on|s 10|0 0 0|90 -45\nshot|5|pov|b|off|R 3\nshot|6|pov|c|on|HOLD\n") };
    EXPECT_EQ(parsed.Skipped, 0u);
    ASSERT_EQ(parsed.File.Shots.size(), 3u);
    EXPECT_NEAR(parsed.File.Shots[0].Yaw, k_Pi / 2.0f, 1e-5f);
    EXPECT_NEAR(parsed.File.Shots[0].Pitch, -k_Pi / 4.0f, 1e-5f);
    EXPECT_EQ(parsed.File.Shots[1].End.Kind, ShotEndKind::Rounds);
    EXPECT_FALSE(parsed.File.Shots[1].IsEnabled);
    EXPECT_EQ(parsed.File.Shots[2].End.Kind, ShotEndKind::Hold);

    // The id the next shot of the session gets is above every one of the file.
    EXPECT_EQ(NextShotIdOf(parsed.File), 7u);
    EXPECT_EQ(NextShotIdOf(DirectorFile{}), 1u);
}

TEST(DirectorTests, InvalidLinesAreSkippedAndCounted)
{
    const std::string text{
        "version 2\r\n"
        "# a comment\r\n"
        "\r\n"
        "   \r\n"
        "shot|1|pov|ok|on|s 10\r\n"
        "shot|2|fixed|few fields|on|s 10|1 2 3\r\n"
        "shot|3|fixed|bad number|on|s 10|1 2 x|0 0\r\n"
        "shot|4|fixed|decimal comma|on|s 10|1,5 2 3|0 0\r\n"
        "shot|5|fixed|zero seconds|on|s 0|1 2 3|0 0\r\n"
        "shot|6|fixed|negative seconds|on|s -5|1 2 3|0 0\r\n"
        "shot|7|fixed|word as seconds|on|s ten|1 2 3|0 0\r\n"
        "shot|8|pov|zero rounds|on|r 0\r\n"
        "shot|9|pov|half a round|on|r 1.5\r\n"
        "shot|10|pov|unknown end|on|x 3\r\n"
        "shot|11|pov|hold with a value|on|hold 4\r\n"
        "shot|12|pov|end without a value|on|s\r\n"
        "shot|13|pov|no end|on\r\n"
        "shot|14|pov|bad switch|maybe|s 10\r\n"
        "shot|0|pov|id zero|on|s 10\r\n"
        "shot|x|pov|id word|on|s 10\r\n"
        "shot|1|pov|id again|on|s 10\r\n"
        "shot|15|orbit|three numbers|on|s 10|0 0 0|4 2 0\r\n"
        "shot|16|orbit|negative radius|on|s 10|0 0 0|-4 2 0 6\r\n"
        "shot|17|dolly|unknown kind|on|s 10\r\n"
        "shot|18|pov|too many|on|s 10|1\r\n"
        "line without a word\r\n"
        "shot|19|orbit|ok|off|r 2|0 0 0|4 2 0 6" };

    const auto parsed{ ParseDirectorFile(text) };

    ASSERT_EQ(parsed.File.Shots.size(), 2u);
    EXPECT_EQ(parsed.Skipped, 21u);
    EXPECT_EQ(parsed.File.Shots[0].Name, "ok");
    EXPECT_EQ(parsed.File.Shots[1].Kind, ShotKind::Orbit);
    EXPECT_EQ(parsed.File.Shots[1].Id, 19u);
}

TEST(DirectorTests, SequenceIdsOfNoShotAreDroppedAndCounted)
{
    const std::string text{
        "version 2\n"
        "shot|1|pov|a|on|s 10\n"
        "shot|2|pov|b|on|s 10\n"
        "sequence|Main|2 9 1 9 2\n"
        "sequence|Main|1\n"
        "sequence||1\n"
        "sequence|Bad ids|1 x\n"
        "sequence|Short\n"
        "sequence|Gone|7 8\n"
        "active|Missing\n" };

    const auto parsed{ ParseDirectorFile(text) };

    // The two ids of 9 and the two of Gone are dropped. The repeated name, the empty name, the bad id and the short line are skipped.
    EXPECT_EQ(parsed.DroppedIds, 4u);
    EXPECT_EQ(parsed.Skipped, 4u);
    ASSERT_EQ(parsed.File.Sequences.size(), 2u);
    EXPECT_EQ(parsed.File.Sequences[0].ShotIds, Ids({ 2, 1, 2 }));
    EXPECT_TRUE(parsed.File.Sequences[1].ShotIds.empty());

    // An active sequence that does not exist is none.
    EXPECT_TRUE(parsed.File.ActiveSequence.empty());
}

TEST(DirectorTests, TheFirstVersionIsMigratedAndWrittenAsTheSecond)
{
    const std::string text{
        "# Artemis director shots of this map. One shot per line.\r\n"
        "#   fixed|<name>|<seconds>|<x> <y> <z>|<yaw> <pitch>\r\n"
        "fixed|Corner|12.5|1 2 3|90 0\r\n"
        "this line is not a shot\r\n"
        "orbit|Round|30|0 0 0|4 2 0 6\r\n"
        "pov|Bot|8\r\n" };

    const auto parsed{ ParseDirectorFile(text) };

    EXPECT_TRUE(parsed.IsMigrated);
    EXPECT_EQ(parsed.Skipped, 1u);
    EXPECT_TRUE(parsed.File.Sequences.empty());
    EXPECT_TRUE(parsed.File.ActiveSequence.empty());
    ASSERT_EQ(parsed.File.Shots.size(), 3u);

    // Ids 1 to N in order, all on, the end is the seconds the shot had.
    for (std::size_t i{ 0 }; i < 3; ++i)
    {
        EXPECT_EQ(parsed.File.Shots[i].Id, i + 1);
        EXPECT_TRUE(parsed.File.Shots[i].IsEnabled);
        EXPECT_EQ(parsed.File.Shots[i].End.Kind, ShotEndKind::Seconds);
    }

    EXPECT_FLOAT_EQ(parsed.File.Shots[0].End.Value, 12.5f);
    EXPECT_FLOAT_EQ(parsed.File.Shots[1].End.Value, 30.0f);
    EXPECT_FLOAT_EQ(parsed.File.Shots[2].End.Value, 8.0f);
    EXPECT_EQ(parsed.File.Shots[2].Name, "Bot");

    // The next save is the second version, and reading it is not a migration.
    const auto again{ ParseDirectorFile(FormatDirectorFile(parsed.File)) };
    EXPECT_FALSE(again.IsMigrated);
    EXPECT_EQ(again.File.Shots.size(), 3u);

    // No file, an empty one and only comments are an empty file that is not migrated.
    EXPECT_FALSE(ParseDirectorFile("").IsMigrated);
    EXPECT_FALSE(ParseDirectorFile("# nothing\n\n").IsMigrated);
}

TEST(DirectorTests, TheNamesAreSanitizedAndTheKindIsReadForgivingly)
{
    const auto parsed{ ParseDirectorFile("version 2\nshot|1| POV |  spaced name  | ON | S 10 \n") };
    ASSERT_EQ(parsed.File.Shots.size(), 1u);
    EXPECT_EQ(parsed.File.Shots[0].Name, "spaced name");

    DirectorFile file{ FileOf({ PovShot("a|b\nc") }) };
    file.Sequences.push_back(SequenceOf("x|y", { 1 }));
    file.ActiveSequence = "x|y";
    const auto back{ ParseDirectorFile(FormatDirectorFile(file)) };
    EXPECT_EQ(back.File.Shots[0].Name, "a b c");
    EXPECT_EQ(SanitizeName("  a|b\r\n"), "a b");
}

TEST(DirectorTests, AShotWithAnEndThatCannotWorkIsNotValid)
{
    Shot shot{ PovShot("a") };
    EXPECT_TRUE(IsShotValid(shot));

    shot.End = Seconds(0.0f);
    EXPECT_FALSE(IsShotValid(shot));
    shot.End = Seconds(std::numeric_limits<float>::infinity());
    EXPECT_FALSE(IsShotValid(shot));
    shot.End = Rounds(0.0f);
    EXPECT_FALSE(IsShotValid(shot));
    shot.End = Rounds(1.5f);
    EXPECT_FALSE(IsShotValid(shot));
    shot.End = Rounds(2.0f);
    EXPECT_TRUE(IsShotValid(shot));
    shot.End = Hold();
    EXPECT_TRUE(IsShotValid(shot));
}

// --- The playlist ---

TEST(DirectorTests, ThePlaylistIsTheActiveSequenceWithoutTheShotsThatAreOff)
{
    DirectorFile file{ FileOf({ PovShot("a"), PovShot("b"), PovShot("c"), PovShot("d") }) };
    file.Shots[1].IsEnabled = false;
    file.Sequences.push_back(SequenceOf("Main", { 3, 2, 1, 3, 4 }));

    // No active sequence: the whole library without the shots that are off, in library order.
    EXPECT_EQ(Playlist(file), Indices({ 0, 2, 3 }));

    // An active sequence: its order, its repeated ids, without the shot that is off.
    file.ActiveSequence = "Main";
    EXPECT_EQ(Playlist(file), Indices({ 2, 0, 2, 3 }));

    // A sequence whose shots are all off is empty, it does not fall back to the library.
    file.Sequences.push_back(SequenceOf("Off", { 2 }));
    file.ActiveSequence = "Off";
    EXPECT_TRUE(Playlist(file).empty());

    // An active name that names no sequence is none.
    file.ActiveSequence = "Missing";
    EXPECT_EQ(Playlist(file), Indices({ 0, 2, 3 }));

    // Everything off: empty.
    for (Shot& shot : file.Shots) shot.IsEnabled = false;
    file.ActiveSequence.clear();
    EXPECT_TRUE(Playlist(file).empty());
}

TEST(DirectorTests, ThePlayableShotSkipsPovWithoutBotsAndNeverLoops)
{
    ShotList shots{};
    shots.push_back(PovShot("a"));
    shots.push_back(FixedShot("b", Seconds(5.0f), Vec3{}));
    shots.push_back(PovShot("c"));
    const ShotIndexList playlist{ Indices({ 0, 1, 2 }) };

    EXPECT_EQ(NextPlayableShot(shots, playlist, 0, 1, k_Somebody), std::optional<std::size_t>{ 0 });
    EXPECT_EQ(NextPlayableShot(shots, playlist, 0, 1, k_Nobody), std::optional<std::size_t>{ 1 });
    EXPECT_EQ(NextPlayableShot(shots, playlist, 2, 1, k_Nobody), std::optional<std::size_t>{ 1 });
    EXPECT_EQ(NextPlayableShot(shots, playlist, 2, -1, k_Nobody), std::optional<std::size_t>{ 1 });
    EXPECT_EQ(NextPlayableShot(shots, playlist, 7, 1, k_Somebody), std::optional<std::size_t>{ 0 });

    // The answer is a playlist position, not a library one.
    const ShotIndexList reordered{ Indices({ 2, 1, 0 }) };
    EXPECT_EQ(NextPlayableShot(shots, reordered, 0, 1, k_Nobody), std::optional<std::size_t>{ 1 });

    ShotList onlyPov{};
    onlyPov.push_back(PovShot("a"));
    onlyPov.push_back(PovShot("b"));
    EXPECT_EQ(NextPlayableShot(onlyPov, Indices({ 0, 1 }), 0, 1, k_Nobody), std::nullopt);
    EXPECT_EQ(NextPlayableShot(shots, ShotIndexList{}, 0, 1, k_Somebody), std::nullopt);

    // A shot that is not valid is not played either, and a position out of the library is skipped.
    ShotList broken{};
    broken.push_back(FixedShot("zero", Seconds(0.0f), Vec3{}));
    EXPECT_EQ(NextPlayableShot(broken, Indices({ 0, 5 }), 0, 1, k_Somebody), std::nullopt);
}

// --- Advance: the end of each shot ---

TEST(DirectorTests, ASecondsShotLeavesWhenItsSecondsPassAndIgnoresRounds)
{
    AdvanceInput input{ .Count = 3, .Index = 0, .ElapsedSeconds = 4.9, .End = Seconds(5.0f) };
    EXPECT_EQ(Advance(input), std::nullopt);

    input.ElapsedSeconds = 5.0;
    EXPECT_EQ(Advance(input), std::optional<std::size_t>{ 1 });

    // After the last shot comes the first.
    input.Index = 2;
    EXPECT_EQ(Advance(input), std::optional<std::size_t>{ 0 });

    // An index out of the playlist goes to the first, an empty playlist does nothing.
    input.Index = 9;
    EXPECT_EQ(Advance(input), std::optional<std::size_t>{ 0 });
    input.Count = 0;
    EXPECT_EQ(Advance(input), std::nullopt);

    // Rounds do not cut a shot that ends by seconds.
    const AdvanceInput rounds{ .Count = 2, .Index = 0, .ElapsedSeconds = 6.0, .End = Seconds(20.0f), .RoundChanges = 5 };
    EXPECT_EQ(Advance(rounds), std::nullopt);

    // Seconds that are not above zero count as the default.
    const AdvanceInput broken{ .Count = 2, .Index = 0, .ElapsedSeconds = 5.0, .End = Seconds(0.0f) };
    EXPECT_EQ(Advance(broken), std::nullopt);
}

TEST(DirectorTests, ARoundsShotLeavesAtItsNthRoundChangeAndIgnoresSeconds)
{
    AdvanceInput input{ .Count = 3, .Index = 1, .ElapsedSeconds = 500.0, .End = Rounds(1.0f), .RoundChanges = 0 };

    // Seconds do not cut it.
    EXPECT_EQ(Advance(input), std::nullopt);

    input.RoundChanges = 1;
    EXPECT_EQ(Advance(input), std::optional<std::size_t>{ 2 });

    input.End = Rounds(2.0f);
    EXPECT_EQ(Advance(input), std::nullopt);
    input.RoundChanges = 2;
    EXPECT_EQ(Advance(input), std::optional<std::size_t>{ 2 });
    input.RoundChanges = 3;
    EXPECT_EQ(Advance(input), std::optional<std::size_t>{ 2 });

    // A value that is not usable counts as one round.
    input.End = Rounds(0.0f);
    input.RoundChanges = 1;
    EXPECT_EQ(Advance(input), std::optional<std::size_t>{ 2 });
}

TEST(DirectorTests, ARoundChangeInTheFirstThreeSecondsDoesNotCount)
{
    EXPECT_EQ(AddRoundChange(0, false, 10.0), 0u);
    EXPECT_EQ(AddRoundChange(0, true, 10.0), 1u);
    EXPECT_EQ(AddRoundChange(1, true, 2.9), 1u);
    EXPECT_EQ(AddRoundChange(1, true, 3.0), 2u);
    EXPECT_EQ(AddRoundChange(4, false, 3.0), 4u);
}

TEST(DirectorTests, AHoldShotNeverLeavesByItself)
{
    const AdvanceInput input{ .Count = 3, .Index = 0, .ElapsedSeconds = 1.0e9, .End = Hold(), .RoundChanges = 1000 };
    EXPECT_EQ(Advance(input), std::nullopt);
}

TEST(DirectorTests, TheProgressTextSaysSecondsRoundsOrHold)
{
    EXPECT_EQ(DescribeShotProgress(Seconds(20.0f), 12.34, 0), "12.3/20 s");
    EXPECT_EQ(DescribeShotProgress(Seconds(7.5f), 1.0, 0), "1.0/7.5 s");
    EXPECT_EQ(DescribeShotProgress(Rounds(2.0f), 40.0, 1), "40.0 s, round 1/2");
    EXPECT_EQ(DescribeShotProgress(Hold(), 3.0, 0), "3.0 s, hold");
}

// --- Edits (pure) ---

TEST(DirectorTests, TheLibraryAndTheSequencesAreReorderedByMoving)
{
    ShotList shots{};
    for (const char* name : { "a", "b", "c", "d" })
    {
        shots.push_back(PovShot(name));
    }

    const auto names{ [&shots]
    {
        std::string text{};
        for (const Shot& shot : shots) text += shot.Name;
        return text;
    } };

    EXPECT_TRUE(MoveShot(shots, 0, 2));
    EXPECT_EQ(names(), "bcad");
    EXPECT_TRUE(MoveShot(shots, 3, 0));
    EXPECT_EQ(names(), "dbca");
    EXPECT_TRUE(MoveShot(shots, 1, 3));
    EXPECT_EQ(names(), "dcab");

    // The borders: the same place, and a place out of the list, change nothing.
    EXPECT_FALSE(MoveShot(shots, 2, 2));
    EXPECT_FALSE(MoveShot(shots, 4, 0));
    EXPECT_FALSE(MoveShot(shots, 0, 4));
    EXPECT_EQ(names(), "dcab");

    Sequence sequence{ SequenceOf("s", { 5, 6, 7 }) };
    EXPECT_TRUE(MoveInSequence(sequence, 2, 0));
    EXPECT_EQ(sequence.ShotIds, Ids({ 7, 5, 6 }));
    EXPECT_TRUE(MoveInSequence(sequence, 0, 2));
    EXPECT_EQ(sequence.ShotIds, Ids({ 5, 6, 7 }));
    EXPECT_FALSE(MoveInSequence(sequence, 1, 1));
    EXPECT_FALSE(MoveInSequence(sequence, 3, 0));
    EXPECT_FALSE(MoveInSequence(sequence, 0, 3));
    EXPECT_EQ(sequence.ShotIds, Ids({ 5, 6, 7 }));
}

TEST(DirectorTests, AShotIsAddedInTheMiddleOfASequenceAndTakenOutWithoutLeavingTheLibrary)
{
    Sequence sequence{ SequenceOf("s", { 1, 2 }) };

    EXPECT_TRUE(AddToSequence(sequence, 9, 1));
    EXPECT_EQ(sequence.ShotIds, Ids({ 1, 9, 2 }));
    EXPECT_TRUE(AddToSequence(sequence, 9, 0));
    EXPECT_EQ(sequence.ShotIds, Ids({ 9, 1, 9, 2 }));

    // A slot past the end appends.
    EXPECT_TRUE(AddToSequence(sequence, 4, 99));
    EXPECT_EQ(sequence.ShotIds, Ids({ 9, 1, 9, 2, 4 }));

    EXPECT_TRUE(RemoveFromSequence(sequence, 0));
    EXPECT_EQ(sequence.ShotIds, Ids({ 1, 9, 2, 4 }));
    EXPECT_FALSE(RemoveFromSequence(sequence, 4));
    EXPECT_EQ(sequence.ShotIds.size(), 4u);
}

TEST(DirectorTests, TakingAShotOutOfASequenceRemovesThePositionThatWasClickedAndKeepsTheShotInTheLibrary)
{
    Rig rig{};

    DirectorFile file{ FileOf({ PovShot("a"), PovShot("b"), PovShot("c") }) };
    file.Sequences.push_back(SequenceOf("Main", { 2, 1, 2, 3 }));
    rig.Store.SetFile(file);

    // The edit the "x" of the panel makes: the third position (the second copy of the shot 2), found by the name of the sequence.
    const std::uint64_t before{ rig.Store.GetRevision() };
    rig.Store.Edit([](DirectorFile& edited) {
        Sequence* sequence{ FindSequence(edited, "Main") };
        return sequence && RemoveFromSequence(*sequence, 2);
    });

    const DirectorFile after{ rig.Store.CopyFile() };
    EXPECT_NE(rig.Store.GetRevision(), before);
    EXPECT_EQ(after.Sequences[0].ShotIds, Ids({ 2, 1, 3 }));
    EXPECT_EQ(after.Shots.size(), 3u);

    // A position that does not exist is not an edit: nothing is saved.
    const std::uint64_t revision{ rig.Store.GetRevision() };
    rig.Store.Edit([](DirectorFile& edited) { return RemoveFromSequence(*FindSequence(edited, "Main"), 3); });
    EXPECT_EQ(rig.Store.GetRevision(), revision);
}

TEST(DirectorTests, DeletingAShotTakesItOutOfEverySequence)
{
    DirectorFile file{ FileOf({ PovShot("a"), PovShot("b"), PovShot("c") }) };
    file.Sequences.push_back(SequenceOf("one", { 2, 1, 2, 3 }));
    file.Sequences.push_back(SequenceOf("two", { 2 }));

    EXPECT_TRUE(RemoveShot(file, 2));
    ASSERT_EQ(file.Shots.size(), 2u);
    EXPECT_EQ(file.Shots[0].Name, "a");
    EXPECT_EQ(file.Sequences[0].ShotIds, Ids({ 1, 3 }));
    EXPECT_TRUE(file.Sequences[1].ShotIds.empty());

    EXPECT_FALSE(RemoveShot(file, 2));

    // A new shot with the active sequence goes to the library and to the end of that sequence.
    file.ActiveSequence = "one";
    Shot added{ PovShot("d") };
    added.Id = 10;
    AddShot(file, added);
    EXPECT_EQ(file.Shots.back().Id, 10u);
    EXPECT_EQ(file.Sequences[0].ShotIds, Ids({ 1, 3, 10 }));
    EXPECT_TRUE(file.Sequences[1].ShotIds.empty());

    // Without an active sequence only the library gets it.
    file.ActiveSequence.clear();
    added.Id = 11;
    AddShot(file, added);
    EXPECT_EQ(file.Shots.size(), 4u);
    EXPECT_EQ(file.Sequences[0].ShotIds.size(), 3u);
}

TEST(DirectorTests, SequenceNamesAreSanitizedAndUnique)
{
    DirectorFile file{};

    EXPECT_EQ(NewSequence(file, "Cuts"), "Cuts");
    EXPECT_EQ(NewSequence(file, "Cuts"), "Cuts 2");
    EXPECT_EQ(NewSequence(file, "  Cuts  "), "Cuts 3");
    EXPECT_EQ(NewSequence(file, "a|b"), "a b");
    EXPECT_EQ(NewSequence(file, ""), "Sequence");
    EXPECT_EQ(NewSequence(file, "|"), "Sequence 2");
    EXPECT_EQ(file.Sequences.size(), 6u);

    // Renaming: the active sequence follows, a taken name gets a number, an empty one is refused, the same name is itself.
    file.ActiveSequence = "Cuts 2";
    EXPECT_EQ(RenameSequence(file, "Cuts 2", "Final"), std::optional<std::string>{ "Final" });
    EXPECT_EQ(file.ActiveSequence, "Final");
    EXPECT_EQ(RenameSequence(file, "Final", "Cuts"), std::optional<std::string>{ "Cuts 2" });
    EXPECT_EQ(file.ActiveSequence, "Cuts 2");
    EXPECT_EQ(RenameSequence(file, "Cuts 2", "Cuts 2"), std::optional<std::string>{ "Cuts 2" });
    EXPECT_EQ(RenameSequence(file, "Cuts 2", "   "), std::nullopt);
    EXPECT_EQ(RenameSequence(file, "Nothing", "x"), std::nullopt);
    EXPECT_EQ(file.ActiveSequence, "Cuts 2");

    // Deleting the active sequence leaves none active, and the shots are not touched.
    file.Shots.push_back(Shot{ .Id = 1 });
    EXPECT_TRUE(DeleteSequence(file, "Cuts 2"));
    EXPECT_TRUE(file.ActiveSequence.empty());
    EXPECT_FALSE(DeleteSequence(file, "Cuts 2"));
    EXPECT_EQ(file.Shots.size(), 1u);
    EXPECT_EQ(FindSequence(file, "Cuts 2"), nullptr);
    EXPECT_EQ(FindSequence(file, ""), nullptr);
    EXPECT_NE(FindSequence(file, "Cuts"), nullptr);
}

// --- The key of the bench ---

TEST(DirectorTests, TheDirectorKeyOfTheBenchIsTheNameOfASequence)
{
    EXPECT_EQ(ParseSequenceRequest("Cuts A"), std::optional<std::string>{ "Cuts A" });
    EXPECT_EQ(ParseSequenceRequest("  Cuts A  "), std::optional<std::string>{ "Cuts A" });

    // The name is sanitized as the names of the file are, so it finds the sequence the file holds.
    EXPECT_EQ(ParseSequenceRequest("a|b"), std::optional<std::string>{ "a b" });

    // Without a value it is an error.
    EXPECT_EQ(ParseSequenceRequest(""), std::nullopt);
    EXPECT_EQ(ParseSequenceRequest("   "), std::nullopt);
    EXPECT_EQ(ParseSequenceRequest("|"), std::nullopt);
}

// --- Orbit, POV agent and the rest of the pure shots ---

TEST(DirectorTests, AnOrbitStartsWhereItsPoseWasMade)
{
    const Vec3 eye{ 3.0f, 4.0f, 10.0f };
    const Vec3 hit{ 0.0f, 0.0f, 0.0f };
    const Vec3 forward{ -3.0f, -4.0f, -10.0f };

    const Shot orbit{ OrbitFromPose(eye, forward, hit) };

    EXPECT_EQ(orbit.Kind, ShotKind::Orbit);
    ExpectNear(orbit.Center, hit);
    EXPECT_NEAR(orbit.Radius, 5.0f, 1e-4f);
    EXPECT_NEAR(orbit.Height, 10.0f, 1e-4f);
    EXPECT_NEAR(orbit.StartDegrees, std::atan2(4.0f, 3.0f) * 180.0f / k_Pi, 1e-3f);

    const auto pose{ OrbitPose(orbit, 0.0) };
    ExpectNear(pose.Eye, eye);

    // It looks at the center.
    const float length{ std::sqrt(9.0f + 16.0f + 100.0f) };
    ExpectNear(pose.Forward, Vec3{ -3.0f / length, -4.0f / length, -10.0f / length });
}

TEST(DirectorTests, AnOrbitTurnsByRealTimeAndTheSignOfTheSpeed)
{
    Shot orbit{ OrbitShot(Vec3{ 0.0f, 0.0f, 0.0f }, 5.0f, 2.0f, 0.0f, 90.0f) };

    ExpectNear(OrbitPose(orbit, 0.0).Eye, Vec3{ 5.0f, 0.0f, 2.0f });
    ExpectNear(OrbitPose(orbit, 1.0).Eye, Vec3{ 0.0f, 5.0f, 2.0f });
    ExpectNear(OrbitPose(orbit, 2.0).Eye, Vec3{ -5.0f, 0.0f, 2.0f });

    orbit.DegreesPerSecond = -90.0f;
    ExpectNear(OrbitPose(orbit, 1.0).Eye, Vec3{ 0.0f, -5.0f, 2.0f });

    // A long run keeps the angle small, and a time that is not a number is zero.
    orbit.DegreesPerSecond = 6.0f;
    ExpectNear(OrbitPose(orbit, 3600.0).Eye, Vec3{ 5.0f, 0.0f, 2.0f });
    ExpectNear(OrbitPose(orbit, std::numeric_limits<double>::quiet_NaN()).Eye, Vec3{ 5.0f, 0.0f, 2.0f });

    // Always looking at the center.
    const auto pose{ OrbitPose(orbit, 7.0) };
    const Vec3 toCenter{ -pose.Eye.X, -pose.Eye.Y, -pose.Eye.Z };
    const float length{ std::sqrt(toCenter.X * toCenter.X + toCenter.Y * toCenter.Y + toCenter.Z * toCenter.Z) };
    ExpectNear(pose.Forward, Vec3{ toCenter.X / length, toCenter.Y / length, toCenter.Z / length });
}

TEST(DirectorTests, WithoutAHitTheCenterIsOnThePlaneBelowTheEye)
{
    const float inverseRoot{ 1.0f / std::sqrt(2.0f) };

    // Looking down at 45 degrees: the plane 5 below the eye is reached 5 ahead.
    const Shot down{ OrbitFromPose(Vec3{ 0.0f, 0.0f, 10.0f }, Vec3{ inverseRoot, 0.0f, -inverseRoot }, std::nullopt) };
    ExpectNear(down.Center, Vec3{ 5.0f, 0.0f, 5.0f });
    EXPECT_NEAR(down.Radius, 5.0f, 1e-3f);
    EXPECT_NEAR(down.Height, 5.0f, 1e-3f);
    EXPECT_NEAR(down.StartDegrees, 180.0f, 1e-3f);

    // Not looking down: 10 ahead.
    const Shot level{ OrbitFromPose(Vec3{ 0.0f, 0.0f, 10.0f }, Vec3{ 1.0f, 0.0f, 0.0f }, std::nullopt) };
    ExpectNear(level.Center, Vec3{ 10.0f, 0.0f, 10.0f });
    EXPECT_NEAR(level.Height, 0.0f, 1e-3f);

    const Shot up{ OrbitFromPose(Vec3{ 0.0f, 0.0f, 10.0f }, Vec3{ 0.0f, 1.0f, 0.5f }, std::nullopt) };
    EXPECT_NEAR(up.Radius, 10.0f * std::cos(std::atan2(0.5f, 1.0f)), 1e-2f);

    // Almost level and down: the plane is very far, so the center stops at the maximum distance.
    const Shot far{ OrbitFromPose(Vec3{ 0.0f, 0.0f, 10.0f }, Vec3{ 1.0f, 0.0f, -0.001f }, std::nullopt) };
    EXPECT_NEAR(far.Radius, 100.0f, 0.1f);

    // A hit that is not a number is no hit.
    const float nan{ std::numeric_limits<float>::quiet_NaN() };
    const Shot bad{ OrbitFromPose(Vec3{ 0.0f, 0.0f, 10.0f }, Vec3{ 1.0f, 0.0f, 0.0f }, Vec3{ nan, 0.0f, 0.0f }) };
    ExpectNear(bad.Center, Vec3{ 10.0f, 0.0f, 10.0f });
}

TEST(DirectorTests, YawAndPitchAreThoseOfTheFreeCamera)
{
    const auto east{ YawPitchOf(Vec3{ 1.0f, 0.0f, 0.0f }) };
    EXPECT_NEAR(east.Yaw, 0.0f, 1e-6f);
    EXPECT_NEAR(east.Pitch, 0.0f, 1e-6f);

    const auto north{ YawPitchOf(Vec3{ 0.0f, 2.0f, 0.0f }) };
    EXPECT_NEAR(north.Yaw, k_Pi / 2.0f, 1e-5f);

    const auto down{ YawPitchOf(Vec3{ 1.0f, 0.0f, -1.0f }) };
    EXPECT_NEAR(down.Pitch, -k_Pi / 4.0f, 1e-5f);

    const auto none{ YawPitchOf(Vec3{ 0.0f, 0.0f, 0.0f }) };
    EXPECT_EQ(none.Yaw, 0.0f);
    EXPECT_EQ(none.Pitch, 0.0f);
}

TEST(DirectorTests, ARoundChangesWhenTheMatchOrTheRoundDoes)
{
    EXPECT_FALSE(IsRoundChange(std::nullopt, RoundKey{ 1, 0 }));
    EXPECT_FALSE(IsRoundChange(RoundKey{ 1, 0 }, RoundKey{ 1, 0 }));
    EXPECT_TRUE(IsRoundChange(RoundKey{ 1, 0 }, RoundKey{ 1, 1 }));
    EXPECT_TRUE(IsRoundChange(RoundKey{ 1, 3 }, RoundKey{ 2, 3 }));
}

TEST(DirectorTests, ThePovAgentCyclesBetweenTheLiveBotsAndSkipsHumans)
{
    const std::vector<RosterEntry> roster{ Human(1), Bot(10, 0), Human(2), Bot(11, 1), Bot(12, 2, false), Bot(13, 3) };

    // From nothing it starts with the first bot, then goes on in the order of the roster, skipping the humans and the dead bot, and wraps.
    EXPECT_EQ(PickPovAgent(roster, k_NoHandle), std::optional<std::uint32_t>{ 10 });
    EXPECT_EQ(PickPovAgent(roster, 10), std::optional<std::uint32_t>{ 11 });
    EXPECT_EQ(PickPovAgent(roster, 11), std::optional<std::uint32_t>{ 13 });
    EXPECT_EQ(PickPovAgent(roster, 13), std::optional<std::uint32_t>{ 10 });

    // A last agent that left the roster starts again at the beginning.
    EXPECT_EQ(PickPovAgent(roster, 99), std::optional<std::uint32_t>{ 10 });

    // The only live bot is chosen again.
    const std::vector<RosterEntry> alone{ Human(1), Bot(10, 0) };
    EXPECT_EQ(PickPovAgent(alone, 10), std::optional<std::uint32_t>{ 10 });
}

TEST(DirectorTests, WithoutLiveBotsThereIsNoPovAgent)
{
    EXPECT_EQ(PickPovAgent({}, k_NoHandle), std::nullopt);

    const std::vector<RosterEntry> humans{ Human(1), Human(2) };
    EXPECT_EQ(PickPovAgent(humans, k_NoHandle), std::nullopt);

    const std::vector<RosterEntry> dead{ Human(1), Bot(10, 0, false) };
    EXPECT_EQ(PickPovAgent(dead, k_NoHandle), std::nullopt);
}

TEST(DirectorTests, TheMapNameIsTheVariantThenTheConfigOfTheStartThenNothing)
{
    EXPECT_EQ(ResolveMapName("Map M.1", "Map B4"), "Map M.1");
    EXPECT_EQ(ResolveMapName("", "Map B4"), "Map B4");
    EXPECT_EQ(SanitizeMapKey(ResolveMapName("", "Map B4")), "Map_B4");

    // Neither: the key of the file is "default".
    EXPECT_EQ(ResolveMapName("", ""), "");
    EXPECT_EQ(SanitizeMapKey(ResolveMapName("", "")), "default");
}

TEST(DirectorTests, TheMapOfTheRecapNamesOnlyTheFileAndOnlyWhenTheGameGivesNoName)
{
    DirectorStore store{};
    store.SetMapName("Map M.1", "Desert Bus");
    EXPECT_EQ(store.GetFileMapName(), "Map M.1");

    store.SetMapName("", "Desert Bus");
    EXPECT_EQ(store.GetFileMapName(), "Desert Bus");
    EXPECT_EQ(store.GetMapName(), "");

    store.SetMapName("");
    EXPECT_EQ(store.GetFileMapName(), "");
}

TEST(DirectorTests, TheFileOfTheMapsWithoutANameIsKnownInAnyCase)
{
    EXPECT_TRUE(IsSharedMapKey(""));
    EXPECT_TRUE(IsSharedMapKey("default"));
    EXPECT_TRUE(IsSharedMapKey("Default"));
    EXPECT_FALSE(IsSharedMapKey("Default_1"));
    EXPECT_FALSE(IsSharedMapKey("Desert_Bus"));
}

TEST(DirectorTests, TheTopDownShotHasTheWholeBoxInThePictureWithTheLongSideAcross)
{
    // The same box along Y and along X, with the lowest, the usual and a wide field of view.
    for (const auto& [min, max] : { std::pair{ Vec3{ -200.0f, -300.0f, -10.0f }, Vec3{ 220.0f, 340.0f, 110.0f } }, std::pair{ Vec3{ -300.0f, -200.0f, -10.0f }, Vec3{ 340.0f, 220.0f, 110.0f } } })
    {
        for (const float fov : { 10.0f, 40.0f, 90.0f })
        {
            const Shot shot{ MakeTopDownShot(min, max, fov) };
            EXPECT_TRUE(IsShotValid(shot));
            EXPECT_EQ(shot.Kind, ShotKind::Fixed);
            EXPECT_EQ(shot.End.Kind, ShotEndKind::Hold);
            EXPECT_EQ(shot.FovDegrees, fov);

            const float tanUp{ std::tan(fov * 0.5f * std::numbers::pi_v<float> / 180.0f) };
            const float tanAcross{ tanUp * 16.0f / 9.0f };
            const Vec3 forward{ std::cos(shot.Pitch) * std::cos(shot.Yaw), std::cos(shot.Pitch) * std::sin(shot.Yaw), std::sin(shot.Pitch) };
            const Vec3 right{ std::sin(shot.Yaw), -std::cos(shot.Yaw), 0.0f };
            const Vec3 up{ right.Y * forward.Z - right.Z * forward.Y, right.Z * forward.X - right.X * forward.Z, right.X * forward.Y - right.Y * forward.X };

            float most{ 0.0f };
            for (const float x : { min.X, max.X })
            {
                for (const float y : { min.Y, max.Y })
                {
                    for (const float z : { min.Z, max.Z })
                    {
                        const Vec3 to{ x - shot.Eye.X, y - shot.Eye.Y, z - shot.Eye.Z };
                        const float depth{ to.X * forward.X + to.Y * forward.Y + to.Z * forward.Z };
                        ASSERT_GT(depth, 0.0f);
                        const float across{ std::abs(to.X * right.X + to.Y * right.Y + to.Z * right.Z) / (depth * tanAcross) };
                        const float upward{ std::abs(to.X * up.X + to.Y * up.Y + to.Z * up.Z) / (depth * tanUp) };
                        EXPECT_LE(across, 1.0f);
                        EXPECT_LE(upward, 1.0f);
                        most = (std::max)({ most, across, upward });
                    }
                }
            }

            // And it is not farther than it needs.
            EXPECT_GT(most, 0.93f);
        }
    }
}

TEST(DirectorTests, PuttingTheTopDownShotAgainKeepsItsPlaceAndTheOtherShots)
{
    DirectorFile file{};
    file.Shots.push_back(Shot{ .Id = 4, .Name = "Mine" });
    file.Sequences.push_back(Sequence{ .Name = "Dance", .ShotIds = ShotIdList(1, 4u) });
    file.ActiveSequence = "Dance";

    PutSoloShot(file, Shot{ .Name = "Top-down", .FovDegrees = 40.0f }, 9);
    file.Shots.push_back(Shot{ .Id = 10, .Name = "Later" });
    file.ActiveSequence = "Dance";
    PutSoloShot(file, Shot{ .Name = "Top-down", .FovDegrees = 20.0f }, 11);

    ASSERT_EQ(file.Shots.size(), 3u);
    EXPECT_EQ(file.Shots[0].Name, "Mine");
    EXPECT_EQ(file.Shots[1].Id, 9u);
    EXPECT_EQ(file.Shots[1].FovDegrees, 20.0f);
    EXPECT_EQ(file.Shots[2].Name, "Later");

    ASSERT_EQ(file.Sequences.size(), 2u);
    EXPECT_EQ(file.Sequences[0].ShotIds, ShotIdList(1, 4u));
    EXPECT_EQ(file.Sequences[1].ShotIds, ShotIdList(1, 9u));
    EXPECT_EQ(file.ActiveSequence, "Top-down");
}

TEST(DirectorTests, TheMapKeyIsAFileName)
{
    EXPECT_EQ(SanitizeMapKey("Map M.1"), "Map_M.1");
    EXPECT_EQ(SanitizeMapKey("a/b\\c:d*?"), "a_b_c_d__");
    EXPECT_EQ(SanitizeMapKey(""), "default");
    EXPECT_EQ(SanitizeMapKey("..\\x"), "___x");
    EXPECT_EQ(SanitizeMapKey(std::string(200, 'a')).size(), 64u);
}

TEST(DirectorTests, WhilePlayingThePovRequestIsTheDirectorsAlone)
{
    const auto request = [](std::optional<std::uint32_t> player) { return PovDecision{ .Player = player }; };

    // A POV shot publishes its player, whatever the option and the selection say.
    EXPECT_EQ(DecidePovRequest(true, 7, false, k_NoHandle, false, k_NoHandle), request(7));
    EXPECT_EQ(DecidePovRequest(true, 7, true, 9, false, k_NoHandle), request(7));

    // Any other shot, or a wait, withdraws it even with Watch POV on and a player selected.
    EXPECT_EQ(DecidePovRequest(true, k_NoHandle, true, 9, false, k_NoHandle), request(std::nullopt));
    EXPECT_EQ(DecidePovRequest(true, k_NoHandle, false, 9, false, k_NoHandle), request(std::nullopt));

    // Not playing: Watch POV with the observed player, as before.
    EXPECT_EQ(DecidePovRequest(false, k_NoHandle, true, 9, false, k_NoHandle), request(9));
    EXPECT_EQ(DecidePovRequest(false, k_NoHandle, true, k_NoHandle, false, k_NoHandle), request(std::nullopt));
    EXPECT_EQ(DecidePovRequest(false, k_NoHandle, false, 9, false, k_NoHandle), request(std::nullopt));

    // An anchor with the local player in the match changes nothing.
    EXPECT_EQ(DecidePovRequest(false, k_NoHandle, false, 9, false, 5), request(std::nullopt));
    EXPECT_EQ(DecidePovRequest(true, k_NoHandle, true, 9, false, 5), request(std::nullopt));
}

TEST(DirectorTests, WithTheLocalPlayerOutTheRequestFallsBackToTheAnchor)
{
    const PovDecision anchored{ .Player = 5, .IsAnchor = true };

    // A Fixed or Orbit shot, a wait, no Watch POV or no observed player: the anchor holds the view.
    EXPECT_EQ(DecidePovRequest(true, k_NoHandle, true, 9, true, 5), anchored);
    EXPECT_EQ(DecidePovRequest(false, k_NoHandle, false, 9, true, 5), anchored);
    EXPECT_EQ(DecidePovRequest(false, k_NoHandle, true, k_NoHandle, true, 5), anchored);

    // The POV of the director and Watch POV win over the anchor and are not the anchor, even when they name the same player.
    EXPECT_EQ(DecidePovRequest(true, 7, false, k_NoHandle, true, 5), PovDecision{ .Player = 7 });
    EXPECT_EQ(DecidePovRequest(true, 5, false, k_NoHandle, true, 5), PovDecision{ .Player = 5 });
    EXPECT_EQ(DecidePovRequest(false, k_NoHandle, true, 9, true, 5), PovDecision{ .Player = 9 });

    // Without an anchor (no agents) the request is withdrawn as before.
    EXPECT_EQ(DecidePovRequest(true, k_NoHandle, true, 9, true, k_NoHandle), PovDecision{});
    EXPECT_EQ(DecidePovRequest(false, k_NoHandle, false, k_NoHandle, true, k_NoHandle), PovDecision{});
}

// --- The store ---

TEST(DirectorTests, TheEditsOfTheFileAreCountedAndTheIdsAreNeverReused)
{
    DirectorStore store{};

    // A load changes the serial and not the revision, so it is not saved back.
    store.SetFile(FileOf({ PovShot("a"), PovShot("b") }));
    EXPECT_EQ(store.GetRevision(), 0u);
    EXPECT_EQ(store.GetLoadSerial(), 1u);

    // The ids of a new shot are above the ones the file has.
    EXPECT_EQ(store.AllocateShotId(), 3u);
    EXPECT_EQ(store.AllocateShotId(), 4u);

    // An edit that did nothing does not change the revision, one that did changes it once.
    EXPECT_FALSE(store.Edit([](DirectorFile&) { return false; }));
    EXPECT_EQ(store.GetRevision(), 0u);

    EXPECT_TRUE(store.Edit([](DirectorFile& file) { return RemoveShot(file, 2); }));
    EXPECT_EQ(store.GetRevision(), 1u);
    EXPECT_EQ(store.CopyFile().Shots.size(), 1u);

    // The id of a deleted shot is not given again in the session, not even the highest one.
    EXPECT_TRUE(store.Edit([](DirectorFile& file) { return RemoveShot(file, 1); }));
    EXPECT_EQ(store.AllocateShotId(), 5u);

    // A file that is loaded later with higher ids raises the next one.
    store.SetFile(FileOf({ PovShot("a"), PovShot("b"), PovShot("c"), PovShot("d"), PovShot("e"), PovShot("f"), PovShot("g") }));
    EXPECT_EQ(store.AllocateShotId(), 8u);
}

TEST(DirectorTests, TheRequestsAreTakenOnceAndTheBenchOnesAreKept)
{
    DirectorStore store{};

    // Play from the start plays, and its sequence is taken once. An empty one means the active sequence of the file.
    EXPECT_FALSE(store.IsPlaying());
    store.RequestPlayFromStart("Cuts");
    EXPECT_TRUE(store.IsPlaying());
    EXPECT_EQ(store.ConsumePlayFromStart(), std::optional<std::string>{ "Cuts" });
    EXPECT_EQ(store.ConsumePlayFromStart(), std::nullopt);

    store.RequestPlayFromStart("");
    EXPECT_EQ(store.ConsumePlayFromStart(), std::optional<std::string>{ "" });

    // Dropping the requests of the panel and the keys does not drop the one of the bench.
    store.RequestPlayFromStart("x");
    store.RequestStep(2);
    store.SetLoadRequest("Bench sequence", 0);
    store.ClearRequests();
    EXPECT_EQ(store.ConsumePlayFromStart(), std::nullopt);
    EXPECT_EQ(store.ConsumeStep(), 0);
    EXPECT_EQ(store.TakeLoadRequest(1), std::optional<std::string>{ "Bench sequence" });
    EXPECT_EQ(store.TakeLoadRequest(2), std::nullopt);

    // A request of the next match replaces the one that was not taken, and ClearRequests does not clear it, ClearLoadRequest does.
    store.SetLoadRequest("one", 0);
    store.SetLoadRequest("two", 0);
    EXPECT_EQ(store.TakeLoadRequest(1), std::optional<std::string>{ "two" });
    store.SetLoadRequest("three", 0);
    store.ClearLoadRequest();
    EXPECT_EQ(store.TakeLoadRequest(1), std::nullopt);
}

TEST(DirectorTests, ARequestOfTheBenchBelongsToTheFirstEngineStartAboveTheOneItWasMadeAt)
{
    DirectorStore store{};

    // Made when the engine had counted 3 starts: the start 3 (the one that was already there) and the ones before never take it.
    store.SetLoadRequest("Bench", 3);
    EXPECT_EQ(store.TakeLoadRequest(0), std::nullopt);
    EXPECT_EQ(store.TakeLoadRequest(2), std::nullopt);
    EXPECT_EQ(store.TakeLoadRequest(3), std::nullopt);

    // A refused take keeps it for the start that follows.
    EXPECT_EQ(store.TakeLoadRequest(4), std::optional<std::string>{ "Bench" });
    EXPECT_EQ(store.TakeLoadRequest(5), std::nullopt);
}

// --- The playback ---

TEST(DirectorTests, ThePlaybackGoesFromShotToShotByRealSeconds)
{
    Rig rig{};
    const std::vector<RosterEntry> roster{ Human(1) };

    rig.Store.SetFile(FileOf({ FixedShot("a", Seconds(5.0f), Vec3{ 1.0f, 0.0f, 0.0f }), FixedShot("b", Seconds(5.0f), Vec3{ 2.0f, 0.0f, 0.0f }) }));

    // Stopped: an empty frame.
    EXPECT_FALSE(rig.Service.Update(Input(0.0, roster)).IsPlaying);

    Play(rig.Store);
    DirectorFrame frame{ rig.Service.Update(Input(0.0, roster)) };
    EXPECT_TRUE(frame.IsPlaying);
    EXPECT_TRUE(frame.HasShot);
    EXPECT_EQ(frame.Kind, ShotKind::Fixed);
    EXPECT_FLOAT_EQ(frame.Eye.X, 1.0f);
    EXPECT_EQ(frame.PovPlayer, k_NoHandle);
    EXPECT_EQ(rig.Store.GetStatus().Index, 0u);
    EXPECT_EQ(rig.Store.GetStatus().ShotName, "a");
    EXPECT_EQ(rig.Store.GetStatus().End.Kind, ShotEndKind::Seconds);

    EXPECT_FLOAT_EQ(rig.Service.Update(Input(4.9, roster)).Eye.X, 1.0f);
    EXPECT_FLOAT_EQ(rig.Service.Update(Input(5.1, roster)).Eye.X, 2.0f);
    EXPECT_EQ(rig.Store.GetStatus().Index, 1u);
    EXPECT_NEAR(rig.Store.GetStatus().ElapsedSeconds, 0.0f, 1e-3f);

    // Back to the first one.
    EXPECT_FLOAT_EQ(rig.Service.Update(Input(10.2, roster)).Eye.X, 1.0f);

    // The toggle stops, and then it has no pose and no POV player.
    Play(rig.Store);
    frame = rig.Service.Update(Input(11.0, roster));
    EXPECT_FALSE(frame.IsPlaying);
    EXPECT_FALSE(rig.Store.IsPlaying());
    EXPECT_EQ(rig.Store.GetPovPlayer(), k_NoHandle);
}

TEST(DirectorTests, AnOrbitIsPlayedByRealTime)
{
    Rig rig{};
    const std::vector<RosterEntry> roster{ Human(1) };

    rig.Store.SetFile(FileOf({ OrbitShot(Vec3{ 0.0f, 0.0f, 0.0f }, 5.0f, 2.0f, 0.0f, 90.0f) }));
    Play(rig.Store);

    DirectorFrame frame{ rig.Service.Update(Input(0.0, roster)) };
    ExpectNear(frame.Eye, Vec3{ 5.0f, 0.0f, 2.0f });

    frame = rig.Service.Update(Input(1.0, roster));
    ExpectNear(frame.Eye, Vec3{ 0.0f, 5.0f, 2.0f });
    EXPECT_NEAR(frame.Yaw, std::atan2(-5.0f, 0.0f), 1e-4f);
}

TEST(DirectorTests, WithRunsLoadedAnOrbitGoesByTheClockOfTheTheater)
{
    Rig rig{};
    const std::vector<RosterEntry> roster{ Human(1) };
    rig.Store.SetFile(FileOf({ OrbitShot(Vec3{}, 5.0f, 2.0f, 0.0f, 90.0f, Seconds(4.0f)) }));
    Play(rig.Store);

    ExpectNear(rig.Service.Update(Ghosts(0.0, 100.0, roster)).Eye, Vec3{ 5.0f, 0.0f, 2.0f });
    EXPECT_TRUE(rig.Store.GetStatus().IsTheaterClock);

    // Half the speed: two real seconds are one of the theater, and a pause of a minute moves nothing and ends nothing.
    ExpectNear(rig.Service.Update(Ghosts(2.0, 101.0, roster)).Eye, Vec3{ 0.0f, 5.0f, 2.0f });
    ExpectNear(rig.Service.Update(Ghosts(62.0, 101.0, roster)).Eye, Vec3{ 0.0f, 5.0f, 2.0f });

    // A scrub inside the shot, forward and back, puts the camera where it belongs.
    ExpectNear(rig.Service.Update(Ghosts(62.1, 103.0, roster)).Eye, Vec3{ 0.0f, -5.0f, 2.0f });
    ExpectNear(rig.Service.Update(Ghosts(62.2, 102.0, roster)).Eye, Vec3{ -5.0f, 0.0f, 2.0f });

    // Before its start (a scrub, or the loop) the shot starts again from there.
    ExpectNear(rig.Service.Update(Ghosts(62.3, 10.0, roster)).Eye, Vec3{ 5.0f, 0.0f, 2.0f });
    ExpectNear(rig.Service.Update(Ghosts(62.4, 11.0, roster)).Eye, Vec3{ 0.0f, 5.0f, 2.0f });
    EXPECT_NEAR(rig.Store.GetStatus().ElapsedSeconds, 1.0f, 1e-4f);
}

TEST(DirectorTests, WithRunsLoadedTheRoundsEndNothingAndTheSecondsAreTheOnesOfTheTheater)
{
    Rig rig{};
    const std::vector<RosterEntry> roster{ Human(1) };
    rig.Store.SetFile(FileOf({ FixedShot("rounds", Rounds(1.0f), Vec3{ 1.0f, 0.0f, 0.0f }), FixedShot("seconds", Seconds(5.0f), Vec3{ 2.0f, 0.0f, 0.0f }) }));
    Play(rig.Store);

    rig.Service.Update(Ghosts(0.0, 0.0, roster, 1, 0));
    rig.Service.Update(Ghosts(10.0, 10.0, roster, 1, 1));
    rig.Service.Update(Ghosts(20.0, 20.0, roster, 1, 2));
    EXPECT_EQ(rig.Store.GetStatus().Index, 0u);
    EXPECT_EQ(rig.Store.GetStatus().RoundChanges, 0u);

    rig.Store.RequestStep(1);
    EXPECT_FLOAT_EQ(rig.Service.Update(Ghosts(21.0, 21.0, roster, 1, 2)).Eye.X, 2.0f);
    EXPECT_FLOAT_EQ(rig.Service.Update(Ghosts(60.0, 25.9, roster, 1, 2)).Eye.X, 2.0f);
    EXPECT_FLOAT_EQ(rig.Service.Update(Ghosts(60.1, 26.1, roster, 1, 2)).Eye.X, 1.0f);
}

TEST(DirectorTests, ASequenceOfOrbitsIsTheSameAtAnyFrameRateOfTheTheater)
{
    // The camera at each second of the clock, whatever the frames that came before.
    const auto eyesAt{ [](double step, const std::vector<double>& places)
    {
        Rig rig{};
        const std::vector<RosterEntry> roster{ Human(1) };
        rig.Store.SetFile(FileOf({ OrbitShot(Vec3{}, 5.0f, 2.0f, 0.0f, 90.0f, Seconds(1.0f)), OrbitShot(Vec3{ 100.0f, 0.0f, 0.0f }, 5.0f, 2.0f, 0.0f, 90.0f, Seconds(1.0f)) }));
        Play(rig.Store);

        std::vector<Vec3> eyes{};
        double clock{ 50.0 };
        rig.Service.Update(Ghosts(0.0, clock, roster));
        for (const double place : places)
        {
            while (clock + step < place)
            {
                clock += step;
                rig.Service.Update(Ghosts(clock, clock, roster));
            }
            clock = place;
            eyes.push_back(rig.Service.Update(Ghosts(clock, clock, roster)).Eye);
        }
        return eyes;
    } };

    const std::vector<double> places{ 50.4, 51.2, 52.9, 54.5, 59.75 };
    const std::vector<Vec3> slow{ eyesAt(1.0 / 31.0, places) };
    const std::vector<Vec3> fast{ eyesAt(1.0 / 144.0, places) };
    for (std::size_t i{ 0 }; i < places.size(); ++i) ExpectNear(slow[i], fast[i], 1e-4f);

    // It did go through both shots.
    EXPECT_GT(slow[1].X, 50.0f);
    EXPECT_LT(slow[2].X, 50.0f);
}

TEST(DirectorTests, AScrubFarPastTheEndStartsTheNextShotWhereTheClockIs)
{
    Rig rig{};
    const std::vector<RosterEntry> roster{ Human(1) };
    rig.Store.SetFile(FileOf({ FixedShot("a", Seconds(5.0f), Vec3{ 1.0f, 0.0f, 0.0f }), FixedShot("b", Seconds(5.0f), Vec3{ 2.0f, 0.0f, 0.0f }) }));
    Play(rig.Store);

    rig.Service.Update(Ghosts(0.0, 0.0, roster));
    EXPECT_FLOAT_EQ(rig.Service.Update(Ghosts(1.0, 300.0, roster)).Eye.X, 2.0f);
    EXPECT_NEAR(rig.Store.GetStatus().ElapsedSeconds, 0.0f, 1e-4f);
    EXPECT_FLOAT_EQ(rig.Service.Update(Ghosts(2.0, 304.0, roster)).Eye.X, 2.0f);
}

TEST(DirectorTests, AShotGoesOnFromItsSecondsWhenTheRunsAreLoadedReplacedOrUnloaded)
{
    Rig rig{};
    const std::vector<RosterEntry> roster{ Human(1) };
    rig.Store.SetFile(FileOf({ OrbitShot(Vec3{}, 5.0f, 2.0f, 0.0f, 10.0f, Seconds(100.0f)) }));
    Play(rig.Store);

    rig.Service.Update(Input(0.0, roster));
    rig.Service.Update(Input(3.0, roster));
    EXPECT_FALSE(rig.Store.GetStatus().IsTheaterClock);

    // Each time the frame that sees the new clock shows what the last one did.
    rig.Service.Update(Ghosts(3.1, 0.0, roster, 1));
    EXPECT_NEAR(rig.Store.GetStatus().ElapsedSeconds, 3.0f, 1e-4f);
    rig.Service.Update(Ghosts(4.1, 2.0, roster, 1));
    EXPECT_NEAR(rig.Store.GetStatus().ElapsedSeconds, 5.0f, 1e-4f);
    rig.Service.Update(Ghosts(4.2, 700.0, roster, 2));
    EXPECT_NEAR(rig.Store.GetStatus().ElapsedSeconds, 5.0f, 1e-4f);
    rig.Service.Update(Input(5.0, roster));
    EXPECT_NEAR(rig.Store.GetStatus().ElapsedSeconds, 5.0f, 1e-4f);
    rig.Service.Update(Input(6.0, roster));
    EXPECT_NEAR(rig.Store.GetStatus().ElapsedSeconds, 6.0f, 1e-4f);
}

TEST(DirectorTests, TheFilesTheUserHasLoadAndAreWrittenAsTheyWere)
{
    // The files of the user, without their comments. Only the last one is of after the marks.
    constexpr std::array<std::string_view, 7> k_Files{ {
        // Map_Alien_Landing_8v8.txt
        R"(version 2
shot|39|follow|Follow 1|on|hold|motion 180.000 13.000 3.600 0.000 2.000 0.000 0.300 0.300|agent|none
sequence|temp|39
active|temp
)",
        // Map_B1.txt
        R"(version 2
shot|41|fixed|Top down|on|s 5|46.568 139.567 34.480|-630.023 -88.668
shot|39|fixed|Two flags 1|on|s 5|41.706 144.721 20.451|-405.665 7.735
shot|40|fixed|Two flags 2|on|s 5|51.438 135.007 20.476|-585.860 8.451
shot|43|fixed|Two flags 3|on|s 5|41.697 144.640 25.500|-764.893 -38.767
shot|42|fixed|Two flags 4|on|s 5|51.335 135.099 25.683|-585.203 -34.548
shot|44|fixed|Two flags 5|on|s 5|41.780 135.167 20.445|-675.979 1.880
shot|45|fixed|Two flags 6|on|s 5|51.475 144.795 20.393|-855.851 5.464
shot|46|orbit|Orbit|on|s 5|46.547 139.930 20.289|4.676 11.255 0.056 10
shot|47|pov|POV|on|s 3
sequence|Test|41 39 40 47 43 42 47 44 45 46
active|Test
)",
        // Map_B4.txt
        R"(version 2
shot|42|fixed|Fixed 3|on|s 5|41.504 99.316 7.141|178.616 2.788
shot|43|orbit|Orbit 2|on|s 5|35.944 111.340 2.141|13.247 5.000 -65.184 6
shot|39|fixed|Fixed 1|on|s 5|62.657 129.065 26.576|-224.657 -30.744
shot|40|fixed|Fixed 2|on|s 5|41.471 149.846 24.108|-43.334 -21.625
shot|41|orbit|Orbit 1|on|s 5|51.696 139.618 20.295|14.926 11.343 90.893 6
)",
        // Map_B6.txt
        R"(version 2
shot|39|follow|Follow 1|on|hold|world 0.000 89.500 40.000 0.000 0.000 0.000 0.300 0.300|agent|none
)",
        // Map_M.1.txt
        R"(version 2
shot|41|follow|Follow 1|on|s 60|world 0.000 89.500 8.000 0.000 0.000 0.000 0.300 0.300|own_stand|enemy_stand
)",
        // default.txt
        R"(version 2
shot|14|fixed|Top-Down|on|s 5|46.562 139.685 33.035|89.769 -89.000
shot|17|fixed|Two flags, one side 1|on|s 5|51.458 144.777 20.414|-134.687 8.689
shot|38|fixed|Two flags, one side 2|on|s 5|42.005 135.297 20.480|-314.452 8.116
shot|32|fixed|Two flags, both sides 1|on|s 5|51.510 135.737 20.482|-220.804 6.321
shot|33|fixed|Two flags, both sides 2|on|s 5|41.569 144.127 20.450|-41.039 5.748
shot|22|orbit|Orbit|on|s 5|46.575 139.860 20.288|3.481 10.595 -0.089 10
shot|29|pov|POV|on|s 3
sequence|Test|14 17 38 32 33 22 29
sequence|asd|
)",
        // Map_C1.txt
        R"(version 2
shot|41|orbit|Orbit 1|on|s 20|46.549 140.826 22.823|4.471 11.536 90.811 10
ghost|41|turn|0|1|together|real
shot|39|fixed|Fixed 1|on|s 5|51.112 144.414 28.872|-135.756 -49.800
ghost|39|turn|0|1|together|theater
shot|50|fixed|Top-Down|on|s 5|46.562 139.685 33.035|89.769 -89.000
shot|51|fixed|Two flags, one side 1|on|s 5|51.458 144.777 20.414|-134.687 8.689
shot|52|fixed|Two flags, one side 2|on|s 5|42.005 135.297 20.480|-314.452 8.116
shot|53|fixed|Two flags, both sides 1|on|s 5|51.510 135.737 20.482|-220.804 6.321
shot|54|fixed|Two flags, both sides 2|on|s 5|41.569 144.127 20.450|-41.039 5.748
shot|55|orbit|Orbit|on|s 5|46.575 139.860 20.288|3.481 10.595 -0.089 10
shot|56|pov|POV|on|s 3
sequence|Test|50 51 52 53 54 55 56
active|Test
)",
    } };

    for (const std::string_view text : k_Files)
    {
        const auto parsed{ ParseDirectorFile(text) };
        EXPECT_EQ(parsed.Skipped, 0u) << text;
        EXPECT_EQ(parsed.DroppedIds, 0u) << text;
        for (const Shot& shot : parsed.File.Shots)
        {
            EXPECT_EQ(shot.Mark == ShotMark{}, !text.contains(std::format("\nghost|{}|", shot.Id)));
            EXPECT_TRUE(shot.Ghost == GhostChoice{});
        }

        std::string written{};
        for (const auto line : std::views::split(FormatDirectorFile(parsed.File), '\n'))
        {
            const std::string_view view{ line.begin(), line.end() };
            if (!view.empty() && !view.starts_with('#')) written += std::format("{}\n", view);
        }
        EXPECT_EQ(written, text);
    }
}

TEST(DirectorTests, TheMarksGoAroundTheFileAndInvalidOnesAreCounted)
{
    DirectorFile file{ FileOf({ FixedShot("a", Seconds(5.0f), Vec3{}), OrbitShot(Vec3{}, 5.0f, 2.0f, 0.0f, 90.0f), PovShot("c"), OrbitShot(Vec3{}, 1.0f, 2.0f, 0.0f, 9.0f) }) };
    file.Shots[0].Mark = ShotMark{ .StartSeconds = 270691.0 / 3.0, .Speed = 0.3f, .IsRealTime = false };
    file.Shots[1].Mark = ShotMark{ .StartSeconds = 0.0, .Speed = 0.0f, .IsRealClock = true };
    file.Shots[2].Mark = ShotMark{ .StartSeconds = 1.0, .Updates = UpdateRange{ .First = 50, .Last = 0 } };
    file.Shots[3].Mark = ShotMark{ .IsRealClock = true };

    const std::string text{ FormatDirectorFile(file) };
    EXPECT_TRUE(text.contains("\nghost|2|turn|0|0|realtime|real\n"));
    EXPECT_TRUE(text.contains("\nghost|4|turn|-|1|realtime|real\n"));
    EXPECT_TRUE(text.contains("\nghost|3|turn|1|1|realtime|theater|50-0\n"));

    const auto back{ ParseDirectorFile(text) };
    EXPECT_EQ(back.Skipped, 0u);
    ASSERT_EQ(back.File.Shots.size(), 4u);
    for (std::size_t i{ 0 }; i < 4; ++i) EXPECT_TRUE(back.File.Shots[i].Mark == file.Shots[i].Mark) << i;

    // A mark may come before its shot. The bad ones leave their shot with none.
    const auto parsed{ ParseDirectorFile("version 2\nghost|1|turn|2.5|1|together|theater\nshot|1|fixed|a|on|s 5|1 2 3|0 0\nshot|2|fixed|b|on|s 5|1 2 3|0 0\n"
        "ghost|1|turn|9|1|together|theater\nghost|7|turn|2|1|together|theater\nghost|2|turn|2|0|together|theater\nghost|2|turn|2|1|together|real\n"
        "ghost|2|turn|-2|1|together|theater\nghost|2|turn|nan|1|together|theater\nghost|2|turn|x|1|together|theater\nghost|2|turn||1|together|theater\n"
        "ghost|2|turn|2|99|together|theater\nghost|2|cast Bob|2|1|together|theater\nghost|2|turn|2|1|later|theater\nghost|2|turn|2|1|together\nghost\n"
        "ghost|2|turn|2|1|together|theater|9-8\nghost|2|turn|2|1|together|theater|9\nghost|2|turn|2|1|together|theater|a-9\nghost|2|turn|2|1|together|theater|1-2|3") };
    EXPECT_EQ(parsed.Skipped, 17u);
    ASSERT_EQ(parsed.File.Shots.size(), 2u);
    EXPECT_TRUE(parsed.File.Shots[0].Mark == (ShotMark{ .StartSeconds = 2.5, .IsRealTime = false }));
    EXPECT_TRUE(parsed.File.Shots[1].Mark == ShotMark{});
}

TEST(DirectorTests, TheFirstSaveOverAFileWithoutMarksKeepsItAsItWasOnce)
{
    TempFolder folder{};
    const std::string directory{ folder.Path.string() };
    const std::filesystem::path path{ folder.Path / "Director" / "Old.txt" };
    const std::filesystem::path backup{ folder.Path / "Director" / "Old.txt.v2.bak" };
    const std::string old{ "version 2\r\n# by hand\r\nshot|3|fixed|a|on|s 5|1 2 3|0 0\r\n" };
    std::filesystem::create_directories(path.parent_path());
    std::ofstream{ path, std::ios::binary } << old;

    const auto rename{ [](DirectorStore& store, std::string name)
    {
        store.Edit([&name](DirectorFile& file) {
            file.Shots.at(0).Name = name;
            return true;
        });
    } };

    // A load writes nothing.
    Rig rig{};
    rig.Store.SetMapName("Old");
    rig.Service.Persist(directory);
    rig.Service.Persist(directory);
    EXPECT_FALSE(std::filesystem::exists(backup));
    EXPECT_EQ(ReadAll(path), old);

    // The first edit does, any of them, and the next ones leave the copy alone, also in another session.
    rename(rig.Store, "b");
    rig.Service.Persist(directory);
    EXPECT_EQ(ReadAll(backup), old);
    EXPECT_TRUE(ReadAll(path).contains("|b|"));
    rename(rig.Store, "c");
    rig.Service.Persist(directory);

    Rig next{};
    next.Store.SetMapName("Old");
    next.Service.Persist(directory);
    rename(next.Store, "d");
    next.Service.Persist(directory);
    EXPECT_EQ(ReadAll(backup), old);
    EXPECT_TRUE(ReadAll(path).contains("|d|"));

    // A file of this Artemis from the start has nothing to keep.
    next.Store.SetMapName("New");
    next.Service.Persist(directory);
    next.Store.Edit([](DirectorFile& file) {
        AddShot(file, FixedShot("a", Seconds(5.0f), Vec3{}));
        return true;
    });
    next.Service.Persist(directory);
    EXPECT_TRUE(std::filesystem::exists(folder.Path / "Director" / "New.txt"));
    EXPECT_FALSE(std::filesystem::exists(folder.Path / "Director" / "New.txt.v2.bak"));
}

TEST(DirectorTests, AnImportCopiesTheShotsExactlyAndTwiceAddsNothing)
{
    DirectorFile source{ FileOf({ Marked(FixedShot("wide", Seconds(5.0f), Vec3{ 1.25f, 2.0f, 3.0f }, 0.3f, -0.2f), 40.0, 0.5f), OrbitShot(Vec3{ 4.0f, 5.0f, 6.0f }, 5.0f, 2.0f, 10.0f, 20.0f),
        FixedShot("twin", Seconds(5.0f), Vec3{ 7.0f, 0.0f, 0.0f }), FixedShot("twin", Seconds(5.0f), Vec3{ 8.0f, 0.0f, 0.0f }) }) };
    source.Sequences.push_back(SequenceOf("Hook", { 1, 4, 3, 1, 2 }));

    // The open map has a shot of the same name and another kind, which is not the same shot.
    DirectorFile file{ FileOf({ PovShot("wide") }) };
    file.Sequences.push_back(SequenceOf("Mine", { 1 }));
    file.ActiveSequence = "Mine";

    const std::vector<std::uint32_t> newIds{ 50, 51, 52, 53, 54 };
    ImportCount count{ ImportSequence(file, source, "Hook", newIds) };
    EXPECT_EQ(count.Added, 4u);
    EXPECT_EQ(count.Updated, 0u);
    EXPECT_EQ(file.ActiveSequence, "Mine");
    EXPECT_EQ(FindSequence(file, "Mine")->ShotIds, Ids({ 1 }));
    ASSERT_EQ(file.Shots.size(), 5u);

    // The same shots in the same order, the numbers and the mark to the bit.
    const Sequence* hook{ FindSequence(file, "Hook") };
    ASSERT_TRUE(hook);
    ASSERT_EQ(hook->ShotIds.size(), 5u);
    const auto shotOf{ [&file](std::uint32_t id) -> Shot& { return *std::ranges::find(file.Shots, id, &Shot::Id); } };
    const auto textOf{ [](const Shot& shot)
    {
        DirectorFile one{};
        one.Shots.push_back(shot);
        return FormatDirectorFile(one);
    } };
    const std::vector<std::uint32_t> order{ 1, 4, 3, 1, 2 };
    for (std::size_t i{ 0 }; i < order.size(); ++i)
    {
        Shot copy{ shotOf(hook->ShotIds[i]) };
        copy.Id = order[i];
        EXPECT_EQ(textOf(copy), textOf(source.Shots[order[i] - 1]));
        EXPECT_EQ(copy.Eye.X, source.Shots[order[i] - 1].Eye.X);
    }

    // Twice: updated in place, with the ids it had.
    const std::string before{ FormatDirectorFile(file) };
    count = ImportSequence(file, source, "Hook", std::vector<std::uint32_t>{ 60, 61, 62, 63, 64 });
    EXPECT_EQ(count.Added, 0u);
    EXPECT_EQ(count.Updated, 4u);
    EXPECT_EQ(FormatDirectorFile(file), before);

    // A change of the other map comes, the shot that is off here stays off, and a mark of here is only replaced by a mark.
    const std::uint32_t twin{ hook->ShotIds[1] };
    shotOf(twin).IsEnabled = false;
    shotOf(twin).Mark.StartSeconds = 9.0;
    source.Shots[3].Eye.X = 80.0f;
    count = ImportShots(file, source, std::vector<std::uint32_t>{ 4, 4, 99 }, newIds);
    EXPECT_EQ(count.Updated, 1u);
    EXPECT_EQ(shotOf(twin).Eye.X, 80.0f);
    EXPECT_FALSE(shotOf(twin).IsEnabled);
    EXPECT_EQ(shotOf(twin).Mark.StartSeconds, std::optional<double>{ 9.0 });

    EXPECT_EQ(ImportSequence(file, source, "None", newIds).Added, 0u);

    // Only the second of two of a name is here: the first one is added and does not take its place.
    DirectorFile partial{};
    ImportShots(partial, source, std::vector<std::uint32_t>{ 4 }, std::vector<std::uint32_t>{ 70 });
    count = ImportShots(partial, source, std::vector<std::uint32_t>{ 3, 4 }, std::vector<std::uint32_t>{ 71, 72 });
    EXPECT_EQ(count.Added, 1u);
    EXPECT_EQ(count.Updated, 1u);
    ASSERT_EQ(partial.Shots.size(), 2u);
    EXPECT_EQ(partial.Shots[0].Id, 70u);
    EXPECT_EQ(partial.Shots[0].Eye.X, 80.0f);
    EXPECT_EQ(partial.Shots[1].Eye.X, 7.0f);
}

TEST(DirectorTests, TheMapsToImportFromAreTheOtherFilesAndReadingThemWritesNothing)
{
    TempFolder folder{};
    const std::string text{ "version 2\nshot|1|fixed|a|on|s 5|1 2 3|0 0\n" };
    for (const std::string_view name : { "Map_M.1.txt", "Map_C1.txt", "Map_C1.txt.v2.bak", "Map_B1.txt.tmp" }) std::ofstream{ folder.Path / name, std::ios::binary } << text;

    EXPECT_EQ(ListDirectorMaps(folder.Path, "Map_C1"), (std::vector<std::string>{ "Map_M.1" }));
    EXPECT_TRUE(ListDirectorMaps(folder.Path / "nothing", "").empty());

    const std::optional<DirectorFile> file{ ReadDirectorMap(folder.Path, "Map_M.1") };
    ASSERT_TRUE(file);
    EXPECT_EQ(file->Shots.size(), 1u);
    EXPECT_FALSE(ReadDirectorMap(folder.Path, "Map_X"));
    EXPECT_EQ(ReadAll(folder.Path / "Map_M.1.txt"), text);
    EXPECT_FALSE(std::filesystem::exists(folder.Path / "Map_M.1.txt.v2.bak"));
}

TEST(DirectorTests, TheMarkTakesOnlyWhatTheTheaterAndTheKindOfShotCanDo)
{
    EXPECT_TRUE(IsMarkValid(ShotKind::Fixed, ShotMark{}));
    EXPECT_TRUE(IsMarkValid(ShotKind::Orbit, ShotMark{ .StartSeconds = 3.0, .Speed = 0.0f, .IsRealClock = true }));
    EXPECT_FALSE(IsMarkValid(ShotKind::Orbit, ShotMark{ .StartSeconds = 3.0, .Speed = 0.0f }));
    EXPECT_FALSE(IsMarkValid(ShotKind::Fixed, ShotMark{ .IsRealClock = true }));
    EXPECT_FALSE(IsMarkValid(ShotKind::Fixed, ShotMark{ .StartSeconds = -1.0 }));
    EXPECT_FALSE(IsMarkValid(ShotKind::Fixed, ShotMark{ .Speed = 9.0f }));
    EXPECT_TRUE(IsMarkValid(ShotKind::Fixed, ShotMark{ .Updates = UpdateRange{ .First = 9 } }));
    EXPECT_FALSE(IsMarkValid(ShotKind::Fixed, ShotMark{ .Updates = UpdateRange{ .First = 9, .Last = 8 } }));
    EXPECT_TRUE(FitMark(ShotKind::Fixed, ShotMark{ .Updates = UpdateRange{ .First = 9, .Last = 8 } }).Updates == (UpdateRange{ .First = 9, .Last = 9 }));
    EXPECT_FALSE(IsMarkValid(ShotKind::Fixed, ShotMark{ .Speed = std::numeric_limits<float>::quiet_NaN() }));

    // Without the real clock a frozen shot runs again, and with it a speed near 0 is 0.
    EXPECT_FLOAT_EQ(FitMark(ShotKind::Orbit, ShotMark{ .Speed = 0.0f }).Speed, 1.0f);
    EXPECT_FLOAT_EQ(FitMark(ShotKind::Orbit, ShotMark{ .Speed = 0.02f, .IsRealClock = true }).Speed, 0.0f);
    EXPECT_FLOAT_EQ(FitMark(ShotKind::Orbit, ShotMark{ .Speed = 0.07f, .IsRealClock = true }).Speed, 0.1f);
    for (const ShotKind kind : { ShotKind::Fixed, ShotKind::Orbit, ShotKind::Pov, ShotKind::Follow })
    {
        for (const float speed : { -3.0f, 0.0f, 0.04f, 1.0f, 99.0f, std::numeric_limits<float>::infinity() })
        {
            for (const bool isRealClock : { false, true })
            {
                EXPECT_TRUE(IsMarkValid(kind, FitMark(kind, ShotMark{ .StartSeconds = -2.0, .Speed = speed, .IsRealClock = isRealClock })));
            }
        }
    }
}

TEST(DirectorTests, ARetakeJumpsWaitsForThePosesStaysStillRunsAndStopsAtItsLastFrame)
{
    Stand stand{};
    stand.Clock = 500.0;
    stand.IsPaused = true;
    stand.Director.Store.SetFile(FileOf({ Marked(OrbitShot(Vec3{}, 5.0f, 2.0f, 0.0f, 90.0f, Seconds(2.0f)), 40.0, 0.5f) }));

    // It starts the playback, and the camera is in place from the first frame.
    stand.Director.Store.RequestRetake(0);
    ExpectNear(stand.Frame(0.01).Eye, Vec3{ 5.0f, 0.0f, 2.0f });
    EXPECT_EQ(stand.Cue(), CuePhase::Jumping);
    ASSERT_TRUE(stand.Hold);
    EXPECT_TRUE(stand.Hold->IsStill);
    EXPECT_EQ(stand.Hold->StartSeconds, 40.0);
    EXPECT_EQ(stand.Hold->IsRealTime, std::optional<bool>{ false });

    // The poses take three frames, then one real second still.
    ExpectNear(stand.Until(CuePhase::Still).Eye, Vec3{ 5.0f, 0.0f, 2.0f });
    EXPECT_EQ(stand.Clock, 40.0);
    const double still{ stand.Now };
    ExpectNear(stand.Until(CuePhase::Running).Eye, Vec3{ 5.0f, 0.0f, 2.0f });
    EXPECT_NEAR(stand.Now - still, 1.0, 0.03);
    EXPECT_EQ(stand.Clock, 40.0);

    // Two seconds of the theater at half speed are four, over the pause of the user. The last frame is the end exactly.
    const double running{ stand.Now };
    const DirectorFrame last{ stand.Until(CuePhase::Done) };
    EXPECT_NEAR(stand.Now - running, 4.0, 0.05);
    EXPECT_EQ(stand.Clock, 42.0);
    ExpectNear(last.Eye, Vec3{ -5.0f, 0.0f, 2.0f });

    // The clock and the camera stay until F7, which gives the clock back.
    for (int i{ 0 }; i < 100; ++i) ExpectNear(stand.Frame(0.1).Eye, last.Eye, 0.0f);
    EXPECT_EQ(stand.Clock, 42.0);
    Play(stand.Director.Store);
    EXPECT_FALSE(stand.Frame(0.01).IsPlaying);
    EXPECT_FALSE(stand.Hold);
}

TEST(DirectorTests, TwoRetakesAtDifferentFrameRatesAreTheSameCameraAtEachSecondOfTheTheater)
{
    // The camera by the second of the clock, at the frames that fall on whole hundredths.
    const auto record{ [](double step)
    {
        Stand stand{};
        stand.PoseFrames = step < 0.01 ? 7 : 2;
        stand.Director.Store.SetFile(FileOf({ Marked(OrbitShot(Vec3{}, 5.0f, 2.0f, 30.0f, 70.0f, Seconds(3.0f)), 40.0) }));
        stand.Director.Store.RequestRetake(1);
        stand.Until(CuePhase::Running, step);

        std::vector<std::pair<double, Vec3>> path{};
        while (stand.Cue() == CuePhase::Running && path.size() < 10000)
        {
            const DirectorFrame frame{ stand.Frame(step) };
            path.emplace_back(stand.Clock, frame.Eye);
        }
        return path;
    } };

    const auto slow{ record(1.0 / 32.0) };
    const auto fast{ record(1.0 / 128.0) };
    std::size_t compared{ 0 };
    for (const auto& [clock, eye] : slow)
    {
        const auto same{ std::ranges::find_if(fast, [clock](const auto& each) { return each.first == clock; }) };
        if (same == fast.end()) continue;

        ExpectNear(eye, same->second, 0.0f);
        ++compared;
    }
    EXPECT_GT(compared, 80u);
    ExpectNear(slow.back().second, fast.back().second, 0.0f);
}

TEST(DirectorTests, AnOrbitWithTheRealClockTurnsOverFrozenGhostsAndItsRetakeRepeatsIt)
{
    Stand stand{};
    stand.Clock = 7.0;
    stand.Director.Store.SetFile(FileOf({ Marked(OrbitShot(Vec3{}, 5.0f, 2.0f, 0.0f, 90.0f, Seconds(3.0f)), 40.0, 0.0f, true) }));

    for (int take{ 0 }; take < 2; ++take)
    {
        stand.Director.Store.RequestRetake(0);
        stand.Until(CuePhase::Running);
        ExpectNear(stand.Frame(1.0).Eye, Vec3{ 0.0f, 5.0f, 2.0f });
        ExpectNear(stand.Frame(1.0).Eye, Vec3{ -5.0f, 0.0f, 2.0f });
        EXPECT_EQ(stand.Clock, 40.0);

        // The end is three real seconds, and the last frame is the end whatever the frame that saw it.
        ExpectNear(stand.Frame(1.3).Eye, Vec3{ 0.0f, -5.0f, 2.0f });
        EXPECT_EQ(stand.Cue(), CuePhase::Done);
        ExpectNear(stand.Frame(5.0).Eye, Vec3{ 0.0f, -5.0f, 2.0f });
    }

    // Without a mark it turns with the theater paused by the user too, and holds nothing.
    Stand plain{};
    plain.IsPaused = true;
    Shot shot{ OrbitShot(Vec3{}, 5.0f, 2.0f, 0.0f, 90.0f, Seconds(3.0f)) };
    shot.Mark.IsRealClock = true;
    plain.Director.Store.SetFile(FileOf({ shot }));
    Play(plain.Director.Store);
    plain.Frame(0.0);
    ExpectNear(plain.Frame(1.0).Eye, Vec3{ 0.0f, 5.0f, 2.0f });
    EXPECT_FALSE(plain.Hold);
}

TEST(DirectorTests, ASequenceOfMarkedShotsJumpsToEachStartAndAnUnmarkedOneGivesTheClockBack)
{
    Stand stand{};
    stand.Clock = 500.0;
    stand.Director.Store.SetFile(FileOf({ Marked(FixedShot("a", Seconds(2.0f), Vec3{ 1.0f, 0.0f, 0.0f }), 40.0), Marked(FixedShot("b", Seconds(2.0f), Vec3{ 2.0f, 0.0f, 0.0f }), 10.0),
        FixedShot("c", Seconds(2.0f), Vec3{ 3.0f, 0.0f, 0.0f }) }));
    Play(stand.Director.Store);

    EXPECT_FLOAT_EQ(stand.Until(CuePhase::Running).Eye.X, 1.0f);
    EXPECT_NEAR(stand.Clock, 40.0, 1e-9);

    // The cut is to the second camera in its place, before its clock is there.
    EXPECT_FLOAT_EQ(stand.Until(CuePhase::Jumping).Eye.X, 2.0f);
    stand.Until(CuePhase::Running);
    EXPECT_NEAR(stand.Clock, 10.0, 1e-9);

    // The third one goes on from the end of the second, with the clock of the panel.
    EXPECT_FLOAT_EQ(stand.Until(CuePhase::None).Eye.X, 3.0f);
    EXPECT_FALSE(stand.Hold);
    EXPECT_NEAR(stand.Clock, 12.0, 0.05);
}

TEST(DirectorTests, AShotWithItsOwnUpdatesAsksForThemWhileItPlays)
{
    Stand stand{};
    Shot early{ Marked(FixedShot("a", Seconds(2.0f), Vec3{ 1.0f, 0.0f, 0.0f }), 40.0) };
    early.Mark.Updates = UpdateRange{ .First = 1, .Last = 50 };
    stand.Director.Store.SetFile(FileOf({ early, Marked(FixedShot("b", Seconds(2.0f), Vec3{ 2.0f, 0.0f, 0.0f }), 10.0) }));
    Play(stand.Director.Store);

    // From the jump, so the poses it waits for are the ones of those runs.
    stand.Frame(0.01);
    ASSERT_TRUE(stand.Hold);
    EXPECT_TRUE(stand.Hold->Updates == early.Mark.Updates);
    stand.Until(CuePhase::Running);
    EXPECT_TRUE(stand.Hold->Updates == early.Mark.Updates);
    stand.Until(CuePhase::Jumping);
    ASSERT_TRUE(stand.Hold);
    EXPECT_FALSE(stand.Hold->Updates);
}

TEST(DirectorTests, AShotWithAMarkEndsWithTheRunsAndAScrubBeforeItsStartCuesItAgain)
{
    Stand stand{};
    stand.Length = 41.0;
    stand.Director.Store.SetFile(FileOf({ Marked(FixedShot("a", Seconds(20.0f), Vec3{ 1.0f, 0.0f, 0.0f }), 40.0) }));
    stand.Director.Store.RequestRetake(0);
    stand.Until(CuePhase::Running);

    stand.Clock = 5.0;
    stand.Frame(0.01);
    EXPECT_EQ(stand.Cue(), CuePhase::Jumping);
    stand.Until(CuePhase::Running);
    EXPECT_EQ(stand.Clock, 40.0);

    const double running{ stand.Now };
    stand.Until(CuePhase::Done);
    EXPECT_NEAR(stand.Now - running, 1.0, 0.05);
}

TEST(DirectorTests, ARetakeWithoutRunsIsInRealTimeAndWithoutAMarkStartsWhereTheClockIs)
{
    Stand live{};
    live.Load = 0;
    live.Director.Store.SetFile(FileOf({ Marked(OrbitShot(Vec3{}, 5.0f, 2.0f, 0.0f, 90.0f, Seconds(2.0f)), 40.0) }));
    live.Director.Store.RequestRetake(0);
    live.Until(CuePhase::Running);
    EXPECT_FALSE(live.Hold);
    ExpectNear(live.Frame(1.0).Eye, Vec3{ 0.0f, 5.0f, 2.0f });
    ExpectNear(live.Frame(1.5).Eye, Vec3{ -5.0f, 0.0f, 2.0f });
    EXPECT_EQ(live.Cue(), CuePhase::Done);

    Stand stand{};
    stand.Clock = 77.0;
    stand.IsPaused = true;
    stand.Director.Store.SetFile(FileOf({ FixedShot("a", Seconds(2.0f), Vec3{ 1.0f, 0.0f, 0.0f }) }));
    stand.Director.Store.RequestRetake(0);
    stand.Until(CuePhase::Running);
    ASSERT_TRUE(stand.Hold);
    EXPECT_FALSE(stand.Hold->Speed);
    EXPECT_EQ(stand.Clock, 77.0);
}

TEST(DirectorTests, ARetakeWithoutAMarkRepeatsFromWhereTheShotStartedAndOverThePause)
{
    Stand stand{};
    stand.Clock = 20.0;
    stand.Director.Store.SetFile(FileOf({ FixedShot("a", Seconds(10.0f), Vec3{ 1.0f, 0.0f, 0.0f }) }));
    Play(stand.Director.Store);
    for (int i{ 0 }; i < 51; ++i) stand.Frame(0.1);
    const double start{ stand.Clock - stand.Director.Store.GetStatus().ElapsedSeconds };
    stand.IsPaused = true;

    // From the middle of the shot, and then from its end, twice.
    for (int take{ 0 }; take < 3; ++take)
    {
        stand.Director.Store.RequestRetake(0);
        stand.Until(CuePhase::Running);
        EXPECT_NEAR(stand.Clock, start, 1e-6) << take;
        stand.Until(CuePhase::Done);
        EXPECT_NEAR(stand.Clock, start + 10.0, 1e-6) << take;
    }

    // Stopped, it starts where the user leaves the clock.
    Play(stand.Director.Store);
    stand.Frame(0.1);
    stand.Clock = 70.0;
    stand.Director.Store.RequestRetake(0);
    stand.Until(CuePhase::Running);
    EXPECT_NEAR(stand.Clock, 70.0, 1e-9);
}

TEST(DirectorTests, ARetakeOfAShotThatPlayedBeforeItsRunsWereLoadedStartsWithThem)
{
    Stand stand{};
    stand.Load = 0;
    stand.Director.Store.SetFile(FileOf({ FixedShot("a", Seconds(10.0f), Vec3{ 1.0f, 0.0f, 0.0f }) }));
    Play(stand.Director.Store);
    for (int i{ 0 }; i < 30; ++i) stand.Frame(0.1);

    stand.Load = 1;
    stand.Clock = 0.0;
    stand.Frame(0.1);
    stand.Director.Store.RequestRetake(0);
    stand.Until(CuePhase::Running);
    EXPECT_NEAR(stand.Clock, 0.0, 1e-9);
}

TEST(DirectorTests, ASequenceWithoutMarksGoesOnAtTheEndOfTheRunsAndOverTheirLoop)
{
    const DirectorFile file{ FileOf({ FixedShot("a", Seconds(10.0f), Vec3{ 1.0f, 0.0f, 0.0f }), FixedShot("b", Seconds(10.0f), Vec3{ 2.0f, 0.0f, 0.0f }),
        FixedShot("c", Seconds(10.0f), Vec3{ 3.0f, 0.0f, 0.0f }) }) };

    // No loop, 25 s of runs: the third ends with them, and the next ones last their seconds over the last frame, one after another.
    Stand stand{};
    stand.Length = 25.0;
    stand.Director.Store.SetFile(file);
    Play(stand.Director.Store);
    std::vector<std::pair<double, float>> cuts{};
    float shown{ 0.0f };
    while (stand.Now < 50.0)
    {
        const float eye{ stand.Frame(1.0 / 60.0).Eye.X };
        if (eye != shown) cuts.emplace_back(stand.Now, eye);
        shown = eye;
    }
    ASSERT_EQ(cuts.size(), 6u);
    const std::array<double, 6> times{ 0.0, 10.0, 20.0, 25.0, 35.0, 45.0 };
    for (std::size_t i{ 0 }; i < 6; ++i)
    {
        EXPECT_NEAR(cuts[i].first, times[i], 0.1);
        EXPECT_FLOAT_EQ(cuts[i].second, static_cast<float>(i % 3) + 1.0f);
    }

    // With the loop each lasts its ten seconds, also longer than the runs.
    Stand loop{};
    loop.Length = 7.0;
    loop.IsLoop = true;
    loop.Director.Store.SetFile(file);
    Play(loop.Director.Store);
    EXPECT_FLOAT_EQ(loop.Frame(0.0).Eye.X, 1.0f);
    while (loop.Now < 9.8) EXPECT_FLOAT_EQ(loop.Frame(1.0 / 60.0).Eye.X, 1.0f);
    while (loop.Now < 10.2) loop.Frame(1.0 / 60.0);
    EXPECT_FLOAT_EQ(loop.Frame(1.0 / 60.0).Eye.X, 2.0f);

    // The second one started at 3 and has gone over the loop: its retake goes back there.
    while (loop.Now < 16.0) loop.Frame(1.0 / 60.0);
    EXPECT_FLOAT_EQ(loop.Frame(1.0 / 60.0).Eye.X, 2.0f);
    loop.Director.Store.RequestRetake(0);
    loop.Until(CuePhase::Running);
    EXPECT_NEAR(loop.Clock, 3.0, 0.05);
}

TEST(DirectorTests, AnArrowAfterARetakeOutOfTheSequenceGoesOnFromWhereItWas)
{
    Stand stand{};
    DirectorFile file{ FileOf({ FixedShot("a", Seconds(9.0f), Vec3{ 1.0f, 0.0f, 0.0f }), FixedShot("b", Seconds(9.0f), Vec3{ 2.0f, 0.0f, 0.0f }),
        FixedShot("c", Seconds(9.0f), Vec3{ 3.0f, 0.0f, 0.0f }), FixedShot("d", Seconds(9.0f), Vec3{ 4.0f, 0.0f, 0.0f }), FixedShot("off", Seconds(2.0f), Vec3{ 5.0f, 0.0f, 0.0f }) }) };
    file.Shots[4].IsEnabled = false;
    stand.Director.Store.SetFile(file);
    Play(stand.Director.Store);
    stand.Frame(0.01);
    stand.Director.Store.RequestStep(2);
    EXPECT_FLOAT_EQ(stand.Frame(0.01).Eye.X, 3.0f);

    // Twice, so the second one does not take the first for the place.
    for (int take{ 0 }; take < 2; ++take)
    {
        stand.Director.Store.RequestRetake(5);
        EXPECT_FLOAT_EQ(stand.Until(CuePhase::Done).Eye.X, 5.0f);
    }
    stand.Director.Store.RequestStep(1);
    EXPECT_FLOAT_EQ(stand.Frame(0.01).Eye.X, 4.0f);
}

TEST(DirectorTests, ARetakePlaysAnyShotOfTheLibraryAndAStepGoesBackToTheSequence)
{
    Stand stand{};
    DirectorFile file{ FileOf({ FixedShot("a", Seconds(2.0f), Vec3{ 1.0f, 0.0f, 0.0f }), FixedShot("b", Seconds(2.0f), Vec3{ 2.0f, 0.0f, 0.0f }),
        FixedShot("off", Seconds(2.0f), Vec3{ 3.0f, 0.0f, 0.0f }) }) };
    file.Shots[2].IsEnabled = false;
    stand.Director.Store.SetFile(file);

    stand.Director.Store.RequestRetake(3);
    EXPECT_FLOAT_EQ(stand.Frame(0.01).Eye.X, 3.0f);
    EXPECT_TRUE(stand.Director.Store.GetStatus().IsRetake);
    EXPECT_FLOAT_EQ(stand.Until(CuePhase::Done).Eye.X, 3.0f);

    // An arrow leaves it.
    stand.Director.Store.RequestStep(1);
    EXPECT_FLOAT_EQ(stand.Frame(0.01).Eye.X, 2.0f);
    EXPECT_FALSE(stand.Director.Store.GetStatus().IsRetake);
    EXPECT_EQ(stand.Director.Store.GetStatus().Count, 2u);
    EXPECT_FALSE(stand.Hold);

    // F8 takes the shot that plays, and deleting it stops the playback.
    stand.Director.Store.RequestRetake(0);
    EXPECT_FLOAT_EQ(stand.Until(CuePhase::Done).Eye.X, 2.0f);
    stand.Director.Store.Edit([](DirectorFile& edited) { return RemoveShot(edited, 2); });
    EXPECT_FALSE(stand.Frame(0.01).IsPlaying);
    EXPECT_FALSE(stand.Director.Store.IsPlaying());

    // Nothing to retake.
    stand.Director.Store.SetFile(DirectorFile{});
    stand.Director.Store.RequestRetake(0);
    EXPECT_FALSE(stand.Frame(0.01).IsPlaying);
}

TEST(DirectorTests, ARetakeOfAPovShotWithoutBotsWaitsForOneAndTakesNoOtherShot)
{
    Stand stand{};
    stand.Director.Store.SetFile(FileOf({ FixedShot("a", Seconds(2.0f), Vec3{ 1.0f, 0.0f, 0.0f }), PovShot("pov", Seconds(2.0f)) }));
    stand.Director.Store.RequestRetake(2);
    for (int i{ 0 }; i < 200; ++i) EXPECT_FALSE(stand.Frame(0.02).HasShot);
    EXPECT_FALSE(stand.Hold);

    // With runs loaded the bot is hidden behind the ghosts, so it still waits.
    stand.Roster = { Human(1), Bot(9, 1) };
    for (int i{ 0 }; i < 200; ++i) EXPECT_FALSE(stand.Frame(0.02).HasShot);

    stand.Load = 0;
    EXPECT_EQ(stand.Until(CuePhase::Running).PovPlayer, 9u);
}

TEST(DirectorTests, RunsLoadedOrUnloadedInARetakeStartItAgainAndOneThatEndedStays)
{
    Stand stand{};
    stand.Load = 0;
    stand.Director.Store.SetFile(FileOf({ Marked(FixedShot("a", Seconds(2.0f), Vec3{ 1.0f, 0.0f, 0.0f }), 40.0) }));
    stand.Director.Store.RequestRetake(0);
    stand.Until(CuePhase::Running);

    stand.Load = 1;
    stand.Frame(0.01);
    EXPECT_EQ(stand.Cue(), CuePhase::Jumping);
    stand.Until(CuePhase::Done);
    EXPECT_EQ(stand.Clock, 42.0);

    stand.Load = 0;
    stand.Frame(0.01);
    EXPECT_EQ(stand.Cue(), CuePhase::Done);
    EXPECT_FALSE(stand.Hold);
}

TEST(DirectorTests, ASecondsShotIgnoresTheRoundsAndARoundsShotCountsThem)
{
    Rig rig{};
    const std::vector<RosterEntry> roster{ Human(1) };

    rig.Store.SetFile(FileOf({ FixedShot("seconds", Seconds(20.0f), Vec3{ 1.0f, 0.0f, 0.0f }), FixedShot("one round", Rounds(1.0f), Vec3{ 2.0f, 0.0f, 0.0f }),
        FixedShot("two rounds", Rounds(2.0f), Vec3{ 3.0f, 0.0f, 0.0f }) }));
    Play(rig.Store);

    rig.Service.Update(Input(0.0, roster, 0));

    // Round after round: the shot of 20 seconds is not cut by any.
    rig.Service.Update(Input(5.0, roster, 1));
    rig.Service.Update(Input(6.0, roster, 2));
    rig.Service.Update(Input(7.0, roster, 3));
    EXPECT_EQ(rig.Store.GetStatus().Index, 0u);

    // Its seconds cut it.
    rig.Service.Update(Input(20.5, roster, 3));
    EXPECT_EQ(rig.Store.GetStatus().Index, 1u);

    // A round change in the first 3 seconds of the next shot does not count: no cut.
    rig.Service.Update(Input(22.0, roster, 4));
    EXPECT_EQ(rig.Store.GetStatus().Index, 1u);
    EXPECT_EQ(rig.Store.GetStatus().RoundChanges, 0u);

    // The next one does: the shot of one round ends, and a long time does not cut the next one.
    rig.Service.Update(Input(25.0, roster, 5));
    EXPECT_EQ(rig.Store.GetStatus().Index, 2u);
    rig.Service.Update(Input(900.0, roster, 5));
    EXPECT_EQ(rig.Store.GetStatus().Index, 2u);

    // It takes two round changes, then it goes back to the first shot.
    rig.Service.Update(Input(901.0, roster, 6));
    EXPECT_EQ(rig.Store.GetStatus().Index, 2u);
    EXPECT_EQ(rig.Store.GetStatus().RoundChanges, 1u);
    rig.Service.Update(Input(905.0, roster, 7));
    EXPECT_EQ(rig.Store.GetStatus().Index, 0u);

    // A new match is a new round change too.
    rig.Service.Update(Input(906.0, roster, 7));
    rig.Service.Update(Input(926.0, roster, 7));
    EXPECT_EQ(rig.Store.GetStatus().Index, 1u);
    rig.Store.SetMatchId(5);
    rig.Service.Update(Input(930.0, roster, 7));
    EXPECT_EQ(rig.Store.GetStatus().Index, 2u);
}

TEST(DirectorTests, AHoldShotStaysUntilTheStepKeys)
{
    Rig rig{};
    const std::vector<RosterEntry> roster{ Human(1) };

    rig.Store.SetFile(FileOf({ FixedShot("hold", Hold(), Vec3{ 1.0f, 0.0f, 0.0f }), FixedShot("next", Seconds(5.0f), Vec3{ 2.0f, 0.0f, 0.0f }) }));
    Play(rig.Store);

    rig.Service.Update(Input(0.0, roster, 0));
    rig.Service.Update(Input(100.0, roster, 1));
    rig.Service.Update(Input(100000.0, roster, 2));
    EXPECT_EQ(rig.Store.GetStatus().Index, 0u);
    EXPECT_EQ(rig.Store.GetStatus().End.Kind, ShotEndKind::Hold);

    rig.Store.RequestStep(1);
    EXPECT_FLOAT_EQ(rig.Service.Update(Input(100001.0, roster, 2)).Eye.X, 2.0f);
    EXPECT_EQ(rig.Store.GetStatus().Index, 1u);

    // The other shot ends by its seconds and the hold comes again.
    EXPECT_FLOAT_EQ(rig.Service.Update(Input(100006.5, roster, 2)).Eye.X, 1.0f);
}

TEST(DirectorTests, ThePlaylistIsTheActiveSequenceAndTheShotsThatAreOffAreSkipped)
{
    Rig rig{};
    const std::vector<RosterEntry> roster{ Human(1) };

    DirectorFile file{ FileOf({ FixedShot("a", Seconds(5.0f), Vec3{ 1.0f, 0.0f, 0.0f }), FixedShot("b", Seconds(5.0f), Vec3{ 2.0f, 0.0f, 0.0f }),
        FixedShot("c", Seconds(5.0f), Vec3{ 3.0f, 0.0f, 0.0f }) }) };
    file.Shots[1].IsEnabled = false;
    file.Sequences.push_back(SequenceOf("Main", { 3, 2, 1, 3 }));
    file.ActiveSequence = "Main";
    rig.Store.SetFile(file);
    Play(rig.Store);

    // c, a, c (b is off), then back to c.
    EXPECT_FLOAT_EQ(rig.Service.Update(Input(0.0, roster)).Eye.X, 3.0f);
    EXPECT_EQ(rig.Store.GetStatus().Count, 3u);
    EXPECT_EQ(rig.Store.GetStatus().SequenceName, "Main");
    EXPECT_FLOAT_EQ(rig.Service.Update(Input(5.1, roster)).Eye.X, 1.0f);
    EXPECT_FLOAT_EQ(rig.Service.Update(Input(10.2, roster)).Eye.X, 3.0f);
    EXPECT_EQ(rig.Store.GetStatus().Index, 2u);
    EXPECT_FLOAT_EQ(rig.Service.Update(Input(15.3, roster)).Eye.X, 3.0f);
    EXPECT_EQ(rig.Store.GetStatus().Index, 0u);

    // Without an active sequence the library plays, without the shot that is off.
    rig.Store.Edit([](DirectorFile& edited) {
        edited.ActiveSequence.clear();
        return true;
    });

    rig.Service.Update(Input(15.4, roster));
    EXPECT_EQ(rig.Store.GetStatus().Count, 2u);
    EXPECT_TRUE(rig.Store.GetStatus().SequenceName.empty());
}

TEST(DirectorTests, AnEditOfThePlayingShotTakesEffectAndOneThatTakesItOutMovesOn)
{
    Rig rig{};
    const std::vector<RosterEntry> roster{ Human(1) };

    rig.Store.SetFile(FileOf({ FixedShot("a", Seconds(5.0f), Vec3{ 1.0f, 0.0f, 0.0f }), FixedShot("b", Seconds(20.0f), Vec3{ 2.0f, 0.0f, 0.0f }),
        FixedShot("c", Seconds(5.0f), Vec3{ 3.0f, 0.0f, 0.0f }) }));
    Play(rig.Store);

    rig.Service.Update(Input(0.0, roster));
    rig.Service.Update(Input(5.1, roster));
    EXPECT_EQ(rig.Store.GetStatus().ShotName, "b");

    // The seconds of the playing shot are edited: it ends at the new ones.
    rig.Store.Edit([](DirectorFile& edited) {
        edited.Shots[1].End = Seconds(6.0f);
        return true;
    });
    EXPECT_FLOAT_EQ(rig.Service.Update(Input(10.0, roster)).Eye.X, 2.0f);
    EXPECT_FLOAT_EQ(rig.Service.Update(Input(11.2, roster)).Eye.X, 3.0f);

    // The shot that plays moves in the library (the playlist is rebuilt): it goes on, it does not start again.
    rig.Store.Edit([](DirectorFile& edited) { return MoveShot(edited.Shots, 2, 0); });
    EXPECT_FLOAT_EQ(rig.Service.Update(Input(12.0, roster)).Eye.X, 3.0f);
    EXPECT_EQ(rig.Store.GetStatus().Index, 0u);
    EXPECT_NEAR(rig.Store.GetStatus().ElapsedSeconds, 0.8f, 1e-3f);

    // The shot that plays is switched off: the one that takes its place goes on.
    rig.Store.Edit([](DirectorFile& edited) {
        edited.Shots[0].IsEnabled = false;
        return true;
    });
    EXPECT_FLOAT_EQ(rig.Service.Update(Input(13.0, roster)).Eye.X, 1.0f);

    // A shot deleted from the library under the playing one too.
    rig.Store.Edit([](DirectorFile& edited) { return RemoveShot(edited, 1); });
    EXPECT_NE(rig.Service.Update(Input(14.0, roster)).Eye.X, 1.0f);
}

TEST(DirectorTests, APovShotShowsTheNextBotEachTimeAndIsSkippedWithoutBots)
{
    Rig rig{};

    rig.Store.SetFile(FileOf({ PovShot("a", Seconds(5.0f)), FixedShot("b", Seconds(5.0f), Vec3{ 2.0f, 0.0f, 0.0f }) }));
    Play(rig.Store);

    // No bots: the POV shot is skipped and the fixed one plays.
    const std::vector<RosterEntry> humans{ Human(1) };
    DirectorFrame frame{ rig.Service.Update(Input(0.0, humans)) };
    EXPECT_EQ(frame.Kind, ShotKind::Fixed);
    EXPECT_EQ(rig.Store.GetPovPlayer(), k_NoHandle);

    // With two bots the POV shot comes again after the fixed one and each time it shows the next bot.
    const std::vector<RosterEntry> bots{ Human(1), Bot(10, 0), Bot(11, 1) };
    frame = rig.Service.Update(Input(5.1, bots));
    EXPECT_EQ(frame.Kind, ShotKind::Pov);
    EXPECT_EQ(frame.PovPlayer, 10u);
    EXPECT_EQ(rig.Store.GetPovPlayer(), 10u);

    rig.Service.Update(Input(10.2, bots));
    frame = rig.Service.Update(Input(15.4, bots));
    EXPECT_EQ(frame.Kind, ShotKind::Pov);
    EXPECT_EQ(frame.PovPlayer, 11u);

    // The agent leaves the table: its shot ends at once.
    const std::vector<RosterEntry> left{ Human(1), Bot(10, 0) };
    frame = rig.Service.Update(Input(16.0, left));
    EXPECT_EQ(frame.Kind, ShotKind::Fixed);
    EXPECT_EQ(rig.Store.GetPovPlayer(), k_NoHandle);

    // A bot that is still there is shown again after the fixed shot. Without a Tick nothing is known, so nothing ends.
    frame = rig.Service.Update(Input(21.5, left));
    EXPECT_EQ(frame.Kind, ShotKind::Pov);
    EXPECT_EQ(frame.PovPlayer, 10u);

    frame = rig.Service.Update(NoTick(22.0));
    EXPECT_EQ(frame.Kind, ShotKind::Pov);
    EXPECT_EQ(frame.PovPlayer, 10u);
}

TEST(DirectorTests, ALoneListOfPovShotsWithoutBotsWaitsAndRetriesOncePerSecond)
{
    Rig rig{};

    rig.Store.SetFile(FileOf({ PovShot("a") }));
    Play(rig.Store);

    const std::vector<RosterEntry> humans{ Human(1) };
    DirectorFrame frame{ rig.Service.Update(Input(0.0, humans)) };

    // It plays and waits: no shot to show, the camera stays where it is.
    EXPECT_TRUE(frame.IsPlaying);
    EXPECT_FALSE(frame.HasShot);
    EXPECT_TRUE(rig.Store.GetStatus().IsHolding);

    frame = rig.Service.Update(Input(0.5, humans));
    EXPECT_FALSE(frame.HasShot);

    // A bot appears: the next try (after a second) finds it.
    const std::vector<RosterEntry> bots{ Human(1), Bot(10, 0) };
    frame = rig.Service.Update(Input(0.7, bots));
    EXPECT_FALSE(frame.HasShot);
    frame = rig.Service.Update(Input(1.1, bots));
    EXPECT_TRUE(frame.HasShot);
    EXPECT_EQ(frame.PovPlayer, 10u);
    EXPECT_FALSE(rig.Store.GetStatus().IsHolding);
}

TEST(DirectorTests, AnEmptyPlaylistDoesNotPlayFromThePanel)
{
    Rig rig{};
    const std::vector<RosterEntry> roster{ Human(1) };

    Play(rig.Store);
    EXPECT_FALSE(rig.Service.Update(Input(0.0, roster)).IsPlaying);
    EXPECT_FALSE(rig.Store.IsPlaying());

    // Every shot off is an empty playlist too.
    DirectorFile file{ FileOf({ PovShot("a") }) };
    file.Shots[0].IsEnabled = false;
    rig.Store.SetFile(file);
    Play(rig.Store);
    EXPECT_FALSE(rig.Service.Update(Input(1.0, roster)).IsPlaying);
}

TEST(DirectorTests, TheStepsGoToTheNextAndPreviousShotAndAreDroppedWhenStopped)
{
    Rig rig{};
    const std::vector<RosterEntry> roster{ Human(1) };

    std::vector<Shot> shots{};
    for (int i{ 0 }; i < 3; ++i) shots.push_back(FixedShot(std::format("s{}", i), Seconds(20.0f), Vec3{ static_cast<float>(i), 0.0f, 0.0f }));
    rig.Store.SetFile(FileOf(shots));

    // A step asked while stopped is not kept for later.
    rig.Store.RequestStep(1);
    rig.Service.Update(Input(0.0, roster));
    Play(rig.Store);
    rig.Service.Update(Input(1.0, roster));
    EXPECT_EQ(rig.Store.GetStatus().Index, 0u);

    rig.Store.RequestStep(1);
    rig.Service.Update(Input(2.0, roster));
    EXPECT_EQ(rig.Store.GetStatus().Index, 1u);

    rig.Store.RequestStep(-1);
    rig.Store.RequestStep(-1);
    rig.Service.Update(Input(3.0, roster));
    EXPECT_EQ(rig.Store.GetStatus().Index, 2u);

    // The shot started again at the step.
    EXPECT_NEAR(rig.Store.GetStatus().ElapsedSeconds, 0.0f, 1e-3f);
}

TEST(DirectorTests, AnotherMapStartsItsFileFromTheFirstShotAndStopStopsEverything)
{
    Rig rig{};
    const std::vector<RosterEntry> roster{ Human(1) };

    const DirectorFile file{ FileOf({ FixedShot("a", Seconds(20.0f), Vec3{ 1.0f, 0.0f, 0.0f }), FixedShot("b", Seconds(20.0f), Vec3{ 2.0f, 0.0f, 0.0f }) }) };
    rig.Store.SetFile(file);
    Play(rig.Store);

    rig.Service.Update(Input(0.0, roster));
    rig.Store.RequestStep(1);
    rig.Service.Update(Input(1.0, roster));
    EXPECT_EQ(rig.Store.GetStatus().Index, 1u);

    rig.Store.SetFile(file);
    EXPECT_FLOAT_EQ(rig.Service.Update(Input(2.0, roster)).Eye.X, 1.0f);

    rig.Store.RequestStep(1);
    rig.Store.RequestAddFixed();
    rig.Service.Stop();
    EXPECT_FALSE(rig.Store.IsPlaying());
    EXPECT_FALSE(rig.Store.ConsumeAddFixed());
    EXPECT_EQ(rig.Store.ConsumeStep(), 0);
    EXPECT_FALSE(rig.Service.Update(Input(5.0, roster)).IsPlaying);
}

// --- Playing from the load of a match: auto-play and the sequence of the bench ---

TEST(DirectorTests, ANewMatchPlaysFromTheLoadOnlyWithAutoPlayOrARequest)
{
    Rig rig{};

    // No match is no start, whatever the option says.
    EXPECT_FALSE(rig.Service.Observe(0, true));

    // The first key seen is a start. Without the option and without a request it does not play.
    EXPECT_FALSE(rig.Service.Observe(1, false));
    EXPECT_FALSE(rig.Store.IsPlaying());

    // The same key again is the same match.
    EXPECT_FALSE(rig.Service.Observe(1, true));

    // A new key with the option: it plays and asks the caller to make the Viewer active.
    EXPECT_TRUE(rig.Service.Observe(2, true));
    EXPECT_TRUE(rig.Store.IsPlaying());
    EXPECT_FALSE(rig.Service.Observe(2, true));

    // The first key seen with the option is a start too (the match was there when the DLL came).
    Rig first{};
    EXPECT_TRUE(first.Service.Observe(7, true));
}

TEST(DirectorTests, ThePlayFromTheLoadStartsInTheFirstFrameEvenWithoutATick)
{
    Rig rig{};
    rig.Store.SetFile(FileOf({ FixedShot("first", Seconds(5.0f), Vec3{ 1.0f, 0.0f, 0.0f }), FixedShot("second", Seconds(5.0f), Vec3{ 2.0f, 0.0f, 0.0f }) }));

    // The match loads: the first frame has no Tick yet, and the camera is already the director's.
    ASSERT_TRUE(rig.Service.Observe(1, true));
    const DirectorFrame frame{ rig.Service.Update(NoTick(0.0)) };
    EXPECT_TRUE(frame.IsPlaying);
    EXPECT_TRUE(frame.HasShot);
    EXPECT_FLOAT_EQ(frame.Eye.X, 1.0f);
    EXPECT_EQ(rig.Store.GetStatus().Index, 0u);

    // Rounds and the roster come with the Tick afterwards: the shot goes on and it is not restarted.
    const std::vector<RosterEntry> roster{ Human(1) };
    EXPECT_FLOAT_EQ(rig.Service.Update(Input(2.0, roster)).Eye.X, 1.0f);
    EXPECT_NEAR(rig.Store.GetStatus().ElapsedSeconds, 2.0f, 1e-3f);
    EXPECT_FLOAT_EQ(rig.Service.Update(Input(5.1, roster)).Eye.X, 2.0f);
}

TEST(DirectorTests, ApovShotThatComesFirstWaitsForTheTickAndThenStartsAtOnce)
{
    Rig rig{};
    rig.Store.SetFile(FileOf({ PovShot("pov", Seconds(5.0f)), FixedShot("fixed", Seconds(5.0f), Vec3{ 2.0f, 0.0f, 0.0f }) }));

    ASSERT_TRUE(rig.Service.Observe(1, true));

    // Without a Tick the roster is unknown: the first shot of the playlist is not skipped, the camera waits for it.
    EXPECT_FALSE(rig.Service.Update(NoTick(0.0)).HasShot);
    EXPECT_FALSE(rig.Service.Update(NoTick(0.1)).HasShot);
    EXPECT_TRUE(rig.Store.GetStatus().IsHolding);

    // The first frame with the roster starts it, with no wait of a second.
    const std::vector<RosterEntry> bots{ Human(1), Bot(10, 0) };
    const DirectorFrame frame{ rig.Service.Update(Input(0.2, bots)) };
    EXPECT_TRUE(frame.HasShot);
    EXPECT_EQ(frame.Kind, ShotKind::Pov);
    EXPECT_EQ(frame.PovPlayer, 10u);
}

TEST(DirectorTests, TheLoadWaitsForShotsAndAMatchStartRestartsAPlayingDirector)
{
    Rig rig{};
    const std::vector<RosterEntry> roster{ Human(1) };

    // Nothing to play yet (the file of the map is not loaded): a start for a new match waits instead of giving up.
    ASSERT_TRUE(rig.Service.Observe(1, true));
    EXPECT_TRUE(rig.Service.Update(NoTick(0.0)).IsPlaying);
    EXPECT_FALSE(rig.Service.Update(NoTick(0.1)).HasShot);
    EXPECT_TRUE(rig.Store.IsPlaying());

    // The file arrives (another map was loaded): it starts from its first shot.
    rig.Store.SetFile(FileOf({ FixedShot("a", Seconds(20.0f), Vec3{ 1.0f, 0.0f, 0.0f }), FixedShot("b", Seconds(20.0f), Vec3{ 2.0f, 0.0f, 0.0f }) }));
    EXPECT_FLOAT_EQ(rig.Service.Update(Input(0.2, roster)).Eye.X, 1.0f);

    // Playing in the second shot, a new match starts from the first.
    rig.Store.RequestStep(1);
    rig.Service.Update(Input(1.0, roster));
    EXPECT_EQ(rig.Store.GetStatus().Index, 1u);

    ASSERT_TRUE(rig.Service.Observe(2, true));
    EXPECT_FLOAT_EQ(rig.Service.Update(NoTick(2.0)).Eye.X, 1.0f);
    EXPECT_EQ(rig.Store.GetStatus().Index, 0u);
}

TEST(DirectorTests, TheSequenceOfTheBenchPlaysInPlaceOfTheActiveOneWithoutChangingTheFile)
{
    Rig rig{};
    const std::vector<RosterEntry> roster{ Human(1) };

    DirectorFile file{ FileOf({ FixedShot("a", Seconds(5.0f), Vec3{ 1.0f, 0.0f, 0.0f }), FixedShot("b", Seconds(5.0f), Vec3{ 2.0f, 0.0f, 0.0f }) }) };
    file.Sequences.push_back(SequenceOf("Main", { 1 }));
    file.Sequences.push_back(SequenceOf("Bench", { 2, 1 }));
    file.ActiveSequence = "Main";
    rig.Store.SetFile(file);

    // The bench asks with the next match, and the director takes it at the first start it sees, option off or on.
    rig.Store.SetLoadRequest("Bench", 0);
    ASSERT_TRUE(rig.Service.Observe(1, false));
    EXPECT_FALSE(rig.Store.TakeLoadRequest(2).has_value());

    EXPECT_FLOAT_EQ(rig.Service.Update(NoTick(0.0)).Eye.X, 2.0f);
    EXPECT_EQ(rig.Store.GetStatus().SequenceName, "Bench");
    EXPECT_EQ(rig.Store.GetStatus().Count, 2u);
    EXPECT_FLOAT_EQ(rig.Service.Update(Input(5.1, roster)).Eye.X, 1.0f);

    // The file of the user is the same, and it is not saved because of this.
    EXPECT_EQ(rig.Store.CopyFile().ActiveSequence, "Main");
    EXPECT_EQ(rig.Store.GetRevision(), 0u);
    EXPECT_EQ(rig.Sink.CountOf(LogLevel::Warning), 0u);

    // Stopping ends the request: the next play uses the active sequence.
    Play(rig.Store);
    rig.Service.Update(Input(6.0, roster));
    Play(rig.Store);
    rig.Service.Update(Input(7.0, roster));
    EXPECT_EQ(rig.Store.GetStatus().SequenceName, "Main");
}

TEST(DirectorTests, ASequenceOfTheBenchThatDoesNotExistIsAWarningAndTheActiveOnePlays)
{
    Rig rig{};
    const std::vector<RosterEntry> roster{ Human(1) };

    DirectorFile file{ FileOf({ FixedShot("a", Seconds(5.0f), Vec3{ 1.0f, 0.0f, 0.0f }), FixedShot("b", Seconds(5.0f), Vec3{ 2.0f, 0.0f, 0.0f }) }) };
    file.Sequences.push_back(SequenceOf("Main", { 2 }));
    file.ActiveSequence = "Main";
    rig.Store.SetFile(file);

    rig.Store.SetLoadRequest("Nope", 0);
    ASSERT_TRUE(rig.Service.Observe(1, false));

    EXPECT_FLOAT_EQ(rig.Service.Update(NoTick(0.0)).Eye.X, 2.0f);
    rig.Service.Update(Input(1.0, roster));
    rig.Service.Update(Input(2.0, roster));

    // One WARNING, said once.
    ASSERT_EQ(rig.Sink.CountOf(LogLevel::Warning), 1u);
    const auto warning{ std::ranges::find(rig.Sink.m_Messages, LogLevel::Warning, &Common::Log::Type::LogMessage::Level) };
    EXPECT_EQ(warning->Tag, "[DirectorService]");
    EXPECT_NE(warning->Message.find("Nope"), std::string::npos);

    // The one that plays is the active sequence.
    EXPECT_EQ(rig.Store.GetStatus().SequenceName, "Main");
}

TEST(DirectorTests, AStartThatIsNotNewerDoesNotTakeTheRequestOfTheBenchAndAClearedOneIsNeverTaken)
{
    Rig rig{};

    DirectorFile file{ FileOf({ FixedShot("a", Seconds(5.0f), Vec3{ 1.0f, 0.0f, 0.0f }) }) };
    file.Sequences.push_back(SequenceOf("Bench", { 1 }));
    rig.Store.SetFile(file);

    // The first key seen (5) is a start, but the bench asked after 5: it is not for that match, so nothing plays.
    rig.Store.SetLoadRequest("Bench", 5);
    EXPECT_FALSE(rig.Service.Observe(5, false));
    EXPECT_FALSE(rig.Store.IsPlaying());

    // The match that follows takes it.
    EXPECT_TRUE(rig.Service.Observe(6, false));
    EXPECT_TRUE(rig.Store.IsPlaying());

    // A match that failed to start (the bench cleared it) leaves nothing for the next one.
    rig.Store.SetPlaying(false);
    rig.Store.ConsumePlayFromStart();
    rig.Store.SetLoadRequest("Bench", 6);
    rig.Store.ClearLoadRequest();
    EXPECT_FALSE(rig.Service.Observe(7, false));
    EXPECT_FALSE(rig.Store.IsPlaying());
}

TEST(DirectorTests, ANewMatchThatDoesNotAskForTheSequenceOfTheBenchForgetsItAndTheWarningIsSaidOncePerMatch)
{
    Rig rig{};
    const std::vector<RosterEntry> roster{ Human(1) };

    DirectorFile file{ FileOf({ FixedShot("a", Seconds(50.0f), Vec3{ 1.0f, 0.0f, 0.0f }), FixedShot("b", Seconds(50.0f), Vec3{ 2.0f, 0.0f, 0.0f }) }) };
    file.Sequences.push_back(SequenceOf("Main", { 1 }));
    file.Sequences.push_back(SequenceOf("Bench", { 2 }));
    file.ActiveSequence = "Main";
    rig.Store.SetFile(file);

    // Match 1 asks for a sequence that does not exist: one WARNING.
    rig.Store.SetMatchId(1);
    rig.Store.SetLoadRequest("Nope", 0);
    ASSERT_TRUE(rig.Service.Observe(1, false));
    rig.Service.Update(NoTick(0.0));
    rig.Service.Update(Input(1.0, roster));
    ASSERT_EQ(rig.Sink.CountOf(LogLevel::Warning), 1u);

    // Match 2 asks for it again: said again, once for this match.
    rig.Store.SetMatchId(2);
    rig.Store.SetLoadRequest("Nope", 1);
    ASSERT_TRUE(rig.Service.Observe(2, false));
    rig.Service.Update(Input(2.0, roster));
    rig.Service.Update(Input(3.0, roster));
    EXPECT_EQ(rig.Sink.CountOf(LogLevel::Warning), 2u);

    // Match 3 asks for the Bench one and plays it.
    rig.Store.SetMatchId(3);
    rig.Store.SetLoadRequest("Bench", 2);
    ASSERT_TRUE(rig.Service.Observe(3, false));
    rig.Service.Update(Input(4.0, roster));
    EXPECT_EQ(rig.Store.GetStatus().SequenceName, "Bench");

    // Match 4 asks for nothing and the director does not stop: the sequence of the bench does not stay, the active one takes its place.
    rig.Store.SetMatchId(4);
    EXPECT_FALSE(rig.Service.Observe(4, false));
    rig.Service.Update(Input(5.0, roster));
    EXPECT_EQ(rig.Store.GetStatus().SequenceName, "Main");
}

// --- The file of the map ---

TEST(DirectorTests, TheFileOfTheMapIsLoadedWhenTheMapChangesAndSavedAfterEachEdit)
{
    TempFolder folder{};
    const std::string directory{ folder.Path.string() };
    const std::filesystem::path path{ folder.Path / "Director" / "Map_M.1.txt" };

    Rig rig{};
    rig.Store.SetMapName("Map M.1");
    rig.Service.Persist(directory);

    EXPECT_EQ(rig.Store.GetFileInfo().MapKey, "Map_M.1");
    EXPECT_EQ(rig.Store.GetFileInfo().Message, "no file yet");
    EXPECT_EQ(std::filesystem::path{ rig.Store.GetFileInfo().Path }, path);

    // The ids are asked before the edit: the store holds its lock while it runs.
    Shot a{ FixedShot("a", Seconds(7.0f), Vec3{ 1.0f, 2.0f, 3.0f }, 0.25f, -0.5f) };
    a.Id = rig.Store.AllocateShotId();
    Shot b{ PovShot("b", Rounds(2.0f)) };
    b.Id = rig.Store.AllocateShotId();

    rig.Store.Edit([&a, &b](DirectorFile& file) {
        AddShot(file, a);
        AddShot(file, b);
        NewSequence(file, "Main");
        file.ActiveSequence = "Main";
        return true;
    });
    rig.Service.Persist(directory);
    EXPECT_TRUE(std::filesystem::exists(path));
    EXPECT_EQ(rig.Store.GetFileInfo().Message, "saved 2 shot(s), 1 sequence(s)");

    // Another map has its own file.
    rig.Store.SetMapName("Other");
    rig.Service.Persist(directory);
    EXPECT_TRUE(rig.Store.CopyFile().Shots.empty());

    // The first one comes back, with its sequence, and a new session reads the same.
    rig.Store.SetMapName("Map M.1");
    rig.Service.Persist(directory);
    const DirectorFile back{ rig.Store.CopyFile() };
    ASSERT_EQ(back.Shots.size(), 2u);
    EXPECT_EQ(back.Shots[0].Name, "a");
    EXPECT_EQ(back.Shots[1].End.Kind, ShotEndKind::Rounds);
    EXPECT_EQ(back.ActiveSequence, "Main");
    EXPECT_EQ(rig.Store.GetFileInfo().Message, "loaded 2 shot(s), 1 sequence(s)");

    // A new shot of the session never gets an id of the file or one that was given.
    EXPECT_EQ(rig.Store.AllocateShotId(), 3u);
}

TEST(DirectorTests, AnEditOfTheFrameTheMapChangesInIsSavedToTheMapItWasMadeOn)
{
    TempFolder folder{};
    const std::string directory{ folder.Path.string() };

    Rig rig{};
    rig.Store.SetMapName("A");
    rig.Service.Persist(directory);
    Shot a{ FixedShot("a", Seconds(7.0f), Vec3{ 1.0f, 2.0f, 3.0f }, 0.25f, -0.5f) };
    a.Id = rig.Store.AllocateShotId();
    rig.Store.Edit([&a](DirectorFile& file) {
        AddShot(file, a);
        return true;
    });

    // The recap of a film gives the name now.
    rig.Store.SetMapName("", "B");
    rig.Service.Persist(directory);
    EXPECT_EQ(rig.Store.GetFileInfo().MapKey, "B");
    EXPECT_TRUE(rig.Store.CopyFile().Shots.empty());
    EXPECT_FALSE(std::filesystem::exists(folder.Path / "Director" / "B.txt"));

    rig.Store.SetMapName("A");
    rig.Service.Persist(directory);
    EXPECT_EQ(rig.Store.CopyFile().Shots.size(), 1u);
}

TEST(DirectorTests, AFileOfTheFirstVersionWithOneShotIsMigratedAndTheMessageSaysSoOnLoadAndOnTheFirstSave)
{
    // One line, with and without a final line break, as the user's file has.
    for (const std::string_view text : { std::string_view{ "fixed|Corner|20|1 2 3|90 0" }, std::string_view{ "fixed|Corner|20|1 2 3|90 0\r\n" } })
    {
        const auto parsed{ ParseDirectorFile(text) };
        EXPECT_TRUE(parsed.IsMigrated);
        EXPECT_EQ(parsed.Skipped, 0u);
        ASSERT_EQ(parsed.File.Shots.size(), 1u);
        EXPECT_EQ(parsed.File.Shots[0].Id, 1u);
        EXPECT_TRUE(parsed.File.Shots[0].IsEnabled);
        EXPECT_FLOAT_EQ(parsed.File.Shots[0].End.Value, 20.0f);
    }

    TempFolder folder{};
    const std::string directory{ folder.Path.string() };
    const std::filesystem::path path{ folder.Path / "Director" / "Map_M.1.txt" };

    std::filesystem::create_directories(path.parent_path());
    {
        std::ofstream file{ path, std::ios::binary | std::ios::trunc };
        file << "fixed|Corner|20|1 2 3|90 0\r\n";
    }

    Rig rig{};
    rig.Store.SetMapName("Map M.1");
    rig.Service.Persist(directory);

    // The panel shows this message (the Director section draws DirectorFileInfo.Message).
    EXPECT_EQ(rig.Store.GetFileInfo().Message, "loaded 1 shot(s), 0 sequence(s), migrated from the first version (saved as the new one at the next edit)");

    // The first save replaces it, so it keeps saying that the file was migrated.
    rig.Store.Edit([](DirectorFile& file) {
        file.Shots[0].IsEnabled = false;
        return true;
    });
    rig.Service.Persist(directory);
    EXPECT_NE(rig.Store.GetFileInfo().Message.find("saved 1 shot(s), 0 sequence(s), migrated"), std::string::npos);

    // The next one is a normal save.
    rig.Store.Edit([](DirectorFile& file) {
        file.Shots[0].IsEnabled = true;
        return true;
    });
    rig.Service.Persist(directory);
    EXPECT_EQ(rig.Store.GetFileInfo().Message, "saved 1 shot(s), 0 sequence(s)");
}

TEST(DirectorTests, AFileOfTheFirstVersionIsMigratedOnLoadAndWrittenAsTheSecondAtTheNextEditKeepingTheOldText)
{
    TempFolder folder{};
    const std::string directory{ folder.Path.string() };
    const std::filesystem::path path{ folder.Path / "Director" / "Map_M.1.txt" };
    const std::string firstVersion{ "# shots\r\nfixed|Corner|12|1 2 3|90 0\r\nnot a shot\r\npov|Bot|8\r\n" };

    std::filesystem::create_directories(path.parent_path());
    {
        std::ofstream file{ path, std::ios::binary | std::ios::trunc };
        file << firstVersion;
    }

    Rig rig{};
    rig.Store.SetMapName("Map M.1");
    rig.Service.Persist(directory);

    const DirectorFile loaded{ rig.Store.CopyFile() };
    ASSERT_EQ(loaded.Shots.size(), 2u);
    EXPECT_EQ(loaded.Shots[0].Id, 1u);
    EXPECT_EQ(loaded.Shots[1].Id, 2u);
    EXPECT_EQ(loaded.Shots[0].End.Kind, ShotEndKind::Seconds);
    EXPECT_FLOAT_EQ(loaded.Shots[0].End.Value, 12.0f);
    EXPECT_NE(rig.Store.GetFileInfo().Message.find("1 invalid line(s) skipped"), std::string::npos);
    EXPECT_NE(rig.Store.GetFileInfo().Message.find("migrated"), std::string::npos);

    // Loading does not save, so the file stays as it was until an edit.
    rig.Service.Persist(directory);
    EXPECT_EQ(ReadAll(path), firstVersion);

    rig.Store.Edit([](DirectorFile& file) {
        file.Shots[0].IsEnabled = false;
        return true;
    });
    rig.Service.Persist(directory);

    const std::string saved{ ReadAll(path) };
    EXPECT_TRUE(saved.starts_with("version 2\n"));
    EXPECT_EQ(ParseDirectorFile(saved).File.Shots.size(), 2u);
    EXPECT_FALSE(ParseDirectorFile(saved).File.Shots[0].IsEnabled);

    std::filesystem::path backup{ path };
    backup += ".v1.bak";
    EXPECT_EQ(ReadAll(backup), firstVersion);

    // The next edits do not touch the backup.
    rig.Store.Edit([](DirectorFile& file) {
        file.Shots[1].IsEnabled = false;
        return true;
    });
    rig.Service.Persist(directory);
    EXPECT_EQ(ReadAll(backup), firstVersion);
}

TEST(DirectorTests, WithoutTheArtemisFolderTheFileLivesInMemoryAndSaysSo)
{
    Rig rig{};

    rig.Service.Persist("");
    rig.Store.Edit([](DirectorFile& file) {
        Shot shot{ PovShot("a") };
        shot.Id = 1;
        AddShot(file, shot);
        return true;
    });
    rig.Service.Persist("");

    EXPECT_EQ(rig.Store.CopyFile().Shots.size(), 1u);
    EXPECT_TRUE(rig.Store.GetFileInfo().Path.empty());
    EXPECT_NE(rig.Store.GetFileInfo().Message.find("not saved"), std::string::npos);
}

// --- Follow shots (VW.14c) ---

namespace
{
    auto FollowShot(float distance = 3.5f, float height = 0.8f, float side = 0.0f, float lag = 0.3f, ShotEnd end = Seconds(20.0f)) -> Shot
    {
        Shot shot{};
        shot.Kind = ShotKind::Follow;
        shot.Name = "follow";
        shot.End = end;

        // The chase of the first version as a sphere (DA0419): behind (azimuth 180), the elevation and the distance of that height and distance. A negative
        // distance stays negative, so a test can ask for an invalid shot.
        shot.FollowFrameKind = FollowFrame::Aim;
        shot.FollowAzimuth = 180.0f;
        shot.FollowElevation = std::atan2(height, std::abs(distance)) * 180.0f / std::numbers::pi_v<float>;
        shot.FollowDistance = distance < 0.0f ? distance : std::hypot(distance, height);
        shot.FollowSide = side;
        shot.FollowLookAhead = 2.0f;
        shot.FollowSpin = 0.0f;
        shot.FollowLagSeconds = lag;
        shot.FollowFrameLagSeconds = lag;
        return shot;
    }

    // The pose a follow shot wants with the forward of its frame as the service takes it (the last one when the frame has none this frame).
    auto PoseOf(const Shot& shot, const FollowSubject& subject, const Vec3& lastForward, double elapsedSeconds = 0.0) -> FollowAim
    {
        return FollowPose(shot, subject, FollowForwardOf(shot.FollowFrameKind, subject).value_or(lastForward), elapsedSeconds);
    }

    auto Subject(std::uint32_t handle, Vec3 eye, Vec3 aim) -> FollowSubject
    {
        return FollowSubject{ .Key = LiveSubject(handle), .Eye = eye, .Aim = aim };
    }

    auto Subjects(std::vector<FollowSubject> subjects) -> FollowSubjectList
    {
        return FollowSubjectList(subjects.begin(), subjects.end());
    }

    auto FollowInput(double seconds, const std::vector<RosterEntry>& roster, const FollowSubjectList& subjects) -> DirectorInput
    {
        return DirectorInput{ .Now = At(seconds), .HasRoster = true, .Roster = roster, .Round = 0, .Subjects = subjects };
    }

    auto HorizontalDistance(const Vec3& a, const Vec3& b) -> float
    {
        return std::hypot(a.X - b.X, a.Y - b.Y);
    }
}

TEST(DirectorTests, TheFollowPoseIsBehindTheAimAtTheDistanceAndTheHeight)
{
    const Shot shot{ FollowShot(3.5f, 0.8f, 0.0f) };
    const Vec3 eye{ 10.0f, 20.0f, 30.0f };

    // The agent aims along +Y and a little down.
    const Vec3 aim{ VecMath::Normalize(Vec3{ 0.0f, 1.0f, -0.3f }) };
    const FollowAim pose{ PoseOf(shot, Subject(7, eye, aim), Vec3{ 1.0f, 0.0f, 0.0f }) };

    EXPECT_NEAR(HorizontalDistance(pose.Eye, eye), 3.5f, 1e-4f);
    EXPECT_NEAR(pose.Eye.Z - eye.Z, 0.8f, 1e-4f);
    EXPECT_NEAR(pose.Eye.X, 10.0f, 1e-4f);
    EXPECT_NEAR(pose.Eye.Y, 20.0f - 3.5f, 1e-4f);

    // The camera looks the way the agent does: the same heading, and the point looked at is 2 wu ahead of its eye along the aim.
    const auto angles{ YawPitchOf(VecMath::Subtract(pose.Look, pose.Eye)) };
    EXPECT_NEAR(angles.Yaw, YawPitchOf(aim).Yaw, 1e-4f);
    ExpectNear(pose.Look, VecMath::Add(eye, VecMath::Scale(aim, 2.0f)));
}

TEST(DirectorTests, ASidePositiveIsToTheRightOfTheAim)
{
    // Aiming along +X with Z up, the right of the screen is -Y (Y is the left of the game).
    const Vec3 eye{ 0.0f, 0.0f, 0.0f };
    const FollowAim over{ PoseOf(FollowShot(3.5f, 0.0f, 0.7f), Subject(1, eye, Vec3{ 1.0f, 0.0f, 0.0f }), Vec3{ 1.0f, 0.0f, 0.0f }) };
    EXPECT_NEAR(over.Eye.Y, -0.7f, 1e-4f);
    EXPECT_NEAR(over.Eye.X, -3.5f, 1e-4f);
    EXPECT_NEAR(over.Look.Y, -0.7f, 1e-4f);

    const FollowAim left{ PoseOf(FollowShot(3.5f, 0.0f, -0.7f), Subject(1, eye, Vec3{ 1.0f, 0.0f, 0.0f }), Vec3{ 1.0f, 0.0f, 0.0f }) };
    EXPECT_NEAR(left.Eye.Y, 0.7f, 1e-4f);

    // Aiming along +Y the right is +X.
    const FollowAim north{ PoseOf(FollowShot(3.5f, 0.0f, 0.7f), Subject(1, eye, Vec3{ 0.0f, 1.0f, 0.0f }), Vec3{ 1.0f, 0.0f, 0.0f }) };
    EXPECT_NEAR(north.Eye.X, 0.7f, 1e-4f);
}

TEST(DirectorTests, AVerticalAimKeepsTheLastHeading)
{
    EXPECT_FALSE(FollowHorizontalOf(Vec3{ 0.0f, 0.0f, 1.0f }).has_value());
    EXPECT_FALSE(FollowHorizontalOf(Vec3{ 0.0f, 0.0f, 0.0f }).has_value());
    ASSERT_TRUE(FollowHorizontalOf(Vec3{ 3.0f, 4.0f, 9.0f }).has_value());
    ExpectNear(*FollowHorizontalOf(Vec3{ 3.0f, 4.0f, 9.0f }), Vec3{ 0.6f, 0.8f, 0.0f });

    const Vec3 eye{ 5.0f, 5.0f, 5.0f };
    const FollowAim pose{ PoseOf(FollowShot(4.0f, 1.0f, 0.0f), Subject(1, eye, Vec3{ 0.0f, 0.0f, 1.0f }), Vec3{ 0.0f, 1.0f, 0.0f }) };

    // Behind the last heading (+Y), looking straight up from the eye.
    EXPECT_NEAR(pose.Eye.X, 5.0f, 1e-4f);
    EXPECT_NEAR(pose.Eye.Y, 1.0f, 1e-4f);
    EXPECT_NEAR(pose.Eye.Z, 6.0f, 1e-4f);
    ExpectNear(pose.Look, Vec3{ 5.0f, 5.0f, 7.0f });
}

TEST(DirectorTests, TheSpringCoversHalfTheWayInOneLag)
{
    const FollowAim previous{ .Eye = Vec3{ 0.0f, 0.0f, 0.0f }, .Look = Vec3{ 1.0f, 0.0f, 0.0f } };
    const FollowAim desired{ .Eye = Vec3{ 4.0f, 0.0f, 0.0f }, .Look = Vec3{ 5.0f, 2.0f, 0.0f } };

    // dt equal to the lag: half of the way, for the eye and the look point apart.
    const FollowAim half{ SmoothFollow(previous, desired, 0.05, 0.05f) };
    ExpectNear(half.Eye, Vec3{ 2.0f, 0.0f, 0.0f });
    ExpectNear(half.Look, Vec3{ 3.0f, 1.0f, 0.0f });

    // Two lags: three quarters.
    ExpectNear(SmoothFollow(previous, desired, 0.1, 0.05f).Eye, Vec3{ 3.0f, 0.0f, 0.0f });

    // No lag, no previous pose: the wanted pose as it is.
    ExpectNear(SmoothFollow(previous, desired, 0.05, 0.0f).Eye, desired.Eye);
    ExpectNear(SmoothFollow(std::nullopt, desired, 0.05, 0.3f).Look, desired.Look);

    // A jump of the look point over the snap distance: the camera jumps too.
    const FollowAim far{ .Eye = Vec3{ 100.0f, 0.0f, 0.0f }, .Look = Vec3{ 101.0f, 0.0f, 0.0f } };
    ExpectNear(SmoothFollow(previous, far, 0.05, 0.3f).Eye, far.Eye);

    // A step longer than 0.1 s counts as 0.1 s: with a lag of 0.1 s that is one half, however long the stall was.
    ExpectNear(SmoothFollow(previous, desired, 10.0, 0.1f).Eye, Vec3{ 2.0f, 0.0f, 0.0f });

    // A time that is not a number or negative does not move the camera.
    ExpectNear(SmoothFollow(previous, desired, -1.0, 0.1f).Eye, previous.Eye);
    ExpectNear(SmoothFollow(previous, desired, std::numeric_limits<double>::quiet_NaN(), 0.1f).Eye, previous.Eye);
}

TEST(DirectorTests, AWallPullsTheEyeInFrontOfItAndNeverBehindIt)
{
    const Vec3 pivot{ 0.0f, 0.0f, 0.0f };
    const Vec3 eye{ -4.0f, 0.0f, 0.0f };

    // No hit: as it is.
    ExpectNear(ClampToWall(pivot, eye, std::nullopt), eye);

    // A hit at 2.5 wu: 0.3 wu before the wall, on the same line.
    ExpectNear(ClampToWall(pivot, eye, 2.5f), Vec3{ -2.2f, 0.0f, 0.0f });

    // A wall closer than the margin to the head: the eye stays at the head, on the right side of the wall, and no minimum distance throws it behind.
    ExpectNear(ClampToWall(pivot, eye, 0.2f), pivot);
    ExpectNear(ClampToWall(pivot, eye, 0.5f), Vec3{ -0.2f, 0.0f, 0.0f });
    EXPECT_LE(VecMath::Distance(pivot, ClampToWall(pivot, eye, 0.7f)), 0.7f);
    EXPECT_LE(VecMath::Distance(pivot, ClampToWall(pivot, eye, 0.1f)), 0.1f);

    // A wall farther than the eye does not move it, and the eye is never pushed farther than it was.
    ExpectNear(ClampToWall(pivot, eye, 9.0f), eye);
    ExpectNear(ClampToWall(pivot, Vec3{ -0.5f, 0.0f, 0.0f }, 2.0f), Vec3{ -0.5f, 0.0f, 0.0f });
}

TEST(DirectorTests, AGhostIsNeverTheAgentOfTheMatchWithItsHandle)
{
    const SubjectKey live{ LiveSubject(10) };
    const SubjectKey ghost{ .Source = SubjectSource::Ghost, .Player = 10, .Pid = 7, .MatchId = 3, .TickStart = 600 };
    SubjectKey later{ ghost };
    later.TickStart = 1200;

    EXPECT_NE(live, ghost);
    EXPECT_NE(ghost, later);
    EXPECT_NE(live, SubjectKey{});
    EXPECT_EQ(LivePlayerOf(live), 10u);
    EXPECT_EQ(LivePlayerOf(ghost), k_NoHandle);
    EXPECT_EQ(LivePlayerOf(SubjectKey{}), k_NoHandle);

    // The answer to the ray of one is not of the other, though they have the same handle.
    const Vec3 along{ 1.0f, 0.0f, 0.0f };
    const WallResult result{ .Subject = ghost, .Direction = along, .Length = 5.0f, .Hit = 3.0f, .Stamp = At(10.0) };
    EXPECT_TRUE(PickWallResult(result, ghost, along, 4.0f, At(10.2)).has_value());
    EXPECT_FALSE(PickWallResult(result, live, along, 4.0f, At(10.2)).has_value());
    EXPECT_FALSE(PickWallResult(result, later, along, 4.0f, At(10.2)).has_value());
}

TEST(DirectorTests, TheAnswerOfTheAiThreadIsUsedOnlyForTheSameAgentAClosedDirectionAndFreshly)
{
    const Vec3 along{ 1.0f, 0.0f, 0.0f };
    WallResult result{ .Subject = LiveSubject(10), .Direction = along, .Length = 5.0f, .Hit = 3.0f, .Stamp = At(10.0) };

    // The same agent, the same direction, inside the length and fresh: used, with its hit.
    const std::optional<WallResult> picked{ PickWallResult(result, LiveSubject(10), along, 4.0f, At(10.2)) };
    ASSERT_TRUE(picked.has_value());
    EXPECT_EQ(picked->Hit, std::optional<float>{ 3.0f });

    // A free answer (no hit) is an answer too.
    result.Hit = std::nullopt;
    ASSERT_TRUE(PickWallResult(result, LiveSubject(10), along, 4.0f, At(10.2)).has_value());
    EXPECT_FALSE(PickWallResult(result, LiveSubject(10), along, 4.0f, At(10.2))->Hit.has_value());
    result.Hit = 3.0f;

    // Another agent, nothing, an old answer, a direction that turned too much (cosine 0.8) and a camera farther than the ray went: ignored.
    EXPECT_FALSE(PickWallResult(result, LiveSubject(11), along, 4.0f, At(10.2)).has_value());
    EXPECT_FALSE(PickWallResult(std::nullopt, LiveSubject(10), along, 4.0f, At(10.2)).has_value());
    EXPECT_FALSE(PickWallResult(result, LiveSubject(10), along, 4.0f, At(10.6)).has_value());
    EXPECT_FALSE(PickWallResult(result, LiveSubject(10), Vec3{ 0.8f, 0.6f, 0.0f }, 4.0f, At(10.2)).has_value());
    EXPECT_TRUE(PickWallResult(result, LiveSubject(10), Vec3{ 0.95f, 0.312f, 0.0f }, 4.0f, At(10.2)).has_value());
    EXPECT_FALSE(PickWallResult(result, LiveSubject(10), along, 5.5f, At(10.2)).has_value());
}

TEST(DirectorTests, TheFollowShotGoesAroundTheFileAndInvalidLinesAreCounted)
{
    Shot shot{ FollowShot(5.0f, 1.25f, 0.7f, 0.5f, Rounds(2.0f)) };
    shot.FollowFrameKind = FollowFrame::Motion;
    shot.FollowAzimuth = -45.0f;
    shot.FollowElevation = 20.0f;
    shot.FollowDistance = 5.0f;
    shot.FollowLookAhead = 0.0f;
    shot.FollowSpin = 12.5f;
    shot.FollowFrameLagSeconds = 0.2f;
    shot.FollowSubjectRole = FollowRole::EnemyFlag;
    shot.FollowSecond = FollowRole::OwnStand;

    Shot chase{};
    chase.Kind = ShotKind::Follow;
    chase.Name = "follow";

    const DirectorFile file{ FileOf({ shot, chase }) };
    const std::string text{ FormatDirectorFile(file) };

    EXPECT_NE(text.find("shot|1|follow|follow|on|r 2|motion -45.000 20.000 5.000 0.700 0.000 12.500 0.500 0.200|enemy_flag|own_stand\n"), std::string::npos);
    EXPECT_NE(text.find("shot|2|follow|follow|on|s 20|motion 180.000 13.000 3.600 0.000 2.000 0.000 0.300 0.300|agent|none\n"), std::string::npos);

    const auto parsed{ ParseDirectorFile(text) };
    EXPECT_EQ(parsed.Skipped, 0u);
    ASSERT_EQ(parsed.File.Shots.size(), 2u);
    const Shot& back{ parsed.File.Shots[0] };
    EXPECT_EQ(back.Kind, ShotKind::Follow);
    EXPECT_EQ(back.FollowFrameKind, FollowFrame::Motion);
    EXPECT_FLOAT_EQ(back.FollowAzimuth, -45.0f);
    EXPECT_FLOAT_EQ(back.FollowElevation, 20.0f);
    EXPECT_FLOAT_EQ(back.FollowDistance, 5.0f);
    EXPECT_FLOAT_EQ(back.FollowSide, 0.7f);
    EXPECT_FLOAT_EQ(back.FollowLookAhead, 0.0f);
    EXPECT_FLOAT_EQ(back.FollowSpin, 12.5f);
    EXPECT_FLOAT_EQ(back.FollowLagSeconds, 0.5f);
    EXPECT_FLOAT_EQ(back.FollowFrameLagSeconds, 0.2f);
    EXPECT_FLOAT_EQ(parsed.File.Shots[1].FollowFrameLagSeconds, 0.3f);
    EXPECT_EQ(back.FollowSubjectRole, FollowRole::EnemyFlag);
    EXPECT_EQ(back.FollowSecond, std::optional<FollowRole>{ FollowRole::OwnStand });
    EXPECT_EQ(back.End.Kind, ShotEndKind::Rounds);
    EXPECT_FALSE(parsed.File.Shots[1].FollowSecond.has_value());
    EXPECT_EQ(parsed.File.Shots[1].FollowSubjectRole, FollowRole::Agent);
    EXPECT_EQ(parsed.File.Shots[1].FollowFrameKind, FollowFrame::Motion);

    for (const std::string_view second : { "enemy_flag", "own_flag", "enemy_stand", "NONE" })
    {
        const auto each{ ParseDirectorFile(std::format("version 2\nshot|1|follow|a|on|s 5|WORLD 0 30 3 0 0 0 0.3|Agent|{}", second)) };
        EXPECT_EQ(each.Skipped, 0u) << second;
    }

    for (const std::string_view subject : { "own_flag", "ENEMY_FLAG", "own_stand", "enemy_stand" })
    {
        const auto each{ ParseDirectorFile(std::format("version 2\nshot|1|follow|a|on|s 5|aim 0 30 3 0 0 0 0.3|{}|enemy_flag", subject)) };
        ASSERT_EQ(each.File.Shots.size(), 1u) << subject;
        EXPECT_NE(each.File.Shots[0].FollowSubjectRole, FollowRole::Agent) << subject;
    }

    const auto invalid{ ParseDirectorFile(
        "version 2\n"
        "shot|1|follow|negative distance|on|s 5|aim 180 10 -1 0 2 0 0.3|agent|none\n"
        "shot|2|follow|negative lag|on|s 5|aim 180 10 3 0 2 0 -0.1|agent|none\n"
        "shot|3|follow|unknown second|on|s 5|aim 180 10 3 0 2 0 0.3|agent|moon\n"
        "shot|4|follow|not finite|on|s 5|aim 180 inf 3 0 2 0 0.3|agent|none\n"
        "shot|5|follow|six numbers|on|s 5|aim 180 10 3 0 2 0|agent|none\n"
        "shot|6|follow|unknown frame|on|s 5|sky 180 10 3 0 2 0 0.3|agent|none\n"
        "shot|7|follow|unknown subject|on|s 5|aim 180 10 3 0 2 0 0.3|moon|none\n"
        "shot|8|follow|negative look ahead|on|s 5|aim 180 10 3 0 -2 0 0.3|agent|none\n"
        "shot|9|follow|no frame|on|s 5|180 10 3 0 2 0 0.3 0|agent|none\n"
        "shot|10|follow|no second|on|s 5|aim 180 10 3 0 2 0 0.3|agent\n"
        "shot|12|follow|negative frame lag|on|s 5|aim 180 10 3 0 2 0 0.3 -0.1|agent|none\n"
        "shot|13|follow|nine numbers|on|s 5|aim 180 10 3 0 2 0 0.3 0.3 0.3|agent|none\n"
        "shot|11|follow|ok|on|s 5|aim 0 -120 0 -0.5 0 -90 0|agent|none") };

    EXPECT_EQ(invalid.Skipped, 12u);
    ASSERT_EQ(invalid.File.Shots.size(), 1u);
    EXPECT_EQ(invalid.File.Shots[0].Id, 11u);

    // A line without the lag of the frame (B1, B2a) has the default one, and one with it keeps it, also 0.
    const auto lags{ ParseDirectorFile(
        "version 2\n"
        "shot|1|follow|seven|on|s 5|motion 180 10 3 0 2 0 0.3|agent|none\n"
        "shot|2|follow|eight|on|s 5|motion 180 10 3 0 2 0 0.3 1.5|agent|none\n"
        "shot|3|follow|zero|on|s 5|motion 180 10 3 0 2 0 0.3 0|agent|none") };
    ASSERT_EQ(lags.File.Shots.size(), 3u);
    EXPECT_FLOAT_EQ(lags.File.Shots[0].FollowFrameLagSeconds, 0.3f);
    EXPECT_FLOAT_EQ(lags.File.Shots[1].FollowFrameLagSeconds, 1.5f);
    EXPECT_FLOAT_EQ(lags.File.Shots[2].FollowFrameLagSeconds, 0.0f);

    EXPECT_TRUE(IsShotValid(FollowShot()));
    EXPECT_FALSE(IsShotValid(FollowShot(-0.1f)));
    EXPECT_FALSE(IsShotValid(FollowShot(3.5f, 0.8f, 0.0f, -1.0f)));
}

TEST(DirectorTests, ALineOfTheFirstFollowFormatIsMigratedToTheSphereAndWrittenInTheNewOne)
{
    const auto parsed{ ParseDirectorFile(
        "version 2\n"
        "shot|1|follow|old|on|s 5|3.5 0.8 0.7 0.4|enemy_flag\n"
        "shot|2|follow|old invalid|on|s 5|-1 0.8 0 0.3|none\n"
        "shot|3|follow|old unknown|on|s 5|3.5 0.8 0 0.3|moon\n"
        "shot|4|follow|old low|on|s 5|4 -1 0 0|none") };

    EXPECT_EQ(parsed.Skipped, 2u);
    ASSERT_EQ(parsed.File.Shots.size(), 2u);

    const Shot& old{ parsed.File.Shots[0] };
    EXPECT_EQ(old.FollowFrameKind, FollowFrame::Aim);
    EXPECT_FLOAT_EQ(old.FollowAzimuth, 180.0f);
    EXPECT_NEAR(old.FollowElevation, std::atan2(0.8f, 3.5f) * 180.0f / std::numbers::pi_v<float>, 1e-4f);
    EXPECT_NEAR(old.FollowDistance, std::hypot(3.5f, 0.8f), 1e-5f);
    EXPECT_FLOAT_EQ(old.FollowSide, 0.7f);
    EXPECT_FLOAT_EQ(old.FollowLookAhead, 2.0f);
    EXPECT_FLOAT_EQ(old.FollowSpin, 0.0f);
    EXPECT_FLOAT_EQ(old.FollowLagSeconds, 0.4f);
    EXPECT_FLOAT_EQ(old.FollowFrameLagSeconds, 0.3f);
    EXPECT_EQ(old.FollowSecond, std::optional<FollowRole>{ FollowRole::EnemyFlag });
    EXPECT_EQ(old.FollowSubjectRole, FollowRole::Agent);
    EXPECT_LT(parsed.File.Shots[1].FollowElevation, 0.0f);

    // The pose of the migrated shot is the one the old line gave: 3.5 behind and 0.8 above.
    const FollowAim pose{ PoseOf(old, Subject(1, Vec3{ 0.0f, 0.0f, 0.0f }, Vec3{ 1.0f, 0.0f, 0.0f }), Vec3{ 1.0f, 0.0f, 0.0f }) };
    EXPECT_NEAR(pose.Eye.X, -3.5f, 1e-3f);
    EXPECT_NEAR(pose.Eye.Z, 0.8f, 1e-3f);
    EXPECT_NEAR(pose.Eye.Y, -0.7f, 1e-3f);

    // The next save is the new format, and what it writes reads back the same.
    const std::string text{ FormatDirectorFile(parsed.File) };
    EXPECT_NE(text.find("|aim 180.000 12.875 3.590 0.700 2.000 0.000 0.400 0.300|agent|enemy_flag\n"), std::string::npos);
    EXPECT_EQ(text.find("0.800"), std::string::npos);

    const auto again{ ParseDirectorFile(text) };
    EXPECT_EQ(again.Skipped, 0u);
    ASSERT_EQ(again.File.Shots.size(), 2u);
    EXPECT_NEAR(again.File.Shots[0].FollowElevation, old.FollowElevation, 1e-3f);
    EXPECT_NEAR(again.File.Shots[0].FollowDistance, old.FollowDistance, 1e-3f);
}

TEST(DirectorTests, TheFollowPresetsAreValidDistinctAndTheFirstIsTheDefaultShot)
{
    std::set<std::string_view> names{};

    for (const FollowPreset& preset : k_FollowPresets)
    {
        EXPECT_FALSE(preset.Name.empty());
        EXPECT_TRUE(names.insert(preset.Name).second) << preset.Name;

        Shot shot{ FollowShot() };
        shot.FollowFrameLagSeconds = 1.0f;
        shot = ApplyFollowPreset(shot, preset);
        EXPECT_TRUE(IsShotValid(shot)) << preset.Name;
        EXPECT_EQ(shot.FollowFrameKind, preset.Frame);
        EXPECT_FLOAT_EQ(shot.FollowAzimuth, preset.Azimuth);
        EXPECT_FLOAT_EQ(shot.FollowElevation, preset.Elevation);
        EXPECT_FLOAT_EQ(shot.FollowDistance, preset.Distance);
        EXPECT_FLOAT_EQ(shot.FollowSide, preset.Side);
        EXPECT_FLOAT_EQ(shot.FollowLookAhead, preset.LookAhead);
        EXPECT_FLOAT_EQ(shot.FollowSpin, preset.Spin);
        EXPECT_FLOAT_EQ(shot.FollowLagSeconds, 0.3f);
        EXPECT_FLOAT_EQ(shot.FollowFrameLagSeconds, 0.3f);
        EXPECT_EQ(shot.FollowSubjectRole, preset.Subject);
        EXPECT_EQ(shot.FollowSecond, preset.Second);
        EXPECT_LE(std::abs(preset.Elevation), 89.5f);

        // The frame Aim made the camera sway: every preset is Motion, or World when it does not turn with anybody.
        EXPECT_NE(preset.Frame, FollowFrame::Aim) << preset.Name;
        EXPECT_EQ(shot.Name, "follow");

        // What is kept: the name, the end and the second.
        const DirectorFile file{ FileOf({ shot }) };
        const auto parsed{ ParseDirectorFile(FormatDirectorFile(file)) };
        EXPECT_EQ(parsed.Skipped, 0u) << preset.Name;
    }

    EXPECT_EQ(names.size(), k_FollowPresets.size());

    // The first preset is what a new shot is.
    Shot fresh{};
    fresh.Kind = ShotKind::Follow;
    const Shot chase{ ApplyFollowPreset(fresh, k_FollowPresets[0]) };
    EXPECT_EQ(k_FollowPresets[0].Name, "Chase");
    EXPECT_EQ(chase.FollowFrameKind, fresh.FollowFrameKind);
    EXPECT_EQ(fresh.FollowFrameKind, FollowFrame::Motion);
    EXPECT_FLOAT_EQ(chase.FollowAzimuth, fresh.FollowAzimuth);
    EXPECT_FLOAT_EQ(chase.FollowElevation, fresh.FollowElevation);
    EXPECT_FLOAT_EQ(chase.FollowDistance, fresh.FollowDistance);
    EXPECT_FLOAT_EQ(chase.FollowLookAhead, fresh.FollowLookAhead);
}

TEST(DirectorTests, TheFramesGiveTheForwardOfTheAimOfTheMotionOrTheWorld)
{
    FollowSubject subject{ Subject(1, Vec3{}, Vec3{ 3.0f, 4.0f, 9.0f }) };
    subject.Velocity = Vec3{ 0.0f, 0.3f, 0.0f };

    ASSERT_TRUE(FollowForwardOf(FollowFrame::Aim, subject).has_value());
    ExpectNear(*FollowForwardOf(FollowFrame::Aim, subject), Vec3{ 0.6f, 0.8f, 0.0f });

    // Motion: slower than 0.5 wu/s has no heading (the last one is used), faster gives the horizontal of the velocity.
    EXPECT_FALSE(FollowForwardOf(FollowFrame::Motion, subject).has_value());
    subject.Velocity = Vec3{ 0.0f, 2.0f, 5.0f };
    ASSERT_TRUE(FollowForwardOf(FollowFrame::Motion, subject).has_value());
    ExpectNear(*FollowForwardOf(FollowFrame::Motion, subject), Vec3{ 0.0f, 1.0f, 0.0f });
    subject.Velocity = Vec3{ std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f };
    EXPECT_FALSE(FollowForwardOf(FollowFrame::Motion, subject).has_value());

    // World: always +X, whatever the agent does.
    ASSERT_TRUE(FollowForwardOf(FollowFrame::World, subject).has_value());
    ExpectNear(*FollowForwardOf(FollowFrame::World, subject), Vec3{ 1.0f, 0.0f, 0.0f });

    // A vertical aim has none in the Aim frame.
    subject.Aim = Vec3{ 0.0f, 0.0f, 1.0f };
    EXPECT_FALSE(FollowForwardOf(FollowFrame::Aim, subject).has_value());
}

TEST(DirectorTests, TheSphericalPoseTurnsFromTheForwardToTheLeftAndRisesWithTheElevation)
{
    Shot shot{ FollowShot(4.0f, 0.0f, 0.0f) };
    shot.FollowElevation = 0.0f;
    shot.FollowDistance = 4.0f;

    const Vec3 forward{ 1.0f, 0.0f, 0.0f };
    const FollowSubject subject{ Subject(1, Vec3{ 1.0f, 2.0f, 3.0f }, forward) };

    const auto eyeAt = [&](float azimuth, float elevation)
    {
        shot.FollowAzimuth = azimuth;
        shot.FollowElevation = elevation;
        return FollowPose(shot, subject, forward, 0.0).Eye;
    };

    // 0 is in front of the subject, 90 to its left (+Y), 180 behind it and -90 to its right.
    ExpectNear(eyeAt(0.0f, 0.0f), Vec3{ 5.0f, 2.0f, 3.0f });
    ExpectNear(eyeAt(90.0f, 0.0f), Vec3{ 1.0f, 6.0f, 3.0f });
    ExpectNear(eyeAt(180.0f, 0.0f), Vec3{ -3.0f, 2.0f, 3.0f });
    ExpectNear(eyeAt(-90.0f, 0.0f), Vec3{ 1.0f, -2.0f, 3.0f });

    // The elevation goes up from the horizon at the same distance; 90 is held to 89.5, over the subject, and negative goes under it.
    const Vec3 up{ eyeAt(180.0f, 90.0f) };
    EXPECT_NEAR(up.X, 1.0f - 4.0f * std::cos(89.5f * std::numbers::pi_v<float> / 180.0f), 1e-4f);
    EXPECT_NEAR(up.Z, 3.0f + 4.0f * std::sin(89.5f * std::numbers::pi_v<float> / 180.0f), 1e-4f);
    EXPECT_NEAR(VecMath::Distance(up, Vec3{ 1.0f, 2.0f, 3.0f }), 4.0f, 1e-3f);
    EXPECT_NEAR(eyeAt(180.0f, 30.0f).Z, 3.0f + 2.0f, 1e-4f);
    EXPECT_LT(eyeAt(180.0f, -89.9f).Z, 3.0f - 3.99f);

    // The frame turns the whole thing: the same azimuth with the forward along +Y goes to -X for 90.
    shot.FollowAzimuth = 90.0f;
    shot.FollowElevation = 0.0f;
    ExpectNear(FollowPose(shot, subject, Vec3{ 0.0f, 1.0f, 0.0f }, 0.0).Eye, Vec3{ -3.0f, 2.0f, 3.0f });

    // Side is to the right of the camera: from the left (azimuth 90, looking along -Y) the right of the screen is -X.
    shot.FollowSide = 0.7f;
    ExpectNear(FollowPose(shot, subject, forward, 0.0).Eye, Vec3{ 0.3f, 6.0f, 3.0f });
    EXPECT_NEAR(FollowPose(shot, subject, forward, 0.0).Look.X, 1.0f + 2.0f - 0.7f, 1e-4f);
}

TEST(DirectorTests, TheSpinAddsDegreesPerSecondOfRealTimeToTheAzimuth)
{
    Shot shot{ FollowShot(4.0f, 0.0f, 0.0f) };
    shot.FollowAzimuth = 0.0f;
    shot.FollowElevation = 0.0f;
    shot.FollowDistance = 4.0f;
    shot.FollowSpin = 30.0f;

    const Vec3 forward{ 1.0f, 0.0f, 0.0f };
    const FollowSubject subject{ Subject(1, Vec3{}, forward) };

    ExpectNear(FollowPose(shot, subject, forward, 0.0).Eye, Vec3{ 4.0f, 0.0f, 0.0f });
    ExpectNear(FollowPose(shot, subject, forward, 3.0).Eye, Vec3{ 0.0f, 4.0f, 0.0f });
    ExpectNear(FollowPose(shot, subject, forward, 6.0).Eye, Vec3{ -4.0f, 0.0f, 0.0f });

    // A whole turn is the start again, and a time that is not a number counts as zero.
    ExpectNear(FollowPose(shot, subject, forward, 12.0).Eye, Vec3{ 4.0f, 0.0f, 0.0f });
    ExpectNear(FollowPose(shot, subject, forward, std::numeric_limits<double>::quiet_NaN()).Eye, Vec3{ 4.0f, 0.0f, 0.0f });
}

TEST(DirectorTests, ACameraOverItsSubjectTakesItsYawFromTheFrameAndTheOthersFromTheLookVector)
{
    Shot shot{ FollowShot() };
    shot.FollowElevation = 89.5f;
    shot.FollowAzimuth = 0.0f;
    shot.FollowDistance = 8.0f;
    shot.FollowLookAhead = 0.0f;

    const FollowSubject subject{ Subject(1, Vec3{ 5.0f, 5.0f, 5.0f }, Vec3{ 0.0f, 1.0f, 0.0f }) };

    // The frame Aim turns with the agent: aiming along +Y the top of the screen is +Y (yaw 90 degrees), along +X it is +X.
    const Vec3 north{ 0.0f, 1.0f, 0.0f };
    FollowAim pose{ FollowPose(shot, subject, north, 0.0) };
    ShotYawPitch angles{ FollowYawPitch(shot, pose, north) };
    EXPECT_NEAR(angles.Yaw, std::numbers::pi_v<float> / 2.0f, 1e-4f);
    EXPECT_NEAR(angles.Pitch, -89.5f * std::numbers::pi_v<float> / 180.0f, 1e-3f);

    const Vec3 east{ 1.0f, 0.0f, 0.0f };
    pose = FollowPose(shot, subject, east, 0.0);
    EXPECT_NEAR(FollowYawPitch(shot, pose, east).Yaw, 0.0f, 1e-4f);

    // From under the subject too: the pitch looks up.
    shot.FollowElevation = -89.5f;
    pose = FollowPose(shot, subject, north, 0.0);
    angles = FollowYawPitch(shot, pose, north);
    EXPECT_NEAR(angles.Yaw, std::numbers::pi_v<float> / 2.0f, 1e-4f);
    EXPECT_NEAR(angles.Pitch, 89.5f * std::numbers::pi_v<float> / 180.0f, 1e-3f);

    // A camera that is not over its subject takes the yaw of the vector: from the left (azimuth 90) it looks at -Y, whatever the forward says.
    shot.FollowElevation = 10.0f;
    shot.FollowAzimuth = 90.0f;
    pose = FollowPose(shot, subject, east, 0.0);
    EXPECT_NEAR(FollowYawPitch(shot, pose, east).Yaw, -std::numbers::pi_v<float> / 2.0f, 1e-4f);
}

TEST(DirectorTests, AFollowShotMeasuredInTheMotionFrameKeepsItsHeadingWhenTheAgentStops)
{
    Rig rig{};
    Shot shot{ FollowShot(4.0f, 0.0f, 0.0f, 0.0f, Hold()) };
    shot.FollowFrameKind = FollowFrame::Motion;
    rig.Store.SetFile(FileOf({ shot }));
    Play(rig.Store);

    const std::vector<RosterEntry> roster{ Bot(10, 0) };
    const auto subjectMoving = [](Vec3 velocity) { return FollowSubject{ .Key = LiveSubject(10), .Eye = Vec3{}, .Aim = Vec3{ 1.0f, 0.0f, 0.0f }, .Velocity = velocity }; };
    std::optional<WallResult> answer{};
    const auto runWith = [&](double time, Vec3 velocity)
    {
        const FollowSubjectList subjects{ Subjects({ subjectMoving(velocity) }) };
        DirectorInput input{ FollowInput(time, roster, subjects) };
        input.Wall = answer;
        const DirectorFrame frame{ rig.Service.Update(input) };

        // The free ray the AI thread would answer to the one of this frame.
        answer = frame.Wall ? std::optional<WallResult>{ WallResult{ .Subject = LiveSubject(10), .Direction = frame.Wall->Direction, .Length = frame.Wall->Length, .Stamp = At(time) } } : std::nullopt;
        return frame;
    };

    // The first frame asks for the ray (no shot); running along +Y the camera is 4 wu behind the motion, at -Y, whatever the aim says.
    runWith(0.0, Vec3{ 0.0f, 5.0f, 0.0f });
    DirectorFrame frame{ runWith(0.05, Vec3{ 0.0f, 5.0f, 0.0f }) };
    ASSERT_TRUE(frame.HasShot);
    ExpectNear(frame.Eye, Vec3{ 0.0f, -4.0f, 0.0f });

    // The agent stops: the last heading holds.
    frame = runWith(0.1, Vec3{ 0.0f, 0.0f, 0.0f });
    ExpectNear(frame.Eye, Vec3{ 0.0f, -4.0f, 0.0f });
}

TEST(DirectorTests, TheMotionHeadingNeedsMoreSpeedToStartThanToKeepGoingAndKeepsTheLastWhenStopped)
{
    FollowMotionState state{};

    // Nothing before there was a heading, and a speed under the entry one (1.0) does not start it.
    EXPECT_FALSE(MotionHeading(state, Vec3{ 0.0f, 0.8f, 0.0f }, 0.016).has_value());
    ASSERT_TRUE(MotionHeading(state, Vec3{ 0.0f, 3.0f, 5.0f }, 0.016).has_value());
    ExpectNear(*MotionHeading(state, Vec3{ 0.0f, 3.0f, 5.0f }, 0.016), Vec3{ 0.0f, 1.0f, 0.0f });

    // Once it moves, 0.6 still counts (over 0.5), and the direction follows within 120 degrees at once (a 90 degree turn).
    ExpectNear(*MotionHeading(state, Vec3{ 0.6f, 0.0f, 0.0f }, 0.016), Vec3{ 1.0f, 0.0f, 0.0f });

    // Under 0.5 it stops: the last heading holds, and 0.8 is not enough to start again.
    ExpectNear(*MotionHeading(state, Vec3{ 0.0f, -0.3f, 0.0f }, 0.016), Vec3{ 1.0f, 0.0f, 0.0f });
    ExpectNear(*MotionHeading(state, Vec3{ 0.0f, -0.8f, 0.0f }, 0.016), Vec3{ 1.0f, 0.0f, 0.0f });
    ExpectNear(*MotionHeading(state, Vec3{ 0.0f, -1.5f, 0.0f }, 0.016), Vec3{ 0.0f, -1.0f, 0.0f });

    // A velocity that is not a number is no velocity.
    ExpectNear(*MotionHeading(state, Vec3{ std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f }, 0.016), Vec3{ 0.0f, -1.0f, 0.0f });
}

TEST(DirectorTests, ADirectionThatFlipsMoreThan120DegreesHasToLastBeforeTheHeadingTurns)
{
    FollowMotionState state{};
    ExpectNear(*MotionHeading(state, Vec3{ 3.0f, 0.0f, 0.0f }, 0.016), Vec3{ 1.0f, 0.0f, 0.0f });

    // A velocity that flips sign every frame (a bot against a corner) never turns it.
    for (int index = 0; index < 100; ++index)
    {
        const float sign{ index % 2 == 0 ? -1.0f : 1.0f };
        ExpectNear(*MotionHeading(state, Vec3{ 3.0f * sign, 0.0f, 0.0f }, 0.016), Vec3{ 1.0f, 0.0f, 0.0f });
    }

    // The opposite direction held for 0.3 s counts, but not before.
    for (int index = 0; index < 18; ++index) ExpectNear(*MotionHeading(state, Vec3{ -3.0f, 0.0f, 0.0f }, 0.016), Vec3{ 1.0f, 0.0f, 0.0f });
    ExpectNear(*MotionHeading(state, Vec3{ -3.0f, 0.0f, 0.0f }, 0.016), Vec3{ -1.0f, 0.0f, 0.0f });

    // Stopping in between forgets the wait.
    MotionHeading(state, Vec3{ 3.0f, 0.0f, 0.0f }, 0.5);
    for (int index = 0; index < 10; ++index) MotionHeading(state, Vec3{ -3.0f, 0.0f, 0.0f }, 0.016);
    MotionHeading(state, Vec3{ 0.0f, 0.0f, 0.0f }, 0.016);
    for (int index = 0; index < 10; ++index) MotionHeading(state, Vec3{ -3.0f, 0.0f, 0.0f }, 0.016);
    EXPECT_GT(MotionHeading(state, Vec3{ 3.0f, 0.0f, 0.0f }, 0.016)->X, 0.99f);
}

TEST(DirectorTests, TheAngularSpringGoesTheShortWayRoundAndCoversHalfInOneHalfLife)
{
    const float pi{ std::numbers::pi_v<float> };

    // The target as it is without a previous angle or without half life.
    EXPECT_FLOAT_EQ(SmoothAngle(std::nullopt, 1.0f, 0.1, 0.5f), 1.0f);
    EXPECT_FLOAT_EQ(SmoothAngle(0.0f, 1.0f, 0.1, 0.0f), 1.0f);

    // Half of the way in one half life (the step is held to 0.1 s, so use a half life of 0.1).
    EXPECT_NEAR(SmoothAngle(0.0f, 1.0f, 0.1, 0.1f), 0.5f, 1e-4f);

    // From 170 degrees to -170 it goes through 180, not back through 0.
    const float from{ 170.0f * pi / 180.0f };
    const float to{ -170.0f * pi / 180.0f };
    const float step{ SmoothAngle(from, to, 0.1, 0.1f) };
    EXPECT_NEAR(step, 180.0f * pi / 180.0f, 1e-3f);
    EXPECT_GT(step, from);
}

TEST(DirectorTests, AnAimThatSwaysHalfATurnEveryFrameDoesNotThrowTheCameraAround)
{
    Rig rig{};
    rig.Store.SetFile(FileOf({ FollowShot(3.5f, 0.0f, 0.0f, 0.3f, Hold()) }));
    Play(rig.Store);

    const std::vector<RosterEntry> roster{ Bot(10, 0) };

    std::optional<WallResult> answer{};
    std::optional<float> last{};
    float biggestStep{ 0.0f };
    float sum{ 0.0f };

    for (int index = 0; index < 240; ++index)
    {
        const double time{ index / 60.0 };
        const Vec3 aim{ index % 2 == 0 ? Vec3{ 1.0f, 0.0f, 0.0f } : Vec3{ -1.0f, 0.0f, 0.0f } };
        const FollowSubjectList subjects{ Subjects({ Subject(10, Vec3{ 0.0f, 0.0f, 0.0f }, aim) }) };

        DirectorInput input{ FollowInput(time, roster, subjects) };
        input.Wall = answer;
        const DirectorFrame frame{ rig.Service.Update(input) };

        answer = frame.Wall ? std::optional<WallResult>{ WallResult{ .Subject = LiveSubject(10), .Direction = frame.Wall->Direction, .Length = frame.Wall->Length, .Stamp = At(time) } } : std::nullopt;
        if (!frame.HasShot) continue;

        const float angle{ std::atan2(frame.Eye.Y, frame.Eye.X) };
        if (last)
        {
            const float step{ std::remainder(angle - *last, 2.0f * std::numbers::pi_v<float>) };
            biggestStep = (std::max)(biggestStep, std::abs(step));
            if (index >= 120) sum += step;
        }

        last = angle;
    }

    // Without the spring of the frame the eye would jump half a turn each frame. With it, a few degrees a frame, and after settling (the first two seconds) a creep of a few degrees a second at most.
    EXPECT_LT(biggestStep * 180.0f / std::numbers::pi_v<float>, 5.0f);
    EXPECT_LT(std::abs(sum) * 180.0f / std::numbers::pi_v<float>, 30.0f);
}

TEST(DirectorTests, ARealQuarterTurnOfTheAimIsFollowedByTheCameraThroughTheSprings)
{
    Rig rig{};
    rig.Store.SetFile(FileOf({ FollowShot(3.5f, 0.0f, 0.0f, 0.3f, Hold()) }));
    Play(rig.Store);

    const std::vector<RosterEntry> roster{ Bot(10, 0) };

    std::optional<WallResult> answer{};
    DirectorFrame frame{};

    for (int index = 0; index < 480; ++index)
    {
        const double time{ index / 60.0 };

        // The agent aims along +X for a second and then along +Y (a quarter turn to the left).
        const Vec3 aim{ index < 60 ? Vec3{ 1.0f, 0.0f, 0.0f } : Vec3{ 0.0f, 1.0f, 0.0f } };
        const FollowSubjectList subjects{ Subjects({ Subject(10, Vec3{ 0.0f, 0.0f, 0.0f }, aim) }) };

        DirectorInput input{ FollowInput(time, roster, subjects) };
        input.Wall = answer;
        frame = rig.Service.Update(input);
        answer = frame.Wall ? std::optional<WallResult>{ WallResult{ .Subject = LiveSubject(10), .Direction = frame.Wall->Direction, .Length = frame.Wall->Length, .Stamp = At(time) } } : std::nullopt;

        if (index == 59) ExpectNear(frame.Eye, Vec3{ -3.5f, 0.0f, 0.0f });
    }

    // Seven seconds later the camera is behind the new aim: 3.5 wu towards -Y.
    ASSERT_TRUE(frame.HasShot);
    EXPECT_NEAR(frame.Eye.X, 0.0f, 0.15f);
    EXPECT_NEAR(frame.Eye.Y, -3.5f, 0.15f);
}

TEST(DirectorTests, ARoleGivesTheAgentOrThePivotOfTheObjectiveWithItsVelocityAndNothingWhenItIsNotThere)
{
    FollowSubject agent{ Subject(10, Vec3{ 1.0f, 2.0f, 3.0f }, Vec3{ 0.0f, 1.0f, 0.0f }) };
    agent.RenderOffset = Vec3{ 0.5f, 0.0f, 0.0f };
    agent.Velocity = Vec3{ 4.0f, 0.0f, 0.0f };
    agent.Objects[1] = FollowObject{ .Position = Vec3{ 10.0f, 20.0f, 30.0f }, .Velocity = Vec3{ 0.0f, 3.0f, 0.0f } };

    // The agent is itself.
    const auto self{ FollowRoleSubject(agent, FollowRole::Agent) };
    ASSERT_TRUE(self.has_value());
    ExpectNear(self->Eye, agent.Eye);

    // The enemy flag (index 1): its position and 0.5 over it, the aim of the agent, the velocity of the flag, no render offset.
    const auto flag{ FollowRoleSubject(agent, FollowRole::EnemyFlag) };
    ASSERT_TRUE(flag.has_value());
    EXPECT_EQ(flag->Key, LiveSubject(10));
    ExpectNear(flag->Eye, Vec3{ 10.0f, 20.0f, 30.5f });
    ExpectNear(flag->Aim, Vec3{ 0.0f, 1.0f, 0.0f });
    ExpectNear(flag->Velocity, Vec3{ 0.0f, 3.0f, 0.0f });
    ExpectNear(flag->RenderOffset, Vec3{ 0.0f, 0.0f, 0.0f });

    // The others are not there this frame.
    EXPECT_FALSE(FollowRoleSubject(agent, FollowRole::OwnFlag).has_value());
    EXPECT_FALSE(FollowRoleSubject(agent, FollowRole::OwnStand).has_value());
    EXPECT_FALSE(FollowRoleSubject(agent, FollowRole::EnemyStand).has_value());
}

TEST(DirectorTests, TheSubjectsGetTheObjectivesOfTheirTeamFromTheViewsAndAFlagTakesTheCarrierPosition)
{
    using Common::Team::Type::Team;
    using Perception::Details::Type::ObjectiveDetail;
    using Perception::Details::Type::ObjectiveDetails;
    using Perception::Details::Type::StandDetail;
    using Perception::Entities::Type::Entities;
    using Perception::Entities::Type::Entity;

    Players players{};
    Player player{};
    player.Handle = 10;
    player.BipedHandle = 100;
    player.Team = Team::Red;
    player.CameraPosition = Vec3{ 1.0f, 1.0f, 1.0f };
    player.CameraForward = Vec3{ 1.0f, 0.0f, 0.0f };
    player.Body = Body{};
    player.Body->Aim = Vec3{ 1.0f, 0.0f, 0.0f };
    players.Index[10] = 0;
    players.Rows.push_back(player);

    // Red owns the stand 300 and the flag 200 (home), Blue the stand 301 and the flag 201, carried by the biped 150.
    ObjectiveDetails objectives{};
    objectives.Stands[300] = StandDetail{ .Handle = 300, .BaseTeam = Team::Red, .OwnerTeam = Team::Red, .WorldOrigin = Vec3{ 1.0f, 1.0f, 0.0f } };
    objectives.Stands[301] = StandDetail{ .Handle = 301, .BaseTeam = Team::Blue, .OwnerTeam = Team::Blue, .WorldOrigin = Vec3{ 50.0f, 0.0f, 0.0f } };
    objectives.Flags[200] = ObjectiveDetail{ .Handle = 200, .BaseTeam = Team::Red, .OwnerTeam = Team::Red, .HomeStand = 300 };
    objectives.Flags[201] = ObjectiveDetail{ .Handle = 201, .BaseTeam = Team::Blue, .OwnerTeam = Team::Blue, .State = Common::Semantic::Type::FlagState::Carried,
        .CarrierBiped = 150, .HomeStand = 301 };

    Entities entities{};
    entities.Rows.push_back(Entity{ .Handle = 150, .WorldOrigin = Vec3{ 7.0f, 7.0f, 7.0f }, .LinearVelocity = Vec3{ 1.0f, 0.0f, 0.0f } });
    entities.Rows.push_back(Entity{ .Handle = 200, .WorldOrigin = Vec3{ 2.0f, 2.0f, 0.0f } });
    entities.Rows.push_back(Entity{ .Handle = 201, .WorldOrigin = Vec3{ 51.0f, 0.0f, 0.0f } });

    const std::vector<RosterEntry> roster{ Bot(10, 0) };
    const FramePoses poses{};
    const FollowSubjectList subjects{ BuildFollowSubjects(roster, players, poses, &objectives, &entities) };

    ASSERT_EQ(subjects.size(), 1u);
    const FollowSubject& subject{ subjects[0] };

    // Own flag at home on its entity, the enemy flag where its carrier is with the velocity of the carrier, the stands of both sides.
    ASSERT_TRUE(subject.Objects[0].has_value());
    ExpectNear(subject.Objects[0]->Position, Vec3{ 2.0f, 2.0f, 0.0f });
    ASSERT_TRUE(subject.Objects[1].has_value());
    ExpectNear(subject.Objects[1]->Position, Vec3{ 7.0f, 7.0f, 7.0f });
    ExpectNear(subject.Objects[1]->Velocity, Vec3{ 1.0f, 0.0f, 0.0f });
    ASSERT_TRUE(subject.Objects[2].has_value());
    ExpectNear(subject.Objects[2]->Position, Vec3{ 1.0f, 1.0f, 0.0f });
    ASSERT_TRUE(subject.Objects[3].has_value());
    ExpectNear(subject.Objects[3]->Position, Vec3{ 50.0f, 0.0f, 0.0f });

    // The engine recreates the enemy flag: no flag, but its stand stays (the stand of the side).
    objectives.Flags.erase(201);
    const FollowSubjectList recreated{ BuildFollowSubjects(roster, players, poses, &objectives, &entities) };
    ASSERT_EQ(recreated.size(), 1u);
    EXPECT_FALSE(recreated[0].Objects[1].has_value());
    ASSERT_TRUE(recreated[0].Objects[3].has_value());
    ExpectNear(recreated[0].Objects[3]->Position, Vec3{ 50.0f, 0.0f, 0.0f });

    // A team without a side has none, and without objectives nothing is there.
    players.Rows[0].Team = Team::Neutral;
    const FollowSubjectList neutral{ BuildFollowSubjects(roster, players, poses, &objectives, &entities) };
    for (const auto& object : neutral[0].Objects) EXPECT_FALSE(object.has_value());

    const FollowSubjectList none{ BuildFollowSubjects(roster, players, poses, nullptr, nullptr) };
    for (const auto& object : none[0].Objects) EXPECT_FALSE(object.has_value());
}

TEST(DirectorTests, ASecondSubjectIsFramedFromBehindTheFirstLookingAtTheMiddlePointAndBacksOffWithTheSpread)
{
    Shot shot{ FollowShot(4.0f, 0.0f, 0.0f) };
    shot.FollowElevation = 0.0f;
    shot.FollowDistance = 4.0f;
    shot.FollowAzimuth = 180.0f;

    const FollowSubject first{ Subject(1, Vec3{ 0.0f, 0.0f, 0.0f }, Vec3{ 0.0f, 1.0f, 0.0f }) };
    const Vec3 line{ 1.0f, 0.0f, 0.0f };

    // B 10 wu away: the pivot is the middle (5), the camera 4 + 10 * 0.6 = 10 behind it along the line, looking at the middle point.
    FollowAim pose{ FollowPose(shot, first, line, 0.0, Vec3{ 10.0f, 0.0f, 0.0f }) };
    ExpectNear(pose.Eye, Vec3{ -5.0f, 0.0f, 0.0f });
    ExpectNear(pose.Look, Vec3{ 5.0f, 0.0f, 0.0f });

    // A very far second is held to 40 wu of distance.
    pose = FollowPose(shot, first, line, 0.0, Vec3{ 100.0f, 0.0f, 0.0f });
    ExpectNear(pose.Eye, Vec3{ 10.0f, 0.0f, 0.0f });

    // One on top of the other: the distance of the shot, looking at the same point as the first would (no look ahead with two).
    pose = FollowPose(shot, first, line, 0.0, Vec3{ 0.0f, 0.0f, 0.0f });
    ExpectNear(pose.Eye, Vec3{ -4.0f, 0.0f, 0.0f });
    ExpectNear(pose.Look, Vec3{ 0.0f, 0.0f, 0.0f });

    // Azimuth 90: the profile of the two, to the left of the line.
    shot.FollowAzimuth = 90.0f;
    pose = FollowPose(shot, first, line, 0.0, Vec3{ 10.0f, 0.0f, 0.0f });
    ExpectNear(pose.Eye, Vec3{ 5.0f, 10.0f, 0.0f });
}

TEST(DirectorTests, ARoleSubjectAndASecondOneAreFollowedAndAnAbsentRoleLeavesTheCameraStill)
{
    Rig rig{};
    Shot shot{ FollowShot(3.5f, 0.0f, 0.0f, 0.0f, Hold()) };
    shot.FollowSubjectRole = FollowRole::EnemyFlag;
    rig.Store.SetFile(FileOf({ shot }));
    Play(rig.Store);

    const std::vector<RosterEntry> roster{ Bot(10, 0) };

    FollowSubject agent{ Subject(10, Vec3{ 0.0f, 0.0f, 0.0f }, Vec3{ 1.0f, 0.0f, 0.0f }) };
    agent.Objects[1] = FollowObject{ .Position = Vec3{ 20.0f, 0.0f, -0.5f }, .Velocity = Vec3{} };

    std::optional<WallResult> answer{};
    const auto run = [&](double time, const FollowSubject& subject)
    {
        const FollowSubjectList subjects{ Subjects({ subject }) };
        DirectorInput input{ FollowInput(time, roster, subjects) };
        input.Wall = answer;
        const DirectorFrame frame{ rig.Service.Update(input) };
        answer = frame.Wall ? std::optional<WallResult>{ WallResult{ .Subject = LiveSubject(10), .Direction = frame.Wall->Direction, .Length = frame.Wall->Length, .Stamp = At(time) } } : std::nullopt;
        return frame;
    };

    // The pivot is the flag, 0.5 over it: the camera is 3.5 behind the aim of the agent from there.
    EXPECT_FALSE(run(0.0, agent).HasShot);
    DirectorFrame frame{ run(0.05, agent) };
    ASSERT_TRUE(frame.HasShot);
    ExpectNear(frame.Eye, Vec3{ 16.5f, 0.0f, 0.0f });
    ASSERT_TRUE(frame.Wall.has_value());
    ExpectNear(frame.Wall->Origin, Vec3{ 20.0f, 0.0f, 0.0f });

    // The flag is being recreated: the camera stays where it was and asks for no ray.
    agent.Objects[1].reset();
    frame = run(0.1, agent);
    ASSERT_TRUE(frame.HasShot);
    ExpectNear(frame.Eye, Vec3{ 16.5f, 0.0f, 0.0f });
    EXPECT_FALSE(frame.Wall.has_value());

    // It comes back somewhere else: the camera follows it (the role, not a handle).
    agent.Objects[1] = FollowObject{ .Position = Vec3{ 30.0f, 0.0f, -0.5f }, .Velocity = Vec3{} };
    run(0.15, agent);
    frame = run(0.2, agent);
    ExpectNear(frame.Eye, Vec3{ 26.5f, 0.0f, 0.0f });
}

TEST(DirectorTests, WithASecondSubjectTheCameraFramesBothFromBehindTheFirstAndAnAbsentSecondLeavesTheFirstAlone)
{
    Rig rig{};
    Shot shot{ FollowShot(4.0f, 0.0f, 0.0f, 0.0f, Hold()) };
    shot.FollowSecond = FollowRole::EnemyFlag;
    rig.Store.SetFile(FileOf({ shot }));
    Play(rig.Store);

    const std::vector<RosterEntry> roster{ Bot(10, 0) };

    // The agent at the origin aiming along +Y, the enemy flag 10 wu along +X (its pivot 0.5 up): the line is +X, not the aim.
    FollowSubject agent{ Subject(10, Vec3{ 0.0f, 0.0f, 0.0f }, Vec3{ 0.0f, 1.0f, 0.0f }) };
    agent.Objects[1] = FollowObject{ .Position = Vec3{ 10.0f, 0.0f, -0.5f }, .Velocity = Vec3{} };

    std::optional<WallResult> answer{};
    const auto run = [&](double time, const FollowSubject& subject)
    {
        const FollowSubjectList subjects{ Subjects({ subject }) };
        DirectorInput input{ FollowInput(time, roster, subjects) };
        input.Wall = answer;
        const DirectorFrame frame{ rig.Service.Update(input) };
        answer = frame.Wall ? std::optional<WallResult>{ WallResult{ .Subject = LiveSubject(10), .Direction = frame.Wall->Direction, .Length = frame.Wall->Length, .Stamp = At(time) } } : std::nullopt;
        return frame;
    };

    run(0.0, agent);
    DirectorFrame frame{ run(0.05, agent) };
    ASSERT_TRUE(frame.HasShot);

    // The camera is behind the agent on the line and looks at the middle point: along +X.
    EXPECT_NEAR(frame.Eye.X, -5.0f, 1e-3f);
    EXPECT_NEAR(frame.Eye.Y, 0.0f, 1e-3f);
    EXPECT_NEAR(frame.Yaw, 0.0f, 1e-3f);

    // The ray of the wall goes from the first subject to the camera.
    ASSERT_TRUE(frame.Wall.has_value());
    ExpectNear(frame.Wall->Origin, Vec3{ 0.0f, 0.0f, 0.0f });
    ExpectNear(frame.Wall->Direction, Vec3{ -1.0f, 0.0f, 0.0f });

    // The flag is not there: the shot of the first alone, behind its aim (along -Y).
    agent.Objects[1].reset();
    run(0.1, agent);
    frame = run(0.15, agent);
    EXPECT_NEAR(frame.Eye.X, 0.0f, 1e-3f);
    EXPECT_NEAR(frame.Eye.Y, -4.0f, 1e-3f);
}

TEST(DirectorTests, TheLagOfTheFrameIsOfTheShotAndZeroFollowsTheHeadingAtOnce)
{
    const auto cameraAfterATurn = [](float frameLag)
    {
        Rig rig{};
        Shot shot{ FollowShot(3.5f, 0.0f, 0.0f, 0.0f, Hold()) };
        shot.FollowFrameLagSeconds = frameLag;
        rig.Store.SetFile(FileOf({ shot }));
        Play(rig.Store);

        const std::vector<RosterEntry> roster{ Bot(10, 0) };
        std::optional<WallResult> answer{};
        DirectorFrame frame{};

        // The agent aims along +X for a second and then a quarter turn to +Y; half a second later the eye of the shot (no lag of its own) is where the frame has it.
        for (int index = 0; index <= 90; ++index)
        {
            const double time{ index / 60.0 };
            const Vec3 aim{ index < 60 ? Vec3{ 1.0f, 0.0f, 0.0f } : Vec3{ 0.0f, 1.0f, 0.0f } };
            const FollowSubjectList subjects{ Subjects({ Subject(10, Vec3{ 0.0f, 0.0f, 0.0f }, aim) }) };

            DirectorInput input{ FollowInput(time, roster, subjects) };
            input.Wall = answer;
            frame = rig.Service.Update(input);
            answer = frame.Wall ? std::optional<WallResult>{ WallResult{ .Subject = LiveSubject(10), .Direction = frame.Wall->Direction, .Length = frame.Wall->Length, .Stamp = At(time) } } : std::nullopt;
        }

        return frame.Eye;
    };

    // Without a lag of the frame the camera is behind the new aim at once; with 2 s it has covered a sixth of the turn in half a second.
    ExpectNear(cameraAfterATurn(0.0f), Vec3{ 0.0f, -3.5f, 0.0f });

    const Vec3 slow{ cameraAfterATurn(2.0f) };
    EXPECT_LT(slow.Y, -0.4f);
    EXPECT_GT(slow.Y, -1.4f);
    EXPECT_NEAR(VecMath::Length(slow), 3.5f, 1e-3f);
}

TEST(DirectorTests, ASpringThatLagsFarBehindTheWantedPoseStillUsesTheWallAnswerAndTheEyeNeverHoldsAndJumps)
{
    // The agent turns 120 degrees per second and the camera, 3.5 wu behind it with a lag of 0.3 s, trails the wanted pose by about 40 degrees: more than the
    // 25 degrees the cosine of the answer allows between the wanted direction and the one of the eye. A wall is the plane x = -2.
    Rig rig{};
    rig.Store.SetFile(FileOf({ FollowShot(3.5f, 0.0f, 0.0f, 0.3f, Hold()) }));
    Play(rig.Store);

    const std::vector<RosterEntry> roster{ Bot(10, 0) };
    const float turn{ 120.0f * std::numbers::pi_v<float> / 180.0f };

    std::optional<WallResult> answer{};
    std::optional<Vec3> last{};
    float biggestJump{ 0.0f };
    float farthestInto{ 0.0f };
    float farthestOut{ 0.0f };

    for (int index = 0; index < 240; ++index)
    {
        const double time{ index / 60.0 };
        const float angle{ turn * static_cast<float>(time) };
        const FollowSubjectList subjects{ Subjects({ Subject(10, Vec3{ 0.0f, 0.0f, 0.0f }, Vec3{ std::cos(angle), std::sin(angle), 0.0f }) }) };

        DirectorInput input{ FollowInput(time, roster, subjects) };
        input.Wall = answer;
        const DirectorFrame frame{ rig.Service.Update(input) };

        if (frame.HasShot)
        {
            if (last) biggestJump = (std::max)(biggestJump, VecMath::Distance(*last, frame.Eye));
            last = frame.Eye;

            // The eye never goes through the plane, and it goes out again to the spring distance where the wall is not on its way.
            farthestInto = (std::min)(farthestInto, frame.Eye.X);
            farthestOut = (std::max)(farthestOut, VecMath::Length(frame.Eye));
        }

        // The wall answers the ray of the frame before: the plane x = -2 along its direction, nothing when the ray goes away from it.
        answer = std::nullopt;
        if (frame.Wall)
        {
            const WallRequest& request{ *frame.Wall };
            std::optional<float> hit{};
            if (request.Direction.X < -1e-3f && 2.0f / -request.Direction.X <= request.Length) hit = 2.0f / -request.Direction.X;

            answer = WallResult{ .Subject = request.Subject, .Direction = request.Direction, .Length = request.Length, .Hit = hit, .Stamp = At(time) };
        }
    }

    EXPECT_GT(farthestInto, -1.95f);
    EXPECT_LT(biggestJump, 0.3f);
    EXPECT_GT(farthestOut, 2.3f);
}

TEST(DirectorTests, AFollowShotIsSkippedWithoutLiveBotsLikeAPovShot)
{
    ShotList shots{};
    shots.push_back(FollowShot());
    shots.push_back(FixedShot("b", Seconds(5.0f), Vec3{}));
    const ShotIndexList playlist{ Indices({ 0, 1 }) };

    EXPECT_EQ(NextPlayableShot(shots, playlist, 0, 1, k_Somebody), std::optional<std::size_t>{ 0 });
    EXPECT_EQ(NextPlayableShot(shots, playlist, 0, 1, k_Nobody), std::optional<std::size_t>{ 1 });

    ShotList only{};
    only.push_back(FollowShot());
    EXPECT_EQ(NextPlayableShot(only, Indices({ 0 }), 0, 1, k_Nobody), std::nullopt);
}

TEST(DirectorTests, AFollowShotAsksTheGameForNoPov)
{
    Rig rig{};
    rig.Store.SetFile(FileOf({ FollowShot() }));
    Play(rig.Store);

    const std::vector<RosterEntry> roster{ Human(1), Bot(10, 0) };
    const FollowSubjectList subjects{ Subjects({ Subject(10, Vec3{ 0.0f, 0.0f, 0.0f }, Vec3{ 1.0f, 0.0f, 0.0f }) }) };

    // The first frame waits for the answer of the wall ray (A3): it asks for it and shows no shot; the next one has it and starts.
    EXPECT_FALSE(rig.Service.Update(FollowInput(0.0, roster, subjects)).HasShot);

    DirectorInput input{ FollowInput(0.05, roster, subjects) };
    input.Wall = WallResult{ .Subject = LiveSubject(10), .Direction = Vec3{ -1.0f, 0.0f, 0.0f }, .Length = 9.0f, .Hit = std::nullopt, .Stamp = At(0.0) };
    const DirectorFrame frame{ rig.Service.Update(input) };

    EXPECT_TRUE(frame.HasShot);
    EXPECT_EQ(frame.Kind, ShotKind::Follow);
    EXPECT_EQ(frame.PovPlayer, k_NoHandle);
    EXPECT_EQ(frame.Followed, LiveSubject(10u));
    EXPECT_EQ(rig.Store.GetPovPlayer(), k_NoHandle);
    EXPECT_EQ(rig.Store.GetStatus().Followed, LiveSubject(10u));

    // What the Layer asks of the game with what the store says: no POV request, and the anchor of VW.22 still holds the view while the local player is out.
    const auto request = [](std::optional<std::uint32_t> player, bool isAnchor = false) { return PovDecision{ .Player = player, .IsAnchor = isAnchor }; };
    EXPECT_EQ(DecidePovRequest(true, rig.Store.GetPovPlayer(), true, 9, false, k_NoHandle), request(std::nullopt));
    EXPECT_EQ(DecidePovRequest(true, rig.Store.GetPovPlayer(), false, k_NoHandle, true, 10), request(10, true));
}

TEST(DirectorTests, TheFollowCameraWaitsForABodyHoldsItsPoseWhenItDiesAndEndsWhenTheAgentLeaves)
{
    Rig rig{};
    rig.Store.SetFile(FileOf({ FollowShot(3.0f, 1.0f, 0.0f, 0.0f, Seconds(5.0f)), FixedShot("b", Seconds(5.0f), Vec3{ 9.0f, 9.0f, 9.0f }) }));
    Play(rig.Store);

    const std::vector<RosterEntry> roster{ Bot(10, 0) };

    // A bot in the roster without a body in the scene yet: no shot, the camera stays.
    DirectorFrame frame{ rig.Service.Update(FollowInput(0.0, roster, FollowSubjectList{})) };
    EXPECT_TRUE(frame.IsPlaying);
    EXPECT_FALSE(frame.HasShot);

    // No Tick at all: the same, nothing starts and nothing ends.
    frame = rig.Service.Update(NoTick(0.5));
    EXPECT_FALSE(frame.HasShot);

    // The body shows up: the pose is the wanted one (lag 0).
    // (the first frame with a body waits for the answer of the wall ray, A3)
    const FollowSubjectList body{ Subjects({ Subject(10, Vec3{ 10.0f, 0.0f, 0.0f }, Vec3{ 1.0f, 0.0f, 0.0f }) }) };
    frame = rig.Service.Update(FollowInput(1.0, roster, body));
    EXPECT_FALSE(frame.HasShot);
    DirectorInput started{ FollowInput(1.05, roster, body) };
    started.Wall = WallResult{ .Subject = LiveSubject(10), .Direction = Vec3{ -1.0f, 0.0f, 0.0f }, .Length = 9.0f, .Hit = std::nullopt, .Stamp = At(1.0) };
    frame = rig.Service.Update(started);
    ASSERT_TRUE(frame.HasShot);
    EXPECT_EQ(frame.Kind, ShotKind::Follow);
    ExpectNear(frame.Eye, Vec3{ 7.0f, 0.0f, 1.0f });
    EXPECT_NEAR(frame.Yaw, 0.0f, 1e-4f);

    // The agent dies (still on the table, no body): the last pose stays.
    frame = rig.Service.Update(FollowInput(2.0, roster, FollowSubjectList{}));
    ASSERT_TRUE(frame.HasShot);
    ExpectNear(frame.Eye, Vec3{ 7.0f, 0.0f, 1.0f });
    EXPECT_EQ(frame.Followed, LiveSubject(10u));

    // It respawns far away: the camera jumps there.
    frame = rig.Service.Update(FollowInput(3.0, roster, Subjects({ Subject(10, Vec3{ 100.0f, 50.0f, 0.0f }, Vec3{ 0.0f, 1.0f, 0.0f }) })));
    ExpectNear(frame.Eye, Vec3{ 100.0f, 47.0f, 1.0f });

    // The agent leaves the table: the shot ends at once and the fixed one plays.
    frame = rig.Service.Update(FollowInput(4.0, std::vector<RosterEntry>{ Human(1) }, FollowSubjectList{}));
    EXPECT_EQ(frame.Kind, ShotKind::Fixed);
    EXPECT_EQ(frame.Followed, SubjectKey{});
    EXPECT_EQ(rig.Store.GetStatus().Followed, SubjectKey{});
}

TEST(DirectorTests, TheFollowCameraSmoothsInRealTimeAsksForItsWallRayAndComesInAtOnceWithTheAnswer)
{
    Rig rig{};
    rig.Store.SetFile(FileOf({ FollowShot(4.0f, 0.0f, 0.0f, 0.1f, Hold()) }));
    Play(rig.Store);

    const std::vector<RosterEntry> roster{ Bot(10, 0) };
    const Vec3 aimX{ 1.0f, 0.0f, 0.0f };

    // The body is drawn 0.5 wu to the side of where the tick has it: the ray starts at the head the tick has.
    FollowSubject subject{ Subject(10, Vec3{ 0.0f, 0.5f, 0.0f }, aimX) };
    subject.RenderOffset = Vec3{ 0.0f, 0.5f, 0.0f };
    const FollowSubjectList subjects{ Subjects({ subject }) };

    // First frame: no answer yet, so no shot (the camera stays) but the ray for the next tick, 1.25 times the distance (A3).
    DirectorFrame frame{ rig.Service.Update(FollowInput(0.0, roster, subjects)) };
    EXPECT_FALSE(frame.HasShot);
    ASSERT_TRUE(frame.Wall.has_value());
    EXPECT_EQ(frame.Wall->Subject, LiveSubject(10));
    ExpectNear(frame.Wall->Origin, Vec3{ 0.0f, 0.0f, 0.0f });
    ExpectNear(frame.Wall->Direction, Vec3{ -1.0f, 0.0f, 0.0f });
    EXPECT_NEAR(frame.Wall->Length, 5.0f, 1e-3f);
    EXPECT_EQ(frame.Wall->Stamp, At(0.0));

    // The answer comes: a wall 3 wu behind. The shot starts from the wanted pose (4 behind) already cut at 3 - 0.3.
    DirectorInput input{ FollowInput(0.1, roster, subjects) };
    input.Wall = WallResult{ .Subject = LiveSubject(10), .Direction = Vec3{ -1.0f, 0.0f, 0.0f }, .Length = 5.0f, .Hit = 3.0f, .Stamp = At(0.05) };
    frame = rig.Service.Update(input);
    ExpectNear(frame.Eye, Vec3{ -2.7f, 0.5f, 0.0f });

    // Without an answer in time the camera is not cut, but it may not go farther from the head than it was kept: it stays at -2.7 (A3, no pop out).
    frame = rig.Service.Update(FollowInput(0.2, roster, subjects));
    EXPECT_NEAR(frame.Eye.X, -2.7f, 1e-3f);

    // No subject (dead): no ray is asked for.
    frame = rig.Service.Update(FollowInput(0.3, roster, FollowSubjectList{}));
    EXPECT_FALSE(frame.Wall.has_value());
}

namespace
{
    // The answer of a wall at hitDistance to the ray a frame asked, as the AI thread gives it one frame later.
    auto AnswerOf(const DirectorFrame& frame, std::optional<float> hitDistance, double stampSeconds) -> std::optional<WallResult>
    {
        if (!frame.Wall) return std::nullopt;

        return WallResult{ .Subject = frame.Wall->Subject, .Direction = frame.Wall->Direction, .Length = frame.Wall->Length,
            .Hit = (hitDistance && *hitDistance <= frame.Wall->Length) ? hitDistance : std::nullopt, .Stamp = At(stampSeconds) };
    }
}

TEST(DirectorTests, ALimitedEyeNeverGoesFartherFromThePivotThanTheLimit)
{
    const Vec3 pivot{ 1.0f, 0.0f, 0.0f };
    const Vec3 eye{ -3.0f, 0.0f, 0.0f };

    ExpectNear(LimitEyeDistance(pivot, eye, 6.0f), eye);
    ExpectNear(LimitEyeDistance(pivot, eye, 4.0f), eye);
    ExpectNear(LimitEyeDistance(pivot, eye, 1.0f), Vec3{ 0.0f, 0.0f, 0.0f });
    ExpectNear(LimitEyeDistance(pivot, eye, 0.0f), pivot);
    ExpectNear(LimitEyeDistance(pivot, eye, -1.0f), pivot);
}

TEST(DirectorTests, AWallCloseToTheHeadKeepsTheFollowCameraStillWithTheAnswerOneFrameLate)
{
    Rig rig{};
    rig.Store.SetFile(FileOf({ FollowShot(3.5f, 0.0f, 0.0f, 0.1f, Hold()) }));
    Play(rig.Store);

    const std::vector<RosterEntry> roster{ Bot(10, 0) };
    const FollowSubjectList subjects{ Subjects({ Subject(10, Vec3{ 0.0f, 0.0f, 0.0f }, Vec3{ 1.0f, 0.0f, 0.0f }) }) };

    // A wall 1 wu behind the head, the wanted eye 3.5 wu behind it. The ray always goes along the wanted pose, so its length does not depend on the cut.
    std::optional<WallResult> answer{};
    std::vector<float> distances{};
    std::vector<float> lifts{};

    for (int index = 0; index < 40; ++index)
    {
        const double time{ 0.05 * index };
        DirectorInput input{ FollowInput(time, roster, subjects) };
        input.Wall = answer;

        const DirectorFrame frame{ rig.Service.Update(input) };
        ASSERT_TRUE(frame.Wall.has_value());
        EXPECT_NEAR(frame.Wall->Length, 3.5f * 1.25f, 1e-3f);
        ExpectNear(frame.Wall->Direction, Vec3{ -1.0f, 0.0f, 0.0f });
        EXPECT_EQ(frame.HasShot, index > 0);

        distances.push_back(frame.HasShot ? -frame.Eye.X : -1.0f);
        lifts.push_back(frame.HasShot ? frame.Eye.Z : 0.0f);
        answer = AnswerOf(frame, 1.0f, time);
    }

    // The first frame has no answer yet and shows no shot (the camera stays); from the second on the eye is at 1.0 - 0.3 and stays there: nothing alternates.
    // The free distance is below the minimum, so the crane lifts it by 1.5 * (1 - 0.7), the same in every frame.
    EXPECT_LT(distances.front(), 0.0f);

    for (std::size_t index = 1; index < distances.size(); ++index) EXPECT_NEAR(distances[index], 0.7f, 1e-3f) << index;
    for (std::size_t index = 1; index < lifts.size(); ++index) EXPECT_NEAR(lifts[index], 0.45f, 1e-3f) << index;
}

TEST(DirectorTests, TheFirstFrameOfAFollowShotWithAWallAnswerStartsAlreadyCut)
{
    Rig rig{};
    rig.Store.SetFile(FileOf({ FollowShot(3.5f, 0.0f, 0.0f, 0.1f, Hold()) }));
    Play(rig.Store);

    const std::vector<RosterEntry> roster{ Bot(10, 0) };
    const FollowSubjectList subjects{ Subjects({ Subject(10, Vec3{ 0.0f, 0.0f, 0.0f }, Vec3{ 1.0f, 0.0f, 0.0f }) }) };

    // An answer that is for another agent does not start it either.
    DirectorInput other{ FollowInput(0.0, roster, subjects) };
    other.Wall = WallResult{ .Subject = LiveSubject(11), .Direction = Vec3{ -1.0f, 0.0f, 0.0f }, .Length = 5.0f, .Hit = 1.0f, .Stamp = At(0.0) };
    DirectorFrame frame{ rig.Service.Update(other) };
    EXPECT_FALSE(frame.HasShot);
    EXPECT_TRUE(frame.Wall.has_value());

    DirectorInput input{ FollowInput(0.05, roster, subjects) };
    input.Wall = WallResult{ .Subject = LiveSubject(10), .Direction = Vec3{ -1.0f, 0.0f, 0.0f }, .Length = 5.0f, .Hit = 1.0f, .Stamp = At(0.05) };
    frame = rig.Service.Update(input);
    ASSERT_TRUE(frame.HasShot);
    EXPECT_NEAR(-frame.Eye.X, 0.7f, 1e-3f);
}

TEST(DirectorTests, WithoutAValidAnswerTheFollowCameraNeverGoesFartherFromTheHeadThanItWas)
{
    Rig rig{};
    rig.Store.SetFile(FileOf({ FollowShot(3.5f, 0.0f, 0.0f, 0.1f, Hold()) }));
    Play(rig.Store);

    const std::vector<RosterEntry> roster{ Bot(10, 0) };
    const FollowSubjectList subjects{ Subjects({ Subject(10, Vec3{ 0.0f, 0.0f, 0.0f }, Vec3{ 1.0f, 0.0f, 0.0f }) }) };

    DirectorFrame frame{ rig.Service.Update(FollowInput(0.0, roster, subjects)) };
    DirectorInput input{ FollowInput(0.05, roster, subjects) };
    input.Wall = AnswerOf(frame, 1.0f, 0.0);
    frame = rig.Service.Update(input);
    float kept{ -frame.Eye.X };
    EXPECT_NEAR(kept, 0.7f, 1e-3f);

    // No answer at all, an answer for another agent, an old one and one for a direction far from the camera: none cuts, none lets the eye out.
    std::vector<std::optional<WallResult>> answers{ std::nullopt };
    WallResult other{ .Subject = LiveSubject(11), .Direction = Vec3{ -1.0f, 0.0f, 0.0f }, .Length = 5.0f, .Hit = std::nullopt, .Stamp = At(0.1) };
    answers.push_back(other);
    WallResult sideways{ .Subject = LiveSubject(10), .Direction = Vec3{ 0.0f, 1.0f, 0.0f }, .Length = 5.0f, .Hit = std::nullopt, .Stamp = At(0.1) };
    answers.push_back(sideways);
    WallResult old{ .Subject = LiveSubject(10), .Direction = Vec3{ -1.0f, 0.0f, 0.0f }, .Length = 5.0f, .Hit = std::nullopt, .Stamp = At(-5.0) };
    answers.push_back(old);

    double time{ 0.1 };
    for (int round = 0; round < 4; ++round)
    {
        for (const std::optional<WallResult>& wall : answers)
        {
            DirectorInput next{ FollowInput(time, roster, subjects) };
            next.Wall = wall;
            frame = rig.Service.Update(next);
            EXPECT_LE(-frame.Eye.X, kept + 1e-4f);
            kept = -frame.Eye.X;
            time += 0.05;
        }
    }

    // A valid answer without a hit lets the eye out again with the spring.
    DirectorInput free{ FollowInput(time, roster, subjects) };
    free.Wall = WallResult{ .Subject = LiveSubject(10), .Direction = Vec3{ -1.0f, 0.0f, 0.0f }, .Length = 5.0f, .Hit = std::nullopt, .Stamp = At(time) };
    frame = rig.Service.Update(free);
    EXPECT_GT(-frame.Eye.X, kept + 0.1f);
}

TEST(DirectorTests, TheCraneRisesOnlyWhenTheFreeDistanceIsBelowTheMinimumAndNeverIntoTheCeiling)
{
    // No lift from the minimum (1.0) on, full when the wall touches the head, linear in between and continuous at the minimum.
    EXPECT_FLOAT_EQ(CraneTarget(3.5f), 0.0f);
    EXPECT_FLOAT_EQ(CraneTarget(1.0f), 0.0f);
    EXPECT_NEAR(CraneTarget(0.9999f), 0.0f, 1e-3f);
    EXPECT_FLOAT_EQ(CraneTarget(0.5f), 0.75f);
    EXPECT_FLOAT_EQ(CraneTarget(0.0f), 1.5f);
    EXPECT_FLOAT_EQ(CraneTarget(-1.0f), 1.5f);

    // The ceiling: free without a hit, the hit less the margin and less what the eye is already above the head.
    EXPECT_FLOAT_EQ(CraneCeiling(std::nullopt, 0.0f), 1.5f);
    EXPECT_NEAR(CraneCeiling(0.8f, 0.0f), 0.5f, 1e-5f);
    EXPECT_NEAR(CraneCeiling(0.8f, 0.3f), 0.2f, 1e-5f);
    EXPECT_FLOAT_EQ(CraneCeiling(0.2f, 0.0f), 0.0f);

    EXPECT_FLOAT_EQ(CraneLift(2.0f, 0.1f, 0.0f), 0.0f);
    EXPECT_FLOAT_EQ(CraneLift(0.0f, std::nullopt, 0.0f), 1.5f);
    EXPECT_NEAR(CraneLift(0.0f, 0.8f, 0.0f), 0.5f, 1e-5f);
    EXPECT_FLOAT_EQ(CraneLift(0.5f, 3.0f, 0.0f), 0.75f);

    // The spring of the lift: the target without a previous value or lag, half of the way in one lag, and the step held to k_FollowMaxDeltaSeconds.
    EXPECT_FLOAT_EQ(SmoothScalar(std::nullopt, 1.0f, 0.1, 0.1f), 1.0f);
    EXPECT_FLOAT_EQ(SmoothScalar(0.0f, 1.0f, 0.1, 0.0f), 1.0f);
    EXPECT_NEAR(SmoothScalar(0.0f, 1.0f, 0.1, 0.1f), 0.5f, 1e-4f);
    EXPECT_NEAR(SmoothScalar(0.0f, 1.0f, 5.0, 0.1f), 0.5f, 1e-4f);
}

TEST(DirectorTests, TheFollowCameraRisesOverTheHeadWhenAWallIsOnTheBackAndStopsAtTheCeiling)
{
    Rig rig{};
    rig.Store.SetFile(FileOf({ FollowShot(3.5f, 0.0f, 0.0f, 0.0f, Hold()) }));
    Play(rig.Store);

    const std::vector<RosterEntry> roster{ Bot(10, 0) };
    const FollowSubjectList subjects{ Subjects({ Subject(10, Vec3{ 0.0f, 0.0f, 0.0f }, Vec3{ 1.0f, 0.0f, 0.0f }) }) };

    const auto answer = [](double time, std::optional<float> hit, std::optional<float> upHit)
    {
        return WallResult{ .Subject = LiveSubject(10), .Direction = Vec3{ -1.0f, 0.0f, 0.0f }, .Length = 9.0f, .Hit = hit, .UpHit = upHit, .Stamp = At(time) };
    };

    // The request carries the ray up too: 1.5 times the slack.
    const DirectorFrame asked{ rig.Service.Update(FollowInput(0.0, roster, subjects)) };
    ASSERT_TRUE(asked.Wall.has_value());
    EXPECT_NEAR(asked.Wall->UpLength, 1.5f * 1.25f, 1e-4f);

    // The wall touches the head and the ceiling is free: the eye is at the head and 1.5 above it.
    DirectorInput input{ FollowInput(0.05, roster, subjects) };
    input.Wall = answer(0.05, 0.2f, std::nullopt);
    DirectorFrame frame{ rig.Service.Update(input) };
    ASSERT_TRUE(frame.HasShot);
    ExpectNear(frame.Eye, Vec3{ 0.0f, 0.0f, 1.5f });

    // A free distance of 1.5 wu leaves it as it is, no lift (lag 0: no spring).
    input = FollowInput(0.1, roster, subjects);
    input.Wall = answer(0.1, 1.8f, std::nullopt);
    frame = rig.Service.Update(input);
    ExpectNear(frame.Eye, Vec3{ -1.5f, 0.0f, 0.0f });

    // Touching again with a ceiling 0.8 above the head: the lift stops at 0.8 - 0.3.
    input = FollowInput(0.15, roster, subjects);
    input.Wall = answer(0.15, 0.2f, 0.8f);
    frame = rig.Service.Update(input);
    ExpectNear(frame.Eye, Vec3{ 0.0f, 0.0f, 0.5f });

    // Without a valid answer nothing is recalculated: the eye stays.
    frame = rig.Service.Update(FollowInput(0.2, roster, subjects));
    ExpectNear(frame.Eye, Vec3{ 0.0f, 0.0f, 0.5f });
}

TEST(DirectorTests, TheFollowCameraNeverJumpsMoreThanAFewTenthsWhenAWallComesInAndGoesOutAtSixtyFramesPerSecond)
{
    Rig rig{};
    rig.Store.SetFile(FileOf({ FollowShot(3.5f, 0.8f, 0.0f, 0.3f, Hold()) }));
    Play(rig.Store);

    const std::vector<RosterEntry> roster{ Bot(10, 0) };
    const FollowSubjectList subjects{ Subjects({ Subject(10, Vec3{ 0.0f, 0.0f, 0.0f }, Vec3{ 1.0f, 0.0f, 0.0f }) }) };

    std::optional<WallResult> answer{};
    std::optional<Vec3> last{};
    float biggest{ 0.0f };
    float highest{ 0.0f };

    // The wall goes from 3.0 wu to 0.1 wu and back, 0.1 wu per frame, with the answer of the frame before.
    for (int index = 0; index < 120; ++index)
    {
        const double time{ index / 60.0 };
        const int step{ index < 60 ? index : 119 - index };
        const float hit{ 3.0f - 0.05f * static_cast<float>(step) };

        DirectorInput input{ FollowInput(time, roster, subjects) };
        input.Wall = answer;
        const DirectorFrame frame{ rig.Service.Update(input) };

        if (frame.HasShot)
        {
            if (last) biggest = (std::max)(biggest, VecMath::Distance(*last, frame.Eye));
            highest = (std::max)(highest, frame.Eye.Z);
            last = frame.Eye;
        }

        answer = AnswerOf(frame, hit, time);
        if (answer) answer->UpHit = std::nullopt;
    }

    EXPECT_LT(biggest, 0.3f);
    EXPECT_GT(highest, 0.9f);
}

TEST(DirectorTests, OnlyWhatStaysWhereItIsStopsTheCameraAMobileObjectBetweenTheHeadAndTheEyeDoesNot)
{
    // A square of 2 x 2 wu on the plane x = -3.
    CollMesh mesh{};
    mesh.Triangles.push_back(Triangle{ { 1.0f, -1.0f, -1.0f }, { 1.0f, 1.0f, -1.0f }, { 1.0f, 1.0f, 1.0f } });
    mesh.Triangles.push_back(Triangle{ { 1.0f, -1.0f, -1.0f }, { 1.0f, 1.0f, 1.0f }, { 1.0f, -1.0f, 1.0f } });
    mesh.LocalMin = { 1.0f, -1.0f, -1.0f };
    mesh.LocalMax = { 1.0f, 1.0f, 1.0f };

    CollidablePart part{};
    part.Source = &mesh;
    part.Transform = { -1.0f, 0.0f, 0.0f, -2.0f, 0.0f, -1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f };

    const auto keyOf = [](const SceneRef&, Perception::Collidable::Type::CollidablePartsKey&, bool isKnown) { return !isKnown; };
    const auto partsOf = [&part](std::uint32_t) -> std::optional<std::vector<CollidablePart>> { return std::vector<CollidablePart>{ part }; };

    const Raycaster raycaster{};
    const WallRequest request{ .Subject = LiveSubject(10), .Origin = Vec3{ 0.0f, 0.0f, 0.0f }, .Direction = Vec3{ -1.0f, 0.0f, 0.0f }, .Length = 5.0f, .UpLength = 1.875f };

    const auto refsOf = [](std::initializer_list<std::pair<std::uint32_t, bool>> items)
    {
        SceneRefs refs{};
        for (const auto& [handle, isFixedPhysics] : items) refs.push_back(SceneRef{ handle, isFixedPhysics, nullptr });

        return refs;
    };

    const auto castAgainst = [&](const SceneRefs& refs)
    {
        Views::Raycast::Type::ScenePartsCache cache{};
        SceneObjects objects{ GatherWallObjects(cache, refs, keyOf, partsOf) };
        RaycastScene scene{};
        ArmFixedScene(scene, objects);
        ArmMobileScene(scene, objects);

        return std::pair{ objects.size(), CastWallRequest(raycaster, scene, SelfExclusion{}, request) };
    };

    // A Fixed or Phased object (a piece of Forge) stops it.
    const auto fixed{ castAgainst(refsOf({ { 7, true } })) };
    EXPECT_EQ(fixed.first, 1u);
    EXPECT_EQ(fixed.second, std::optional<float>{ 3.0f });

    // The same part as a mobile object (a biped, a weapon, the flag, a grenade, a vehicle) is not even in the scene.
    const auto mobile{ castAgainst(refsOf({ { 8, false } })) };
    EXPECT_EQ(mobile.first, 0u);
    EXPECT_FALSE(mobile.second.has_value());

    // Both together: the mobile one is left out and the fixed one cuts.
    const auto both{ castAgainst(refsOf({ { 7, true }, { 8, false } })) };
    EXPECT_EQ(both.first, 1u);
    EXPECT_EQ(both.second, std::optional<float>{ 3.0f });

    // The ray straight up from the head does not touch a wall that is behind it.
    RaycastScene empty{};
    EXPECT_FALSE(CastUpRequest(raycaster, empty, SelfExclusion{}, request).has_value());
}

TEST(DirectorTests, ARayAgainstAnArmedSceneIsCutByAFixedObjectAndNotByOneThatMoves)
{
    // A square of 2 x 2 wu on the plane x = -3 (local x = 1 of a half turn around Z at the origin of the world, moved).
    CollMesh mesh{};
    mesh.Triangles.push_back(Triangle{ { 1.0f, -1.0f, -1.0f }, { 1.0f, 1.0f, -1.0f }, { 1.0f, 1.0f, 1.0f } });
    mesh.Triangles.push_back(Triangle{ { 1.0f, -1.0f, -1.0f }, { 1.0f, 1.0f, 1.0f }, { 1.0f, -1.0f, 1.0f } });
    mesh.LocalMin = { 1.0f, -1.0f, -1.0f };
    mesh.LocalMax = { 1.0f, 1.0f, 1.0f };

    CollidablePart part{};
    part.Source = &mesh;
    part.Transform = { -1.0f, 0.0f, 0.0f, -2.0f, 0.0f, -1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f };

    // The same part as the object 7 (at rest, Fixed) and as the object 8 (moving), in two scenes, to see who cuts the ray.
    const std::vector<CollidablePart> parts{ part };
    const Raycaster raycaster{};
    const WallRequest request{ .Subject = LiveSubject(10), .Origin = Vec3{ 0.0f, 0.0f, 0.0f }, .Direction = Vec3{ -1.0f, 0.0f, 0.0f }, .Length = 5.0f };

    RaycastScene fixedScene{};
    SceneObjects fixedObjects{};
    fixedObjects.push_back(SceneObject{ 7, true, parts });
    ArmFixedScene(fixedScene, fixedObjects);
    ArmMobileScene(fixedScene, fixedObjects);
    EXPECT_EQ(CastWallRequest(raycaster, fixedScene, SelfExclusion{}, request), std::optional<float>{ 3.0f });

    // A scene with the same part in the mobile tree cuts it too: the observer arms both trees, as the agents do.
    RaycastScene mobileScene{};
    SceneObjects mobileObjects{};
    mobileObjects.push_back(SceneObject{ 8, false, parts });
    ArmFixedScene(mobileScene, mobileObjects);
    ArmMobileScene(mobileScene, mobileObjects);
    EXPECT_EQ(CastWallRequest(raycaster, mobileScene, SelfExclusion{}, request), std::optional<float>{ 3.0f });

    // What the ray ignores does not cut it (the body of the agent and what hangs from it), and a ray that stops short does not reach the wall.
    SelfExclusion excluded{};
    excluded.insert(7);
    EXPECT_FALSE(CastWallRequest(raycaster, fixedScene, excluded, request).has_value());
    WallRequest shortRequest{ request };
    shortRequest.Length = 2.0f;
    EXPECT_FALSE(CastWallRequest(raycaster, fixedScene, SelfExclusion{}, shortRequest).has_value());

    // The empty scene and no map: nothing cuts.
    EXPECT_FALSE(CastWallRequest(raycaster, RaycastScene{}, SelfExclusion{}, request).has_value());
}

TEST(DirectorTests, TheFollowSubjectsAreTheLiveBotsWithABodyAtTheEyeAsItIsDrawn)
{
    Players players{};

    const auto add = [&players](std::uint32_t handle, std::uint32_t biped, Vec3 camera, std::optional<Body> body) {
        Player player{};
        player.Handle = handle;
        player.BipedHandle = biped;
        player.CameraPosition = camera;
        player.CameraForward = Vec3{ 0.0f, 1.0f, 0.0f };
        player.Body = body;
        players.Index[handle] = players.Rows.size();
        players.Rows.push_back(std::move(player));
    };

    Body alive{};
    alive.Aim = Vec3{ 2.0f, 0.0f, 0.0f };
    alive.OwnVelocity = Vec3{ 1.0f, 2.0f, 3.0f };

    add(10, 100, Vec3{ 1.0f, 1.0f, 1.0f }, alive);
    add(11, 101, Vec3{ 2.0f, 2.0f, 2.0f }, std::nullopt);
    add(12, 102, Vec3{ 3.0f, 3.0f, 3.0f }, alive);
    add(13, 103, Vec3{ 4.0f, 4.0f, 4.0f }, Body{});

    FramePoses poses{};
    poses.Objects.push_back(ObjectDelta{ .Handle = 100, .Offset = Vec3{ 0.5f, 0.0f, -0.25f } });

    // 10: bot with a body. 11: bot without a body (dead). 12: a human with a body. 13: a bot whose aim is empty, so its camera forward is used. 14: not in the table.
    const std::vector<RosterEntry> roster{ Bot(10, 0), Bot(11, 1, false), Human(12), Bot(13, 2), Bot(14, 3) };
    const FollowSubjectList subjects{ BuildFollowSubjects(roster, players, poses, nullptr, nullptr) };

    ASSERT_EQ(subjects.size(), 2u);

    EXPECT_EQ(subjects[0].Key, LiveSubject(10));
    ExpectNear(subjects[0].Eye, Vec3{ 1.5f, 1.0f, 0.75f });
    ExpectNear(subjects[0].RenderOffset, Vec3{ 0.5f, 0.0f, -0.25f });
    ExpectNear(subjects[0].Aim, Vec3{ 1.0f, 0.0f, 0.0f });
    ExpectNear(subjects[0].Velocity, Vec3{ 1.0f, 2.0f, 3.0f });

    EXPECT_EQ(subjects[1].Key, LiveSubject(13));
    ExpectNear(subjects[1].Eye, Vec3{ 4.0f, 4.0f, 4.0f });
    ExpectNear(subjects[1].Aim, Vec3{ 0.0f, 1.0f, 0.0f });
}