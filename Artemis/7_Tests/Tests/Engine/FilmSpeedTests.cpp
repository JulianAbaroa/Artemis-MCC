#include <gtest/gtest.h>

import Services.Layer;
import Engine.Base.Layer;
import Engine.Base.Film.Type;
import Engine.Base.Film.State;
import Engine.Base.Film.System;
import std;

// The speed of the films of the theater (BOT4): the globals read from the code of the engine, the decision of what to write, the store, and the
// service over a film made of plain memory. No game needed.

namespace
{
    using Engine::Base::Film::State::FilmSpeedStore;
    using Engine::Base::Film::System::DecideFilmSpeed;
    using Engine::Base::Film::System::FilmSpeedService;
    using Engine::Base::Film::System::ReadFilmScaleGlobals;
    using Engine::Base::Film::Type::FilmScaleGlobals;
    using Engine::Base::Film::Type::k_FilmScaleRva;
    using Engine::Base::Film::Type::k_FilmScaleSourceRva;
    using Engine::Base::Film::Type::k_FilmSpeedDelay;
    using Engine::Base::Film::Type::k_SetFilmScaleRva;
    using Engine::Base::Film::Type::k_SetFilmScaleSize;

    using std::chrono::milliseconds;
    using std::chrono::steady_clock;

    // The setter of haloreach.dll (rva 0x5BF64).
    constexpr std::array<std::uint8_t, k_SetFilmScaleSize> k_SetterCode{ 0xF3, 0x0F, 0x5F, 0x05, 0xC8, 0xE4, 0xA1, 0x00, 0xF3, 0x0F, 0x10, 0x0D, 0x88, 0xF2,
        0xA2, 0x00, 0x0F, 0x2F, 0xC8, 0x76, 0x0A, 0xF3, 0x0F, 0x11, 0x05, 0xBB, 0x2E, 0x73, 0x02, 0xEB, 0x0A, 0xC7, 0x05, 0xAF, 0x2E, 0x73, 0x02, 0x00, 0x00,
        0x40, 0x40, 0x88, 0x15, 0xAD, 0x2E, 0x73, 0x02, 0xC3 };

    // A film being played: the thread context, the game globals and the two globals of the speed.
    class FilmSpeedTests : public testing::Test
    {
    protected:
        auto SetUp() -> void override
        {
            m_Context[0x48 / sizeof(std::uintptr_t)] = reinterpret_cast<std::uintptr_t>(m_GameGlobals.data());
            m_GameGlobals[0x1DA] = 1;
            m_Base.m_LifecycleStore.MarkLoaded(m_Base.m_LifecycleStore.GetTeardownEpoch());
            m_Speed.Attach(&m_Scale, &m_Source);
        }

        // Runs one frame, a time after the start.
        auto Frame(milliseconds time) -> void
        {
            m_Speed.Update(reinterpret_cast<std::uintptr_t>(m_Context.data()), m_Start + time);
        }

        // Loads the film and waits until the speed may change.
        auto Play() -> void
        {
            this->Frame(milliseconds{ 0 });
            this->Frame(k_FilmSpeedDelay);
        }

        Services::Layer m_Service{};
        Engine::Base::Layer m_Base{ m_Service };
        FilmSpeedStore& m_Store{ m_Base.m_FilmSpeedStore };
        FilmSpeedService& m_Speed{ m_Base.m_FilmSpeedService };

        std::array<std::uintptr_t, 0x20> m_Context{};
        std::array<std::uint8_t, 0x200> m_GameGlobals{};
        float m_Scale{ 1.0f };
        std::uint8_t m_Source{ 0 };
        steady_clock::time_point m_Start{ steady_clock::now() };
    };
}

TEST(FilmSpeedCodeTests, TheSetterWritesTheKnownGlobals)
{
    EXPECT_EQ(ReadFilmScaleGlobals(k_SetterCode, k_SetFilmScaleRva), (FilmScaleGlobals{ .Scale = k_FilmScaleRva, .Source = k_FilmScaleSourceRva }));
}

TEST(FilmSpeedCodeTests, TwoWritesToDifferentPlacesAreRefused)
{
    auto code{ k_SetterCode };
    code[0x21] ^= 0x10;
    EXPECT_FALSE(ReadFilmScaleGlobals(code, k_SetFilmScaleRva));
}

TEST(FilmSpeedDecisionTests, OnlyTheNormalSpeedAndTheOneOfArtemisChange)
{
    EXPECT_EQ(DecideFilmSpeed(8.0f, 0.0f, 1.0f, false), 8.0f);
    EXPECT_EQ(DecideFilmSpeed(4.0f, 8.0f, 8.0f, false), 4.0f) << "another request";
    EXPECT_EQ(DecideFilmSpeed(8.0f, 8.0f, 3.0f, false), 8.0f) << "a menu gave it back clamped";
    EXPECT_EQ(DecideFilmSpeed(0.0f, 8.0f, 8.0f, false), 1.0f) << "the request ended";
    EXPECT_EQ(DecideFilmSpeed(0.0f, 8.0f, 3.0f, false), 1.0f);

    EXPECT_FALSE(DecideFilmSpeed(8.0f, 8.0f, 8.0f, false));
    EXPECT_FALSE(DecideFilmSpeed(8.0f, 8.0f, 0.0f, false)) << "paused or over";
    EXPECT_FALSE(DecideFilmSpeed(2.0f, 2.0f, 3.0f, false)) << "the trigger of the user";
    EXPECT_FALSE(DecideFilmSpeed(8.0f, 8.0f, 0.5f, false)) << "the trigger, slower";
    EXPECT_FALSE(DecideFilmSpeed(8.0f, 0.0f, 1.0f, true)) << "a jump";
    EXPECT_FALSE(DecideFilmSpeed(0.0f, 0.0f, 1.0f, false));
    EXPECT_FALSE(DecideFilmSpeed(0.0f, 0.0f, 3.0f, false));
}

TEST(FilmSpeedStoreTests, TheRequestIsClampedAndNothingElseIsARequest)
{
    FilmSpeedStore store{};
    EXPECT_EQ(store.GetRequestedSpeed(), 0.0f);
    EXPECT_FALSE(store.GetCurrentSpeed());

    store.SetRequestedSpeed(50.0f);
    EXPECT_EQ(store.GetRequestedSpeed(), 10.0f);
    store.SetRequestedSpeed(0.01f);
    EXPECT_EQ(store.GetRequestedSpeed(), 0.1f);

    for (const float speed : { 0.0f, -2.0f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity() })
    {
        store.SetRequestedSpeed(8.0f);
        store.SetRequestedSpeed(speed);
        EXPECT_EQ(store.GetRequestedSpeed(), 0.0f) << speed;
    }
}

TEST_F(FilmSpeedTests, ItStartsOneSecondAfterTheMapIsLoaded)
{
    m_Store.SetRequestedSpeed(8.0f);
    m_Base.m_LifecycleStore.MarkLoaded(m_Base.m_LifecycleStore.GetTeardownEpoch() + 1);
    this->Frame(milliseconds{ 0 });
    this->Frame(milliseconds{ 5000 });
    EXPECT_EQ(m_Scale, 1.0f) << "the map is not loaded";
    EXPECT_EQ(m_Store.GetCurrentSpeed(), 1.0f);

    m_Base.m_LifecycleStore.MarkLoaded(m_Base.m_LifecycleStore.GetTeardownEpoch());
    this->Frame(milliseconds{ 6000 });
    this->Frame(milliseconds{ 6999 });
    EXPECT_EQ(m_Scale, 1.0f);
    this->Frame(milliseconds{ 7000 });
    EXPECT_EQ(m_Scale, 8.0f);
    EXPECT_EQ(m_Store.GetCurrentSpeed(), 8.0f);
}

TEST_F(FilmSpeedTests, WithoutARequestTheFilmIsNeverWritten)
{
    for (const float scale : { 1.0f, 0.0f, 3.0f, 0.5f })
    {
        m_Scale = scale;
        this->Play();
        EXPECT_EQ(m_Scale, scale);
    }
}

TEST_F(FilmSpeedTests, APauseAndAJumpKeepTheirSpeedAndTheRequestComesBack)
{
    m_Store.SetRequestedSpeed(8.0f);
    this->Play();

    m_Scale = 0.0f;
    this->Frame(milliseconds{ 2000 });
    EXPECT_EQ(m_Scale, 0.0f);

    m_Scale = 3.0f;
    this->Frame(milliseconds{ 3000 });
    EXPECT_EQ(m_Scale, 8.0f) << "the menu closes";

    m_Scale = 1.0f;
    m_Source = 1;
    this->Frame(milliseconds{ 4000 });
    EXPECT_EQ(m_Scale, 1.0f);

    m_Source = 0;
    this->Frame(milliseconds{ 5000 });
    EXPECT_EQ(m_Scale, 8.0f);
}

TEST_F(FilmSpeedTests, WithoutTheRequestTheFilmGoesBackOnceAndIsLeftAlone)
{
    m_Store.SetRequestedSpeed(8.0f);
    this->Play();

    // The request ends in a pause: the speed goes back when the film plays again.
    m_Store.SetRequestedSpeed(0.0f);
    m_Scale = 0.0f;
    this->Frame(milliseconds{ 2000 });
    EXPECT_EQ(m_Scale, 0.0f);
    m_Scale = 3.0f;
    this->Frame(milliseconds{ 3000 });
    EXPECT_EQ(m_Scale, 1.0f);

    m_Scale = 3.0f;
    this->Frame(milliseconds{ 4000 });
    EXPECT_EQ(m_Scale, 3.0f) << "now it is the trigger of the user";
}

TEST_F(FilmSpeedTests, AMatchIsNeverTouched)
{
    m_GameGlobals[0x1DA] = 0;
    m_Store.SetRequestedSpeed(8.0f);
    this->Play();
    EXPECT_EQ(m_Scale, 1.0f);
    EXPECT_FALSE(m_Store.GetCurrentSpeed());

    m_Speed.Update(0, m_Start);
    m_Speed.Update(1, m_Start);
    EXPECT_EQ(m_Scale, 1.0f);
}

TEST_F(FilmSpeedTests, TheNextFilmWaitsAgainAndKeepsTheRequest)
{
    m_Store.SetRequestedSpeed(8.0f);
    this->Play();
    m_Speed.Uninstall();
    EXPECT_EQ(m_Scale, 1.0f) << "Artemis leaves the film as it was";
    EXPECT_FALSE(m_Store.GetCurrentSpeed());

    this->Frame(milliseconds{ 9000 });
    EXPECT_EQ(m_Scale, 1.0f) << "nothing is attached";

    m_Speed.Attach(&m_Scale, &m_Source);
    this->Frame(milliseconds{ 10000 });
    EXPECT_EQ(m_Scale, 1.0f);
    this->Frame(milliseconds{ 11000 });
    EXPECT_EQ(m_Scale, 8.0f);
}

TEST_F(FilmSpeedTests, AnInstallThatFailsForgetsTheGlobalsOfBefore)
{
    m_Store.SetRequestedSpeed(8.0f);
    this->Play();
    EXPECT_FALSE(m_Speed.Install()) << "there is no game";

    m_Scale = 1.0f;
    this->Play();
    m_Speed.Uninstall();
    EXPECT_EQ(m_Scale, 1.0f);
}

TEST(FilmSpeedInstallTests, WithoutTheGameItSaysSoAndDoesNothing)
{
    Services::Layer service{};
    Engine::Base::Layer base{ service };

    EXPECT_FALSE(base.m_FilmSpeedService.Install());
    EXPECT_TRUE(base.m_FilmSpeedStore.IsUnsupported());
    base.m_FilmSpeedStore.SetRequestedSpeed(8.0f);
    base.m_FilmSpeedService.Update(1, steady_clock::now());
    base.m_FilmSpeedService.Uninstall();
    EXPECT_FALSE(base.m_FilmSpeedStore.GetCurrentSpeed());
}