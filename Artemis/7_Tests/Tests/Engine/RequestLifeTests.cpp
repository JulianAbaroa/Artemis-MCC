#include <gtest/gtest.h>

import Common.Log.System;
import Common.Log.Type;
import Engine.Base.Memory.State;
import Engine.Base.Memory.System;
import Engine.Base.Memory.Type;
import Tests.Support.Log;
import std;

// The life of the requests of the Viewer (own camera, POV, camera override): how late they are and what the log says about it (DA0379). No game and no
// clock needed, the time is a parameter.

namespace
{
    using Common::Log::System::Log;
    using Engine::Base::Memory::State::PresentBeatStore;
    using Engine::Base::Memory::State::RequestLifeStore;
    using Engine::Base::Memory::System::RequestWatchService;
    using Engine::Base::Memory::Type::Store::RequestLateness;
    using Engine::Base::Memory::Type::Store::RequestStamp;
    using Tests::Support::Log::CollectingSink;

    constexpr std::int64_t k_Millisecond{ 1'000'000 };
    constexpr std::int64_t k_Start{ 1'000 * k_Millisecond };
    constexpr std::chrono::milliseconds k_MaxAge{ 100 };
    constexpr std::uint32_t k_PresentThread{ 11 };
    constexpr std::uint32_t k_GameThread{ 22 };

    // Publishes a request in the frame in progress.
    auto Publish(RequestLifeStore& life, std::int64_t now) -> RequestStamp
    {
        const RequestStamp stamp{ life.MakeStamp(now) };
        life.Renew(stamp);
        return stamp;
    }

    // The game reads the request every 16 ms from its stamp to the end.
    // return: Whether it held at every read.
    auto ReadUntil(RequestLifeStore& life, const RequestStamp& stamp, std::int64_t end) -> bool
    {
        bool isAlive{ true };
        for (std::int64_t now{ stamp.Nanoseconds }; now <= end; now += 16 * k_Millisecond) isAlive = life.IsAlive(true, stamp, now, k_MaxAge) && isAlive;
        return isAlive;
    }

    // One request that takes 144 ms to be repeated, with the game reading all along.
    auto PublishLate(PresentBeatStore& beats, RequestLifeStore& life, std::int64_t start) -> void
    {
        // The game was reading before too: without this read the time since the last case would be a stall.
        life.IsAlive(false, RequestStamp{}, start - k_Millisecond, k_MaxAge);

        beats.Beat(k_PresentThread);
        const RequestStamp stamp{ Publish(life, start) };
        ReadUntil(life, stamp, start + 143 * k_Millisecond);
        beats.Beat(k_PresentThread);
        Publish(life, start + 144 * k_Millisecond);
    }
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
    EXPECT_TRUE(life.IsAlive(true, stamp, k_Start + k_Millisecond, k_MaxAge));
    EXPECT_TRUE(life.IsAlive(true, stamp, k_Start + 5'000 * k_Millisecond, k_MaxAge));
    EXPECT_EQ(life.Read().LateCount, 0u);
}

TEST(RequestLifeTests, ARequestThatAsksForNothingIsNeverLate)
{
    PresentBeatStore beats{};
    RequestLifeStore life{ beats };

    const RequestStamp stamp{ Publish(life, k_Start) };
    for (int read{ 0 }; read < 50; ++read) EXPECT_FALSE(life.IsAlive(false, stamp, k_Start + read * 16 * k_Millisecond, k_MaxAge));
    EXPECT_EQ(life.Read().LateCount, 0u);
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
    EXPECT_TRUE(sink.m_Messages.empty());

    beats.Beat(k_PresentThread);
    watch.Update(k_GameThread, start);
    watch.Update(k_GameThread, start);
    ASSERT_EQ(sink.m_Messages.size(), 1u);
    EXPECT_EQ(sink.m_Messages[0].Message, "Present runs on thread 11 and the game on thread 22 (two threads).");

    PublishLate(beats, ownCamera, k_Start);
    watch.Update(k_GameThread, start);
    ASSERT_EQ(sink.m_Messages.size(), 2u);
    EXPECT_EQ(sink.m_Messages[1].Message, "The request of the own camera was late 1 times (1 in the match). The last one: 144 ms, 1 frames of Present, 9 reads. Longest 144 ms.");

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
    EXPECT_EQ(sink.m_Messages[3].Message, "Match over after 7 frames of Present. Late requests: own camera 3 (longest 144 ms), POV 0 (longest 0 ms), camera override 0 (longest 0 ms).");

    // Nothing ran since: there is no second match to close.
    watch.Finish();
    EXPECT_EQ(sink.m_Messages.size(), 4u);

    // The next match starts from zero.
    watch.Update(k_GameThread, start + std::chrono::seconds{ 20 });
    watch.Finish();
    EXPECT_TRUE(sink.m_Messages.back().Message.ends_with("own camera 0 (longest 0 ms), POV 0 (longest 0 ms), camera override 0 (longest 0 ms)."));
}