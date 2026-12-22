#include <gtest/gtest.h>

import Blam.Layout.Pose.Type;
import Blam.Layout.Snapshot.System;
import Blam.Layout.Snapshot.Type;
import Blam.Runtime.Pose.System;
import Tests.Support.FilmPass;
import Tests.Support.Pipeline;
import Tests.Support.Pose;
import std;

// The pose frame of a sample tick built from the extended light snapshot equals the one built from the full snapshot of the same record (GRAB.2, DA0432).

namespace
{
    namespace SnapshotCodec = Blam::Layout::Snapshot::System;

    using Blam::Layout::Pose::Type::PoseFrame;
    using Blam::Layout::Snapshot::Type::Snapshot;
    using Tests::Support::FilmPass::FilmOutcome;
    using Tests::Support::FilmPass::RunFilmPass;
    using Tests::Support::Pipeline::Chain;
    using Tests::Support::Pose::IsSameFrame;

    constexpr std::uint32_t k_SampleEveryTicks{ 2 };
    constexpr std::uint32_t k_MatchId{ 7 };
    constexpr std::uint32_t k_MapId{ 9 };
    // Every fifth record goes through the pipeline (about 3300 of ctf_d): both parities of the tick show up.
    constexpr std::size_t k_EveryRecords{ 5 };

    class LightPoseCheck
    {
    public:
        // Decodes the light snapshot of the record on the light stores of the chain and builds its frame, as the AI thread does.
        auto Before(const Chain& chain, const Snapshot& snapshot) -> void
        {
            m_Snapshot = &snapshot;
            m_IsSample = false;

            Chain& target{ const_cast<Chain&>(chain) };
            const Snapshot light{ SnapshotCodec::MakeLight(snapshot, k_SampleEveryTicks) };
            target.m_Tables.m_LightObjectService.UpdateObjectTable(light);
            target.m_Tables.m_LightGameService.Update(light);
            if (!light.IsPoseSample)
            {
                ++m_Plain;
                return;
            }

            target.m_Tables.m_LightPlayerService.UpdatePlayerTable(light);
            const auto objects{ chain.m_Tables.m_LightObjectStore.Acquire() };
            const auto players{ chain.m_Tables.m_LightPlayerStore.Acquire() };
            const auto game{ chain.m_Tables.m_LightGameStore.Acquire() };
            if (!objects || !players || !game) return;

            m_LightFrame = Blam::Runtime::Pose::System::BuildPoseFrame(light, *objects, chain.m_Tables.m_LightBoneMatricesStore, *players, *game, k_MatchId, k_MapId);
            m_IsSample = true;
        }

        // Builds the frame from the tables the full pipeline just published and compares it with the light one.
        auto After(const Chain& chain) -> void
        {
            if (!m_IsSample || m_Snapshot == nullptr) return;

            const auto objects{ chain.m_Tables.m_ObjectStore.Acquire() };
            const auto players{ chain.m_Tables.m_PlayerStore.Acquire() };
            const auto game{ chain.m_Tables.m_GameStore.Acquire() };
            if (!objects || !players || !game) return;

            const PoseFrame full{ Blam::Runtime::Pose::System::BuildPoseFrame(*m_Snapshot, *objects, chain.m_Tables.m_BoneMatricesStore, *players, *game, k_MatchId, k_MapId) };
            ++m_Compared;
            m_Objects += full.Objects.size();
            if (IsSameFrame(m_LightFrame, full)) return;

            ++m_Different;
            if (m_FirstDifference.empty())
            {
                m_FirstDifference = std::format("tick {}: light frame has {} objects, full frame {}", full.GameTick, m_LightFrame.Objects.size(), full.Objects.size());
            }
        }

        std::size_t m_Compared{};
        std::size_t m_Different{};
        std::size_t m_Objects{};
        std::size_t m_Plain{};
        std::string m_FirstDifference{};

    private:
        const Snapshot* m_Snapshot{};
        bool m_IsSample{};
        PoseFrame m_LightFrame{};
    };

    auto CheckFilm(std::string_view film) -> void
    {
        LightPoseCheck check{};
        const FilmOutcome outcome{ RunFilmPass(film, false,
            [&](const Chain& chain, std::size_t) { check.After(chain); },
            [&](const Chain& chain, const Snapshot& snapshot, std::size_t) { check.Before(chain, snapshot); return std::function<void()>{}; },
            k_EveryRecords) };
        if (!outcome.Skip.empty()) GTEST_SKIP() << outcome.Skip;
        ASSERT_TRUE(outcome.Error.empty()) << outcome.Error;

        EXPECT_GT(check.m_Compared, 100u);
        EXPECT_GT(check.m_Plain, 100u);
        EXPECT_GT(check.m_Objects, check.m_Compared);
        EXPECT_EQ(check.m_Different, 0u) << check.m_FirstDifference;
    }
}

TEST(PoseLightTests, FrameOfTheExtendedLightSnapshotEqualsTheFullOneInCtfD)
{
    CheckFilm("ctf_d");
}