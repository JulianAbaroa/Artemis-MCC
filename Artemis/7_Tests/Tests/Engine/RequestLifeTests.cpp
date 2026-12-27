#include <gtest/gtest.h>

import Common.Log.System;
import Common.Log.Type;
import Engine.Base.Memory.State;
import Engine.Base.Memory.System;
import Engine.Base.Memory.Type;
import Engine.Base.Pov.State;
import Tests.Support.Log;
import std;

// The life of the requests of the Viewer (own camera, POV, camera override): how late they are and what the log says about it (DA0379). No game needed.
// The time is a parameter, except in the test of the real stores.

namespace
{
    using Common::Log::System::Log;
    using Engine::Base::Memory::State::OwnCameraStore;
    using Engine::Base::Memory::State::PresentBeatStore;
    using Engine::Base::Memory::State::RequestLifeStore;
    using Engine::Base::Memory::System::RequestWatchService;
    using Engine::Base::Memory::Type::OwnCamera::OwnCameraMode;
    using Engine::Base::Memory::Type::Store::DecideRequestLife;
    using Engine::Base::Memory::Type::Store::RequestLateness;
    using Engine::Base::Memory::Type::Store::RequestLife;
    using Engine::Base::Memory::Type::Store::RequestStamp;
    using Engine::Base::Pov::State::PovRequestStore;
    using Tests::Support::Log::CollectingSink;

    using Engine::Base::Memory::Type::Store::k_RequestAbandonAge;
    using Engine::Base::Memory::Type::Store::k_RequestMaxAge;

    constexpr std::int64_t k_Millisecond{ 1'000'000 };
    constexpr std::int64_t k_Start{ 1'000 * k_Millisecond };
    constexpr std::uint32_t k_PresentThread{ 11 };
    constexpr std::uint32_t k_GameThread{ 22 };

    // Publishes a request in the frame in progress.
    auto Publish(RequestLifeStore& life, std::int64_t now) -> RequestStamp
    {
        const RequestStamp stamp{ life.MakeStamp(now) };
        life.Renew(stamp);
        return stamp;
    }

    // One read of the request, as the stores do it.
    auto ReadOnce(RequestLifeStore& life, bool isActive, const RequestStamp& stamp, std::int64_t now) -> bool
    {
        const std::int64_t stalled{ life.BeginRead(now) };
        return life.IsAlive(isActive, stamp, now, stalled);
    }

    // The game reads the request every 16 ms from its stamp to the end.
    // return: Whether it held at every read.
    auto ReadUntil(RequestLifeStore& life, const RequestStamp& stamp, std::int64_t end) -> bool
    {
        bool isAlive{ true };
        for (std::int64_t now{ stamp.Nanoseconds }; now <= end; now += 16 * k_Millisecond) isAlive = ReadOnce(life, true, stamp, now) && isAlive;
        return isAlive;
    }

    // One request that takes 144 ms to be repeated, with the game reading all along.
    auto PublishLate(PresentBeatStore& beats, RequestLifeStore& life, std::int64_t start) -> void
    {
        // The game was reading before too: without this read the time since the last case would be a stall.
        life.BeginRead(start - k_Millisecond);

        beats.Beat(k_PresentThread);
        const RequestStamp stamp{ Publish(life, start) };
        ReadUntil(life, stamp, start + 143 * k_Millisecond);
        beats.Beat(k_PresentThread);
        Publish(life, start + 144 * k_Millisecond);
    }
}

TEST(RequestLifeTests, TheDecisionTellsASlowViewerFromOneThatIsGone)
{
    using std::chrono::milliseconds;

    // A request that asks for nothing is withdrawn, however new.
    EXPECT_EQ(DecideRequestLife(false, 0, milliseconds{ 0 }), RequestLife::Withdrawn);

    // A new one holds whatever Present does: at 144 Hz three frames are 21 ms.
    EXPECT_EQ(DecideRequestLife(true, 50, k_RequestMaxAge), RequestLife::Alive);

    // A slow Viewer: a late request holds while fewer than three frames began without it.
    for (const milliseconds age : { milliseconds{ 144 }, milliseconds{ 500 }, milliseconds{ 15'000 }, milliseconds{ 29'900 } })
    {
        for (const std::uint64_t frames : { 0u, 1u, 2u }) EXPECT_EQ(DecideRequestLife(true, frames, age), RequestLife::Alive);
        EXPECT_EQ(DecideRequestLife(true, 3, age), RequestLife::Silent);
    }

    // Nothing presented for longer than the net.
    EXPECT_EQ(DecideRequestLife(true, 0, k_RequestAbandonAge), RequestLife::Alive);
    EXPECT_EQ(DecideRequestLife(true, 0, k_RequestAbandonAge + milliseconds{ 1 }), RequestLife::Abandoned);
}

TEST(RequestLifeTests, ASlowPresentKeepsTheRequestWhileTheGameReads)
{
    // The cause of the black (CAM.2): the game reads every 16 ms, so no gap is a stall, and the next request takes longer than the max age.
    for (const std::int64_t milliseconds : { 144, 500, 15'000 })
    {
        PresentBeatStore beats{};
        RequestLifeStore life{ beats };
        beats.Beat(k_PresentThread);
        const RequestStamp stamp{ Publish(life, k_Start) };
        beats.Beat(k_PresentThread);

        EXPECT_TRUE(ReadUntil(life, stamp, k_Start + milliseconds * k_Millisecond));
        EXPECT_EQ(life.Read().LateCount, 1u);
        EXPECT_EQ(life.Read().SilentCount + life.Read().AbandonedCount, 0u);
    }
}

TEST(RequestLifeTests, ASilentViewerEndsTheRequestOnceAndANewOneHolds)
{
    PresentBeatStore beats{};
    RequestLifeStore life{ beats };
    beats.Beat(k_PresentThread);
    const RequestStamp stamp{ Publish(life, k_Start) };
    for (int frame{ 0 }; frame < 3; ++frame) beats.Beat(k_PresentThread);

    EXPECT_FALSE(ReadUntil(life, stamp, k_Start + 400 * k_Millisecond));
    EXPECT_EQ(life.Read().SilentCount, 1u);
    EXPECT_EQ(life.Read().AbandonedCount, 0u);

    const RequestStamp next{ Publish(life, k_Start + 401 * k_Millisecond) };
    EXPECT_TRUE(ReadOnce(life, true, next, k_Start + 402 * k_Millisecond));
}

TEST(RequestLifeTests, WithoutPresentTheNetEndsTheRequest)
{
    PresentBeatStore beats{};
    RequestLifeStore life{ beats };
    const RequestStamp stamp{ Publish(life, k_Start) };

    EXPECT_TRUE(ReadUntil(life, stamp, k_Start + 29'900 * k_Millisecond));
    EXPECT_FALSE(ReadUntil(life, stamp, k_Start + 30'100 * k_Millisecond));
    EXPECT_EQ(life.Read().AbandonedCount, 1u);
    EXPECT_EQ(life.Read().SilentCount, 0u);
}

TEST(RequestLifeTests, TheCameraAndThePovEndInTheSameFrame)
{
    // One without the other is the black: the stores of the own camera and of the POV must always agree.
    PresentBeatStore beats{};
    OwnCameraStore ownCamera{ beats };
    PovRequestStore pov{ beats };
    beats.Beat(k_PresentThread);
    pov.Publish(0x00030001);
    ownCamera.Publish(true, OwnCameraMode::Fly);

    // note: No read before the wait, which would be a stall of the reader.
    std::this_thread::sleep_for(std::chrono::milliseconds{ 120 });

    for (int silent{ 0 }; silent <= 4; ++silent)
    {
        EXPECT_EQ(pov.Read().has_value(), silent < 3) << silent;
        EXPECT_EQ(ownCamera.Read().has_value(), silent < 3) << silent;
        beats.Beat(k_PresentThread);
    }
}

TEST(RequestLifeTests, ARequestPublishedInTheMiddleOfAReadDoesNotMakeTheOldOneLate)
{
    // After a stall of 40 s the reader has the old stamp, and the Viewer publishes before the reader decides.
    PresentBeatStore beats{};
    RequestLifeStore life{ beats };
    const RequestStamp stamp{ Publish(life, k_Start) };
    EXPECT_TRUE(ReadOnce(life, true, stamp, k_Start + k_Millisecond));

    const std::int64_t now{ k_Start + 40'000 * k_Millisecond };
    const std::int64_t stalled{ life.BeginRead(now) };
    Publish(life, now);
    EXPECT_TRUE(life.IsAlive(true, stamp, now, stalled));
    EXPECT_EQ(life.Read().LateCount, 0u);
}

TEST(RequestLifeTests, TheTimeOfALateRequestDoesNotCountTheStalls)
{
    PresentBeatStore beats{};
    RequestLifeStore life{ beats };
    const RequestStamp stamp{ Publish(life, k_Start) };
    ReadUntil(life, stamp, k_Start + 128 * k_Millisecond);

    // The game stands still for five seconds and reads again before the next request.
    ReadOnce(life, true, stamp, k_Start + 5'128 * k_Millisecond);
    Publish(life, k_Start + 5'138 * k_Millisecond);

    const RequestLateness lateness{ life.Read() };
    EXPECT_EQ(lateness.LateCount, 1u);
    EXPECT_EQ(lateness.LastNanoseconds, 138 * k_Millisecond);
    EXPECT_EQ(lateness.LastStalledNanoseconds, 5'000 * k_Millisecond);
    EXPECT_EQ(life.TakeLongest(), 138 * k_Millisecond);
}

TEST(RequestLifeTests, ASecondReaderDoesNotChangeALateRequest)
{
    // The camera override is read by the game and by the render thread: the reads of one hide the stalls of the other from the age.
    PresentBeatStore beats{};
    RequestLifeStore life{ beats };
    const RequestStamp stamp{ Publish(life, k_Start) };

    EXPECT_TRUE(ReadOnce(life, true, stamp, k_Start));
    for (int read{ 1 }; read <= 10; ++read) EXPECT_TRUE(ReadOnce(life, true, stamp, k_Start + read * 40 * k_Millisecond));
    EXPECT_TRUE(ReadOnce(life, true, stamp, k_Start + 401 * k_Millisecond));
}

TEST(RequestLifeTests, ALateRequestCountsOnceAndKeepsItsNumbers)
{
    PresentBeatStore beats{};
    RequestLifeStore life{ beats };
    PublishLate(beats, life, k_Start);

    const RequestLateness lateness{ life.Read() };
    EXPECT_EQ(lateness.LateCount, 1u);
    EXPECT_FALSE(lateness.IsLate);
    EXPECT_EQ(lateness.LastNanoseconds, 144 * k_Millisecond);
    EXPECT_EQ(lateness.LastFrames, 1u);
    EXPECT_EQ(lateness.LastReads, 9u);
    EXPECT_EQ(life.TakeLongest(), 144 * k_Millisecond);
    EXPECT_EQ(life.TakeLongest(), 0);
}

TEST(RequestLifeTests, ARequestInTimeIsNotLate)
{
    PresentBeatStore beats{};
    RequestLifeStore life{ beats };

    const RequestStamp stamp{ Publish(life, k_Start) };
    EXPECT_TRUE(ReadUntil(life, stamp, k_Start + 100 * k_Millisecond));
    Publish(life, k_Start + 101 * k_Millisecond);
    EXPECT_EQ(life.Read().LateCount, 0u);
}

TEST(RequestLifeTests, AStallOfTheReaderIsNotALateRequest)
{
    PresentBeatStore beats{};
    RequestLifeStore life{ beats };

    const RequestStamp stamp{ Publish(life, k_Start) };
    EXPECT_TRUE(ReadOnce(life, true, stamp, k_Start + k_Millisecond));
    EXPECT_TRUE(ReadOnce(life, true, stamp, k_Start + 5'000 * k_Millisecond));
    EXPECT_EQ(life.Read().LateCount, 0u);
}

TEST(RequestLifeTests, ARequestThatAsksForNothingIsNeverLate)
{
    PresentBeatStore beats{};
    RequestLifeStore life{ beats };

    const RequestStamp stamp{ Publish(life, k_Start) };
    for (int read{ 0 }; read < 50; ++read) EXPECT_FALSE(ReadOnce(life, false, stamp, k_Start + read * 16 * k_Millisecond));
    EXPECT_EQ(life.Read().LateCount, 0u);
}

TEST(RequestLifeTests, TheLogWarnsOfARequestThatEndedWhileItIsStillLate)
{
    CollectingSink sink{};
    Log log{ sink };
    PresentBeatStore beats{};
    RequestLifeStore ownCamera{ beats };
    RequestLifeStore pov{ beats };
    RequestLifeStore cameraOverride{ beats };
    RequestWatchService watch{ log, beats, ownCamera, pov, cameraOverride };
    const std::chrono::steady_clock::time_point start{ std::chrono::hours{ 1 } };

    const RequestStamp stamp{ Publish(pov, k_Start) };
    for (int frame{ 0 }; frame < 3; ++frame) beats.Beat(k_PresentThread);
    ReadUntil(pov, stamp, k_Start + 200 * k_Millisecond);

    watch.Update(k_GameThread, start);
    watch.Update(k_GameThread, start);
    ASSERT_EQ(sink.m_Messages.size(), 2u);
    EXPECT_EQ(sink.m_Messages[1].Message, "The request of the POV ended 1 times without being withdrawn. In the match: 1 with a silent Viewer, 0 not repeated in 30 s.");
    EXPECT_EQ(sink.CountOf(Common::Log::Type::LogLevel::Warning), 1u);

    watch.Finish();
    EXPECT_TRUE(sink.m_Messages.back().Message.ends_with("POV 1 (longest 192 ms, 1 ended), camera override 0 (longest 0 ms, 0 ended)."));

    // The request was still late: the time until the next match is not its own.
    Publish(pov, k_Start + 90'000 * k_Millisecond);
    watch.Update(k_GameThread, start + std::chrono::seconds{ 90 });
    watch.Finish();
    EXPECT_TRUE(sink.m_Messages.back().Message.ends_with("POV 0 (longest 0 ms, 0 ended), camera override 0 (longest 0 ms, 0 ended)."));
}

TEST(RequestLifeTests, TheLogTellsTheThreadsTheLateRequestsAndTheMatch)
{
    CollectingSink sink{};
    Log log{ sink };
    PresentBeatStore beats{};
    RequestLifeStore ownCamera{ beats };
    RequestLifeStore pov{ beats };
    RequestLifeStore cameraOverride{ beats };
    RequestWatchService watch{ log, beats, ownCamera, pov, cameraOverride };
    const std::chrono::steady_clock::time_point start{ std::chrono::hours{ 1 } };

    // Without a frame of Present the thread is not known, and without a late request there is nothing to say.
    watch.Update(k_GameThread, start);
    EXPECT_EQ(beats.GetGameFrame(), 1u);
    EXPECT_EQ(beats.GetGameThread(), k_GameThread);
    EXPECT_TRUE(sink.m_Messages.empty());

    beats.Beat(k_PresentThread);
    watch.Update(k_GameThread, start);
    watch.Update(k_GameThread, start);
    ASSERT_EQ(sink.m_Messages.size(), 1u);
    EXPECT_EQ(sink.m_Messages[0].Message, "Present runs on thread 11 and the game on thread 22 (two threads).");

    PublishLate(beats, ownCamera, k_Start);
    watch.Update(k_GameThread, start);
    ASSERT_EQ(sink.m_Messages.size(), 2u);
    EXPECT_EQ(sink.m_Messages[1].Message, "The request of the own camera was late 1 times (1 in the match). The last one: 144 ms (the game stood still 0 ms more), 1 frames of Present, 9 reads. Longest 144 ms.");

    // Two more in the next seconds are one line, when the period is over.
    PublishLate(beats, ownCamera, 2 * k_Start);
    PublishLate(beats, ownCamera, 3 * k_Start);
    watch.Update(k_GameThread, start + std::chrono::seconds{ 4 });
    EXPECT_EQ(sink.m_Messages.size(), 2u);
    watch.Update(k_GameThread, start + std::chrono::seconds{ 5 });
    ASSERT_EQ(sink.m_Messages.size(), 3u);
    EXPECT_TRUE(sink.m_Messages[2].Message.starts_with("The request of the own camera was late 2 times (3 in the match)."));

    watch.Finish();
    ASSERT_EQ(sink.m_Messages.size(), 4u);
    EXPECT_EQ(sink.m_Messages[3].Message, "Match over after 7 frames of Present. Late requests: own camera 3 (longest 144 ms, 0 ended), POV 0 (longest 0 ms, 0 ended), camera override 0 (longest 0 ms, 0 ended).");

    // Nothing ran since: there is no second match to close.
    watch.Finish();
    EXPECT_EQ(sink.m_Messages.size(), 4u);

    // The next match starts from zero.
    watch.Update(k_GameThread, start + std::chrono::seconds{ 20 });
    watch.Finish();
    EXPECT_TRUE(sink.m_Messages.back().Message.ends_with("own camera 0 (longest 0 ms, 0 ended), POV 0 (longest 0 ms, 0 ended), camera override 0 (longest 0 ms, 0 ended)."));
}