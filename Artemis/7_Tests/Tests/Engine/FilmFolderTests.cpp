#include <gtest/gtest.h>
#include <process.h>

import Common.Log.System;
import Services.Settings.State;
import Engine.Base.Film.State;
import Engine.Base.Memory.State;
import Engine.Base.Memory.System;
import Engine.Match.Type;
import Engine.Match.State;
import Engine.Match.System;
import Tests.Support.Log;
import std;

// The folder of films of MCC (BOT4), over temporary folders: the film that is asked for ends in it with the date of now, every film of the user MCC could
// delete has a copy, and nothing of the user is ever deleted or changed. Then the service that joins it with the opening.

namespace
{
    using Common::Log::System::Log;
    using Engine::Base::Film::State::FilmSpeedStore;
    using Engine::Base::Memory::State::PresentBeatStore;
    using Engine::Base::Memory::System::AOBService;
    using Engine::Base::Memory::System::MemoryReaderService;
    using Engine::Match::State::FilmOpenStore;
    using Engine::Match::State::FilmQueueStore;
    using Engine::Match::State::LobbyOpenStore;
    using Engine::Match::System::FilmFolderService;
    using Engine::Match::System::FilmOpenService;
    using Engine::Match::System::FilmProbeService;
    using Engine::Match::System::FilmQueueService;
    using Engine::Match::System::FilmStallService;
    using Engine::Match::System::HostLookService;
    using Engine::Match::System::LobbyProbeService;
    using Engine::Match::Type::FilmFolder::FilmFile;
    using Engine::Match::Type::FilmFolder::FilmFolders;
    using Engine::Match::Type::FilmQueue::FilmJob;
    using Engine::Match::Type::FilmQueue::FilmJobState;
    using Engine::Match::Type::FilmQueue::FilmQueueRequest;
    using Engine::Match::Type::FilmQueue::FilmSight;
    using Engine::Match::Type::FilmStall::FrameBeats;
    using Engine::Match::Type::FilmStall::WindowSight;
    using Engine::Match::Type::LobbyOpen::LobbyOpenProblem;
    using Engine::Match::Type::LobbyOpen::LobbyOpenState;
    using Engine::Match::Type::LobbyOpen::LobbyOpenTarget;
    using Services::Settings::State::SettingsStore;
    using Tests::Support::Log::CollectingSink;

    using std::chrono::hours;
    using std::chrono::seconds;
    using std::chrono::steady_clock;
    using std::filesystem::file_time_type;
    using std::filesystem::path;

    class FilmFolderTests : public testing::Test
    {
    protected:
        CollectingSink m_Sink{};
        Log m_Log{ m_Sink };
        FilmFolderService m_Service{ m_Log };
        path m_Root{};
        FilmFolders m_Folders{};

        auto SetUp() -> void override
        {
            const std::string test{ testing::UnitTest::GetInstance()->current_test_info()->name() };
            m_Root = std::filesystem::temp_directory_path() / std::format("artemis_film_folder_{}_{}", _getpid(), test);
            std::filesystem::remove_all(m_Root);

            m_Folders = FilmFolders{ .Movie = m_Root / "Movie", .Autosave = m_Root / "autosave", .Backup = m_Root / "FilmBackup",
                .List = m_Root / "film_copies.txt" };
            std::filesystem::create_directories(m_Folders.Movie);
            std::filesystem::create_directories(m_Folders.Autosave);
            std::filesystem::create_directories(m_Root / "Other");
        }

        auto TearDown() -> void override
        {
            std::error_code error{};
            std::filesystem::remove_all(m_Root, error);
        }

        // Writes a film whose content is its name, that many hours old.
        static auto MakeFilm(const path& file, int age) -> path
        {
            std::ofstream{ file, std::ios::binary } << "_blf" << file.filename().string();
            std::filesystem::last_write_time(file, file_time_type::clock::now() - hours{ age });
            return file;
        }

        // Fills the folder of MCC with user_0.mov, the newest, to the oldest one.
        auto MakeUserFilms(int count) -> void
        {
            for (int i = 0; i < count; ++i) MakeFilm(m_Folders.Movie / std::format("user_{}.mov", i), i + 1);
        }

        static auto Read(const path& file) -> std::string
        {
            std::ifstream input{ file, std::ios::binary };
            return std::string{ std::istreambuf_iterator<char>{ input }, std::istreambuf_iterator<char>{} };
        }

        static auto CountFiles(const path& folder) -> std::size_t
        {
            if (!std::filesystem::exists(folder)) return 0;
            return static_cast<std::size_t>(std::ranges::distance(std::filesystem::directory_iterator{ folder }));
        }

        // Checks that no film of the user was lost or changed.
        auto ExpectUserFilms(int count) -> void
        {
            for (int i = 0; i < count; ++i)
            {
                const std::string name{ std::format("user_{}.mov", i) };
                EXPECT_EQ(Read(m_Folders.Movie / name), "_blf" + name);
            }
        }
    };
}

TEST_F(FilmFolderTests, CopiesAFilmFromAnotherFolderWithTheDateOfNow)
{
    const path film{ MakeFilm(m_Root / "Other" / "my film.mov", 500) };
    const file_time_type before{ std::filesystem::last_write_time(film) };

    const auto name{ m_Service.Prepare(m_Folders, film) };
    ASSERT_TRUE(name.has_value()) << name.error();
    EXPECT_TRUE(name->starts_with("artemis_my_film_") && name->ends_with(".mov")) << *name;
    EXPECT_EQ(Read(m_Folders.Movie / *name), Read(film));
    EXPECT_LT(file_time_type::clock::now() - std::filesystem::last_write_time(m_Folders.Movie / *name), hours{ 1 });
    EXPECT_EQ(std::filesystem::last_write_time(film), before);

    // The same film again takes the same copy.
    EXPECT_EQ(m_Service.Prepare(m_Folders, film), name);
    EXPECT_EQ(CountFiles(m_Folders.Movie), 1u);
}

TEST_F(FilmFolderTests, AFilmWithTheNameOfTheAutosaveIsCopiedAsOneOfTheTheater)
{
    const path film{ MakeFilm(m_Root / "Other" / "asq_1.film", 500) };
    const auto name{ m_Service.Prepare(m_Folders, film) };
    ASSERT_TRUE(name.has_value()) << name.error();
    EXPECT_TRUE(name->starts_with("artemis_asq_1_") && name->ends_with(".mov")) << *name;
    EXPECT_EQ(Read(m_Folders.Movie / *name), "_blfasq_1.film");

    // The Theater does not list one that was put in its folder with that name.
    const auto other{ m_Service.Prepare(m_Folders, MakeFilm(m_Folders.Movie / "ASQ_2.FILM", 1)) };
    ASSERT_TRUE(other.has_value()) << other.error();
    EXPECT_TRUE(other->starts_with("artemis_ASQ_2_") && other->ends_with(".mov")) << *other;
    EXPECT_TRUE(std::filesystem::exists(m_Folders.Movie / "ASQ_2.FILM"));
}

TEST_F(FilmFolderTests, AFilmMccMovedFromAutosaveMeanwhileIsTakenFromWhereItIs)
{
    MakeFilm(m_Folders.Movie / "asq_1.mov", 1);
    EXPECT_EQ(m_Service.Prepare(m_Folders, m_Folders.Autosave / "asq_1.film"), "asq_1.mov");
    EXPECT_FALSE(m_Service.Prepare(m_Folders, m_Root / "Other" / "asq_1.film").has_value());
    EXPECT_FALSE(m_Service.Prepare(m_Folders, m_Folders.Autosave / "asq_2.film").has_value());

    // And if it was deleted later, from its backup.
    this->MakeUserFilms(12);
    MakeFilm(m_Folders.Movie / "asq_1.mov", 900);
    ASSERT_TRUE(m_Service.Prepare(m_Folders, MakeFilm(m_Root / "Other" / "new.mov", 0)).has_value());
    std::filesystem::remove(m_Folders.Movie / "asq_1.mov");
    const auto name{ m_Service.Prepare(m_Folders, m_Folders.Autosave / "asq_1.film") };
    ASSERT_TRUE(name.has_value()) << name.error();
    EXPECT_EQ(Read(m_Folders.Movie / *name), "_blfasq_1.mov");
}

TEST_F(FilmFolderTests, OpensAFilmOfTheFolderWithoutACopy)
{
    this->MakeUserFilms(5);
    EXPECT_EQ(m_Service.Prepare(m_Folders, m_Folders.Movie / "user_3.mov"), "user_3.mov");
    EXPECT_EQ(CountFiles(m_Folders.Movie), 5u);
    EXPECT_EQ(CountFiles(m_Folders.Backup), 0u);
}

TEST_F(FilmFolderTests, KeepsEveryFilmMccCouldDelete)
{
    this->MakeUserFilms(14);
    const auto name{ m_Service.Prepare(m_Folders, MakeFilm(m_Root / "Other" / "new.mov", 0)) };
    ASSERT_TRUE(name.has_value()) << name.error();

    // Eleven are safe, and one of them is the copy.
    for (int i = 10; i < 14; ++i)
    {
        const std::string film{ std::format("user_{}.mov", i) };
        EXPECT_EQ(Read(m_Folders.Backup / film), "_blf" + film);
        EXPECT_EQ(std::filesystem::last_write_time(m_Folders.Backup / film), std::filesystem::last_write_time(m_Folders.Movie / film));
    }
    this->ExpectUserFilms(14);

    // A second time it keeps nothing twice.
    const std::size_t count{ CountFiles(m_Folders.Backup) };
    ASSERT_TRUE(m_Service.Prepare(m_Folders, m_Root / "Other" / "new.mov").has_value());
    EXPECT_EQ(CountFiles(m_Folders.Backup), count);
}

TEST_F(FilmFolderTests, KeepsTheNewFilmsOfTheLastMatchesToo)
{
    this->MakeUserFilms(10);
    MakeFilm(m_Folders.Autosave / "last.film", 900);
    ASSERT_TRUE(m_Service.Prepare(m_Folders, MakeFilm(m_Root / "Other" / "new.mov", 0)).has_value());
    EXPECT_EQ(Read(m_Folders.Backup / "last.film"), "_blflast.film");
}

TEST_F(FilmFolderTests, AnOldFilmOfTheFolderIsOpenedFromACopy)
{
    this->MakeUserFilms(14);
    const auto name{ m_Service.Prepare(m_Folders, m_Folders.Movie / "user_13.mov") };
    ASSERT_TRUE(name.has_value()) << name.error();
    EXPECT_TRUE(name->starts_with("artemis_user_13_")) << *name;
    EXPECT_EQ(Read(m_Folders.Movie / *name), "_blfuser_13.mov");
    EXPECT_EQ(Read(m_Folders.Backup / "user_13.mov"), "_blfuser_13.mov");
    this->ExpectUserFilms(14);
}

TEST_F(FilmFolderTests, TwoFilmsWithTheSameNameAreBothKept)
{
    this->MakeUserFilms(14);
    std::filesystem::create_directories(m_Folders.Backup);
    MakeFilm(m_Folders.Backup / "user_13.mov", 2000);
    ASSERT_TRUE(m_Service.Prepare(m_Folders, m_Folders.Movie / "user_0.mov").has_value());
    EXPECT_EQ(Read(m_Folders.Backup / "user_13_2.mov"), "_blfuser_13.mov");
}

TEST_F(FilmFolderTests, DeletesOnlyTheCopiesItMade)
{
    this->MakeUserFilms(3);
    MakeFilm(m_Folders.Movie / "artemis_by_hand.mov", 1);
    const auto first{ m_Service.Prepare(m_Folders, MakeFilm(m_Root / "Other" / "first.mov", 0)) };
    ASSERT_TRUE(first.has_value());
    const auto second{ m_Service.Prepare(m_Folders, MakeFilm(m_Root / "Other" / "second.mov", 0)) };
    ASSERT_TRUE(second.has_value());
    EXPECT_FALSE(std::filesystem::exists(m_Folders.Movie / *first));

    // A file of the user with the name of a copy is not the copy.
    std::ofstream{ m_Folders.Movie / *second, std::ios::binary } << "_blf something else";
    m_Service.RemoveCopies(m_Folders, {});
    EXPECT_TRUE(std::filesystem::exists(m_Folders.Movie / *second));
    EXPECT_TRUE(std::filesystem::exists(m_Folders.Movie / "artemis_by_hand.mov"));
    this->ExpectUserFilms(3);
}

TEST_F(FilmFolderTests, AListThatNamesAnotherFolderDeletesNothing)
{
    MakeFilm(m_Root / "Other" / "mine.mov", 0);
    const auto size{ std::filesystem::file_size(m_Root / "Other" / "mine.mov") };
    this->MakeUserFilms(1);
    std::ofstream{ m_Folders.List } << size << " ..\\Other\\mine.mov\n" << size << " artemis_\\..\\..\\Other\\mine.mov\n"
        << std::filesystem::file_size(m_Folders.Movie / "user_0.mov") << " user_0.mov\n";
    m_Service.RemoveCopies(m_Folders, {});
    EXPECT_TRUE(std::filesystem::exists(m_Root / "Other" / "mine.mov"));
    this->ExpectUserFilms(1);
}

TEST_F(FilmFolderTests, RefusesWhatIsNotAFilm)
{
    std::ofstream{ m_Root / "Other" / "text.mov" } << "hello";
    MakeFilm(m_Root / "Other" / "film.txt", 0);
    EXPECT_FALSE(m_Service.Prepare(m_Folders, m_Root / "Other" / "text.mov").has_value());
    EXPECT_FALSE(m_Service.Prepare(m_Folders, m_Root / "Other" / "film.txt").has_value());
    EXPECT_FALSE(m_Service.Prepare(m_Folders, m_Root / "Other" / "nothing.mov").has_value());
    EXPECT_FALSE(m_Service.Prepare(m_Folders, "relative.mov").has_value());
    EXPECT_FALSE(m_Service.Prepare(m_Folders, m_Root / "Other").has_value());
    EXPECT_EQ(CountFiles(m_Folders.Movie), 0u);
}

TEST_F(FilmFolderTests, WithoutTheBackupItRefuses)
{
    this->MakeUserFilms(14);
    // A file in the place of the folder: nothing can be kept in it.
    std::ofstream{ m_Folders.Backup } << "x";
    EXPECT_FALSE(m_Service.Prepare(m_Folders, m_Folders.Movie / "user_0.mov").has_value());
    this->ExpectUserFilms(14);
}

TEST_F(FilmFolderTests, WithoutTheFolderOfMccItRefuses)
{
    std::filesystem::remove_all(m_Folders.Movie);
    EXPECT_FALSE(m_Service.Prepare(m_Folders, MakeFilm(m_Root / "Other" / "new.mov", 0)).has_value());
}

TEST(FilmFolderDangerTests, LooksAtBothDates)
{
    const auto now{ file_time_type::clock::now() };
    std::vector<FilmFile> files{};
    for (int i = 0; i < 4; ++i) files.push_back({ .Path = std::format("{}", i), .WriteTime = now - hours{ i }, .CreationTime = now - hours{ i } });
    // The newest one to be written is the first one that was created.
    files[0].CreationTime = now - hours{ 100 };

    EXPECT_EQ(FilmFolderService::FindInDanger(files, 4), std::vector<path>{});
    EXPECT_EQ(FilmFolderService::FindInDanger(files, 3), (std::vector<path>{ "3", "0" }));
    EXPECT_EQ(FilmFolderService::FindInDanger({}, 3), std::vector<path>{});
}

TEST_F(FilmFolderTests, TheFilmsAreKeptBeforeTheCopyIsThere)
{
    this->MakeUserFilms(11);
    // The place of the copy is taken, so it cannot be made: by then the film it would push out has its backup.
    const path film{ MakeFilm(m_Root / "Other" / "new.mov", 0) };
    std::filesystem::create_directories(m_Folders.Movie / FilmFolderService::NameCopy(std::filesystem::canonical(film)));
    EXPECT_FALSE(m_Service.Prepare(m_Folders, film).has_value());
    EXPECT_EQ(Read(m_Folders.Backup / "user_10.mov"), "_blfuser_10.mov");
}

TEST_F(FilmFolderTests, AFilmMccDeletedMeanwhileIsTakenFromItsBackup)
{
    this->MakeUserFilms(12);
    // Another one with its name was kept before.
    std::filesystem::create_directories(m_Folders.Backup);
    MakeFilm(m_Folders.Backup / "user_11.mov", 2000);
    ASSERT_TRUE(m_Service.Prepare(m_Folders, MakeFilm(m_Root / "Other" / "new.mov", 0)).has_value());
    std::filesystem::remove(m_Folders.Movie / "user_11.mov");
    std::ofstream{ m_Folders.Backup / "user_11.mov", std::ios::binary } << "_blf another one";

    const auto name{ m_Service.Prepare(m_Folders, m_Folders.Movie / "USER_11.mov") };
    ASSERT_TRUE(name.has_value()) << name.error();
    EXPECT_EQ(Read(m_Folders.Movie / *name), "_blfuser_11.mov");
    // Only for the ones of the folder of MCC.
    EXPECT_FALSE(m_Service.Prepare(m_Folders, m_Root / "Other" / "user_11.mov").has_value());
}

TEST_F(FilmFolderTests, TheBackupsAreNotInTheFolderTheWorkbenchDeletes)
{
    const auto folders{ FilmFolderService::FindFolders(m_Root / "Artemis") };
    ASSERT_TRUE(folders.has_value());
    EXPECT_EQ(folders->Backup, m_Root / "ArtemisFilmBackup");
    EXPECT_EQ(folders->List.parent_path(), m_Root / "Artemis");
    EXPECT_FALSE(FilmFolderService::FindFolders({}).has_value());
}

TEST_F(FilmFolderTests, TheCopyThatIsPlayingStaysUntilTheNextOne)
{
    const auto first{ m_Service.Prepare(m_Folders, MakeFilm(m_Root / "Other" / "first.mov", 0)) };
    const auto second{ m_Service.Prepare(m_Folders, MakeFilm(m_Root / "Other" / "second.mov", 0), *first) };
    EXPECT_TRUE(std::filesystem::exists(m_Folders.Movie / *first));
    const auto third{ m_Service.Prepare(m_Folders, MakeFilm(m_Root / "Other" / "third.mov", 0), *second) };
    EXPECT_FALSE(std::filesystem::exists(m_Folders.Movie / *first));
    EXPECT_TRUE(std::filesystem::exists(m_Folders.Movie / *second));
    EXPECT_TRUE(std::filesystem::exists(m_Folders.Movie / *third));
}

TEST_F(FilmFolderTests, ACopyDoesNotStayWhenTheFilmsOfTheUserCannotBeKept)
{
    this->MakeUserFilms(11);
    std::ofstream{ m_Folders.Backup } << "x";
    EXPECT_FALSE(m_Service.Prepare(m_Folders, MakeFilm(m_Root / "Other" / "new.mov", 0)).has_value());
    EXPECT_EQ(CountFiles(m_Folders.Movie), 11u);
    this->ExpectUserFilms(11);
}

namespace
{
    // The queue over temporary folders, with MCC played by the test.
    class FilmQueueTests : public FilmFolderTests
    {
    protected:
        SettingsStore m_SettingsStore{};
        AOBService m_AOBService{ m_Log };
        MemoryReaderService m_MemoryReaderService{};
        LobbyProbeService m_LobbyProbeService{ m_SettingsStore, m_MemoryReaderService };
        FilmProbeService m_FilmProbeService{ m_MemoryReaderService, m_LobbyProbeService };
        FilmSpeedStore m_SpeedStore{};
        LobbyOpenStore m_LobbyStore{};
        FilmOpenStore m_OpenStore{};
        FilmOpenService m_OpenService{ m_Log, m_AOBService, m_MemoryReaderService, m_LobbyProbeService, m_FilmProbeService, m_LobbyStore, m_OpenStore };
        FilmQueueStore m_Store{};
        PresentBeatStore m_BeatStore{};
        HostLookService m_HostLookService{ m_MemoryReaderService };
        FilmStallService m_StallService{ m_Log, m_BeatStore, m_HostLookService };
        FilmQueueService m_QueueService{ m_Log, m_SettingsStore, m_SpeedStore, m_Service, m_OpenService, m_StallService, m_LobbyStore, m_OpenStore, m_Store };
        FilmSight m_Sight{};
        FrameBeats m_Beats{};
        steady_clock::time_point m_Now{ steady_clock::now() };

        auto SetUp() -> void override
        {
            FilmFolderTests::SetUp();
            m_SettingsStore.SetAppDataEnabled(true);
            m_QueueService.SetWorld(m_Folders, [this] { return m_Sight; });
            m_StallService.SetWorld([this] { return m_Beats; }, [] { return WindowSight{}; }, [](std::uint32_t) { return std::vector<std::string>{}; });
        }

        auto Update(int time = 0) -> void
        {
            m_Now += seconds{ time };
            m_QueueService.Update(m_Now);
        }

        // Asks to record films that are in another folder.
        auto Ask(std::initializer_list<const char*> names, float speed = 0.0f) -> void
        {
            FilmQueueRequest request{ .Id = "a", .IsRecording = true, .Speed = speed, .Limit = seconds{ 1000 } };
            for (const char* name : names) request.Films.push_back(MakeFilm(m_Root / "Other" / name, 0));
            ASSERT_TRUE(m_Store.Request(std::move(request)));
        }

        auto Job(std::size_t index) const -> FilmJob
        {
            return m_Store.GetStatus().Jobs[index];
        }

        // MCC opens the film that was asked for.
        auto Play() -> void
        {
            this->Update();
            ASSERT_TRUE(m_OpenStore.IsWorking());
            ASSERT_EQ(m_OpenStore.GetRequest()->Target, LobbyOpenTarget::Film);
            ASSERT_TRUE(std::filesystem::exists(m_Folders.Movie / m_OpenStore.GetRequest()->Film));
            m_OpenStore.SetProgress(LobbyOpenState::Ready, "open");
            m_Sight = FilmSight{ .LoaderPhase = 2, .GameMode = 7, .Frame = 0 };
            this->Update();
        }

        // MCC leaves the film it was asked to leave.
        auto Leave() -> void
        {
            this->Update();
            ASSERT_TRUE(m_OpenStore.IsWorking());
            ASSERT_EQ(m_OpenStore.GetRequest()->Target, LobbyOpenTarget::LeaveFilm);
            EXPECT_FALSE(m_OpenStore.GetRequest()->Film.empty());
            m_OpenStore.SetProgress(LobbyOpenState::Ready, "back");
            m_Sight = {};
            this->Update();
        }

        // Plays the film that is asked for and lets it stand still until it is left. Present goes on, one second at a time, or not.
        auto PlayStill(bool isDrawing) -> void
        {
            this->Play();
            m_Sight.Frame = 700;
            for (int i = 0; i <= 60; ++i)
            {
                if (isDrawing) ++m_Beats.PresentFrames;
                this->Update(1);
            }
            this->Leave();
        }

        auto CountLog(std::string_view text) const -> std::size_t
        {
            return static_cast<std::size_t>(std::ranges::count_if(m_Sink.m_Messages, [&](const auto& message) { return message.Tag.contains(text) || message.Message.contains(text); }));
        }
    };
}

TEST_F(FilmQueueTests, OnlyOpensAFilmAndLeavesItPlaying)
{
    ASSERT_TRUE(m_Store.Request({ .Id = "a", .Films = { MakeFilm(m_Root / "Other" / "one.mov", 0) } }));
    EXPECT_FALSE(m_Store.Request({ .Id = "b", .Films = { "other.mov" } }));
    this->Update();
    EXPECT_EQ(this->Job(0).State, FilmJobState::Opening);
    m_OpenStore.SetProgress(LobbyOpenState::Working, "step");
    this->Update();
    EXPECT_EQ(this->Job(0).Message, "step");
    EXPECT_TRUE(m_Store.IsWorking());

    m_Sight = FilmSight{ .LoaderPhase = 2, .GameMode = 7 };
    m_OpenStore.SetProgress(LobbyOpenState::Ready, "open");
    this->Update();
    EXPECT_EQ(this->Job(0).State, FilmJobState::Playing);
    EXPECT_FALSE(m_Store.IsWorking());
    // Its copy is the one MCC has open. It goes when the film is over, by whoever closes it.
    this->Update(10);
    EXPECT_EQ(CountFiles(m_Folders.Movie), 1u);
    m_Sight = {};
    this->Update(10);
    EXPECT_EQ(CountFiles(m_Folders.Movie), 0u);
}

TEST_F(FilmQueueTests, RecordsOneFilmAfterAnother)
{
    this->Ask({ "one.mov", "two.mov", "three.mov" }, 8.0f);
    m_SpeedStore.SetRequestedSpeed(2.0f);

    for (std::size_t i = 0; i < 3; ++i)
    {
        this->Play();
        m_Store.SetPoses(std::format("{}.gpose", i));
        EXPECT_EQ(m_SpeedStore.GetRequestedSpeed(), 8.0f);
        EXPECT_EQ(this->Job(i).State, FilmJobState::Playing);
        m_Sight.Frame = 5000;
        this->Update(30);
        EXPECT_EQ(this->Job(i).State, FilmJobState::Playing);

        m_Store.AddSavedMatch({ .File = std::format("{}.gmatch", i), .IsComplete = true });
        this->Update();
        EXPECT_EQ(this->Job(i).State, FilmJobState::Leaving);
        // The next one is in its place before MCC lists the films again. The one before stays until then.
        EXPECT_EQ(CountFiles(m_Folders.Movie), 2u);
        this->Leave();
        EXPECT_EQ(this->Job(i).State, FilmJobState::Saved);
        EXPECT_EQ(this->Job(i).Match, std::format("{}.gmatch", i));
        EXPECT_EQ(this->Job(i).Poses, std::format("{}.gpose", i));
    }

    EXPECT_FALSE(m_Store.IsWorking());
    m_Store.SetPoses("late.gpose");
    EXPECT_EQ(this->Job(2).Poses, "2.gpose");
    EXPECT_EQ(m_SpeedStore.GetRequestedSpeed(), 2.0f);
    EXPECT_EQ(CountFiles(m_Folders.Movie), 0u);
}

TEST_F(FilmQueueTests, ABadFilmDoesNotStopTheRest)
{
    this->Ask({ "one.mov", "two.mov", "three.mov", "four.mov" });
    std::filesystem::remove(m_Root / "Other" / "two.mov");

    // MCC does not list the first one, the second one is not there and the third one closes while it loads.
    this->Update();
    m_OpenStore.SetProgress(LobbyOpenState::Failed, "not there", LobbyOpenProblem::NotListed);
    this->Update();
    EXPECT_EQ(this->Job(0).State, FilmJobState::NotListed);
    EXPECT_EQ(this->Job(0).Message, "not there");
    this->Update();
    EXPECT_EQ(this->Job(1).State, FilmJobState::Failed);
    this->Update();
    m_OpenStore.SetProgress(LobbyOpenState::Failed, "closed", LobbyOpenProblem::Closed);
    this->Update();
    EXPECT_EQ(this->Job(2).State, FilmJobState::Closed);

    this->Play();
    m_Store.AddSavedMatch({ .File = "four.gmatch", .IsComplete = true });
    this->Update();
    this->Leave();
    EXPECT_EQ(this->Job(3).State, FilmJobState::Saved);
    EXPECT_FALSE(m_Store.IsWorking());
}

TEST_F(FilmQueueTests, AFilmMccClosesAtItsStartIsClosed)
{
    this->Ask({ "one.mov", "two.mov" });
    this->Play();
    m_Sight = FilmSight{ .EndCode = 7 };
    this->Update();
    this->Update(9);
    EXPECT_EQ(this->Job(0).State, FilmJobState::Playing);
    this->Update(1);
    EXPECT_EQ(this->Job(0).State, FilmJobState::Closed);
    EXPECT_TRUE(this->Job(0).Message.contains("code 7")) << this->Job(0).Message;

    // Cut in the middle, with the part that was recorded.
    this->Play();
    m_Sight.Frame = 5000;
    this->Update();
    m_Sight = {};
    m_Store.AddSavedMatch({ .File = "part.gmatch", .IsComplete = false });
    this->Update();
    EXPECT_EQ(this->Job(1).State, FilmJobState::Failed);
    EXPECT_EQ(this->Job(1).Match, "part.gmatch");
}

TEST_F(FilmQueueTests, AFilmHasALimitAndMustMove)
{
    this->Ask({ "one.mov", "two.mov" });
    this->Play();
    for (int i = 1; i <= 19; ++i)
    {
        m_Sight.Frame = i * 100;
        this->Update(50);
        ASSERT_EQ(this->Job(0).State, FilmJobState::Playing) << i;
    }
    m_Sight.Frame = 5000;
    this->Update(50);
    EXPECT_EQ(this->Job(0).State, FilmJobState::Leaving);
    this->Leave();
    EXPECT_EQ(this->Job(0).State, FilmJobState::Failed);
    EXPECT_TRUE(this->Job(0).Message.contains("1000 s")) << this->Job(0).Message;

    // One that did not end in its time is not tried again.
    EXPECT_TRUE(this->Job(0).FirstTry.empty());

    this->Play();
    this->Update(59);
    EXPECT_EQ(this->Job(1).State, FilmJobState::Playing);
    this->Update(1);
    this->Leave();
    EXPECT_EQ(this->Job(1).State, FilmJobState::Waiting);
    EXPECT_TRUE(this->Job(1).Message.contains("stopped")) << this->Job(1).Message;
}

TEST_F(FilmQueueTests, AFilmThatStoodStillIsTriedAgainAtTheEnd)
{
    this->Ask({ "one.mov", "two.mov", "three.mov" }, 8.0f);
    this->PlayStill(false);
    EXPECT_EQ(this->Job(0).State, FilmJobState::Waiting);
    EXPECT_TRUE(this->Job(0).Message.starts_with("It is tried again at the end.")) << this->Job(0).Message;
    EXPECT_TRUE(this->Job(0).Message.contains("MCC did not draw")) << this->Job(0).Message;
    EXPECT_EQ(this->CountLog("MCC does not draw"), 1u);
    EXPECT_EQ(this->CountLog("The film is left after"), 1u);
    EXPECT_EQ(this->CountLog("The film was closed"), 1u);

    // The others go first.
    for (std::size_t i = 1; i < 3; ++i)
    {
        EXPECT_EQ(m_Store.GetStatus().Current, i);
        this->Play();
        m_Store.AddSavedMatch({ .File = std::format("{}.gmatch", i), .IsComplete = true });
        this->Update();
        this->Leave();
        EXPECT_EQ(this->Job(i).State, FilmJobState::Saved);
        EXPECT_FALSE(this->Job(i).Message.contains("try")) << this->Job(i).Message;
    }

    EXPECT_EQ(m_Store.GetStatus().Current, 0u);
    this->Play();
    EXPECT_EQ(m_SpeedStore.GetRequestedSpeed(), 8.0f);
    m_Store.AddSavedMatch({ .File = "0.gmatch", .IsComplete = true });
    this->Update();
    this->Leave();
    EXPECT_EQ(this->Job(0).State, FilmJobState::Saved);
    EXPECT_EQ(this->Job(0).Match, "0.gmatch");
    EXPECT_TRUE(this->Job(0).Message.starts_with("Second try: ")) << this->Job(0).Message;
    EXPECT_TRUE(this->Job(0).Message.contains("MCC did not draw")) << this->Job(0).Message;
    EXPECT_FALSE(m_Store.IsWorking());
    EXPECT_EQ(CountFiles(m_Folders.Movie), 0u);
}

TEST_F(FilmQueueTests, AFilmIsTriedAgainOnlyOnce)
{
    this->Ask({ "one.mov" });
    this->PlayStill(true);
    EXPECT_EQ(this->Job(0).State, FilmJobState::Waiting);
    EXPECT_TRUE(this->Job(0).Message.contains("it was paused")) << this->Job(0).Message;
    EXPECT_EQ(this->CountLog("The film is paused"), 1u);
    EXPECT_EQ(this->CountLog("MCC does not draw"), 0u);

    this->PlayStill(false);
    EXPECT_EQ(this->Job(0).State, FilmJobState::Failed);
    EXPECT_TRUE(this->Job(0).Message.starts_with("Second try: ")) << this->Job(0).Message;
    EXPECT_TRUE(this->Job(0).Message.contains("First try: ")) << this->Job(0).Message;
    EXPECT_FALSE(m_Store.IsWorking());
}

TEST_F(FilmQueueTests, TheSecondTryForgetsTheFilesOfTheFirst)
{
    this->Ask({ "one.mov" });
    // The poses of a film that the user opened before the one of the queue.
    m_Store.SetPoses("other.gpose");
    EXPECT_TRUE(this->Job(0).Poses.empty());

    this->Play();
    m_Store.SetPoses("part.gpose");
    EXPECT_EQ(this->Job(0).Poses, "part.gpose");
    this->Update(60);
    m_Store.AddSavedMatch({ .File = "part.gmatch", .IsComplete = false });
    this->Leave();
    EXPECT_EQ(this->Job(0).State, FilmJobState::Waiting);
    EXPECT_TRUE(this->Job(0).Match.empty());
    EXPECT_TRUE(this->Job(0).Poses.empty());
}

// The first pose can come before the queue sees that the film plays.
TEST_F(FilmQueueTests, ThePosesOfAFilmAreToldFromItsOpeningToItsLeaving)
{
    this->Ask({ "one.mov" });
    this->Update();
    ASSERT_EQ(this->Job(0).State, FilmJobState::Opening);
    m_Store.SetPoses("opening.gpose");
    EXPECT_EQ(this->Job(0).Poses, "opening.gpose");

    this->Play();
    EXPECT_EQ(this->Job(0).Poses, "opening.gpose");
    m_Store.AddSavedMatch({ .File = "one.gmatch", .IsComplete = true });
    this->Update();
    ASSERT_EQ(this->Job(0).State, FilmJobState::Leaving);
    m_Store.SetPoses("leaving.gpose");
    EXPECT_EQ(this->Job(0).Poses, "leaving.gpose");
}

TEST_F(FilmQueueTests, CancelTellsTheFirstTry)
{
    this->Ask({ "one.mov", "two.mov", "three.mov" });
    this->PlayStill(false);
    this->Play();
    m_Store.Cancel();
    this->Update();
    this->Leave();
    EXPECT_EQ(this->Job(0).State, FilmJobState::Failed);
    EXPECT_TRUE(this->Job(0).Message.starts_with("The film stopped at frame 700")) << this->Job(0).Message;
    EXPECT_EQ(this->Job(1).State, FilmJobState::Cancelled);
    EXPECT_EQ(this->Job(2).State, FilmJobState::Cancelled);
    EXPECT_FALSE(m_Store.IsWorking());
}

TEST_F(FilmQueueTests, TheEndOfAFilmIsNotAStop)
{
    this->Ask({ "one.mov", "two.mov" });
    this->Play();
    m_Store.AddSavedMatch({ .File = "one.gmatch", .IsComplete = true });
    this->Update();
    for (int i = 0; i < 20; ++i) this->Update(1);
    this->Leave();
    EXPECT_EQ(this->Job(0).State, FilmJobState::Saved);
    EXPECT_EQ(this->CountLog("[FilmStallService]"), 0u);
}

TEST_F(FilmQueueTests, CancelLeavesTheFilmAndOpensNoMore)
{
    this->Ask({ "one.mov", "two.mov", "three.mov" });
    this->Play();
    m_Store.Cancel();
    this->Update();
    this->Leave();
    for (std::size_t i = 0; i < 3; ++i) EXPECT_EQ(this->Job(i).State, FilmJobState::Cancelled) << i;
    EXPECT_FALSE(m_Store.IsWorking());
    this->Update();
    EXPECT_FALSE(m_OpenStore.IsWorking());
}

TEST_F(FilmQueueTests, AFilmThatCannotBeLeftSaysIt)
{
    this->Ask({ "one.mov" });
    this->Play();
    m_Store.AddSavedMatch({ .File = "one.gmatch", .IsComplete = true });
    this->Update();
    this->Update();
    m_OpenStore.SetProgress(LobbyOpenState::Failed, "stuck");
    this->Update();
    EXPECT_EQ(this->Job(0).State, FilmJobState::Saved);
    EXPECT_TRUE(this->Job(0).Message.contains("stuck")) << this->Job(0).Message;
    EXPECT_FALSE(m_Store.IsWorking());
}

TEST_F(FilmQueueTests, NothingIsTouchedWhenItCannotStart)
{
    // Another request, a game of the user, and the recording turned off.
    m_LobbyStore.Request("lobby");
    this->Ask({ "one.mov" });
    this->Update();
    EXPECT_EQ(this->Job(0).State, FilmJobState::Failed);
    m_LobbyStore.SetProgress(LobbyOpenState::Failed, "over");

    m_Sight = FilmSight{ .LoaderPhase = 2, .GameMode = 1 };
    this->Ask({ "one.mov" });
    this->Update();
    EXPECT_TRUE(this->Job(0).Message.contains("running")) << this->Job(0).Message;
    m_Sight = {};

    m_SettingsStore.SetMatchRecordingEnabled(false);
    this->Ask({ "one.mov" });
    this->Update();
    EXPECT_TRUE(this->Job(0).Message.contains(".gmatch")) << this->Job(0).Message;

    m_SettingsStore.SetMatchRecordingEnabled(true);
    m_SettingsStore.SetAppDataEnabled(false);
    this->Ask({ "one.mov" });
    this->Update();
    EXPECT_TRUE(this->Job(0).Message.contains("storage")) << this->Job(0).Message;

    EXPECT_FALSE(m_OpenStore.IsWorking());
    EXPECT_EQ(CountFiles(m_Folders.Movie), 0u);
}

TEST_F(FilmQueueTests, NeverLeavesAFilmTheUserOpened)
{
    // While Artemis is on its way to the first one.
    this->Ask({ "one.mov", "two.mov" });
    this->Update();
    m_Sight = FilmSight{ .LoaderPhase = 2, .GameMode = 7, .Frame = 100 };
    m_OpenStore.SetProgress(LobbyOpenState::Failed, "A game is running.");
    this->Update();
    EXPECT_EQ(this->Job(0).State, FilmJobState::Failed);
    this->Update();
    EXPECT_EQ(this->Job(1).State, FilmJobState::Failed);
    EXPECT_FALSE(m_Store.IsWorking());
    EXPECT_FALSE(m_OpenStore.IsWorking());

    // After leaving by hand the one Artemis opened.
    m_Sight = {};
    this->Ask({ "one.mov" });
    this->Play();
    m_Sight = {};
    this->Update(1);
    this->Update(1);
    m_Sight = FilmSight{ .LoaderPhase = 2, .GameMode = 7, .Frame = 100 };
    this->Update(10);
    EXPECT_EQ(this->Job(0).State, FilmJobState::Closed);
    EXPECT_FALSE(m_Store.IsWorking());
    EXPECT_FALSE(m_OpenStore.IsWorking());
}

TEST_F(FilmQueueTests, AFilmThatWasStartedAndDoesNotOpenIsLeft)
{
    this->Ask({ "one.mov" });
    this->Update();
    m_Sight = FilmSight{ .LoaderPhase = 1, .GameMode = 7 };
    m_OpenStore.SetProgress(LobbyOpenState::Failed, "too slow", LobbyOpenProblem::Started);
    this->Update();
    EXPECT_EQ(this->Job(0).State, FilmJobState::Leaving);
    this->Leave();
    EXPECT_EQ(this->Job(0).State, FilmJobState::Failed);
}

TEST_F(FilmQueueTests, CancelGivesUpAFilmThatIsBeingOpened)
{
    this->Ask({ "one.mov", "two.mov" });
    this->Update();
    m_Store.Cancel();
    this->Update();
    EXPECT_TRUE(m_OpenStore.IsCancelAsked());
    m_OpenStore.SetProgress(LobbyOpenState::Failed, "Cancelled.");
    this->Update();
    EXPECT_EQ(this->Job(0).State, FilmJobState::Cancelled);
    EXPECT_EQ(this->Job(1).State, FilmJobState::Cancelled);
    EXPECT_FALSE(m_Store.IsWorking());

    // One that was only to be opened and had already started is left too.
    ASSERT_TRUE(m_Store.Request({ .Id = "b", .Films = { m_Root / "Other" / "one.mov" } }));
    this->Update();
    EXPECT_FALSE(m_OpenStore.IsCancelAsked());
    m_Store.Cancel();
    this->Play();
    this->Update();
    this->Leave();
    EXPECT_EQ(this->Job(0).State, FilmJobState::Cancelled);
}

TEST_F(FilmQueueTests, ALateGmatchIsNotTheOneOfTheNextFilm)
{
    this->Ask({ "one.mov" });
    this->Update();
    m_Store.AddSavedMatch({ .File = "before.gmatch", .IsComplete = true });
    this->Play();
    EXPECT_EQ(this->Job(0).State, FilmJobState::Playing);
    EXPECT_TRUE(this->Job(0).Match.empty());
}

TEST_F(FilmQueueTests, TheNextFilmWaitsUntilMccClosesTheLastOne)
{
    m_Sight.LoaderPhase = 3;
    this->Ask({ "one.mov", "two.mov" });
    this->Update();
    this->Update(59);
    EXPECT_EQ(this->Job(0).State, FilmJobState::Preparing);
    this->Update(1);
    EXPECT_EQ(this->Job(0).State, FilmJobState::Failed);
    this->Update();
    // It clears the mode before the phase.
    m_Sight = FilmSight{ .LoaderPhase = 2, .GameMode = 0 };
    this->Update();
    EXPECT_EQ(this->Job(1).State, FilmJobState::Preparing);
    m_Sight = {};
    this->Update();
    EXPECT_EQ(this->Job(1).State, FilmJobState::Opening);
}

TEST_F(FilmQueueTests, TheCopiesOfAProcessThatEndedAreDeleted)
{
    ASSERT_TRUE(m_Service.Prepare(m_Folders, MakeFilm(m_Root / "Other" / "one.mov", 0)).has_value());
    m_Sight = FilmSight{ .LoaderPhase = 2, .GameMode = 1 };
    this->Update();
    EXPECT_EQ(CountFiles(m_Folders.Movie), 1u);
    m_Sight = {};
    this->Update(5);
    EXPECT_EQ(CountFiles(m_Folders.Movie), 0u);
}

TEST_F(FilmQueueTests, TheSpeedTheUserChoseMeanwhileStays)
{
    this->Ask({ "one.mov" }, 8.0f);
    this->Play();
    m_SpeedStore.SetRequestedSpeed(4.0f);
    m_Store.AddSavedMatch({ .File = "one.gmatch", .IsComplete = true });
    this->Update();
    this->Leave();
    EXPECT_EQ(m_SpeedStore.GetRequestedSpeed(), 4.0f);
}

TEST(FilmQueueParseTests, ReadsTheRequestOfATool)
{
    const auto parse{ [](std::vector<std::string> lines) { return FilmQueueService::ParseRequest(lines); } };

    const auto open{ parse({ "id", "open", "C:\\a b.mov" }) };
    ASSERT_TRUE(open.has_value());
    EXPECT_FALSE(open->IsRecording);
    EXPECT_EQ(open->Films, std::vector<path>{ "C:\\a b.mov" });

    const auto queue{ parse({ "id", "queue 7.5 1800", "C:\\a.mov", "C:\\\xC3\xA1.mov" }) };
    ASSERT_TRUE(queue.has_value());
    EXPECT_TRUE(queue->IsRecording);
    EXPECT_EQ(queue->Speed, 7.5f);
    EXPECT_EQ(queue->Limit, seconds{ 1800 });
    EXPECT_EQ(queue->Films.back(), path{ L"C:\\\u00e1.mov" });

    for (const std::string& line : { "queue", "queue 8", "queue x 10", "queue 8 0", "queue 8 99999999", "queue -1 10", "queue nan 10", "queue 8 10 9", "play", "" })
    {
        EXPECT_FALSE(parse({ "id", line, "C:\\a.mov" }).has_value()) << line;
    }
    EXPECT_FALSE(parse({ "id", "open", "C:\\a.mov", "C:\\b.mov" }).has_value());
    EXPECT_FALSE(parse({ "id", "open" }).has_value());
    EXPECT_FALSE(parse({}).has_value());
}