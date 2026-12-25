#include <gtest/gtest.h>

import Common.Log.System;
import Common.Math.Type;
import DevTools.Viewer.Roster.Type;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Director.Type;
import DevTools.Viewer.Director.State;
import DevTools.Viewer.Director.System;
import Tests.Support.Log;
import std;

// The cameras that move by themselves (CAM): the file of a path and its curve, the frame of an actor, the lines of the file of the director and the playback.

namespace
{
    using std::chrono::steady_clock;

    using Common::Log::System::Log;
    using Common::Math::Type::Vec3;
    using DevTools::Viewer::Director::State::DirectorStore;
    using DevTools::Viewer::Director::State::PathStore;
    using DevTools::Viewer::Director::State::TrackStore;
    using DevTools::Viewer::Director::Type::CameraPath;
    using DevTools::Viewer::Director::Type::CameraPose;
    using DevTools::Viewer::Director::Type::CuePhase;
    using DevTools::Viewer::Director::Type::DirectorFile;
    using DevTools::Viewer::Director::Type::DirectorFrame;
    using DevTools::Viewer::Director::Type::DirectorInput;
    using DevTools::Viewer::Director::Type::DirectorStatus;
    using DevTools::Viewer::Director::Type::ParsedDirector;
    using DevTools::Viewer::Director::Type::PathFile;
    using DevTools::Viewer::Director::Type::PathLibrary;
    using DevTools::Viewer::Director::Type::PathReading;
    using DevTools::Viewer::Director::Type::PathSpace;
    using DevTools::Viewer::Director::Type::Shot;
    using DevTools::Viewer::Director::Type::ShotEnd;
    using DevTools::Viewer::Director::Type::ShotEndKind;
    using DevTools::Viewer::Director::Type::ShotKind;
    using DevTools::Viewer::Director::Type::ShotPath;
    using DevTools::Viewer::Director::Type::StageActor;
    using DevTools::Viewer::Theater::Type::TheaterShownClock;
    using Tests::Support::Log::CollectingSink;
    using namespace DevTools::Viewer::Director::System;

    using Common::Math::Type::k_DegreesPerRadian;
    using Common::Math::Type::k_RadiansPerDegree;
    using DevTools::Viewer::Director::Type::k_PathWaitSeconds;

    // The shots of a real file of an Artemis without paths.
    constexpr std::string_view k_OldFile{
        "version 2\n"
        "# Artemis director file of this map.\n"
        "#   shot|<id>|fixed|<name>|<on|off>|<end>|<x> <y> <z>|<yaw> <pitch>\n"
        "#   ghost|<id>|turn\n"
        "#   active|<name>\n"
        "shot|40|fixed|Initial window|on|s 3|72.513 202.331 62.358|-141.047 -32.600\n"
        "shot|41|fixed|Close to spartan|on|s 4|71.388 204.575 60.225|-91.414 1.667\n"
        "shot|39|fixed|Main follow|on|s 81|70.592 208.628 60.522|-91.081 0.900\n"
        "shot|42|fixed|Final window|on|s 3|71.077 202.060 60.364|-29.532 -0.274\n"
        "shot|43|fixed|Frag throw|on|s 7|71.399 201.836 60.434|-63.299 -1.741\n"
        "sequence|Chika dance|40 41 39 42 43\n"
        "active|Chika dance\n" };

    // return: The lines of a text that are not comments.
    auto LinesOf(std::string_view text) -> std::vector<std::string>
    {
        std::vector<std::string> lines{};
        for (const auto part : std::views::split(text, '\n'))
        {
            const std::string line{ std::string_view{ part } };
            if (!line.empty() && line.front() != '#') lines.push_back(line);
        }
        return lines;
    }

    auto At(double seconds) -> steady_clock::time_point
    {
        return steady_clock::time_point{ std::chrono::seconds{ 1000 } } + std::chrono::duration_cast<steady_clock::duration>(std::chrono::duration<double>(seconds));
    }

    // A path along x at a unit per second, turning a degree per second and closing its field of view, at 10 poses per second.
    auto LinePath(PathSpace space, double seconds, std::string actor = {}) -> CameraPath
    {
        CameraPath path{ .Space = space, .Actor = std::move(actor), .Fps = 10.0f };
        for (int index{ 0 }; index <= static_cast<int>(seconds * 10.0); ++index)
        {
            const float at{ static_cast<float>(index) / 10.0f };
            path.Samples.push_back(CameraPose{ .Eye = Vec3{ at, 0.0f, 1.0f }, .Yaw = at * k_RadiansPerDegree, .Pitch = 0.0f, .FovDegrees = 50.0f - at });
        }
        return path;
    }

    auto PathShot(std::uint32_t id, std::string file, float seconds, double from = 0.0) -> Shot
    {
        Shot shot{ .Id = id, .Kind = ShotKind::Fixed, .Name = std::format("Shot {}", id), .End = ShotEnd{ .Kind = ShotEndKind::Seconds, .Value = seconds } };
        shot.Eye = Vec3{ -5.0f, -5.0f, -5.0f };
        if (!file.empty()) shot.Path = ShotPath{ .File = std::move(file), .FromSeconds = from };
        return shot;
    }

    // The director with the files of the paths, played a frame at a time.
    struct PathRig
    {
        CollectingSink Sink{};
        Log Logger{ Sink };
        DirectorStore Store{};
        TrackStore Tracks{};
        PathStore Paths{};
        DirectorService Service{ Store, Tracks, Paths, Logger };
        std::vector<StageActor> Actors{};
        bool IsFovIgnored{ false };
        TheaterShownClock Clock{};

        // The reader of the test answers before the next frame, unless it is off.
        bool IsReaderOn{ true };

        auto Give(std::vector<Shot> shots) -> void
        {
            DirectorFile file{};
            for (Shot& shot : shots) file.Shots.push_back(std::move(shot));
            Store.SetFile(std::move(file));
        }

        auto Publish(std::string name, std::optional<CameraPath> path, std::string problem = {}) -> void
        {
            PathLibrary library{ *Paths.Share() };
            library.Files.insert_or_assign(std::move(name),
                PathFile{ .Path = path ? std::make_shared<const CameraPath>(std::move(*path)) : nullptr, .Problem = std::move(problem) });
            Paths.Publish(std::move(library));
        }

        auto Frame(double seconds) -> DirectorFrame
        {
            const DirectorInput input{ .Now = At(seconds), .Theater = Clock, .Actors = Actors, .IsFovIgnored = IsFovIgnored };
            const DirectorFrame frame{ Service.Update(input) };
            if (!IsReaderOn || Paths.GetAnswered() == Paths.GetAsked()) return frame;

            Paths.Answer(Paths.GetAsked());
            return Service.Update(input);
        }
    };

    // A folder of the test that goes away with it.
    struct PathDirectory
    {
        std::filesystem::path Path{ std::filesystem::temp_directory_path() / std::format("artemis_path_test_{}", steady_clock::now().time_since_epoch().count()) };

        PathDirectory()
        {
            std::filesystem::create_directories(Path);
        }

        ~PathDirectory()
        {
            std::error_code error{};
            std::filesystem::remove_all(Path, error);
        }

        auto Write(const std::string& name, std::string_view text) const -> void
        {
            std::ofstream stream{ Path / name, std::ios::binary | std::ios::trunc };
            stream << text;
        }
    };

    constexpr std::string_view k_ShortPath{ R"({"version": 1, "fps": 30, "space": "world", "samples": [[1, 2, 3, 90, -10], [2, 2, 3, 90, -10]]})" };
}

// --- The file of a path ---

TEST(DirectorPathTests, AFileOfAPathReadsWithItsFrameItsActorAndItsFieldOfView)
{
    const PathReading reading{ ParseCameraPath(
        R"({"version": 1, "fps": 24, "space": "actor", "actor": "Chika", "samples": [[3, 0.5, 1.2, 180, -5, 40], [3.1, 0.5, 1.2, -179, -5, 41]]})") };

    ASSERT_TRUE(reading.Path.has_value()) << reading.Problem;
    EXPECT_EQ(reading.Path->Space, PathSpace::Actor);
    EXPECT_EQ(reading.Path->Actor, "Chika");
    EXPECT_EQ(reading.Path->Fps, 24.0f);
    ASSERT_EQ(reading.Path->Samples.size(), 2u);
    EXPECT_NEAR(reading.Path->Samples[0].Eye.X, 3.0f, 1e-6f);
    EXPECT_NEAR(reading.Path->Samples[0].Pitch * k_DegreesPerRadian, -5.0f, 1e-4f);
    EXPECT_EQ(reading.Path->Samples[0].FovDegrees, 40.0f);

    // From 180 to -179 is one degree, not a turn.
    EXPECT_NEAR(reading.Path->Samples[1].Yaw * k_DegreesPerRadian, 181.0f, 1e-3f);
}

TEST(DirectorPathTests, ABrokenFileOfAPathGivesItsProblemAndNoPath)
{
    const std::vector<std::string_view> broken{
        "",
        "{",
        R"({"fps": 30, "space": "world", "samples": [[1, 2, 3, 0, 0]]})",
        R"({"version": 2, "fps": 30, "space": "world", "samples": [[1, 2, 3, 0, 0]]})",
        R"({"version": 1, "fps": 0, "space": "world", "samples": [[1, 2, 3, 0, 0]]})",
        R"({"version": 1, "fps": 30, "space": "room", "samples": [[1, 2, 3, 0, 0]]})",
        R"({"version": 1, "fps": 30, "space": "world", "samples": []})",
        R"({"version": 1, "fps": 30, "space": "world"})",
        R"({"version": 1, "fps": 30, "space": "world", "samples": [[1, 2, 3, 0]]})",
        R"({"version": 1, "fps": 30, "space": "world", "samples": [[1, 2, 3, 0, 0], [1, 2, 3, 0, 0, 50]]})",
        R"({"version": 1, "fps": 30, "space": "world", "samples": [[1, 2, 3, 0, 91]]})",
        R"({"version": 1, "fps": 30, "space": "world", "samples": [[1, 2, 3, 0, 0, 170]]})",
        R"({"version": 1, "fps": 30, "space": "world", "samples": [[1, 2, 1e30, 0, 0]]})",
        R"({"version": 1, "fps": 30, "space": "world", "samples": [[1, 2, "3", 0, 0]]})",
        R"({"version": 1, "fps": 30, "space": "world", "samples": [5]})",
    };

    for (const std::string_view text : broken)
    {
        const PathReading reading{ ParseCameraPath(text) };
        EXPECT_FALSE(reading.Path.has_value()) << text;
        EXPECT_FALSE(reading.Problem.empty()) << text;
    }
}

TEST(DirectorPathTests, APathGoesThroughItsSamplesAndStaysAtItsEnds)
{
    CameraPath path{ .Fps = 10.0f };
    for (const float x : { 0.0f, 1.0f, 4.0f, 2.0f }) path.Samples.push_back(CameraPose{ .Eye = Vec3{ x, 0.0f, 0.0f }, .FovDegrees = 40.0f + x });

    for (int index{ 0 }; index < 4; ++index)
    {
        const CameraPose pose{ SamplePath(path, index / 10.0) };
        EXPECT_NEAR(pose.Eye.X, path.Samples[static_cast<std::size_t>(index)].Eye.X, 1e-4f) << index;
        EXPECT_NEAR(*pose.FovDegrees, 40.0f + pose.Eye.X, 1e-3f) << index;
    }

    EXPECT_EQ(SamplePath(path, -1.0).Eye.X, 0.0f);
    EXPECT_EQ(SamplePath(path, 100.0).Eye.X, 2.0f);
    EXPECT_EQ(SamplePath(path, std::numeric_limits<double>::quiet_NaN()).Eye.X, 0.0f);
    EXPECT_NEAR(PathLength(path), 0.3, 1e-6);

    // One pose alone is a camera that stays.
    CameraPath single{ .Fps = 30.0f };
    single.Samples.push_back(CameraPose{ .Eye = Vec3{ 7.0f, 0.0f, 0.0f } });
    EXPECT_EQ(SamplePath(single, 3.0).Eye.X, 7.0f);
}

TEST(DirectorPathTests, TheCurveOfAPathHasNoStepsInItsSpeed)
{
    // A camera that speeds up, sampled 30 times a second and seen 240: between two frames its speed never jumps as it does with straight lines.
    CameraPath path{ .Fps = 30.0f };
    for (int index{ 0 }; index <= 60; ++index)
    {
        const float at{ static_cast<float>(index) / 30.0f };
        path.Samples.push_back(CameraPose{ .Eye = Vec3{ std::sin(at * 3.0f), 0.0f, 0.0f } });
    }

    float worst{ 0.0f };
    for (int frame{ 20 }; frame < 440; ++frame)
    {
        const auto x{ [&path](int index) { return SamplePath(path, index / 240.0).Eye.X; } };
        worst = (std::max)(worst, std::abs(x(frame + 1) - 2.0f * x(frame) + x(frame - 1)));
    }

    // The bend of the sine itself is 9 / 240^2 = 1.6e-4, and straight lines would have 1.2e-3 at every sample.
    EXPECT_LT(worst, 4e-4f);
}

TEST(DirectorPathTests, APoseOfAnActorGoesToItsPlaceAndItsHeading)
{
    const StageActor actor{ .Name = "Chika", .Position = Vec3{ 10.0f, 20.0f, 30.0f }, .YawDegrees = 90.0f };
    const CameraPose placed{ PlaceAtActor(CameraPose{ .Eye = Vec3{ 3.0f, 1.0f, 2.0f }, .Yaw = 180.0f * k_RadiansPerDegree, .Pitch = 0.1f, .FovDegrees = 45.0f }, actor) };

    // It faces +y: 3 ahead of it is +y, and 1 to its left is -x.
    EXPECT_NEAR(placed.Eye.X, 9.0f, 1e-4f);
    EXPECT_NEAR(placed.Eye.Y, 23.0f, 1e-4f);
    EXPECT_NEAR(placed.Eye.Z, 32.0f, 1e-4f);
    EXPECT_NEAR(placed.Yaw * k_DegreesPerRadian, 270.0f, 1e-3f);
    EXPECT_EQ(placed.Pitch, 0.1f);
    EXPECT_EQ(placed.FovDegrees, 45.0f);
}

TEST(DirectorPathTests, TheNameOfAPathNeverLeavesItsFolder)
{
    for (const std::string_view name : { "chika_3", "Chika dance", "a.b" }) EXPECT_TRUE(IsPathName(name)) << name;
    for (const std::string_view name : { "", ".", "..", "..\\x", "a/b", "a\\b", "C:x", "a|b", "x.", " x", "x ", "a*b", "a\nb" }) EXPECT_FALSE(IsPathName(name)) << name;
    EXPECT_FALSE(IsPathName(std::string(65, 'a')));
}

// --- The folder ---

TEST(DirectorPathTests, TheFolderKeepsTheLastGoodPathOfAFileThatBreaksOrGoes)
{
    const PathDirectory folder{};
    folder.Write("one.json", k_ShortPath);
    folder.Write("two.json", k_ShortPath);
    folder.Write("notes.txt", "x");

    PathFolder reader{};
    const std::set<std::string> wanted{ "one", "ghost" };
    const std::optional<PathLibrary> first{ reader.Read(folder.Path, wanted) };
    ASSERT_TRUE(first.has_value());
    EXPECT_EQ(first->Names, (std::vector<std::string>{ "one", "two" }));
    ASSERT_EQ(first->Files.size(), 2u);
    ASSERT_TRUE(first->Files.at("one").Path);
    EXPECT_TRUE(first->Files.at("one").Problem.empty());
    EXPECT_FALSE(first->Files.at("ghost").Path);
    EXPECT_FALSE(first->Files.at("ghost").Problem.empty());

    // Nothing changed.
    EXPECT_FALSE(reader.Read(folder.Path, wanted).has_value());

    folder.Write("one.json", "{ broken");
    const std::optional<PathLibrary> broken{ reader.Read(folder.Path, wanted) };
    ASSERT_TRUE(broken.has_value());
    EXPECT_EQ(broken->Files.at("one").Path, first->Files.at("one").Path);
    EXPECT_FALSE(broken->Files.at("one").Problem.empty());

    std::filesystem::remove(folder.Path / "one.json");
    const std::optional<PathLibrary> gone{ reader.Read(folder.Path, wanted) };
    ASSERT_TRUE(gone.has_value());
    EXPECT_TRUE(gone->Files.at("one").Path);
    EXPECT_FALSE(gone->Files.at("one").Problem.empty());

    folder.Write("one.json", k_ShortPath);
    const std::optional<PathLibrary> back{ reader.Read(folder.Path, wanted) };
    ASSERT_TRUE(back.has_value());
    EXPECT_TRUE(back->Files.at("one").Problem.empty());

    // One that nobody wants is forgotten.
    const std::optional<PathLibrary> none{ reader.Read(folder.Path, {}) };
    ASSERT_TRUE(none.has_value());
    EXPECT_TRUE(none->Files.empty());
}

TEST(DirectorPathTests, ANameThatIsNotUtf8IsAProblemOfItsFileOnly)
{
    const PathDirectory folder{};
    folder.Write("one.json", k_ShortPath);

    PathFolder reader{};
    const std::set<std::string> wanted{ "c\xE1mara", "one" };
    const std::optional<PathLibrary> library{ reader.Read(folder.Path, wanted) };
    ASSERT_TRUE(library.has_value());
    EXPECT_TRUE(library->Files.at("one").Path);
    EXPECT_FALSE(library->Files.at("c\xE1mara").Problem.empty());
    EXPECT_FALSE(reader.Read(folder.Path, wanted).has_value());
}

TEST(DirectorPathTests, AQuestionWakesTheReaderAndIsAnsweredOnlyByALaterLook)
{
    PathStore store{};
    EXPECT_EQ(store.GetAnswered(), store.GetAsked());

    const auto start{ steady_clock::now() };
    std::jthread reader{ [&store](std::stop_token stop)
    {
        while (!stop.stop_requested())
        {
            const std::uint64_t question{ store.GetAsked() };
            store.Answer(question);
            store.WaitForQuestion(stop, question, std::chrono::seconds{ 30 });
        }
    } };
    for (int index{ 0 }; index < 3; ++index)
    {
        const std::uint64_t question{ store.Ask() };
        while (store.GetAnswered() < question && steady_clock::now() - start < std::chrono::seconds{ 20 }) std::this_thread::yield();
        EXPECT_GE(store.GetAnswered(), question);
    }
    reader.request_stop();
    reader.join();
    EXPECT_LT(steady_clock::now() - start, std::chrono::seconds{ 20 });

    store.Answer(1);
    EXPECT_EQ(store.GetAnswered(), 3u);
}

// --- The file of the director ---

TEST(DirectorPathTests, AFileWithoutPathsLoadsTheSameAndLosesNothingWhenItIsSaved)
{
    const ParsedDirector parsed{ ParseDirectorFile(k_OldFile) };
    EXPECT_EQ(parsed.Skipped, 0u);
    EXPECT_EQ(parsed.DroppedIds, 0u);
    ASSERT_EQ(parsed.File.Shots.size(), 5u);
    for (const Shot& shot : parsed.File.Shots)
    {
        EXPECT_FALSE(shot.Path.has_value());
        EXPECT_FALSE(shot.FovDegrees.has_value());
    }

    EXPECT_EQ(LinesOf(FormatDirectorFile(parsed.File)), LinesOf(k_OldFile));
}

TEST(DirectorPathTests, TheLinesOfAPathGoAroundAndTheShotStaysOneAnOldArtemisReads)
{
    DirectorFile file{ ParseDirectorFile(k_OldFile).File };
    file.Shots[1].Path = ShotPath{ .File = "chika 2", .Actor = "Chika", .FromSeconds = 1.0 / 3.0 };
    file.Shots[1].FovDegrees = 37.3f;
    file.Shots[2].Path = ShotPath{ .File = "chika_3" };

    const std::string text{ FormatDirectorFile(file) };
    const ParsedDirector parsed{ ParseDirectorFile(text) };
    EXPECT_EQ(parsed.Skipped, 0u);
    EXPECT_EQ(parsed.File.Shots[1].Path, file.Shots[1].Path);
    EXPECT_EQ(parsed.File.Shots[1].FovDegrees, file.Shots[1].FovDegrees);
    EXPECT_EQ(parsed.File.Shots[2].Path, file.Shots[2].Path);
    EXPECT_EQ(FormatDirectorFile(parsed.File), text);

    // Without the lines it does not know, the file is the old one: every shot is still there.
    std::vector<std::string> known{ LinesOf(text) };
    std::erase_if(known, [](const std::string& line) { return line.starts_with("path|") || line.starts_with("fov|"); });
    EXPECT_EQ(known, LinesOf(k_OldFile));
}

TEST(DirectorPathTests, ABadLineOfAPathIsCountedAndItsShotStays)
{
    const std::string base{ "version 2\nshot|1|fixed|A|on|s 3|1 2 3|0 0\nshot|2|orbit|B|on|s 3|1 2 3|1 1 0 6\nshot|3|pov|C|on|s 3\n" };
    const std::vector<std::string_view> bad{ "path|1|x|-", "path|1|..|-|0", "path|1|a/b|-|0", "path|1||-|0", "path|1|x|-|-1", "path|1|x|-|nan", "path|9|x|-|0", "path|2|x|-|0",
        "path|z|x|-|0", "fov|1|0", "fov|1|179", "fov|1|", "fov|3|50", "fov|1|50|2", "path" };

    for (const std::string_view line : bad)
    {
        const ParsedDirector parsed{ ParseDirectorFile(base + std::string{ line } + "\n") };
        EXPECT_EQ(parsed.Skipped, 1u) << line;
        ASSERT_EQ(parsed.File.Shots.size(), 3u) << line;
        for (const Shot& shot : parsed.File.Shots) EXPECT_TRUE(!shot.Path && !shot.FovDegrees) << line;
    }

    // The second line of the same thing is the one left out.
    const ParsedDirector twice{ ParseDirectorFile(base + "path|1|x|-|0\npath|1|y|-|0\nfov|1|50\nfov|1|60\n") };
    EXPECT_EQ(twice.Skipped, 2u);
    EXPECT_EQ(twice.File.Shots[0].Path->File, "x");
    EXPECT_EQ(twice.File.Shots[0].FovDegrees, 50.0f);
}

TEST(DirectorPathTests, TheFirstSaveOverAFileWithoutPathsKeepsACopyOnce)
{
    const PathDirectory folder{};
    std::filesystem::create_directories(folder.Path / "Director");
    const std::filesystem::path path{ folder.Path / "Director" / "arena.txt" };
    std::ofstream{ path, std::ios::binary } << k_OldFile;

    PathRig rig{};
    rig.Store.SetMapName("arena");
    rig.Service.Persist(folder.Path.string());
    ASSERT_EQ(rig.Store.CopyFile().Shots.size(), 5u);

    const auto rename{ [&rig](std::string name)
    {
        rig.Store.Edit([&name](DirectorFile& file) {
            file.Shots[0].Name = name;
            return true;
        });
    } };
    rename("first");
    rig.Service.Persist(folder.Path.string());
    rename("second");
    rig.Service.Persist(folder.Path.string());

    const auto read{ [](const std::filesystem::path& file)
    {
        std::ifstream stream{ file, std::ios::binary };
        return std::string{ std::istreambuf_iterator<char>{ stream }, std::istreambuf_iterator<char>{} };
    } };
    EXPECT_EQ(read(folder.Path / "Director" / "arena.txt.cam.bak"), k_OldFile);
    EXPECT_TRUE(read(path).contains("second"));
}

// --- The playback ---

TEST(DirectorPathTests, AShotGoesAlongItsFileFromItsSecondAndGivesItsFieldOfView)
{
    PathRig rig{};
    rig.Publish("line", LinePath(PathSpace::World, 20.0));
    rig.Give({ PathShot(1, "line", 5.0f, 2.0) });
    rig.Store.RequestTogglePlay();

    const DirectorFrame first{ rig.Frame(0.0) };
    ASSERT_TRUE(first.HasShot);
    EXPECT_NEAR(first.Eye.X, 2.0f, 1e-3f);
    EXPECT_NEAR(*first.FovDegrees, 48.0f, 1e-3f);

    const DirectorFrame later{ rig.Frame(1.25) };
    EXPECT_NEAR(later.Eye.X, 3.25f, 1e-3f);
    EXPECT_NEAR(later.Yaw * k_DegreesPerRadian, 3.25f, 1e-3f);

    // The one of the shot wins over the one of the file.
    rig.Store.Edit([](DirectorFile& file) {
        file.Shots[0].FovDegrees = 60.0f;
        return true;
    });
    rig.IsFovIgnored = true;
    EXPECT_EQ(rig.Frame(1.5).FovDegrees, 60.0f);
    EXPECT_TRUE(rig.Store.GetStatus().IsFovIgnored);
}

TEST(DirectorPathTests, ARetakeOfAPathIsTheCurveOfItsSecondsAtAnyFrameRate)
{
    const CameraPath path{ LinePath(PathSpace::World, 20.0) };
    const auto take{ [&path](double step)
    {
        PathRig rig{};
        rig.Publish("line", LinePath(PathSpace::World, 20.0));
        rig.Give({ PathShot(1, "line", 4.0f) });
        rig.Store.RequestRetake(1);

        DirectorFrame frame{};
        for (double now{ 0.0 }; now < 3.0; now += step)
        {
            // In every frame it is the pose of the file at the second of the shot, and nothing else.
            frame = rig.Frame(now);
            const CameraPose expected{ SamplePath(path, rig.Store.GetStatus().ElapsedSeconds) };
            EXPECT_NEAR(frame.Eye.X, expected.Eye.X, 1e-4f) << now;
            EXPECT_NEAR(frame.Yaw, expected.Yaw, 1e-5f) << now;
        }
        EXPECT_EQ(rig.Store.GetStatus().Cue, CuePhase::Running);
        const float seconds{ rig.Store.GetStatus().ElapsedSeconds };
        EXPECT_NEAR(frame.Eye.X, seconds, 2e-3f);

        for (double now{ 3.0 }; now < 8.0; now += step) frame = rig.Frame(now);
        EXPECT_EQ(rig.Store.GetStatus().Cue, CuePhase::Done);
        return frame.Eye.X;
    } };

    EXPECT_NEAR(take(1.0 / 60.0), 4.0f, 1e-3f);
    EXPECT_NEAR(take(1.0 / 37.0), 4.0f, 1e-3f);
}

TEST(DirectorPathTests, AShotWaitsAtItsStartForItsFileButNotForever)
{
    PathRig rig{};
    rig.Give({ PathShot(1, "line", 5.0f), PathShot(2, "", 5.0f) });
    rig.Store.RequestTogglePlay();

    EXPECT_FALSE(rig.Frame(0.0).HasShot);
    EXPECT_FALSE(rig.Frame(3.0).HasShot);
    EXPECT_FALSE(rig.Store.GetStatus().MoveProblem.empty());

    // It comes at 4 s, and the shot starts then.
    rig.Publish("line", LinePath(PathSpace::World, 20.0));
    EXPECT_NEAR(rig.Frame(4.0).Eye.X, 0.0f, 1e-4f);
    EXPECT_NEAR(rig.Frame(4.5).Eye.X, 0.5f, 1e-3f);

    // Without an answer of the reader the time of the shot goes on after k_PathWaitSeconds, so the sequence does not stop.
    PathRig silent{};
    silent.IsReaderOn = false;
    silent.Give({ PathShot(1, "line", 5.0f), PathShot(2, "", 5.0f) });
    silent.Store.RequestTogglePlay();
    double now{ 0.0 };
    for (; now < k_PathWaitSeconds + 6.0; now += 0.25) silent.Frame(now);
    EXPECT_EQ(silent.Store.GetStatus().ShotId, 2u);
}

TEST(DirectorPathTests, AFileThatCannotBeReadKeepsTheLastPoseAndSaysWhy)
{
    PathRig rig{};
    rig.Publish("line", std::nullopt, "it has no samples");
    rig.Give({ PathShot(1, "", 2.0f), PathShot(2, "line", 5.0f), PathShot(3, "", 5.0f) });
    rig.Store.RequestTogglePlay();
    rig.Frame(0.0);

    const DirectorFrame kept{ rig.Frame(2.5) };
    EXPECT_FALSE(kept.HasShot);
    EXPECT_TRUE(kept.IsKept);
    EXPECT_EQ(kept.Eye.X, -5.0f);
    EXPECT_TRUE(rig.Store.GetStatus().MoveProblem.contains("it has no samples"));

    // Its time goes on.
    for (double now{ 3.0 }; now < 8.0; now += 0.5) rig.Frame(now);
    EXPECT_EQ(rig.Store.GetStatus().ShotId, 3u);
}

TEST(DirectorPathTests, AFileThatChangesDoesNotChangeTheShotThatPlays)
{
    PathRig rig{};
    rig.Publish("line", LinePath(PathSpace::World, 20.0));
    rig.Give({ PathShot(1, "line", 10.0f) });
    rig.Store.RequestTogglePlay();
    rig.Frame(0.0);

    CameraPath other{ .Fps = 10.0f };
    other.Samples.push_back(CameraPose{ .Eye = Vec3{ 100.0f, 0.0f, 0.0f } });
    rig.Publish("line", other);
    EXPECT_NEAR(rig.Frame(1.0).Eye.X, 1.0f, 1e-3f);

    // The next take has the new one.
    rig.Store.RequestRetake(1);
    EXPECT_EQ(rig.Frame(2.0).Eye.X, 100.0f);
}

TEST(DirectorPathTests, ATakeNeverStartsWithAFileThatWasNotLookedAtAgain)
{
    PathRig rig{};
    rig.Publish("line", LinePath(PathSpace::World, 20.0));
    rig.Give({ PathShot(1, "line", 10.0f) });
    rig.IsReaderOn = false;
    rig.Store.RequestRetake(1);

    // The one there is may be old: it waits for the reader, and takes what it found.
    EXPECT_FALSE(rig.Frame(0.0).HasShot);
    EXPECT_TRUE(rig.Store.GetStatus().MoveProblem.contains("being read"));
    CameraPath other{ .Fps = 10.0f };
    other.Samples.push_back(CameraPose{ .Eye = Vec3{ 100.0f, 0.0f, 0.0f } });
    rig.Publish("line", other);
    rig.Paths.Answer(rig.Paths.GetAsked());
    EXPECT_EQ(rig.Frame(0.1).Eye.X, 100.0f);
}

TEST(DirectorPathTests, AFileChosenWhileTheShotPlaysDoesNotStartItAgain)
{
    PathRig rig{};
    rig.Publish("line", LinePath(PathSpace::World, 20.0));
    rig.Give({ PathShot(1, "line", 3.0f) });
    rig.Store.RequestRetake(1);
    rig.Frame(0.0);
    rig.Frame(1.0);
    EXPECT_NEAR(rig.Frame(3.0).Eye.X, 2.0f, 1e-3f);

    const auto choose{ [&rig](std::string name)
    {
        rig.Store.Edit([&name](DirectorFile& file) {
            file.Shots[0].Path->File = name;
            return true;
        });
    } };
    choose("other");
    EXPECT_TRUE(rig.Frame(3.2).IsKept);
    CameraPath other{ LinePath(PathSpace::World, 20.0) };
    for (CameraPose& pose : other.Samples) pose.Eye.Y = 7.0f;
    rig.Publish("other", other);
    const DirectorFrame frame{ rig.Frame(3.5) };
    EXPECT_NEAR(frame.Eye.X, 2.5f, 1e-3f);
    EXPECT_NEAR(frame.Eye.Y, 7.0f, 1e-4f);

    // Also after the end of a retake, at its last second.
    rig.Frame(6.0);
    ASSERT_EQ(rig.Store.GetStatus().Cue, CuePhase::Done);
    choose("line");
    const DirectorFrame done{ rig.Frame(6.1) };
    EXPECT_NEAR(done.Eye.X, 3.0f, 1e-3f);
    EXPECT_NEAR(done.Eye.Y, 0.0f, 1e-4f);
}

TEST(DirectorPathTests, WithAStartTheClockOfTheTheaterIsHeldUntilTheFileComes)
{
    PathRig rig{};
    rig.IsReaderOn = false;
    Shot shot{ PathShot(1, "line", 5.0f) };
    shot.Mark.StartSeconds = 12.0;
    rig.Give({ shot });
    rig.Clock = TheaterShownClock{ .Load = 1, .Seconds = 3.0, .Length = 60.0 };
    rig.Store.RequestTogglePlay();

    // The theater does what the hold says, and the file takes 2 s to come.
    double now{ 0.0 };
    const auto step{ [&rig, &now]()
    {
        const DirectorFrame frame{ rig.Frame(now) };
        now += 0.1;
        if (!frame.Hold) return frame;

        if (rig.Clock.HoldSerial != frame.Hold->Serial) rig.Clock.Seconds = frame.Hold->StartSeconds;
        else if (!frame.Hold->IsStill) rig.Clock.Seconds += 0.1;
        rig.Clock.HoldSerial = frame.Hold->Serial;
        return frame;
    } };
    for (int index{ 0 }; index < 20; ++index)
    {
        const DirectorFrame frame{ step() };
        ASSERT_TRUE(frame.Hold.has_value());
        EXPECT_TRUE(frame.Hold->IsStill);
        EXPECT_FALSE(frame.HasShot);
    }
    EXPECT_EQ(rig.Clock.Seconds, 12.0);

    rig.Publish("line", LinePath(PathSpace::World, 20.0));
    rig.Paths.Answer(rig.Paths.GetAsked());
    EXPECT_NEAR(step().Eye.X, 0.0f, 1e-4f);

    // Then the still second, and the camera goes with the ghosts.
    for (int index{ 0 }; index < 30; ++index)
    {
        const double shown{ rig.Clock.Seconds };
        EXPECT_NEAR(step().Eye.X, shown - 12.0, 1e-3) << index;
    }
    EXPECT_GT(rig.Clock.Seconds, 13.0);
}

TEST(DirectorPathTests, APathOfAnActorFollowsItsPlaceAndSaysWhenItIsNotThere)
{
    PathRig rig{};
    rig.Publish("line", LinePath(PathSpace::Actor, 20.0, "Chika"));
    rig.Give({ PathShot(1, "line", 60.0f) });
    rig.Store.RequestTogglePlay();

    EXPECT_FALSE(rig.Frame(0.0).HasShot);
    EXPECT_TRUE(rig.Store.GetStatus().MoveProblem.contains("Chika"));

    // The time went on without it.
    rig.Actors = { StageActor{ .Name = "Other" }, StageActor{ .Name = "Chika", .Position = Vec3{ 10.0f, 20.0f, 30.0f }, .YawDegrees = 90.0f } };
    const DirectorFrame frame{ rig.Frame(2.0) };
    ASSERT_TRUE(frame.HasShot);
    EXPECT_NEAR(frame.Eye.X, 10.0f, 1e-3f);
    EXPECT_NEAR(frame.Eye.Y, 22.0f, 1e-3f);
    EXPECT_NEAR(frame.Eye.Z, 31.0f, 1e-3f);
    EXPECT_NEAR(frame.Yaw * k_DegreesPerRadian, 92.0f, 1e-3f);
    EXPECT_TRUE(rig.Store.GetStatus().MoveProblem.empty());

    // The actor of the shot wins over the one of the file, and two with a name are said.
    rig.Store.Edit([](DirectorFile& file) {
        file.Shots[0].Path->Actor = "Other";
        return true;
    });
    EXPECT_NEAR(rig.Frame(3.0).Eye.X, 3.0f, 1e-3f);
    rig.Actors.push_back(StageActor{ .Name = "Other", .Position = Vec3{ 50.0f, 0.0f, 0.0f } });
    EXPECT_NEAR(rig.Frame(4.0).Eye.X, 4.0f, 1e-3f);
    EXPECT_FALSE(rig.Store.GetStatus().MoveProblem.empty());
}

TEST(DirectorPathTests, ThePoseOfAPathIsKeptBetweenShotsWithItsFieldOfView)
{
    PathRig rig{};
    rig.Publish("line", LinePath(PathSpace::World, 20.0));
    rig.Give({ PathShot(1, "line", 2.0f), PathShot(2, "none", 5.0f) });
    rig.Store.RequestTogglePlay();
    rig.Frame(0.0);
    rig.Frame(1.9);

    const DirectorFrame kept{ rig.Frame(2.1) };
    EXPECT_TRUE(kept.IsKept);
    EXPECT_NEAR(kept.Eye.X, 1.9f, 1e-3f);
    EXPECT_NEAR(kept.FovDegrees.value_or(0.0f), 48.1f, 1e-3f);
}