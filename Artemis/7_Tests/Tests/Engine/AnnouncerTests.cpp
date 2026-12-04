#include <gtest/gtest.h>

import Services.Layer;
import Engine.Base.Layer;
import Engine.Base.Audio.Type;
import Engine.Base.Audio.State;
import Engine.Base.Audio.System;
import std;

// The volume of the announcer (RE.1): the pure decision of when to call the engine, the store with its two requests, and the service without the
// game. No game needed.

namespace
{
    using Engine::Base::Audio::State::AnnouncerStore;
    using Engine::Base::Audio::System::DecideAnnouncerCall;
    using Engine::Base::Audio::Type::k_AnnouncerRefreshPeriod;

    using std::chrono::nanoseconds;

    constexpr nanoseconds k_Soon{ std::chrono::milliseconds{ 10 } };
    constexpr nanoseconds k_Late{ k_AnnouncerRefreshPeriod };
}

TEST(AnnouncerTests, TheDefaultGainNeverSentLeavesTheGameUntouched)
{
    for (const bool isNewEpoch : { false, true })
    {
        for (const nanoseconds since : { k_Soon, k_Late, nanoseconds::max() })
        {
            EXPECT_FALSE(DecideAnnouncerCall(1.0f, std::nullopt, isNewEpoch, since));
        }
    }
}

TEST(AnnouncerTests, AGainThatIsNotTheDefaultIsSentTheFirstTime)
{
    EXPECT_TRUE(DecideAnnouncerCall(0.0f, std::nullopt, false, k_Soon));
    EXPECT_TRUE(DecideAnnouncerCall(0.5f, std::nullopt, false, k_Soon));
}

TEST(AnnouncerTests, AChangedRequestIsSentAtOnce)
{
    EXPECT_TRUE(DecideAnnouncerCall(0.2f, std::optional<float>{ 0.5f }, false, k_Soon));
    EXPECT_TRUE(DecideAnnouncerCall(0.0f, std::optional<float>{ 1.0f }, false, k_Soon));
}

TEST(AnnouncerTests, BackToTheDefaultIsSentOnceAndThenNeverAgain)
{
    EXPECT_TRUE(DecideAnnouncerCall(1.0f, std::optional<float>{ 0.0f }, false, k_Soon));

    for (const bool isNewEpoch : { false, true })
    {
        for (const nanoseconds since : { k_Soon, k_Late })
        {
            EXPECT_FALSE(DecideAnnouncerCall(1.0f, std::optional<float>{ 1.0f }, isNewEpoch, since));
        }
    }
}

TEST(AnnouncerTests, ASameGainIsRefreshedEveryPeriodAndAtANewEpoch)
{
    EXPECT_FALSE(DecideAnnouncerCall(0.3f, std::optional<float>{ 0.3f }, false, k_Soon));
    EXPECT_TRUE(DecideAnnouncerCall(0.3f, std::optional<float>{ 0.3f }, false, k_Late));
    EXPECT_TRUE(DecideAnnouncerCall(0.3f, std::optional<float>{ 0.3f }, true, k_Soon));

    // A clock that has no last call (the maximum) counts as late.
    EXPECT_TRUE(DecideAnnouncerCall(0.3f, std::optional<float>{ 0.3f }, false, (nanoseconds::max)()));

    // Just under the period it waits.
    EXPECT_FALSE(DecideAnnouncerCall(0.0f, std::optional<float>{ 0.0f }, false, k_Late - nanoseconds{ 1 }));
}

TEST(AnnouncerTests, TheStoreGivesTheBenchRequestWhenItIsSetAndTheViewerOneOtherwise)
{
    AnnouncerStore store{};
    EXPECT_FLOAT_EQ(store.GetRequestedGain(), 1.0f);

    store.SetViewerGain(0.4f);
    EXPECT_FLOAT_EQ(store.GetRequestedGain(), 0.4f);

    store.SetBenchGain(0.0f);
    EXPECT_TRUE(store.IsBenchGainSet());
    EXPECT_FLOAT_EQ(store.GetRequestedGain(), 0.0f);
    EXPECT_FLOAT_EQ(store.GetViewerGain(), 0.4f);

    store.ClearBenchGain();
    EXPECT_FALSE(store.IsBenchGainSet());
    EXPECT_FLOAT_EQ(store.GetRequestedGain(), 0.4f);
}

TEST(AnnouncerTests, TheStoreClampsTheGainAndTreatsNotANumberAsTheDefault)
{
    AnnouncerStore store{};

    store.SetViewerGain(-3.0f);
    EXPECT_FLOAT_EQ(store.GetViewerGain(), 0.0f);

    store.SetViewerGain(7.0f);
    EXPECT_FLOAT_EQ(store.GetViewerGain(), 1.0f);

    store.SetViewerGain(0.5f);
    store.SetViewerGain(std::numeric_limits<float>::quiet_NaN());
    EXPECT_FLOAT_EQ(store.GetViewerGain(), 1.0f);

    store.SetBenchGain(std::numeric_limits<float>::infinity());
    EXPECT_FLOAT_EQ(store.GetRequestedGain(), 1.0f);
}

TEST(AnnouncerTests, TheStoreCountsCallsAndResetsAndZeroesThemKeepingTheRequests)
{
    AnnouncerStore store{};
    store.SetViewerGain(0.25f);
    store.CountCall();
    store.CountCall();
    store.CountReset();
    EXPECT_EQ(store.GetCallCount(), 2u);
    EXPECT_EQ(store.GetResetCount(), 1u);

    store.ResetCounts();
    EXPECT_EQ(store.GetCallCount(), 0u);
    EXPECT_EQ(store.GetResetCount(), 0u);
    EXPECT_FLOAT_EQ(store.GetViewerGain(), 0.25f);
}

TEST(AnnouncerTests, TheServiceWithoutTheGameDoesNothing)
{
    Services::Layer service{};
    Engine::Base::Layer base{ service };

    // No haloreach.dll in the process: nothing is found and nothing is called, whatever the request.
    base.m_AnnouncerStore.SetViewerGain(0.0f);
    base.m_AnnouncerService.Update(0);
    base.m_AnnouncerService.Update(1);
    base.m_AnnouncerService.Update(1);

    EXPECT_EQ(base.m_AnnouncerStore.GetCallCount(), 0u);
    EXPECT_EQ(base.m_AnnouncerStore.GetResetCount(), 0u);
}