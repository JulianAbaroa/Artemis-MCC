#include <gtest/gtest.h>
#include <process.h>

import Common.Log.System;
import Services.Settings.State;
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
    using Engine::Match::State::FilmOpenStore;
    using Engine::Match::State::FilmQueueStore;
    using Engine::Match::State::LobbyOpenStore;
    using Engine::Match::System::FilmFolderService;
    using Engine::Match::System::FilmQueueService;
    using Engine::Match::Type::FilmFolder::FilmFile;
    using Engine::Match::Type::FilmFolder::FilmFolders;
    using Engine::Match::Type::FilmQueue::FilmJobState;
    using Engine::Match::Type::LobbyOpen::LobbyOpenState;
    using Engine::Match::Type::LobbyOpen::LobbyOpenTarget;
    using Services::Settings::State::SettingsStore;
    using Tests::Support::Log::CollectingSink;

    using std::chrono::hours;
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

namespace
{
    class FilmQueueTests : public FilmFolderTests
    {
    protected:
        SettingsStore m_SettingsStore{};
        LobbyOpenStore m_LobbyStore{};
        FilmOpenStore m_OpenStore{};
        FilmQueueStore m_Store{};
        FilmQueueService m_QueueService{ m_Log, m_SettingsStore, m_Service, m_LobbyStore, m_OpenStore, m_Store };

        auto SetUp() -> void override
        {
            FilmFolderTests::SetUp();
            m_QueueService.SetFolders(m_Folders);
        }

        auto GetState() const -> FilmJobState
        {
            return m_Store.GetStatus().Jobs.front().State;
        }
    };
}

TEST_F(FilmQueueTests, OpensTheFilmItPutInTheFolder)
{
    ASSERT_TRUE(m_Store.Request("a", MakeFilm(m_Root / "Other" / "one.mov", 0)));
    EXPECT_FALSE(m_Store.Request("b", "other.mov"));
    m_QueueService.Update();
    EXPECT_EQ(this->GetState(), FilmJobState::Opening);
    ASSERT_TRUE(m_OpenStore.IsWorking());
    EXPECT_EQ(m_OpenStore.GetRequest()->Target, LobbyOpenTarget::Film);
    EXPECT_TRUE(std::filesystem::exists(m_Folders.Movie / m_OpenStore.GetRequest()->Film));

    m_OpenStore.SetProgress(LobbyOpenState::Working, "step");
    m_QueueService.Update();
    EXPECT_EQ(m_Store.GetStatus().Jobs.front().Message, "step");
    EXPECT_TRUE(m_Store.IsWorking());

    m_OpenStore.SetProgress(LobbyOpenState::Ready, "open");
    m_QueueService.Update();
    EXPECT_EQ(this->GetState(), FilmJobState::Playing);
    EXPECT_FALSE(m_Store.IsWorking());
}

TEST_F(FilmQueueTests, NeverOpensTheTheaterWithoutTheFolderReady)
{
    ASSERT_TRUE(m_Store.Request("a", m_Root / "Other" / "nothing.mov"));
    m_QueueService.Update();
    EXPECT_EQ(this->GetState(), FilmJobState::Failed);
    EXPECT_FALSE(m_OpenStore.IsWorking());
}

TEST_F(FilmQueueTests, DoesNotCrossARequestOfTheLobby)
{
    m_LobbyStore.Request("lobby");
    ASSERT_TRUE(m_Store.Request("a", MakeFilm(m_Root / "Other" / "one.mov", 0)));
    m_QueueService.Update();
    EXPECT_EQ(this->GetState(), FilmJobState::Failed);
    EXPECT_FALSE(m_OpenStore.IsWorking());
    EXPECT_EQ(CountFiles(m_Folders.Movie), 0u);
}

TEST_F(FilmQueueTests, TellsWhyMccDidNotOpenIt)
{
    ASSERT_TRUE(m_Store.Request("a", MakeFilm(m_Root / "Other" / "one.mov", 0)));
    m_QueueService.Update();
    m_OpenStore.SetProgress(LobbyOpenState::Failed, "reason");
    m_QueueService.Update();
    EXPECT_EQ(this->GetState(), FilmJobState::Failed);
    EXPECT_EQ(m_Store.GetStatus().Jobs.front().Message, "reason");
}