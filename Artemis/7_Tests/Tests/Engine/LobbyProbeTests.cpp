#include <gtest/gtest.h>
#include <process.h>
#include <windows.h>

import Common.Log.System;
import Common.Log.Type;
import Services.Settings.State;
import Engine.Base.Memory.System;
import Engine.Match.Type;
import Engine.Match.System;
import Engine.Match.Hook;
import Tests.Support.Log;
import std;

// The lobby probe (RE.LOBBY): what it reads, over a fake image of MCC with the globals at their rvas, and that without its switch file, or
// without MCC, it installs nothing.

namespace
{
    using Common::Log::System::Log;
    using Common::Log::Type::LogLevel;
    using Engine::Base::Memory::System::AOBService;
    using Engine::Base::Memory::System::MemoryReaderService;
    using Engine::Match::Hook::LobbyProbeDetour;
    using Engine::Match::System::LobbyProbeService;
    using Engine::Match::Type::LobbyProbe::ProbeSnapshot;
    using Services::Settings::State::SettingsStore;
    using Tests::Support::Log::CollectingSink;

    using Engine::Match::Type::LobbyProbe::k_BootDoneRva;
    using Engine::Match::Type::LobbyProbe::k_ControllerTitleOffset;
    using Engine::Match::Type::LobbyProbe::k_EmptyMapIdRva;
    using Engine::Match::Type::LobbyProbe::k_LifecycleStateRva;
    using Engine::Match::Type::LobbyProbe::k_LocalSessionRva;
    using Engine::Match::Type::LobbyProbe::k_MaxProbeScreens;
    using Engine::Match::Type::LobbyProbe::k_OnlineRva;
    using Engine::Match::Type::LobbyProbe::k_ProbeBuildTimestamp;
    using Engine::Match::Type::LobbyProbe::k_ProbeSwitchFile;
    using Engine::Match::Type::LobbyProbe::k_ProbeUnknown;
    using Engine::Match::Type::LobbyProbe::k_ScreenManagerRva;
    using Engine::Match::Type::LobbyProbe::k_SignInRva;
    using Engine::Match::Type::LobbyProbe::k_SquadSessionRva;
    using Engine::Match::Type::LobbyProbe::k_SquadStateRva;
    using Engine::Match::Type::LobbyProbe::k_UiStateManagerRva;
    using Engine::Match::Type::LobbyProbe::k_UiStates;

    using std::filesystem::path;

    // Bytes of the image of MCC 1.3528.0.0. Its pages are zero until a test writes them.
    constexpr std::size_t k_ImageSize{ 0x4333000 };

    // What the fake getter of the session returns, and how many times it was called.
    const std::byte* s_SessionMap{ nullptr };
    int s_SessionCalls{ 0 };

    auto __fastcall FakeGetSessionMap(const void* session) -> const std::byte*
    {
        static_cast<void>(session);
        ++s_SessionCalls;
        return s_SessionMap;
    }

    class LobbyProbeTests : public testing::Test
    {
    protected:
        SettingsStore m_SettingsStore{};
        MemoryReaderService m_MemoryReaderService{};
        LobbyProbeService m_Service{ m_SettingsStore, m_MemoryReaderService };
        path m_Folder{};
        std::byte* m_Image{ nullptr };

        // Memory of the objects the globals point to. Each one takes 0x1000 bytes.
        std::vector<std::vector<std::byte>> m_Objects{};

        auto SetUp() -> void override
        {
            const std::string test{ testing::UnitTest::GetInstance()->current_test_info()->name() };
            m_Folder = std::filesystem::temp_directory_path() / std::format("artemis_probe_{}_{}", _getpid(), test);

            std::error_code error{};
            std::filesystem::remove_all(m_Folder, error);
            std::filesystem::create_directories(m_Folder, error);

            m_Image = static_cast<std::byte*>(VirtualAlloc(nullptr, k_ImageSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
            ASSERT_NE(m_Image, nullptr);

            s_SessionMap = nullptr;
            s_SessionCalls = 0;
        }

        auto TearDown() -> void override
        {
            if (m_Image != nullptr) VirtualFree(m_Image, 0, MEM_RELEASE);

            std::error_code error{};
            std::filesystem::remove_all(m_Folder, error);
        }

        auto Base() const -> std::uintptr_t
        {
            return reinterpret_cast<std::uintptr_t>(m_Image);
        }

        template<typename T>
        static auto Put(std::uintptr_t address, T value) -> void
        {
            std::memcpy(reinterpret_cast<void*>(address), &value, sizeof(value));
        }

        auto MakeObject() -> std::uintptr_t
        {
            return reinterpret_cast<std::uintptr_t>(m_Objects.emplace_back(0x1000).data());
        }

        // return: A state object of the UI with that vtable rva and phase.
        auto MakeState(std::uint32_t vtableRva, std::int32_t phase) -> std::uintptr_t
        {
            const std::uintptr_t state{ this->MakeObject() };
            Put<std::uintptr_t>(state, this->Base() + vtableRva);
            Put<std::int32_t>(state + 0x8, phase);
            return state;
        }

        auto MakeScreen(const char* name) -> std::uintptr_t
        {
            const std::uintptr_t screen{ this->MakeObject() };
            std::memcpy(reinterpret_cast<void*>(screen + 0x58), name, std::strlen(name) + 1);
            return screen;
        }

        auto WriteSwitchFile() -> void
        {
            std::ofstream{ m_Folder / k_ProbeSwitchFile };
        }
    };
}

TEST_F(LobbyProbeTests, IsOffWithoutTheSwitchFileOrTheStorageFolder)
{
    this->WriteSwitchFile();
    EXPECT_FALSE(m_Service.IsRequested());

    m_SettingsStore.SetAppDataDirectory(m_Folder.string());
    EXPECT_TRUE(m_Service.IsRequested());

    std::filesystem::remove(m_Folder / k_ProbeSwitchFile);
    EXPECT_FALSE(m_Service.IsRequested());
}

TEST_F(LobbyProbeTests, OffTheDetourInstallsNothingAndLogsNothing)
{
    CollectingSink sink{};
    Log log{ sink };
    AOBService aobService{ log };
    LobbyProbeDetour detour{ log, aobService, m_Service };
    m_SettingsStore.SetAppDataDirectory(m_Folder.string());

    EXPECT_FALSE(detour.Install());
    EXPECT_FALSE(detour.IsInstalled());
    detour.Uninstall();
    EXPECT_TRUE(sink.m_Messages.empty());
}

TEST_F(LobbyProbeTests, OnWithoutMccTheDetourLogsTheErrorAndInstallsNothing)
{
    CollectingSink sink{};
    Log log{ sink };
    AOBService aobService{ log };
    LobbyProbeDetour detour{ log, aobService, m_Service };
    m_SettingsStore.SetAppDataDirectory(m_Folder.string());
    this->WriteSwitchFile();

    EXPECT_FALSE(detour.Install());
    EXPECT_FALSE(detour.IsInstalled());
    EXPECT_EQ(sink.CountOf(LogLevel::Error), 1u);
}

TEST_F(LobbyProbeTests, KnowsTheBuildByItsTimestamp)
{
    EXPECT_FALSE(m_Service.IsExpectedBuild(this->Base()));

    Put<std::uint32_t>(this->Base() + 0x3C, 0x100);
    Put<std::uint32_t>(this->Base() + 0x108, k_ProbeBuildTimestamp);
    EXPECT_TRUE(m_Service.IsExpectedBuild(this->Base()));

    Put<std::uint32_t>(this->Base() + 0x108, k_ProbeBuildTimestamp + 1);
    EXPECT_FALSE(m_Service.IsExpectedBuild(this->Base()));
}

TEST_F(LobbyProbeTests, FindsEveryStateByItsVtable)
{
    std::set<std::int32_t> ids{};
    for (const auto& state : k_UiStates)
    {
        EXPECT_EQ(LobbyProbeService::FindStateId(state.VtableRva), state.Id);
        ids.insert(state.Id);
    }

    EXPECT_EQ(ids.size(), 24u);
    EXPECT_EQ(LobbyProbeService::FindStateId(0x32ABA10), 10);
    EXPECT_EQ(LobbyProbeService::FindStateId(0x1234), k_ProbeUnknown);
}

TEST_F(LobbyProbeTests, BeforeMccBuildsAnythingTheSnapshotIsEmptyAndNothingIsCalled)
{
    EXPECT_EQ(m_Service.ReadSnapshot(this->Base(), &FakeGetSessionMap), ProbeSnapshot{});
    EXPECT_EQ(s_SessionCalls, 0);
    EXPECT_TRUE(m_Service.ReadScreens(this->Base()).empty());
}

TEST_F(LobbyProbeTests, ReadsTheStatesTheSessionsAndTheOnlineLayer)
{
    const std::uintptr_t manager{ this->MakeObject() };
    Put(manager, this->MakeState(0x32ABCD0, 3));
    Put(manager + 0x8, this->MakeState(0x32ABA10, 1));
    Put(this->Base() + k_UiStateManagerRva, manager);

    const std::uintptr_t properties{ this->MakeObject() };
    Put<std::uint8_t>(properties + 0x1E, 0xA6);
    Put<std::uint8_t>(properties + 0x20, 0xE6);
    Put<std::uint8_t>(properties + 0xB3, 0x11);
    Put<std::uint8_t>(properties + 0xC2, 0x22);
    s_SessionMap = reinterpret_cast<const std::byte*>(properties + 0xB3);
    Put(this->Base() + k_SquadSessionRva, this->MakeObject());

    const std::uintptr_t signIn{ this->MakeObject() };
    Put<std::int32_t>(signIn + 0xE0, 5);
    Put<std::uint8_t>(signIn + 0x1E4, 1);
    Put(this->Base() + k_SignInRva, signIn);

    const std::uintptr_t online{ this->MakeObject() };
    Put<std::int32_t>(online + 0xE88, 1);
    Put<std::int32_t>(online + 0xD38, 2);
    Put(this->Base() + k_OnlineRva, online);

    Put<std::int32_t>(this->Base() + k_LifecycleStateRva, 2);
    Put<std::int32_t>(this->Base() + k_SquadStateRva, 8);
    Put<std::uint8_t>(this->Base() + k_BootDoneRva, 1);

    const ProbeSnapshot snapshot{ m_Service.ReadSnapshot(this->Base(), &FakeGetSessionMap) };

    EXPECT_EQ(snapshot.Current.Id, 3);
    EXPECT_EQ(snapshot.Current.Phase, 3);
    EXPECT_EQ(snapshot.Pending.Id, 10);
    EXPECT_EQ(snapshot.Pending.Phase, 1);
    EXPECT_EQ(snapshot.Squad.Mode, 6);
    EXPECT_EQ(snapshot.Squad.Title, 6);
    EXPECT_EQ(snapshot.Squad.Map.front(), 0x11);
    EXPECT_EQ(snapshot.Squad.Map.back(), 0x22);
    EXPECT_EQ(snapshot.Local.Mode, k_ProbeUnknown);
    EXPECT_EQ(s_SessionCalls, 1);
    EXPECT_EQ(snapshot.Lifecycle, 2);
    EXPECT_EQ(snapshot.SquadState, 8);
    EXPECT_EQ(snapshot.BootDone, 1);
    EXPECT_EQ(snapshot.SignInState, 5);
    EXPECT_EQ(snapshot.SignInRunning, 1);
    EXPECT_EQ(snapshot.OnlineKind, 1);
    EXPECT_EQ(snapshot.OnlineState, 2);
}

TEST_F(LobbyProbeTests, ASessionWithoutPropertiesIsUnknown)
{
    Put(this->Base() + k_LocalSessionRva, this->MakeObject());
    s_SessionMap = m_Image + k_EmptyMapIdRva;

    const ProbeSnapshot snapshot{ m_Service.ReadSnapshot(this->Base(), &FakeGetSessionMap) };
    EXPECT_EQ(s_SessionCalls, 1);
    EXPECT_EQ(snapshot.Local.Mode, k_ProbeUnknown);
    EXPECT_EQ(snapshot.Local.Title, k_ProbeUnknown);
}

TEST_F(LobbyProbeTests, ListsTheScreensAndOverlaysOfBothLists)
{
    const std::uintptr_t manager{ this->MakeObject() };
    Put(this->Base() + k_ScreenManagerRva, manager);

    // Screens: two linked ones. The last one points back to the group.
    const std::uintptr_t menu{ this->MakeScreen("MainMenuBeta") };
    const std::uintptr_t lobby{ this->MakeScreen("MultiplayerCustomGame") };
    Put(manager + 0x10, menu + 0x8);
    Put(menu + 0x10, lobby + 0x8);
    Put(lobby + 0x10, manager + 0x8);

    // Second list of the screens: one node with its screen inside.
    const std::uintptr_t node{ this->MakeObject() };
    Put(manager + 0x60, node);
    Put(node + 0x8, manager + 0x58);
    Put(node + 0x10, this->MakeScreen("Queued"));

    // Overlays: one without a name, and an empty second list.
    const std::uintptr_t overlay{ this->MakeObject() };
    Put(manager + 0x20, overlay + 0x8);
    Put(overlay + 0x10, manager + 0x18);
    Put(manager + 0x70, manager + 0x68);

    const std::vector<std::string> expected{ "screen:MainMenuBeta", "screen:MultiplayerCustomGame", "screen2:Queued", "overlay:?" };
    EXPECT_EQ(m_Service.ReadScreens(this->Base()), expected);
}

TEST_F(LobbyProbeTests, AListThatNeverEndsOrPointsNowhereStops)
{
    const std::uintptr_t manager{ this->MakeObject() };
    Put(this->Base() + k_ScreenManagerRva, manager);

    const std::uintptr_t loop{ this->MakeScreen("Loop") };
    Put(manager + 0x10, loop + 0x8);
    Put(loop + 0x10, loop + 0x8);
    EXPECT_EQ(m_Service.ReadScreens(this->Base()).size(), k_MaxProbeScreens);

    // An address that cannot be read ends the list after its nameless screen.
    Put<std::uintptr_t>(manager + 0x10, 0x18);
    EXPECT_EQ(m_Service.ReadScreens(this->Base()), std::vector<std::string>{ "screen:?" });
}

TEST_F(LobbyProbeTests, ReadsTheGameOfTheController)
{
    const std::uintptr_t controller{ this->MakeObject() };
    Put<std::int32_t>(controller + k_ControllerTitleOffset, 6);

    EXPECT_EQ(m_Service.ReadControllerTitle(reinterpret_cast<const void*>(controller)), 6);
    EXPECT_EQ(m_Service.ReadControllerTitle(nullptr), k_ProbeUnknown);
}

TEST_F(LobbyProbeTests, DescribesOnlyWhatChanged)
{
    ProbeSnapshot before{};
    before.Current = { .Id = 3, .Phase = 2 };
    before.Squad.Mode = 0;
    ProbeSnapshot after{ before };
    after.Current = { .Id = 10, .Phase = 1 };
    after.Squad.Mode = 6;

    EXPECT_EQ(LobbyProbeService::DescribeChanges(before, after), "ui 3/2 -> 10/1, squad mode 0 -> 6");
    EXPECT_EQ(LobbyProbeService::DescribeChanges(after, after), "");
    EXPECT_TRUE(LobbyProbeService::DescribeSnapshot(after).starts_with("ui 10/1, ui pending 0/0, squad mode 6"));
}