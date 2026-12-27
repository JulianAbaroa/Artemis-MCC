#include <gtest/gtest.h>

import Common.Log.System;
import Common.Math.Type;
import Common.Semantic.Type;
import Common.Team.Type;
import Services.Settings.State;
import Blam.Layout.MatchFile.Type;
import Blam.Layout.MatchFile.System;
import DevTools.Viewer.Recap.Type;
import DevTools.Viewer.Recap.State;
import DevTools.Viewer.Recap.System;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Theater.State;
import DevTools.Viewer.Theater.System;
import Tests.Support.Log;
import std;

// The recap of a match (BOT2 V1): the tracks with their cuts, what is shown at a tick and the ribbon of a trail. From samples made here, without a file.

namespace
{
    using Common::Log::System::Log;
    using Common::Math::Type::Vec2;
    using Common::Math::Type::Vec3;
    using Common::Semantic::Type::Event;
    using Common::Semantic::Type::FlagState;
    using Common::Team::Type::Team;
    using Services::Settings::State::SettingsStore;
    using DevTools::Viewer::Recap::State::RecapStore;
    using Tests::Support::Log::CollectingSink;
    using Blam::Layout::MatchFile::Type::MatchEventRow;
    using Blam::Layout::MatchFile::Type::MatchFlagRow;
    using Blam::Layout::MatchFile::Type::MatchMeta;
    using Blam::Layout::MatchFile::Type::MatchPlayerRow;
    using Blam::Layout::MatchFile::Type::MatchRecording;
    using Blam::Layout::MatchFile::Type::MatchSample;
    using Blam::Layout::MatchFile::Type::MatchSampleIndex;
    using Blam::Layout::MatchFile::Type::MatchWriterState;
    using DevTools::Viewer::Recap::System::ListRecapFiles;
    using DevTools::Viewer::Recap::System::MakeDashes;
    using DevTools::Viewer::Recap::System::MakeRecapMatch;
    using DevTools::Viewer::Recap::System::MakeRecapFrame;
    using DevTools::Viewer::Recap::System::MakeRecapTracks;
    using DevTools::Viewer::Recap::System::MakeRibbon;
    using DevTools::Viewer::Recap::System::MakeSpeedPlan;
    using DevTools::Viewer::Recap::System::PlayAt;
    using DevTools::Viewer::Recap::System::RecapReaderService;
    using DevTools::Viewer::Recap::System::ScoreAt;
    using DevTools::Viewer::Recap::System::ThinRibbon;
    using DevTools::Viewer::Recap::System::VideoPlanService;
    using DevTools::Viewer::Recap::Type::RecapFlagSample;
    using DevTools::Viewer::Recap::Type::RecapFrame;
    using DevTools::Viewer::Recap::Type::RecapMatch;
    using DevTools::Viewer::Recap::Type::RecapPlay;
    using DevTools::Viewer::Recap::Type::RecapPlayerSample;
    using DevTools::Viewer::Recap::Type::RecapSample;
    using DevTools::Viewer::Recap::Type::RecapTrack;
    using DevTools::Viewer::Recap::Type::RecapTrail;
    using DevTools::Viewer::Recap::Type::RibbonPoint;
    using DevTools::Viewer::Recap::Type::RibbonVertex;
    using DevTools::Viewer::Theater::State::TheaterStore;
    using DevTools::Viewer::Theater::System::FilmAt;
    using DevTools::Viewer::Theater::System::VideoAt;
    using DevTools::Viewer::Theater::Type::SpeedPlan;
    using DevTools::Viewer::Theater::Type::TheaterFilmTick;

    using Blam::Layout::MatchFile::Type::k_NoSlot;
    using Blam::Layout::MatchFile::Type::k_MatchSampleEveryTicks;
    using DevTools::Viewer::Recap::Type::k_RibbonSides;
    using DevTools::Viewer::Theater::Type::k_MaxFilmSpeed;
    using DevTools::Viewer::Theater::Type::k_VideoClosingSeconds;

    constexpr std::uint32_t k_Biped{ 0xE0010001 };
    constexpr float k_LongTrail{ 6000.0f };

    auto At(float x, std::uint32_t biped = k_Biped, std::uint8_t slot = 3) -> RecapPlayerSample
    {
        return RecapPlayerSample{ .Slot = slot, .Team = Team::Blue, .Biped = biped, .Position = { x, 0.0f, 10.0f } };
    }

    // One player at each place, a sample apart. NaN is a sample without the player.
    auto Walk(std::initializer_list<float> places) -> std::vector<RecapSample>
    {
        std::vector<RecapSample> samples{};
        for (const float x : places)
        {
            RecapSample sample{ .Tick = 100 + static_cast<std::uint32_t>(samples.size()) * k_MatchSampleEveryTicks };
            if (!std::isnan(x)) sample.Players.push_back(At(x));
            samples.push_back(std::move(sample));
        }
        return samples;
    }

    auto MatchOf(const std::vector<RecapSample>& samples) -> RecapMatch
    {
        return RecapMatch{ .Tracks = MakeRecapTracks(samples) };
    }

    auto JoinedOf(const std::vector<RecapSample>& samples) -> std::vector<bool>
    {
        std::vector<bool> joined{};
        for (const RecapTrack& track : MakeRecapTracks(samples))
        {
            for (const auto& point : track.Points) joined.push_back(point.IsJoined);
        }
        return joined;
    }

    constexpr float k_Dead{ std::numeric_limits<float>::quiet_NaN() };

    // A match of two teams made sample by sample (10 per second), with the flag of Red at 0, 0, 0. Slot 0 is Red and slot 1 is Blue. Both walk, so they count.
    struct Script
    {
        MatchRecording Recording{};

        // Adds the samples of some seconds.
        auto Play(float seconds, const std::function<void(std::uint32_t tick, std::array<MatchPlayerRow, 2>& players, MatchFlagRow& flag)>& change = {}, std::array<std::int16_t, 2> score = {}) -> void
        {
            for (int i{ 0 }; i < static_cast<int>(seconds * 10.0f); ++i)
            {
                const std::uint32_t tick{ static_cast<std::uint32_t>(Recording.Samples.size()) * k_MatchSampleEveryTicks };
                std::array<MatchPlayerRow, 2> players{};
                for (std::uint8_t slot{ 0 }; slot < 2; ++slot)
                {
                    players[slot] = MatchPlayerRow{ .Slot = slot, .Team = slot, .Bits = 3, .Connection = 1, .Position = { static_cast<float>(tick) / 60.0f, 50.0f * slot, 1.0f },
                        .Aim = { 0, 32767, 0 }, .Biped = k_Biped + slot };
                }

                MatchFlagRow flag{ .BaseTeam = 0 };
                if (change) change(tick, players, flag);

                Recording.Samples.push_back(MatchSampleIndex{ .Row = { .Tick = tick, .PlayerCount = 2, .FlagCount = 1, .Score = score }, .FirstPlayer = static_cast<std::uint32_t>(Recording.Players.size()),
                    .FirstFlag = static_cast<std::uint32_t>(Recording.Flags.size()) });
                Recording.Players.insert(Recording.Players.end(), players.begin(), players.end());
                Recording.Flags.push_back(flag);
            }
        }

        auto Now() const -> std::uint32_t
        {
            return static_cast<std::uint32_t>(Recording.Samples.size()) * k_MatchSampleEveryTicks;
        }

        auto Add(Event kind, std::uint32_t tick, std::uint8_t cause, std::uint8_t effect = k_NoSlot) -> void
        {
            Recording.Events.push_back(MatchEventRow{ .Tick = tick, .Kind = static_cast<std::uint8_t>(kind), .CauseSlot = cause, .EffectSlot = effect });
        }

        // Blue carries the flag of Red that many seconds, away from its stand at 2 units per second.
        auto Carry(float seconds) -> void
        {
            const std::uint32_t start{ this->Now() };
            this->Play(seconds, [start](std::uint32_t tick, std::array<MatchPlayerRow, 2>&, MatchFlagRow& flag) {
                flag.State = static_cast<std::uint8_t>(FlagState::Carried);
                flag.CarrierSlot = 1;
                flag.Position = { static_cast<float>(tick - start) / 30.0f, 0.0f, 0.0f };
            });
        }
    };
}

TEST(RecapTracksTests, AWalkIsOnePieceAndItsFirstPointStartsIt)
{
    EXPECT_EQ(JoinedOf(Walk({ 0.0f, 1.0f, 2.0f, 2.5f })), (std::vector<bool>{ false, true, true, true }));
}

TEST(RecapTracksTests, ANewBipedIsANewLife)
{
    std::vector<RecapSample> samples{ Walk({ 0.0f, 1.0f, 2.0f }) };
    samples[2].Players[0].Biped = k_Biped + 1;
    EXPECT_EQ(JoinedOf(samples), (std::vector<bool>{ false, true, false }));
}

TEST(RecapTracksTests, ALongGapIsACutAndAShortOneIsNot)
{
    std::vector<RecapSample> samples{ Walk({ 0.0f, 1.0f, 2.0f }) };
    samples[1].Tick = samples[0].Tick + 23;
    samples[2].Tick = samples[1].Tick + 31;
    EXPECT_EQ(JoinedOf(samples), (std::vector<bool>{ false, true, false }));
}

TEST(RecapTracksTests, AFarStepWithSamplesMissingIsACut)
{
    std::vector<RecapSample> samples{ Walk({ 0.0f, 1.0f, 13.0f }) };
    samples[2].Tick = samples[1].Tick + 30;
    EXPECT_EQ(JoinedOf(samples), (std::vector<bool>{ false, true, false }));

    samples[2].Players[0].Position.X = 9.0f;
    EXPECT_EQ(JoinedOf(samples), (std::vector<bool>{ false, true, true }));
}

TEST(RecapTracksTests, ATeleportIsACutHoweverFastThePlayerWas)
{
    // 100 units in a sample, between two fast steps of 10.
    EXPECT_EQ(JoinedOf(Walk({ 0.0f, 10.0f, 110.0f, 120.0f })), (std::vector<bool>{ false, true, false, true }));
}

TEST(RecapTracksTests, AShortTeleportIsACutBecauseThePlayerWasSlowOnBothSides)
{
    EXPECT_EQ(JoinedOf(Walk({ 0.0f, 0.3f, 8.0f, 8.3f })), (std::vector<bool>{ false, true, false, true }));
}

TEST(RecapTracksTests, AManCannonIsNotATeleport)
{
    EXPECT_EQ(JoinedOf(Walk({ 0.0f, 0.3f, 8.0f, 15.0f, 21.0f })), (std::vector<bool>{ false, true, true, true, true }));
}

TEST(RecapTracksTests, ATickThatRepeatsOrGoesBackIsLeftOut)
{
    std::vector<RecapSample> samples{ Walk({ 0.0f, 1.0f, 50.0f, 60.0f, 2.0f }) };
    samples[2].Tick = samples[1].Tick;
    samples[3].Tick = samples[0].Tick;

    const std::vector<RecapTrack> tracks{ MakeRecapTracks(samples) };
    ASSERT_EQ(tracks.size(), 1u);
    ASSERT_EQ(tracks[0].Points.size(), 3u);
    EXPECT_FLOAT_EQ(tracks[0].Points[2].Position.X, 2.0f);
}

TEST(RecapTracksTests, AFlagWithoutACarrierIsNobodys)
{
    std::vector<RecapSample> samples{ Walk({ 0.0f, 1.0f }) };
    samples[0].Flags = { RecapFlagSample{ .Owner = Team::Red, .CarrierSlot = k_NoSlot } };
    samples[0].Players.push_back(At(5.0f, k_Biped, k_NoSlot));
    samples[1].Flags = { RecapFlagSample{ .Owner = Team::Blue, .CarrierSlot = k_NoSlot }, RecapFlagSample{ .Owner = Team::Red, .CarrierSlot = 3 } };

    const std::vector<RecapTrack> tracks{ MakeRecapTracks(samples) };
    ASSERT_EQ(tracks.size(), 1u);
    EXPECT_FALSE(tracks[0].Points[0].Flag);
    EXPECT_EQ(tracks[0].Points[1].Flag, Team::Red);
}

TEST(RecapFrameTests, ThePlayerIsBetweenItsSamples)
{
    const RecapMatch match{ MatchOf(Walk({ 0.0f, 3.0f })) };

    ASSERT_EQ(MakeRecapFrame(match, 102, 0.0f).Dots.size(), 1u);
    EXPECT_FLOAT_EQ(MakeRecapFrame(match, 100, 0.0f).Dots[0].Position.X, 0.0f);
    EXPECT_FLOAT_EQ(MakeRecapFrame(match, 102, 0.0f).Dots[0].Position.X, 1.0f);
    EXPECT_FLOAT_EQ(MakeRecapFrame(match, 106, 0.0f).Dots[0].Position.X, 3.0f);
    EXPECT_EQ(MakeRecapFrame(match, 102, 0.0f).Dots[0].Team, Team::Blue);
    EXPECT_TRUE(MakeRecapFrame(match, 102, 0.0f).Trails.empty());
}

TEST(RecapFrameTests, NobodyIsShownBeforeTheFirstSampleNorAfterTheLast)
{
    const RecapMatch match{ MatchOf(Walk({ 0.0f, 3.0f })) };

    EXPECT_TRUE(MakeRecapFrame(match, 99, k_LongTrail).Dots.empty());
    EXPECT_TRUE(MakeRecapFrame(match, 99, k_LongTrail).Trails.empty());
    EXPECT_EQ(MakeRecapFrame(match, 111, 0.0f).Dots.size(), 1u);
    EXPECT_TRUE(MakeRecapFrame(match, 112, 0.0f).Dots.empty());
    EXPECT_TRUE(MakeRecapFrame(RecapMatch{}, 100, k_LongTrail).Dots.empty());
}

TEST(RecapFrameTests, ADeadPlayerIsNotShownAndItsTrailFadesWhereItWas)
{
    const RecapMatch match{ MatchOf(Walk({ 0.0f, 1.0f, k_Dead, k_Dead, k_Dead, k_Dead, k_Dead, k_Dead, 40.0f, 41.0f })) };

    const RecapFrame dead{ MakeRecapFrame(match, 120, 60.0f) };
    EXPECT_TRUE(dead.Dots.empty());
    ASSERT_EQ(dead.Trails.size(), 1u);
    EXPECT_FLOAT_EQ(dead.Trails[0].Points.back().Position.X, 1.0f);
    EXPECT_NEAR(dead.Trails[0].Points.back().Strength, 1.0f - 14.0f / 60.0f, 1e-5f);

    // Back alive elsewhere: two pieces, and none goes from one place to the other.
    const RecapFrame back{ MakeRecapFrame(match, 154, 60.0f) };
    ASSERT_EQ(back.Trails.size(), 2u);
    EXPECT_FLOAT_EQ(back.Trails[0].Points.back().Position.X, 1.0f);
    EXPECT_FLOAT_EQ(back.Trails[1].Points.front().Position.X, 40.0f);
}

TEST(RecapFrameTests, ATeleportDoesNotSlideThePlayerNorDrawALine)
{
    const RecapMatch match{ MatchOf(Walk({ 0.0f, 1.0f, 200.0f, 201.0f })) };

    EXPECT_FLOAT_EQ(MakeRecapFrame(match, 109, 0.0f).Dots[0].Position.X, 1.0f);
    EXPECT_FLOAT_EQ(MakeRecapFrame(match, 112, 0.0f).Dots[0].Position.X, 200.0f);

    for (const RecapTrail& trail : MakeRecapFrame(match, 118, k_LongTrail).Trails)
    {
        EXPECT_LE(std::abs(trail.Points.back().Position.X - trail.Points.front().Position.X), 1.0f);
    }
}

TEST(RecapFrameTests, TheTrailEndsAtThePlayerAndGoesBackItsLengthInTicks)
{
    const RecapMatch match{ MatchOf(Walk({ 0.0f, 6.0f, 12.0f, 18.0f })) };

    const RecapFrame frame{ MakeRecapFrame(match, 115, 10.0f) };
    ASSERT_EQ(frame.Trails.size(), 1u);
    const RecapTrail& trail{ frame.Trails[0] };

    EXPECT_FLOAT_EQ(trail.Points.back().Position.X, frame.Dots[0].Position.X);
    EXPECT_FLOAT_EQ(trail.Points.back().Strength, 1.0f);
    EXPECT_FLOAT_EQ(trail.Points.front().Position.X, 5.0f);
    EXPECT_FLOAT_EQ(trail.Points.front().Strength, 0.0f);
    EXPECT_TRUE(std::ranges::is_sorted(trail.Points, {}, [](const auto& point) { return point.Strength; }));
}

TEST(RecapFrameTests, TheWayWithTheFlagIsATrailOfItsOwnWithNoGap)
{
    std::vector<RecapSample> samples{ Walk({ 0.0f, 1.0f, 2.0f, 3.0f, 4.0f }) };
    for (const std::size_t i : { 2u, 3u }) samples[i].Flags = { RecapFlagSample{ .Owner = Team::Red, .CarrierSlot = 3 } };
    const RecapMatch match{ MatchOf(samples) };

    EXPECT_FALSE(MakeRecapFrame(match, 106, 0.0f).Dots[0].Flag);
    EXPECT_EQ(MakeRecapFrame(match, 112, 0.0f).Dots[0].Flag, Team::Red);
    EXPECT_FALSE(MakeRecapFrame(match, 124, 0.0f).Dots[0].Flag);

    const RecapFrame frame{ MakeRecapFrame(match, 124, k_LongTrail) };
    ASSERT_EQ(frame.Trails.size(), 2u);
    EXPECT_FALSE(frame.Trails[0].IsCarrier);
    EXPECT_TRUE(frame.Trails[1].IsCarrier);
    EXPECT_FLOAT_EQ(frame.Trails[0].Points.back().Position.X, 2.0f);
    EXPECT_FLOAT_EQ(frame.Trails[1].Points.front().Position.X, 2.0f);
}

TEST(RecapFrameTests, ASeekGivesTheSameFrameAsPlayingThere)
{
    const RecapMatch match{ MatchOf(Walk({ 0.0f, 1.0f, 3.0f, 100.0f, 101.0f, 103.0f })) };

    std::vector<RecapFrame> played{};
    for (std::uint32_t tick{ 100 }; tick <= 130; ++tick) played.push_back(MakeRecapFrame(match, tick, 20.0f));

    for (std::uint32_t tick{ 131 }; tick-- > 100;)
    {
        const RecapFrame& before{ played[tick - 100] };
        const RecapFrame sought{ MakeRecapFrame(match, tick, 20.0f) };
        ASSERT_EQ(sought.Dots.size(), before.Dots.size());
        ASSERT_EQ(sought.Trails.size(), before.Trails.size());
        for (std::size_t i{ 0 }; i < sought.Dots.size(); ++i) EXPECT_EQ(sought.Dots[i].Position.X, before.Dots[i].Position.X);
    }
}

TEST(RecapRibbonTests, AStraightLineHasItsWidthAndASoftEdge)
{
    const std::vector<RibbonPoint> points{ { { 0.0f, 0.0f }, 0.0f }, { { 10.0f, 0.0f }, 1.0f } };
    const std::vector<RibbonVertex> ribbon{ MakeRibbon(points, 5.0f) };

    ASSERT_EQ(ribbon.size(), 2 * k_RibbonSides);
    EXPECT_FLOAT_EQ(ribbon[4].Position.Y - ribbon[7].Position.Y, 6.0f);
    EXPECT_FLOAT_EQ(ribbon[5].Position.Y - ribbon[6].Position.Y, 4.0f);
    EXPECT_FLOAT_EQ(ribbon[4].Alpha, 0.0f);
    EXPECT_FLOAT_EQ(ribbon[5].Alpha, 1.0f);
    EXPECT_FLOAT_EQ(ribbon[1].Alpha, 0.0f);
}

TEST(RecapRibbonTests, ACornerNeverShootsOutAndEqualPointsAreSafe)
{
    const std::vector<RibbonPoint> points{ { { 0.0f, 0.0f }, 1.0f }, { { 10.0f, 0.0f }, 1.0f }, { { 10.0f, 0.0f }, 1.0f }, { { 0.0f, 0.1f }, 1.0f }, { { 0.0f, 20.0f }, 1.0f } };

    const std::vector<RibbonVertex> ribbon{ MakeRibbon(points, 4.0f) };
    ASSERT_EQ(ribbon.size(), points.size() * k_RibbonSides);
    for (std::size_t i{ 0 }; i < ribbon.size(); ++i)
    {
        const auto& center{ points[i / k_RibbonSides].Position };
        EXPECT_LE(std::hypot(ribbon[i].Position.X - center.X, ribbon[i].Position.Y - center.Y), 2.0f * 2.5f + 1e-3f);
    }

    EXPECT_TRUE(MakeRibbon(std::span{ points }.first(1), 4.0f).empty());
    EXPECT_TRUE(MakeRibbon({}, 4.0f).empty());
}

TEST(RecapRibbonTests, ThinKeepsTheEndsAndDropsWhatIsNear)
{
    const std::vector<RibbonPoint> points{ { { 0.0f, 0.0f }, 0.0f }, { { 0.5f, 0.0f }, 0.2f }, { { 3.0f, 0.0f }, 0.5f }, { { 3.5f, 0.0f }, 1.0f } };
    const std::vector<RibbonPoint> kept{ ThinRibbon(points, 1.5f) };

    ASSERT_EQ(kept.size(), 2u);
    EXPECT_FLOAT_EQ(kept[0].Position.X, 0.0f);
    EXPECT_FLOAT_EQ(kept[1].Position.X, 3.5f);
    EXPECT_FLOAT_EQ(kept[1].Strength, 1.0f);
}

TEST(RecapRibbonTests, AThinnerPointHasLessWidth)
{
    const std::vector<RibbonPoint> points{ RibbonPoint{ .Position = { 0.0f, 0.0f }, .Strength = 1.0f, .Width = 0.5f }, RibbonPoint{ .Position = { 10.0f, 0.0f }, .Strength = 1.0f } };
    const std::vector<RibbonVertex> vertices{ MakeRibbon(points, 8.0f) };

    ASSERT_EQ(vertices.size(), 2 * k_RibbonSides);
    EXPECT_FLOAT_EQ(std::abs(vertices[0].Position.Y - vertices[3].Position.Y), 5.0f);
    EXPECT_FLOAT_EQ(std::abs(vertices[4].Position.Y - vertices[7].Position.Y), 9.0f);
}

TEST(RecapRibbonTests, TheDashesGoOnAroundACorner)
{
    const std::vector<Vec2> corner{ Vec2{ 0.0f, 0.0f }, Vec2{ 10.0f, 0.0f }, Vec2{ 10.0f, 10.0f } };
    const auto strokes{ MakeDashes(corner, 6.0f, 2.0f) };

    // From 0 to 6, from 8 to 14 with the corner at 10, and from 16 to 20.
    ASSERT_EQ(strokes.size(), 4u);
    EXPECT_FLOAT_EQ(strokes[0].To.X, 6.0f);
    EXPECT_FLOAT_EQ(strokes[1].From.X, 8.0f);
    EXPECT_FLOAT_EQ(strokes[1].To.X, 10.0f);
    EXPECT_FLOAT_EQ(strokes[2].To.Y, 4.0f);
    EXPECT_FLOAT_EQ(strokes[3].From.Y, 6.0f);
    EXPECT_FLOAT_EQ(strokes[3].To.Y, 10.0f);

    EXPECT_TRUE(MakeDashes(corner, 0.0f, 2.0f).empty());
    EXPECT_TRUE(MakeDashes({}, 6.0f, 2.0f).empty());

    // A point almost behind the camera is very far out of the screen: it ends, and is not drawn.
    const std::vector<Vec2> far{ Vec2{ 0.0f, 0.0f }, Vec2{ 3.0e7f, 1.0f }, Vec2{ 3.0e7f, 9.0f } };
    EXPECT_LE(MakeDashes(far, 6.0f, 2.0f).size(), 2u);
}

TEST(RecapFrameTests, AVehicleIsOneIconWhoeverIsInIt)
{
    const auto rider = [](std::uint8_t slot, float x, std::uint32_t vehicle, std::uint16_t seat, Team team = Team::Blue) -> RecapPlayerSample
    {
        return RecapPlayerSample{ .Slot = slot, .Team = team, .Biped = k_Biped + slot, .Position = { x, 0.0f, 0.0f }, .Vehicle = vehicle, .Seat = seat };
    };

    // A driver, its passenger with the flag of Red, the gunner in a turret of its own, another vehicle, an enemy next to the first one, and somebody on foot there.
    const RecapSample sample{ .Tick = 100, .Players = { rider(1, 0.4f, 7, 1), rider(2, 0.0f, 7, 0), rider(3, 1.0f, 8, 0), rider(4, 5.0f, 9, 0), rider(5, 0.2f, 10, 0, Team::Red), At(0.5f, k_Biped + 6, 6) },
        .Flags = { RecapFlagSample{ .Owner = Team::Red, .CarrierSlot = 1 } } };
    const RecapFrame frame{ MakeRecapFrame(MatchOf({ sample }), 100, 0.0f) };

    ASSERT_EQ(frame.Dots.size(), 4u);
    EXPECT_EQ(frame.Dots[0].Slot, 6);
    EXPECT_FALSE(frame.Dots[0].IsVehicle);
    EXPECT_EQ(frame.Dots[1].Slot, 2);
    EXPECT_TRUE(frame.Dots[1].IsVehicle);
    EXPECT_EQ(frame.Dots[1].Flag, Team::Red);
    EXPECT_FALSE(frame.Dots[2].Flag);
    EXPECT_EQ(frame.Dots[3].IsVehicle, true);
}

TEST(RecapStoryTests, ADeathIsAPlayerThatStopsLivingAndIsStillThere)
{
    Script script{};
    script.Play(2.0f);
    const std::uint32_t died{ script.Now() };
    // Red dies, waits as a corpse and comes back with another biped. Blue leaves.
    script.Play(1.0f, [](std::uint32_t, std::array<MatchPlayerRow, 2>& players, MatchFlagRow&) {
        players[0].Bits = 1;
        players[1].Connection = 2;
    });
    script.Play(1.0f, [](std::uint32_t, std::array<MatchPlayerRow, 2>& players, MatchFlagRow&) {
        players[0].Biped = k_Biped + 50;
        players[1].Connection = 2;
    });
    const RecapMatch match{ MakeRecapMatch(script.Recording) };

    ASSERT_EQ(match.Deaths.size(), 1u);
    EXPECT_EQ(match.Deaths[0].Tick, died);
    EXPECT_EQ(match.Deaths[0].Team, Team::Red);
    EXPECT_FLOAT_EQ(match.Deaths[0].Position.X, static_cast<float>(died - k_MatchSampleEveryTicks) / 60.0f);

    EXPECT_EQ(ScoreAt(match, died - 1).Deaths, (std::array<int, 2>{ 0, 0 }));
    EXPECT_EQ(ScoreAt(match, died).Deaths, (std::array<int, 2>{ 1, 0 }));

    // Its cross is there a while and its dot stays.
    EXPECT_TRUE(MakeRecapFrame(match, died - 1, 0.0f, 60.0f).Crosses.empty());
    const RecapFrame half{ MakeRecapFrame(match, died + 30, 0.0f, 60.0f) };
    ASSERT_EQ(half.Crosses.size(), 1u);
    EXPECT_FLOAT_EQ(half.Crosses[0].Age, 0.5f);
    const RecapFrame later{ MakeRecapFrame(match, died + 60, 0.0f, 60.0f) };
    EXPECT_TRUE(later.Crosses.empty());
    EXPECT_EQ(later.Deaths, 1u);
}

TEST(RecapStoryTests, TheScoreboardLeavesOutTheKillsOfATeamMateAndWhoIsAway)
{
    Script script{};
    // Blue stands still the whole match.
    const auto still = [](std::uint32_t, std::array<MatchPlayerRow, 2>& players, MatchFlagRow&) { players[1].Position = { 5.0f, 5.0f, 5.0f }; };
    script.Play(90.0f, still, { 0, 0 });
    script.Play(10.0f, still, { 0, 1 });
    script.Add(Event::Kill, 600, 0, 1);
    script.Add(Event::Kill, 1200, 0, 0);
    script.Add(Event::Kill, 1800, 1, 0);
    const RecapMatch match{ MakeRecapMatch(script.Recording) };

    EXPECT_EQ(ScoreAt(match, 594).Kills, (std::array<int, 2>{ 0, 0 }));
    EXPECT_EQ(ScoreAt(match, 600).Kills, (std::array<int, 2>{ 1, 0 }));
    EXPECT_EQ(ScoreAt(match, match.LastTick).Kills, (std::array<int, 2>{ 1, 0 }));
    EXPECT_EQ(ScoreAt(match, 5394).Points, (std::array<int, 2>{ 0, 0 }));
    EXPECT_EQ(ScoreAt(match, 5400).Points, (std::array<int, 2>{ 0, 1 }));
    EXPECT_EQ(ScoreAt(RecapMatch{}, 100).Tick, 0u);
}

TEST(RecapStoryTests, ARunWithTheFlagIsARouteAndACaptureIsKnownByItsEvent)
{
    Script script{};
    script.Play(60.0f);
    const std::uint32_t first{ script.Now() };
    script.Carry(20.0f);
    const std::uint32_t end{ script.Now() };
    // Dropped, and back at its stand.
    script.Play(5.0f, [](std::uint32_t, std::array<MatchPlayerRow, 2>&, MatchFlagRow& flag) {
        flag.State = static_cast<std::uint8_t>(FlagState::Dropped);
        flag.Position = { 40.0f, 0.0f, 0.0f };
    });
    script.Play(60.0f);
    // A grab of half a second is no route.
    script.Carry(0.5f);
    script.Play(30.0f);
    script.Carry(10.0f);
    const std::uint32_t captured{ script.Now() + 60 };
    script.Add(Event::FlagCaptured, captured, 1);
    script.Play(60.0f);
    const RecapMatch match{ MakeRecapMatch(script.Recording) };

    ASSERT_EQ(match.Routes.size(), 2u);
    EXPECT_EQ(match.Routes[0].FirstTick, first);
    EXPECT_EQ(match.Routes[0].LastTick, end - k_MatchSampleEveryTicks);
    EXPECT_EQ(match.Routes[0].FarthestTick, match.Routes[0].LastTick);
    EXPECT_EQ(match.Routes[0].Team, Team::Blue);
    EXPECT_FALSE(match.Routes[0].CaptureTick);
    EXPECT_FALSE(match.Routes[0].Points[0].IsJoined);
    EXPECT_TRUE(match.Routes[0].Points[1].IsJoined);
    EXPECT_EQ(match.Routes[1].CaptureTick, captured);

    // The route is there once it ends, and the flag goes from its stand to where it is.
    EXPECT_EQ(MakeRecapFrame(match, end - k_MatchSampleEveryTicks - 1, 0.0f).Routes, 0u);
    EXPECT_EQ(MakeRecapFrame(match, end, 0.0f).Routes, 1u);
    EXPECT_TRUE(MakeRecapFrame(match, 60, 0.0f).Flags.at(0).IsHome);
    const RecapFrame dropped{ MakeRecapFrame(match, end + 60, 0.0f) };
    EXPECT_FALSE(dropped.Flags.at(0).IsHome);
    EXPECT_FLOAT_EQ(dropped.Flags.at(0).Position.X, 40.0f);
    // Carried, it is over who has it, not where the file says the object is.
    const RecapFrame carried{ MakeRecapFrame(match, first + 60, 0.0f) };
    EXPECT_FLOAT_EQ(carried.Flags.at(0).Position.Y, 50.0f);

    // The capture is chosen and so is the run, each 9 seconds before its point.
    ASSERT_EQ(match.Plays.size(), 2u);
    EXPECT_EQ(match.Plays[0].Label, "Blue flag run");
    EXPECT_EQ(match.Plays[0].FirstTick, match.Routes[0].FarthestTick - 9 * 60);
    EXPECT_EQ(match.Plays[0].LastTick - match.Plays[0].FirstTick, 12u * 60u);
    EXPECT_EQ(match.Plays[1].Label, "Blue captures");
    EXPECT_EQ(PlayAt(match, match.Plays[0].FirstTick), &match.Plays[0]);
    EXPECT_EQ(PlayAt(match, match.Plays[0].LastTick), nullptr);
}

TEST(RecapStoryTests, TheBestPlaysAreChosenApartFromEachOther)
{
    Script script{};
    script.Play(400.0f);
    const auto streak = [&script](std::uint32_t second, int kills) -> void
    {
        for (int i{ 0 }; i < kills; ++i) script.Add(Event::Kill, second * 60 + static_cast<std::uint32_t>(i) * 60, 1, 0);
    };
    // Two kills are nothing. The four at 110 are better than the three at 100, which are too near. The ones at the very start and at the end are left out.
    streak(1, 3);
    streak(40, 2);
    streak(100, 3);
    streak(110, 4);
    streak(200, 6);
    streak(395, 3);
    const RecapMatch match{ MakeRecapMatch(script.Recording) };

    ASSERT_EQ(match.Plays.size(), 2u);
    EXPECT_EQ(match.Plays[0].Label, "Quad kill");
    EXPECT_EQ(match.Plays[0].FirstTick, 110u * 60u - 150u);
    EXPECT_EQ(match.Plays[1].Label, "6 kills");
}

namespace
{
    // return: A match of that many minutes with a play in the middle.
    auto LongMatch(std::uint32_t minutes) -> RecapMatch
    {
        const std::uint32_t middle{ minutes * 1800 };
        return RecapMatch{ .Path = "a.gmatch", .FirstTick = 600, .LastTick = 600 + minutes * 3600, .Plays = { RecapPlay{ .FirstTick = 600 + middle, .LastTick = 600 + middle + 720 } } };
    }
}

TEST(RecapVideoTests, TheVideoLastsWhatItIsAskedAndIsSlowInItsPlays)
{
    for (const float seconds : { 75.0f, 90.0f })
    {
        const RecapMatch match{ LongMatch(27) };
        const SpeedPlan plan{ MakeSpeedPlan(match, seconds) };
        ASSERT_FALSE(plan.Points.empty());
        EXPECT_EQ(plan.MatchFile, match.Path);
        EXPECT_EQ(plan.VideoSeconds, seconds);
        // The last seconds are of the closing.
        EXPECT_NEAR(plan.Points.back().Video, seconds - k_VideoClosingSeconds, 0.01);
        EXPECT_DOUBLE_EQ(plan.Points.back().Film, 27.0 * 60.0);

        const auto speedAt = [&plan](double film) -> double { return 0.2 / (VideoAt(plan, film + 0.1) - VideoAt(plan, film - 0.1)); };
        EXPECT_NEAR(speedAt(100.0), plan.FastSpeed, 0.01);
        EXPECT_NEAR(speedAt(27.0 * 30.0 + 6.0), 3.0, 0.1);
        // Little by little: it is on the way at the edge of the play.
        EXPECT_GT(speedAt(27.0 * 30.0), 4.0);
        EXPECT_LT(speedAt(27.0 * 30.0), plan.FastSpeed * 0.6);

        for (std::size_t i{ 1 }; i < plan.Points.size(); ++i)
        {
            ASSERT_GT(plan.Points[i].Video, plan.Points[i - 1].Video);
            ASSERT_GT(plan.Points[i].Film, plan.Points[i - 1].Film);
        }
        for (const double film : { 0.0, 1.0, 812.3, 1000.0, 1620.0 }) EXPECT_NEAR(FilmAt(plan, VideoAt(plan, film)), film, 1e-6);
        EXPECT_EQ(FilmAt(plan, -1.0), 0.0);
        EXPECT_DOUBLE_EQ(FilmAt(plan, 1000.0), 27.0 * 60.0);
    }

    EXPECT_GT(MakeSpeedPlan(LongMatch(27), 75.0f).FastSpeed, MakeSpeedPlan(LongMatch(27), 90.0f).FastSpeed);
}

TEST(RecapVideoTests, AMatchTooLongOrTooShortGoesAsFastOrAsSlowAsItMay)
{
    const SpeedPlan tooLong{ MakeSpeedPlan(LongMatch(300), 75.0f) };
    EXPECT_NEAR(tooLong.FastSpeed, k_MaxFilmSpeed, 0.01);
    EXPECT_GT(tooLong.Points.back().Video, 72.0);

    const SpeedPlan tooShort{ MakeSpeedPlan(LongMatch(1), 75.0f) };
    EXPECT_NEAR(tooShort.FastSpeed, 1.0, 0.01);
    EXPECT_NEAR(tooShort.Points.back().Video, 60.0, 0.1);

    EXPECT_TRUE(MakeSpeedPlan(RecapMatch{}, 75.0f).Points.empty());
    EXPECT_EQ(FilmAt(SpeedPlan{}, 3.0), 0.0);
}

TEST(RecapVideoTests, TheTheaterGetsThePlanOfItsFilmOnce)
{
    RecapStore recapStore{};
    TheaterStore theaterStore{};
    VideoPlanService service{ recapStore, theaterStore };
    const TheaterFilmTick film{ .Load = 1, .MatchFile = "a.gmatch" };

    // Not without a video asked, a film, or its match.
    ASSERT_TRUE(recapStore.SetMatch(std::make_shared<const RecapMatch>(LongMatch(27)), recapStore.GetEngineStarts()));
    service.Follow(film);
    EXPECT_EQ(theaterStore.GetSpeedPlan(), nullptr);
    theaterStore.ChangeControls([](auto& each) { each.VideoSeconds = 75.0f; });
    EXPECT_FALSE(service.Follow(std::nullopt));
    // The match of another file is asked for once.
    const TheaterFilmTick other{ .Load = 1, .MatchFile = "b.gmatch" };
    EXPECT_TRUE(service.Follow(other));
    EXPECT_FALSE(service.Follow(other));
    EXPECT_EQ(theaterStore.GetSpeedPlan(), nullptr);

    EXPECT_FALSE(service.Follow(film));
    const auto plan{ theaterStore.GetSpeedPlan() };
    ASSERT_NE(plan, nullptr);
    service.Follow(film);
    EXPECT_EQ(theaterStore.GetSpeedPlan(), plan);

    // Another length is another plan.
    theaterStore.ChangeControls([](auto& each) { each.VideoSeconds = 90.0f; });
    service.Follow(film);
    ASSERT_NE(theaterStore.GetSpeedPlan(), plan);
    EXPECT_EQ(theaterStore.GetSpeedPlan()->VideoSeconds, 90.0f);
}

TEST(RecapStoreTests, AMatchTakenOutlivesTheOneThatReplacesIt)
{
    RecapStore store{};
    EXPECT_EQ(store.GetMatch(), nullptr);
    EXPECT_EQ(store.GetMapVariant(), "");

    store.SetMatch(std::make_shared<const RecapMatch>(RecapMatch{ .MapVariant = "Desert Bus" }), store.GetEngineStarts());
    const std::shared_ptr<const RecapMatch> taken{ store.GetMatch() };
    EXPECT_EQ(store.GetMapVariant(), "Desert Bus");

    store.SetMatch(nullptr, store.GetEngineStarts());
    EXPECT_EQ(store.GetMapVariant(), "");
    EXPECT_EQ(taken->MapVariant, "Desert Bus");
}

TEST(RecapStoreTests, AMatchIsTakenAwayWhenAnotherEngineStarts)
{
    RecapStore store{};
    store.ObserveEngineStarts(3);
    store.SetMatch(std::make_shared<const RecapMatch>(RecapMatch{ .MapVariant = "Desert Bus" }), store.GetEngineStarts());

    store.ObserveEngineStarts(3);
    EXPECT_EQ(store.GetMapVariant(), "Desert Bus");

    store.ObserveEngineStarts(4);
    EXPECT_EQ(store.GetMatch(), nullptr);
}

TEST(RecapStoreTests, AMatchReadForTheFilmBeforeIsNotTaken)
{
    RecapStore store{};
    store.ObserveEngineStarts(3);
    const std::uint64_t asked{ store.GetEngineStarts() };
    store.ObserveEngineStarts(4);

    EXPECT_FALSE(store.SetMatch(std::make_shared<const RecapMatch>(), asked));
    EXPECT_EQ(store.GetMatch(), nullptr);

    EXPECT_TRUE(store.BeginRead());
    EXPECT_FALSE(store.BeginRead());
    store.EndRead("why", true);
    EXPECT_TRUE(store.CopyStatus().IsProblem);
    EXPECT_TRUE(store.BeginRead());
}

TEST(RecapFilesTests, ARecordingKeepsWhoIsAliveInTheMapAndWhoHasTheFlag)
{
    // The file as the recorder writes it, read back with the reader of the format.
    std::stringstream file{ std::ios::in | std::ios::out | std::ios::binary };
    MatchWriterState state{};
    namespace Codec = Blam::Layout::MatchFile::System;
    Codec::WriteFileHeader(file, state);
    Codec::WriteMeta(file, state, MatchMeta{ .MapVariant = "Desert Bus" });

    for (const std::uint32_t tick : { 60u, 66u })
    {
        const auto row = [tick](std::uint8_t slot, std::uint8_t bits, std::uint8_t connection) -> MatchPlayerRow
        {
            return MatchPlayerRow{ .Slot = slot, .Team = 1, .Bits = bits, .Connection = connection, .Position = { static_cast<float>(tick), 2.0f, 3.0f }, .Biped = k_Biped + slot };
        };

        // Alive, dead with a body, without a body, and two that left, one before the first spawn.
        Codec::WriteSample(file, state, MatchSample{ .Row = { .Tick = tick }, .Players = { row(0, 3, 0), row(1, 1, 0), row(2, 0, 0), row(3, 3, 2), row(4, 3, 1), row(5, 3, 10) },
            .Flags = { MatchFlagRow{ .BaseTeam = 0, .CarrierSlot = 4 }, MatchFlagRow{ .BaseTeam = 1 } } });
    }
    Codec::WriteEnd(file, state, {});

    const auto reading{ Codec::ReadMatch(file) };
    ASSERT_EQ(reading.Problem, "");
    const RecapMatch match{ MakeRecapMatch(reading.Recording) };

    EXPECT_EQ(match.MapVariant, "Desert Bus");
    EXPECT_EQ(match.FirstTick, 60u);
    EXPECT_EQ(match.LastTick, 66u);
    ASSERT_EQ(match.Tracks.size(), 2u);
    EXPECT_EQ(match.Tracks[0].Slot, 0);
    EXPECT_EQ(match.Tracks[1].Slot, 4);
    EXPECT_EQ(match.Tracks[0].Points[1].Team, Team::Blue);
    EXPECT_FLOAT_EQ(match.Tracks[0].Points[1].Position.X, 66.0f);
    EXPECT_FALSE(match.Tracks[0].Points[0].Flag);
    EXPECT_EQ(match.Tracks[1].Points[0].Flag, Team::Red);
}

TEST(RecapFilesTests, OnlyTheMatchFilesAreListedAndAMissingFolderIsEmpty)
{
    const std::filesystem::path folder{ std::filesystem::temp_directory_path() / std::format("artemis_recap_{}", std::chrono::steady_clock::now().time_since_epoch().count()) };
    EXPECT_TRUE(ListRecapFiles(folder).empty());

    std::filesystem::create_directories(folder);
    const auto now{ std::filesystem::file_time_type::clock::now() };
    for (const auto& [name, age] : { std::pair{ "old.gmatch", 2 }, std::pair{ "new.gmatch", 1 }, std::pair{ "now.gmatch.part", 0 }, std::pair{ "note.txt", 0 } })
    {
        std::ofstream{ folder / name } << "x";
        std::filesystem::last_write_time(folder / name, now - std::chrono::hours{ age });
    }

    const auto files{ ListRecapFiles(folder) };
    std::filesystem::remove_all(folder);
    ASSERT_EQ(files.size(), 2u);
    EXPECT_EQ(files[0].Name, "new");
    EXPECT_EQ(files[1].Name, "old");
}

TEST(RecapReaderServiceTests, AMatchIsLoadedOnItsThreadAndABadFileSaysWhy)
{
    const std::filesystem::path folder{ std::filesystem::temp_directory_path() / std::format("artemis_recap_load_{}", std::chrono::steady_clock::now().time_since_epoch().count()) };
    std::filesystem::create_directories(folder);
    {
        std::ofstream file{ folder / "good.gmatch", std::ios::binary };
        MatchWriterState state{};
        namespace Codec = Blam::Layout::MatchFile::System;
        Codec::WriteFileHeader(file, state);
        Codec::WriteMeta(file, state, MatchMeta{ .MapVariant = "Desert Bus" });
        for (std::uint32_t tick{ 0 }; tick <= 3900; tick += k_MatchSampleEveryTicks)
        {
            Codec::WriteSample(file, state, MatchSample{ .Row = { .Tick = tick }, .Players = { MatchPlayerRow{ .Slot = 0, .Bits = 3, .Biped = k_Biped } } });
        }
        Codec::WriteEnd(file, state, {});
        std::ofstream{ folder / "bad.gmatch", std::ios::binary } << "not a match";
    }

    CollectingSink sink{};
    Log log{ sink };
    SettingsStore settings{};
    RecapStore store{};
    RecapReaderService reader{ log, settings, store };
    const auto wait = [&store]() -> void
    {
        for (int i{ 0 }; i < 1000 && store.CopyStatus().IsBusy; ++i) std::this_thread::sleep_for(std::chrono::milliseconds{ 5 });
    };

    reader.RequestLoad(folder / "good.gmatch");
    wait();
    const auto match{ store.GetMatch() };
    ASSERT_TRUE(match);
    EXPECT_EQ(match->Summary, "Desert Bus, 1:05, 1 players");
    EXPECT_FALSE(store.CopyStatus().IsProblem);

    // A bad file leaves the match there was.
    reader.RequestLoad(folder / "bad.gmatch");
    wait();
    EXPECT_FALSE(store.CopyStatus().IsBusy);
    EXPECT_TRUE(store.CopyStatus().IsProblem);
    EXPECT_FALSE(store.CopyStatus().Message.empty());
    EXPECT_EQ(store.GetMatch(), match);

    // The film of the theater is read once for each load and match of the game, also when it cannot be read.
    store.SetMatch(nullptr, store.GetEngineStarts());
    const TheaterFilmTick film{ .Load = 1, .MatchFile = folder / "good.gmatch", .Tick = 60 };
    reader.FollowTheater(film);
    wait();
    ASSERT_TRUE(store.GetMatch());
    EXPECT_EQ(store.GetMatch()->Path, film.MatchFile);
    store.SetMatch(nullptr, store.GetEngineStarts());
    reader.FollowTheater(film);
    EXPECT_FALSE(store.CopyStatus().IsBusy);
    EXPECT_EQ(store.GetMatch(), nullptr);

    store.ObserveEngineStarts(store.GetEngineStarts() + 1);
    reader.FollowTheater(film);
    wait();
    EXPECT_TRUE(store.GetMatch());

    // The same file in another load is already there, and one that is gone leaves its problem.
    const auto kept{ store.GetMatch() };
    reader.FollowTheater(TheaterFilmTick{ .Load = 2, .MatchFile = film.MatchFile });
    wait();
    EXPECT_EQ(store.GetMatch(), kept);
    reader.FollowTheater(TheaterFilmTick{ .Load = 3, .MatchFile = folder / "gone.gmatch" });
    wait();
    EXPECT_TRUE(store.CopyStatus().IsProblem);
    reader.FollowTheater(TheaterFilmTick{ .Load = 3, .MatchFile = folder / "gone.gmatch" });
    EXPECT_FALSE(store.CopyStatus().IsBusy);

    // Without the film the match read for it goes, and one the user loaded stays.
    reader.FollowTheater(TheaterFilmTick{ .Load = 4, .MatchFile = film.MatchFile });
    wait();
    store.SetMatch(nullptr, store.GetEngineStarts());
    reader.FollowTheater(TheaterFilmTick{ .Load = 5, .MatchFile = film.MatchFile });
    wait();
    ASSERT_TRUE(store.GetMatch());
    reader.FollowTheater(std::nullopt);
    EXPECT_EQ(store.GetMatch(), nullptr);
    store.SetMatch(kept, store.GetEngineStarts());
    reader.FollowTheater(TheaterFilmTick{ .Load = 6, .MatchFile = film.MatchFile });
    reader.FollowTheater(std::nullopt);
    EXPECT_EQ(store.GetMatch(), kept);

    std::filesystem::remove_all(folder);
}

// The numbers of the story of the matches of this PC, to compare with other readers of the same files. Prints no names of players.
TEST(DISABLED_RecapMeasure, TheMatchesOfThisPc)
{
    std::size_t size{};
    std::array<char, 1024> storage{};
    if (getenv_s(&size, storage.data(), storage.size(), "ARTEMIS_RECAP_FOLDER") != 0 || size == 0) GTEST_SKIP() << "No ARTEMIS_RECAP_FOLDER.";

    for (const auto& file : ListRecapFiles(std::filesystem::path{ storage.data() }))
    {
        std::ifstream stream{ file.Path, std::ios::binary };
        const auto reading{ Blam::Layout::MatchFile::System::ReadMatch(stream) };
        const auto start{ std::chrono::steady_clock::now() };
        const RecapMatch match{ MakeRecapMatch(reading.Recording) };
        const std::chrono::duration<double, std::milli> made{ std::chrono::steady_clock::now() - start };

        const auto frameStart{ std::chrono::steady_clock::now() };
        std::size_t drawn{ 0 };
        for (std::uint32_t tick{ match.FirstTick }; tick < match.LastTick; tick += (std::max)((match.LastTick - match.FirstTick) / 1000, 1u)) drawn += MakeRecapFrame(match, tick, 840.0f, 2000.0f).Dots.size();
        const std::chrono::duration<double, std::milli> frames{ std::chrono::steady_clock::now() - frameStart };

        const auto score{ ScoreAt(match, match.LastTick) };
        std::cout << std::format("{} deaths {} routes {} kills {} {} dead {} {} made {:.0f} ms, frame {:.3f} ms, dots {}\n", file.Name, match.Deaths.size(), match.Routes.size(), score.Kills[0], score.Kills[1],
            score.Deaths[0], score.Deaths[1], made.count(), frames.count() / 1000.0, drawn);
        std::cout << std::format("    x{:.1f} for 75 s, x{:.1f} for 90 s\n", MakeSpeedPlan(match, 75.0f).FastSpeed, MakeSpeedPlan(match, 90.0f).FastSpeed);
        for (const auto& play : match.Plays) std::cout << std::format("    {:.1f} {}\n", static_cast<double>(play.FirstTick) / 3600.0, play.Label);
    }
}