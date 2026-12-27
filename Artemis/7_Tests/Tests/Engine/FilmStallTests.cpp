#include <gtest/gtest.h>
#include <windows.h>

import Common.Log.System;
import Engine.Base.Memory.State;
import Engine.Base.Memory.System;
import Engine.Match.Type;
import Engine.Match.System;
import Tests.Support.Log;
import std;

// How a film that stands still is told from a pause (BOT5), what the log says of it, and how a thread that waits is read.

namespace
{
    using Common::Log::System::Log;
    using Engine::Base::Memory::State::PresentBeatStore;
    using Engine::Base::Memory::System::MemoryReaderService;
    using Engine::Match::System::FilmStallService;
    using Engine::Match::System::HostLookService;
    using Engine::Match::Type::FilmStall::FilmStallKind;
    using Engine::Match::Type::FilmStall::FrameBeats;
    using Engine::Match::Type::FilmStall::WindowSight;
    using Tests::Support::Log::CollectingSink;

    using std::chrono::milliseconds;
    using std::chrono::steady_clock;

    class FilmStallTests : public testing::Test
    {
    protected:
        CollectingSink m_Sink{};
        Log m_Log{ m_Sink };
        PresentBeatStore m_BeatStore{};
        MemoryReaderService m_MemoryReaderService{};
        HostLookService m_HostLookService{ m_MemoryReaderService };
        FilmStallService m_Service{ m_Log, m_BeatStore, m_HostLookService };

        FrameBeats m_Beats{ .PresentFrames = 10, .PresentThread = 11, .GameFrames = 10, .GameThread = 22 };
        WindowSight m_Window{ .Thread = 33 };
        std::vector<std::uint32_t> m_Read{};
        steady_clock::time_point m_Now{ steady_clock::now() };
        std::int32_t m_Frame{ 100 };

        auto SetUp() -> void override
        {
            m_Service.SetWorld([this] { return m_Beats; }, [this] { return m_Window; }, [this](std::uint32_t thread) {
                m_Read.push_back(thread);
                return std::vector<std::string>{ "one.dll+0x1", "two.dll+0x2" };
            });
            m_Service.Begin(m_Now);
        }

        // Looks five times a second, as the film thread.
        auto Run(int looks, bool isMoving, bool isDrawing) -> void
        {
            for (int i = 0; i < looks; ++i)
            {
                m_Now += milliseconds{ 200 };
                if (isMoving) m_Frame += 90;
                if (isDrawing) ++m_Beats.PresentFrames;
                m_Service.Update(m_Frame, m_Now);
            }
        }

        auto CountLog(std::string_view text) const -> std::size_t
        {
            return static_cast<std::size_t>(std::ranges::count_if(m_Sink.m_Messages, [&](const auto& message) { return message.Tag.contains(text) || message.Message.contains(text); }));
        }
    };
}

TEST_F(FilmStallTests, AFilmThatMovesSaysNothing)
{
    this->Run(200, true, true);
    // Some seconds of a load.
    this->Run(20, false, false);
    this->Run(20, true, true);
    EXPECT_EQ(m_Service.GetKind(), FilmStallKind::None);
    EXPECT_TRUE(m_Sink.m_Messages.empty());
}

TEST_F(FilmStallTests, APauseGoesOnDrawing)
{
    this->Run(10, true, true);
    this->Run(24, false, true);
    EXPECT_EQ(m_Service.GetKind(), FilmStallKind::None);
    this->Run(100, false, true);
    EXPECT_EQ(m_Service.GetKind(), FilmStallKind::Paused);
    EXPECT_EQ(this->CountLog("The film is paused"), 1u);
    EXPECT_TRUE(m_Read.empty());

    this->Run(1, true, true);
    EXPECT_EQ(m_Service.GetKind(), FilmStallKind::None);
    EXPECT_EQ(this->CountLog("The film goes on"), 1u);
}

TEST_F(FilmStallTests, WithoutPresentMccDoesNotDraw)
{
    this->Run(10, true, true);
    // The last frame of Present comes a little after the last one of the film.
    this->Run(3, false, true);
    this->Run(100, false, false);
    EXPECT_EQ(m_Service.GetKind(), FilmStallKind::NotDrawing);
    EXPECT_EQ(this->CountLog("The film is paused"), 0u);
    EXPECT_EQ(this->CountLog("MCC does not draw"), 1u);
    EXPECT_EQ(this->CountLog("in the background, not minimized and answers"), 1u);
    EXPECT_EQ(this->CountLog("one.dll+0x1 < two.dll+0x2"), 3u);
    EXPECT_EQ(m_Read, (std::vector<std::uint32_t>{ 11, 22, 33 }));

    m_Window.IsForeground = true;
    this->Run(5, false, false);
    EXPECT_EQ(this->CountLog("the window of MCC is in the foreground"), 1u);

    this->Run(1, true, true);
    EXPECT_EQ(this->CountLog("MCC draws again"), 1u);
    EXPECT_EQ(this->CountLog("The film goes on"), 1u);
}

TEST_F(FilmStallTests, OneCanBecomeTheOther)
{
    this->Run(50, false, true);
    EXPECT_EQ(m_Service.GetKind(), FilmStallKind::Paused);
    this->Run(30, false, false);
    EXPECT_EQ(m_Service.GetKind(), FilmStallKind::NotDrawing);
    this->Run(1, false, true);
    EXPECT_EQ(m_Service.GetKind(), FilmStallKind::Paused);
    EXPECT_EQ(this->CountLog("MCC draws again"), 1u);
}

TEST_F(FilmStallTests, SaysItBeforeLeavingAndWhenItCloses)
{
    m_Service.TellAgain(m_Now);
    m_Service.End(m_Now);
    EXPECT_TRUE(m_Sink.m_Messages.empty());

    m_Beats.GameThread = 11;
    this->Run(50, false, false);
    EXPECT_EQ(m_Read, (std::vector<std::uint32_t>{ 11, 33 }));
    m_Service.TellAgain(m_Now);
    EXPECT_EQ(m_Read.size(), 4u);
    m_Beats.PresentFrames += 7;
    m_Service.End(m_Now);
    EXPECT_EQ(this->CountLog("there are 7 frames of Present"), 1u);
    m_Service.End(m_Now);
    EXPECT_EQ(this->CountLog("The film was closed"), 1u);

    // The next film starts clean.
    m_Service.Begin(m_Now);
    EXPECT_EQ(m_Service.GetKind(), FilmStallKind::None);
}

TEST_F(FilmStallTests, CountsTheFramesOfTheGame)
{
    m_BeatStore.Beat(1);
    m_BeatStore.BeatGame(2);
    m_BeatStore.BeatGame(2);
    EXPECT_EQ(m_BeatStore.GetFrame(), 1u);
    EXPECT_EQ(m_BeatStore.GetThread(), 1u);
    EXPECT_EQ(m_BeatStore.GetGameFrame(), 2u);
    EXPECT_EQ(m_BeatStore.GetGameThread(), 2u);
}

TEST(HostLookTests, KnowsTheCallInstructions)
{
    const auto isCall{ [](std::array<std::uint8_t, 7> bytes) { return HostLookService::IsCall(bytes); } };
    EXPECT_TRUE(isCall({ 0, 0, 0xE8, 1, 2, 3, 4 }));
    // call rax, call r8, call [rax], call [rax+8], call [rsp+8], call [rip+x], call [rax+x], call [rsp+x], call [rax*8+x].
    EXPECT_TRUE(isCall({ 0, 0, 0, 0, 0, 0xFF, 0xD0 }));
    EXPECT_TRUE(isCall({ 0, 0, 0, 0, 0x41, 0xFF, 0xD0 }));
    EXPECT_TRUE(isCall({ 0, 0, 0, 0, 0, 0xFF, 0x10 }));
    EXPECT_TRUE(isCall({ 0, 0, 0, 0, 0xFF, 0x50, 8 }));
    EXPECT_TRUE(isCall({ 0, 0, 0, 0xFF, 0x54, 0x24, 8 }));
    EXPECT_TRUE(isCall({ 0, 0xFF, 0x15, 1, 2, 3, 4 }));
    EXPECT_TRUE(isCall({ 0, 0xFF, 0x90, 1, 2, 3, 4 }));
    EXPECT_TRUE(isCall({ 0xFF, 0x94, 0x24, 1, 2, 3, 4 }));
    EXPECT_TRUE(isCall({ 0xFF, 0x14, 0xC5, 1, 2, 3, 4 }));

    // jmp rax, push [rax], and nothing.
    EXPECT_FALSE(isCall({ 0, 0, 0, 0, 0, 0xFF, 0xE0 }));
    EXPECT_FALSE(isCall({ 0, 0, 0, 0, 0, 0xFF, 0x30 }));
    EXPECT_FALSE(isCall({}));
}

TEST(HostLookTests, ReadsWhereAThreadWaits)
{
    MemoryReaderService reader{};
    HostLookService service{ reader };

    const HANDLE event{ CreateEventW(nullptr, TRUE, FALSE, nullptr) };
    std::atomic<std::uint32_t> id{ 0 };
    std::jthread thread{ [&] {
        id = GetCurrentThreadId();
        id.notify_all();
        WaitForSingleObject(event, INFINITE);
    } };
    id.wait(0);

    // Until it is inside the wait.
    std::vector<std::string> calls{};
    for (int i = 0; i < 200; ++i)
    {
        calls = service.ReadCalls(id);
        if (!calls.empty() && calls.front().contains("ntdll") && std::ranges::any_of(calls, [](const std::string& call) { return call.contains("Artemis.Tests"); })) break;
        std::this_thread::sleep_for(milliseconds{ 5 });
    }

    ASSERT_FALSE(calls.empty());
    EXPECT_TRUE(calls.front().contains("ntdll.dll+0x")) << calls.front();
    EXPECT_TRUE(std::ranges::any_of(calls, [](const std::string& call) { return call.contains("Artemis.Tests"); }));

    // It goes on as if nothing had happened.
    SetEvent(event);
    thread.join();
    CloseHandle(event);

    EXPECT_TRUE(service.ReadCalls(0).empty());
    EXPECT_TRUE(service.ReadCalls(GetCurrentThreadId()).empty());
}

TEST(HostLookTests, AThreadThatWorksGoesOnWhileItIsRead)
{
    MemoryReaderService reader{};
    HostLookService service{ reader };

    // It takes the lock of the memory all the time: a look that asked for memory with the thread suspended would never end.
    std::atomic<std::uint64_t> rounds{ 0 };
    std::atomic<std::uint32_t> id{ 0 };
    std::jthread thread{ [&](const std::stop_token& stop) {
        id = GetCurrentThreadId();
        id.notify_all();
        while (!stop.stop_requested())
        {
            const auto block{ std::make_unique<std::array<char, 4096>>() };
            rounds += block != nullptr ? 1u : 0u;
        }
    } };
    id.wait(0);

    for (int i = 0; i < 300; ++i) service.ReadCalls(id);
    const std::uint64_t before{ rounds };
    while (rounds == before) std::this_thread::yield();
}

TEST(HostLookTests, LooksAtTheWindowOfThisProcess)
{
    MemoryReaderService reader{};
    const HostLookService service{ reader };

    // Windows takes a thread that has not read its messages for 5 s as hung, and the tests before this one may have been longer than that.
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != FALSE) DispatchMessageW(&message);

    // Out of the screen, without a button in the taskbar and without taking the focus. The largest one of the process is the one that is looked at.
    const HWND window{ CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, -30000, -30000, 9000, 9000, nullptr, nullptr,
        nullptr, nullptr) };
    ASSERT_NE(window, nullptr);
    ShowWindow(window, SW_SHOWNOACTIVATE);
    const WindowSight sight{ service.LookAtWindow() };
    ShowWindow(window, SW_SHOWMINNOACTIVE);
    const WindowSight minimized{ service.LookAtWindow() };
    DestroyWindow(window);

    EXPECT_EQ(sight, (WindowSight{ .Thread = GetCurrentThreadId() }));
    EXPECT_EQ(minimized, (WindowSight{ .Thread = GetCurrentThreadId(), .IsMinimized = true }));
}