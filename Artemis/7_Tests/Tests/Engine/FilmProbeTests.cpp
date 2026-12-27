#include <gtest/gtest.h>
#include <process.h>
#include <windows.h>

import Common.Log.System;
import Common.Log.Type;
import Services.Settings.State;
import Engine.Base.Film.Type;
import Engine.Base.Memory.System;
import Engine.Match.Type;
import Engine.Match.System;
import Engine.Match.Hook;
import Tests.Support.Log;
import std;

// The film probe (DA0548): what it reads, over fake images of MCC and of Reach with the globals at their rvas, when it says that MCC came
// back from a film, and that without its switch file, or without MCC, it installs nothing.

namespace
{
    using Common::Log::System::Log;
    using Common::Log::Type::LogLevel;
    using Engine::Base::Memory::System::AOBService;
    using Engine::Base::Memory::System::MemoryReaderService;
    using Engine::Match::Hook::FilmProbeDetour;
    using Engine::Match::System::FilmProbeService;
    using Engine::Match::System::LobbyProbeService;
    using Engine::Match::Type::FilmProbe::FilmProbeSnapshot;
    using Engine::Match::Type::FilmProbe::FilmReturn;
    using Engine::Match::Type::FilmProbe::ProbeFilm;
    using Engine::Match::Type::LobbyProbe::ProbeScreen;
    using Services::Settings::State::SettingsStore;
    using Tests::Support::Log::CollectingSink;

    using Engine::Match::Type::FilmProbe::k_ClosingUiState;
    using Engine::Match::Type::FilmProbe::k_ContentManagerRva;
    using Engine::Match::Type::FilmProbe::k_EndCodeRva;
    using Engine::Match::Type::FilmProbe::k_FilmErrorCodeRva;
    using Engine::Match::Type::FilmProbe::k_FilmFrameRva;
    using Engine::Match::Type::FilmProbe::k_FilmGameMode;
    using Engine::Match::Type::FilmProbe::k_FilmProbeSwitchFile;
    using Engine::Match::Type::FilmProbe::k_FilmReadRva;
    using Engine::Match::Type::FilmProbe::k_FilmRequiredRva;
    using Engine::Base::Film::Type::k_FilmScaleRva;
    using Engine::Match::Type::LobbyOpen::k_GameConfigurationRva;
    using Engine::Match::Type::FilmProbe::k_LoaderRva;
    using Engine::Match::Type::FilmProbe::k_MaxProbeFilms;
    using Engine::Match::Type::FilmProbe::k_MaxProbePath;
    using Engine::Match::Type::FilmProbe::k_ReachBuildTimestamp;
    using Engine::Match::Type::FilmProbe::k_ReturnSettleTime;
    using Engine::Match::Type::FilmProbe::k_TheatreReadyStep;
    using Engine::Match::Type::LobbyProbe::k_ProbeSwitchFile;
    using Engine::Match::Type::LobbyProbe::k_UiStateManagerRva;

    using std::chrono::milliseconds;
    using std::filesystem::path;

    // Bytes of the images of MCC 1.3528.0.0 and of its haloreach.dll that hold the globals the probe reads. Their pages are zero until a test
    // writes them.
    constexpr std::size_t k_ImageSize{ 0x4333000 };
    constexpr std::size_t k_ReachImageSize{ 0x2790000 };

    // UI states of MCC: the main menu, the Theater screen and the one of a game that loads or runs.
    constexpr std::int32_t k_MenuState{ 3 };
    constexpr std::int32_t k_TheatreState{ 18 };
    constexpr std::int32_t k_GameState{ 19 };

    // return: What the probe sees with the loader in that phase and that UI state, already open.
    auto MakeSnapshot(std::int32_t loaderPhase, std::int32_t gameMode, std::int32_t uiState) -> FilmProbeSnapshot
    {
        FilmProbeSnapshot snapshot{};
        snapshot.LoaderPhase = loaderPhase;
        snapshot.GameMode = gameMode;
        snapshot.Current = { .Id = uiState, .Phase = 2 };
        return snapshot;
    }

    class FilmProbeTests : public testing::Test
    {
    protected:
        SettingsStore m_SettingsStore{};
        MemoryReaderService m_MemoryReaderService{};
        LobbyProbeService m_LobbyProbeService{ m_SettingsStore, m_MemoryReaderService };
        FilmProbeService m_Service{ m_MemoryReaderService, m_LobbyProbeService };
        path m_Folder{};
        std::byte* m_Image{ nullptr };
        std::byte* m_Reach{ nullptr };

        // Memory of the objects the globals point to.
        std::vector<std::vector<std::byte>> m_Objects{};

        auto SetUp() -> void override
        {
            const std::string test{ testing::UnitTest::GetInstance()->current_test_info()->name() };
            m_Folder = std::filesystem::temp_directory_path() / std::format("artemis_film_probe_{}_{}", _getpid(), test);

            std::error_code error{};
            std::filesystem::remove_all(m_Folder, error);
            std::filesystem::create_directories(m_Folder, error);

            m_Image = static_cast<std::byte*>(VirtualAlloc(nullptr, k_ImageSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
            m_Reach = static_cast<std::byte*>(VirtualAlloc(nullptr, k_ReachImageSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
            ASSERT_NE(m_Image, nullptr);
            ASSERT_NE(m_Reach, nullptr);
        }

        auto TearDown() -> void override
        {
            if (m_Image != nullptr) VirtualFree(m_Image, 0, MEM_RELEASE);
            if (m_Reach != nullptr) VirtualFree(m_Reach, 0, MEM_RELEASE);

            std::error_code error{};
            std::filesystem::remove_all(m_Folder, error);
        }

        auto Base() const -> std::uintptr_t
        {
            return reinterpret_cast<std::uintptr_t>(m_Image);
        }

        auto ReachBase() const -> std::uintptr_t
        {
            return reinterpret_cast<std::uintptr_t>(m_Reach);
        }

        template<typename T>
        static auto Put(std::uintptr_t address, T value) -> void
        {
            std::memcpy(reinterpret_cast<void*>(address), &value, sizeof(value));
        }

        auto MakeObject(std::size_t size = 0x1000) -> std::uintptr_t
        {
            return reinterpret_cast<std::uintptr_t>(m_Objects.emplace_back(size).data());
        }

        // Writes a string of MCC whose characters live in another object.
        auto PutString(std::uintptr_t address, std::string_view text) -> void
        {
            const std::uintptr_t characters{ this->MakeObject(text.size() + 1) };
            std::memcpy(reinterpret_cast<void*>(characters), text.data(), text.size());
            Put<std::uint32_t>(address + 0x14, static_cast<std::uint32_t>(text.size()));
            Put(address + 0x18, characters);
        }

        // return: A node of a content list with a film inside.
        auto MakeFilm(std::uint8_t id, std::string_view file, std::int32_t seconds) -> std::uintptr_t
        {
            const std::uintptr_t item{ this->MakeObject() };
            Put(item + 0x24, id);
            Put<std::uint8_t>(item + 0xF4, 1);
            this->PutString(item + 0x1F8, file);
            Put<std::int32_t>(item + 0x468, 3);
            Put(item + 0x490, seconds);

            const std::uintptr_t node{ this->MakeObject() };
            Put(node + 0x10, item);
            return node;
        }

        // return: The content provider of this PC, with the list of films of every game empty.
        auto MakeProvider() -> std::uintptr_t
        {
            const std::uintptr_t manager{ this->MakeObject() };
            const std::uintptr_t provider{ this->MakeObject() };
            Put(this->Base() + k_ContentManagerRva, manager);
            Put(manager + 0x8, provider);

            for (std::size_t game = 0; game < 7; ++game) Put(FilmList(provider, game) + 0x8, FilmList(provider, game));
            return provider;
        }

        static auto FilmList(std::uintptr_t provider, std::size_t game) -> std::uintptr_t
        {
            return provider + 0x588 + (2 + game * 4) * 0x10;
        }

        auto WriteSwitchFile(const char* name) -> void
        {
            std::ofstream{ m_Folder / name };
        }
    };
}

TEST_F(FilmProbeTests, OnlyItsOwnSwitchFileTurnsItOn)
{
    this->WriteSwitchFile(k_FilmProbeSwitchFile);
    EXPECT_FALSE(m_Service.IsRequested());

    m_SettingsStore.SetAppDataDirectory(m_Folder.string());
    EXPECT_TRUE(m_Service.IsRequested());
    EXPECT_FALSE(m_LobbyProbeService.IsRequested());

    std::filesystem::remove(m_Folder / k_FilmProbeSwitchFile);
    this->WriteSwitchFile(k_ProbeSwitchFile);
    EXPECT_FALSE(m_Service.IsRequested());
    EXPECT_TRUE(m_LobbyProbeService.IsRequested());
}

TEST_F(FilmProbeTests, OffTheDetourInstallsNothingAndLogsNothing)
{
    CollectingSink sink{};
    Log log{ sink };
    AOBService aobService{ log };
    FilmProbeDetour detour{ log, aobService, m_LobbyProbeService, m_Service };
    m_SettingsStore.SetAppDataDirectory(m_Folder.string());

    EXPECT_FALSE(detour.Install());
    EXPECT_FALSE(detour.IsInstalled());
    detour.Uninstall();
    EXPECT_TRUE(sink.m_Messages.empty());
}

TEST_F(FilmProbeTests, OnWithoutMccTheDetourLogsTheErrorAndInstallsNothing)
{
    CollectingSink sink{};
    Log log{ sink };
    AOBService aobService{ log };
    FilmProbeDetour detour{ log, aobService, m_LobbyProbeService, m_Service };
    m_SettingsStore.SetAppDataDirectory(m_Folder.string());
    this->WriteSwitchFile(k_FilmProbeSwitchFile);

    EXPECT_FALSE(detour.Install());
    EXPECT_FALSE(detour.IsInstalled());
    EXPECT_EQ(sink.CountOf(LogLevel::Error), 1u);
}

TEST_F(FilmProbeTests, KnowsTheBuildOfReachByItsTimestamp)
{
    EXPECT_FALSE(m_Service.IsExpectedReach(0));
    EXPECT_FALSE(m_Service.IsExpectedReach(this->ReachBase()));

    Put<std::uint32_t>(this->ReachBase() + 0x3C, 0x100);
    Put<std::uint32_t>(this->ReachBase() + 0x108, k_ReachBuildTimestamp);
    EXPECT_TRUE(m_Service.IsExpectedReach(this->ReachBase()));
}

TEST_F(FilmProbeTests, BeforeMccBuildsAnythingEverythingIsEmpty)
{
    EXPECT_EQ(m_Service.ReadSnapshot(this->Base(), 0, 0), FilmProbeSnapshot{});
    EXPECT_EQ(m_Service.ReadLoaderPhase(this->Base()), 0);
    EXPECT_TRUE(m_Service.ReadFilms(this->Base()).empty());
    EXPECT_EQ(m_Service.ReadLaunchPath(this->Base()), "");
}

TEST_F(FilmProbeTests, ReadsTheMenusTheLoaderAndTheTheaterScreen)
{
    const std::uintptr_t manager{ this->MakeObject() };
    const std::uintptr_t state{ this->MakeObject() };
    Put<std::uintptr_t>(state, this->Base() + 0x32AB8D0);
    Put<std::int32_t>(state + 0x8, 2);
    Put(manager, state);
    Put(this->Base() + k_UiStateManagerRva, manager);

    const std::uintptr_t loader{ this->MakeObject(0x2C000) };
    Put<std::int32_t>(loader + 0x2BFD8, 2);
    Put<std::int32_t>(loader + 0x2BFDC, 1);
    Put(this->Base() + k_LoaderRva, loader);

    const std::uintptr_t configuration{ this->MakeObject(0x2C100) };
    Put(configuration + 0x64, k_FilmGameMode);
    this->PutString(configuration + 0x2C098, "C:\\Movie\\one.mov");
    Put(this->Base() + k_GameConfigurationRva, configuration);
    Put<std::int32_t>(this->Base() + k_EndCodeRva, 12);

    const std::uintptr_t theatre{ this->MakeObject() };
    Put<std::uint8_t>(theatre + 0x240, 1);
    Put(theatre + 0xFF0, k_TheatreReadyStep);
    Put<std::uint8_t>(theatre + 0xFF4, 0xAB);

    const FilmProbeSnapshot snapshot{ m_Service.ReadSnapshot(this->Base(), 0, theatre) };

    EXPECT_EQ(snapshot.Current.Id, k_TheatreState);
    EXPECT_EQ(snapshot.Current.Phase, 2);
    EXPECT_EQ(snapshot.LoaderTarget, 2);
    EXPECT_EQ(snapshot.LoaderPhase, 1);
    EXPECT_EQ(m_Service.ReadLoaderPhase(this->Base()), 1);
    EXPECT_EQ(snapshot.GameMode, k_FilmGameMode);
    EXPECT_EQ(snapshot.EndCode, 12);
    EXPECT_EQ(snapshot.TheatreHasFilms, 1);
    EXPECT_EQ(snapshot.TheatreStep, k_TheatreReadyStep);
    EXPECT_EQ(snapshot.TheatreFilm.Bytes.front(), 0xAB);
    EXPECT_EQ(snapshot.IsRead, 0);
    EXPECT_EQ(m_Service.ReadLaunchPath(this->Base()), "C:\\Movie\\one.mov");
}

TEST_F(FilmProbeTests, ReadsTheFilmOfReachAndLeavesTheFrameOutOfTheSnapshot)
{
    Put<std::int32_t>(this->ReachBase() + k_FilmFrameRva, 3600);
    Put<std::int32_t>(this->ReachBase() + k_FilmReadRva, 500);
    Put<std::int32_t>(this->ReachBase() + k_FilmRequiredRva, 900);
    Put(this->ReachBase() + k_FilmScaleRva, 1.0f);
    Put<std::int32_t>(this->ReachBase() + k_FilmErrorCodeRva, 4);

    const auto progress{ m_Service.ReadProgress(this->ReachBase()) };
    EXPECT_EQ(progress.Frame, 3600);
    EXPECT_EQ(progress.Read, 500);
    EXPECT_EQ(progress.Required, 900);
    EXPECT_FLOAT_EQ(progress.Scale, 1.0f);

    const FilmProbeSnapshot before{ m_Service.ReadSnapshot(this->Base(), this->ReachBase(), 0) };
    EXPECT_EQ(before.IsRead, 0);
    EXPECT_EQ(before.ErrorCode, 4);

    // Another frame and a speed that rounds to the same one are not a change. The whole film read is.
    Put<std::int32_t>(this->ReachBase() + k_FilmFrameRva, 3601);
    Put(this->ReachBase() + k_FilmScaleRva, 1.001f);
    EXPECT_EQ(m_Service.ReadSnapshot(this->Base(), this->ReachBase(), 0), before);

    Put<std::int32_t>(this->ReachBase() + k_FilmReadRva, 900);
    EXPECT_EQ(m_Service.ReadSnapshot(this->Base(), this->ReachBase(), 0).IsRead, 1);
}

TEST_F(FilmProbeTests, AScaleThatIsNotANumberIsZeroAndDoesNotRepeatTheLine)
{
    Put(this->ReachBase() + k_FilmScaleRva, std::numeric_limits<float>::quiet_NaN());

    const FilmProbeSnapshot snapshot{ m_Service.ReadSnapshot(this->Base(), this->ReachBase(), 0) };
    EXPECT_EQ(snapshot.Scale, 0.0f);
    EXPECT_EQ(m_Service.ReadSnapshot(this->Base(), this->ReachBase(), 0), snapshot);
}

TEST_F(FilmProbeTests, AVerySlowFilmIsNotAPausedOne)
{
    Put(this->ReachBase() + k_FilmScaleRva, 0.017f);
    EXPECT_FLOAT_EQ(m_Service.ReadSnapshot(this->Base(), this->ReachBase(), 0).Scale, 0.1f);

    Put(this->ReachBase() + k_FilmScaleRva, 0.0f);
    EXPECT_EQ(m_Service.ReadSnapshot(this->Base(), this->ReachBase(), 0).Scale, 0.0f);
}

TEST_F(FilmProbeTests, ListsTheFilmsOfEveryGameInTheirOrder)
{
    const std::uintptr_t provider{ this->MakeProvider() };
    const std::uintptr_t first{ this->MakeFilm(0x11, "a.mov", 60) };
    const std::uintptr_t second{ this->MakeFilm(0x22, "b\n.mov", 90) };
    Put(FilmList(provider, 6) + 0x8, first);
    Put(first + 0x8, second);
    Put(second + 0x8, FilmList(provider, 6));

    const std::vector<ProbeFilm> films{ m_Service.ReadFilms(this->Base()) };

    ASSERT_EQ(films.size(), 2u);
    EXPECT_EQ(films[0].Game, 6u);
    EXPECT_EQ(films[0].Id.Bytes.front(), 0x11);
    EXPECT_EQ(films[0].IsCorrupt, 1);
    EXPECT_EQ(films[0].Kind, 3);
    EXPECT_EQ(films[0].Seconds, 60);
    EXPECT_EQ(films[0].Path, "a.mov");
    EXPECT_EQ(films[1].Path, "b?.mov");
    EXPECT_EQ(FilmProbeService::DescribeFilm(films[0]),
        "film of game 6: id 11000000000000000000000000000000, corrupt 1, kind 3, 60 s, path \"a.mov\"");
}

TEST_F(FilmProbeTests, AListOfFilmsThatNeverEndsOrAPathTooLongStops)
{
    const std::uintptr_t provider{ this->MakeProvider() };
    const std::uintptr_t loop{ this->MakeFilm(0x11, std::string(k_MaxProbePath + 10, 'x'), 60) };
    Put(FilmList(provider, 6) + 0x8, loop);
    Put(loop + 0x8, loop);

    const std::vector<ProbeFilm> films{ m_Service.ReadFilms(this->Base()) };
    EXPECT_EQ(films.size(), k_MaxProbeFilms);
    EXPECT_EQ(films.front().Path.size(), k_MaxProbePath);
}

TEST_F(FilmProbeTests, ReadsTheReasonOfAnEnd)
{
    EXPECT_EQ(m_Service.ReadEndReason(nullptr), "");
    EXPECT_EQ(m_Service.ReadEndReason(reinterpret_cast<const char*>(0x18)), "");

    // The text is at the start of an object, so the whole read is inside it.
    const std::uintptr_t text{ this->MakeObject() };
    std::memcpy(reinterpret_cast<void*>(text), "bad\tfilm", 9);
    EXPECT_EQ(m_Service.ReadEndReason(reinterpret_cast<const char*>(text)), "bad?film");
}

TEST_F(FilmProbeTests, FindsTheTheaterAmongTheScreens)
{
    const std::vector<ProbeScreen> closed{ { .List = "screen", .Name = "MainMenuBeta", .Address = 0x10 } };
    const std::vector<ProbeScreen> open{ closed.front(), { .List = "screen", .Name = "Theatre", .Address = 0x20 } };

    EXPECT_EQ(FilmProbeService::FindTheatre({}), 0u);
    EXPECT_EQ(FilmProbeService::FindTheatre(closed), 0u);
    EXPECT_EQ(FilmProbeService::FindTheatre(open), 0x20u);
}

TEST_F(FilmProbeTests, SaysOnceWhereMccSettlesAfterAFilm)
{
    FilmReturn state{};

    // MCC clears the mode while the game closes: it was a film all the same.
    EXPECT_FALSE(FilmProbeService::FollowReturn(state, MakeSnapshot(2, k_FilmGameMode, k_GameState), milliseconds{ 0 }));
    EXPECT_FALSE(FilmProbeService::FollowReturn(state, MakeSnapshot(3, 0, k_GameState), milliseconds{ 1000 }));

    // The states MCC only goes through do not count, nor one that is still entering.
    EXPECT_FALSE(FilmProbeService::FollowReturn(state, MakeSnapshot(0, 0, k_ClosingUiState), milliseconds{ 2000 }));
    EXPECT_FALSE(FilmProbeService::FollowReturn(state, MakeSnapshot(0, 0, k_ClosingUiState), milliseconds{ 9000 }));
    FilmProbeSnapshot entering{ MakeSnapshot(0, 0, k_TheatreState) };
    entering.Current.Phase = 1;
    EXPECT_FALSE(FilmProbeService::FollowReturn(state, entering, milliseconds{ 9500 }));

    EXPECT_FALSE(FilmProbeService::FollowReturn(state, MakeSnapshot(0, 0, k_TheatreState), milliseconds{ 10000 }));
    EXPECT_FALSE(FilmProbeService::FollowReturn(state, MakeSnapshot(0, 0, k_TheatreState), milliseconds{ 10500 }));
    EXPECT_TRUE(FilmProbeService::FollowReturn(state, MakeSnapshot(0, 0, k_TheatreState), milliseconds{ 10000 } + k_ReturnSettleTime));
    EXPECT_EQ(state.UiTime - state.EndTime, milliseconds{ 8000 });

    EXPECT_FALSE(FilmProbeService::FollowReturn(state, MakeSnapshot(0, 0, k_TheatreState), milliseconds{ 60000 }));
}

TEST_F(FilmProbeTests, AnotherScreenOnTheWayStartsTheWaitAgain)
{
    FilmReturn state{};
    FilmProbeService::FollowReturn(state, MakeSnapshot(2, k_FilmGameMode, k_GameState), milliseconds{ 0 });

    EXPECT_FALSE(FilmProbeService::FollowReturn(state, MakeSnapshot(0, 0, k_MenuState), milliseconds{ 1000 }));
    EXPECT_FALSE(FilmProbeService::FollowReturn(state, MakeSnapshot(0, 0, k_MenuState), milliseconds{ 1900 }));
    EXPECT_FALSE(FilmProbeService::FollowReturn(state, MakeSnapshot(0, 0, k_TheatreState), milliseconds{ 2000 }));
    EXPECT_FALSE(FilmProbeService::FollowReturn(state, MakeSnapshot(0, 0, k_TheatreState), milliseconds{ 2900 }));
    EXPECT_TRUE(FilmProbeService::FollowReturn(state, MakeSnapshot(0, 0, k_TheatreState), milliseconds{ 3000 }));
}

TEST_F(FilmProbeTests, AFilmThatFailsWhileItLoadsAlsoReturns)
{
    // It never gets to the phase of a running game.
    FilmReturn state{};
    EXPECT_FALSE(FilmProbeService::FollowReturn(state, MakeSnapshot(1, k_FilmGameMode, k_GameState), milliseconds{ 0 }));
    EXPECT_FALSE(FilmProbeService::FollowReturn(state, MakeSnapshot(3, 0, k_GameState), milliseconds{ 500 }));
    EXPECT_FALSE(FilmProbeService::FollowReturn(state, MakeSnapshot(0, 0, k_MenuState), milliseconds{ 1000 }));
    EXPECT_TRUE(FilmProbeService::FollowReturn(state, MakeSnapshot(0, 0, k_MenuState), milliseconds{ 1000 } + k_ReturnSettleTime));
}

TEST_F(FilmProbeTests, AMatchThatIsNotAFilmHasNoReturn)
{
    FilmReturn state{};
    EXPECT_FALSE(FilmProbeService::FollowReturn(state, MakeSnapshot(0, 0, k_MenuState), milliseconds{ 0 }));
    EXPECT_FALSE(FilmProbeService::FollowReturn(state, MakeSnapshot(2, 1, k_GameState), milliseconds{ 1000 }));
    EXPECT_FALSE(FilmProbeService::FollowReturn(state, MakeSnapshot(0, 1, k_MenuState), milliseconds{ 2000 }));
    EXPECT_FALSE(FilmProbeService::FollowReturn(state, MakeSnapshot(0, 1, k_MenuState), milliseconds{ 9000 }));
}

TEST_F(FilmProbeTests, AMatchLaunchedAfterAFilmIsNotAFilm)
{
    // While the match loads MCC may still hold the mode of the film before it.
    FilmReturn state{};
    EXPECT_FALSE(FilmProbeService::FollowReturn(state, MakeSnapshot(1, k_FilmGameMode, k_GameState), milliseconds{ 0 }));
    EXPECT_FALSE(FilmProbeService::FollowReturn(state, MakeSnapshot(2, 1, k_GameState), milliseconds{ 1000 }));
    EXPECT_FALSE(FilmProbeService::FollowReturn(state, MakeSnapshot(3, 1, k_GameState), milliseconds{ 2000 }));
    EXPECT_FALSE(FilmProbeService::FollowReturn(state, MakeSnapshot(0, 1, k_MenuState), milliseconds{ 3000 }));
    EXPECT_FALSE(FilmProbeService::FollowReturn(state, MakeSnapshot(0, 1, k_MenuState), milliseconds{ 9000 }));
}

TEST_F(FilmProbeTests, NamesTheFieldsThatChanged)
{
    const FilmProbeSnapshot before{ MakeSnapshot(1, 0, k_TheatreState) };
    FilmProbeSnapshot after{ before };
    after.LoaderPhase = 2;
    after.Scale = 0.5f;

    EXPECT_EQ(LobbyProbeService::JoinChanges(FilmProbeService::ListFields(before), FilmProbeService::ListFields(after)),
        "loader 1 -> 2, scale 0.0 -> 0.5");
    EXPECT_TRUE(LobbyProbeService::JoinFields(FilmProbeService::ListFields(after)).starts_with("ui 18/2, ui pending 0/0, lifecycle 0"));
}