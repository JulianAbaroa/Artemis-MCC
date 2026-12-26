#include <gtest/gtest.h>

import Common.Engine.Type;
import Blam.Layout.Pose.Type;
import Blam.Layout.Pose.System;
import Blam.Layout.Snapshot.Type;
import Blam.Runtime.Object.Type;
import Blam.Runtime.Pose.System;
import Tests.Support.FilmPass;
import Tests.Support.Pipeline;
import std;

// The pose frames of a recording as those of a film (BOT3): what the frame of a match has, and once each everything the engine can move.

namespace
{
    namespace Codec = Blam::Layout::Pose::System;

    using Blam::Layout::Pose::Type::PoseFileInfo;
    using Blam::Layout::Pose::Type::PoseFrame;
    using Blam::Layout::Pose::Type::PoseObject;
    using Blam::Layout::Pose::Type::PoseReaderState;
    using Blam::Layout::Pose::Type::PoseRole;
    using Blam::Layout::Pose::Type::PoseWriterState;
    using Blam::Layout::Pose::Type::QuantizedPoseFrame;
    using Blam::Layout::Snapshot::Type::Snapshot;
    using Blam::Runtime::Object::Type::Vehicle::Vehicle;
    using Tests::Support::FilmPass::FilmOutcome;
    using Tests::Support::FilmPass::RunFilmPass;
    using Tests::Support::Pipeline::Chain;

    using Common::Engine::Type::k_NoHandle;

    constexpr std::uint32_t k_MatchId{ 7 };
    constexpr std::uint32_t k_MapId{ 9 };
    // Every fifth record goes through the pipeline, 720 of the minute.
    constexpr std::size_t k_EveryRecords{ 5 };

    class FilmPoseCheck
    {
    public:
        FilmPoseCheck() { Codec::WriteFileHeader(m_File, m_Writer, PoseFileInfo{ .Pid = 1 }); }

        auto After(const Chain& chain) -> void
        {
            const auto objects{ chain.m_Tables.m_ObjectStore.Acquire() };
            const auto players{ chain.m_Tables.m_PlayerStore.Acquire() };
            const auto game{ chain.m_Tables.m_GameStore.Acquire() };
            if (!objects || !players || !game || m_Snapshot == nullptr) return;

            const auto build{ [&](bool isFilm) {
                return Blam::Runtime::Pose::System::BuildPoseFrame(*m_Snapshot, *objects, chain.m_Tables.m_BoneMatricesStore, *players, *game, k_MatchId, k_MapId, isFilm);
            } };
            const PoseFrame match{ build(false) };
            const PoseFrame film{ build(true) };
            ++m_Frames;

            std::unordered_map<std::uint32_t, const PoseObject*> found{};
            for (const PoseObject& object : film.Objects)
            {
                if (!found.emplace(object.Handle, &object).second) this->Fail(film.GameTick, object.Handle, "comes out twice");
            }

            // What the match says of the players and the flags does not change, only the role of what they ride.
            for (const PoseObject& object : match.Objects)
            {
                const auto same{ found.find(object.Handle) };
                if (same == found.end()) this->Fail(film.GameTick, object.Handle, "is in the match and not in the film");
                else if (object.Role == PoseRole::Parent ? same->second->Role != PoseRole::World :
                    same->second->Role != object.Role || same->second->OwnerPlayer != object.OwnerPlayer || same->second->Team != object.Team)
                {
                    this->Fail(film.GameTick, object.Handle, "has another role, owner or team");
                }
            }

            for (const PoseObject& object : film.Objects)
            {
                if (object.Role != PoseRole::Biped || object.ParentHandle == k_NoHandle) continue;

                // The whole chain it hangs from is there.
                ++m_Seated;
                std::uint32_t parent{ object.ParentHandle };
                while (parent != k_NoHandle)
                {
                    const auto above{ found.find(parent) };
                    if (above == found.end())
                    {
                        this->Fail(film.GameTick, parent, "is ridden and not there");
                        break;
                    }
                    parent = above->second->ParentHandle;
                }
            }

            for (const auto& [handle, object] : *objects)
            {
                if (object.ParentHandle != k_NoHandle || !Blam::Runtime::Pose::System::IsLoose(object)) continue;

                const auto* bones{ chain.m_Tables.m_BoneMatricesStore.Get(handle) };
                if (bones == nullptr || bones->Matrices.empty())
                {
                    ++m_WithoutBones;
                    continue;
                }

                ++m_Loose;
                if (std::holds_alternative<Vehicle>(object.Specific)) ++m_Vehicles;
                if (!found.contains(handle)) this->Fail(film.GameTick, handle, "can move and is not there");
            }

            m_Written.push_back(Codec::Quantize(film));
            Codec::WriteFrame(m_File, m_Writer, m_Written.back());
        }

        // Reads the file back.
        // return: How many frames are the ones written.
        auto ReadBack() -> std::size_t
        {
            Codec::WriteFooter(m_File, m_Writer);
            std::istringstream stream{ m_File.str() };
            PoseReaderState reader{};
            if (!Codec::OpenReader(stream, reader).empty()) return 0;

            std::size_t same{ 0 };
            std::size_t next{ 0 };
            for (std::size_t block{ 0 }; block < reader.Blocks.size(); ++block)
            {
                for (const QuantizedPoseFrame& frame : Codec::ReadBlock(stream, reader, block).Frames)
                {
                    if (next < m_Written.size() && frame == m_Written[next]) ++same;
                    ++next;
                }
            }
            return same;
        }

        const Snapshot* m_Snapshot{};
        std::size_t m_Frames{};
        std::size_t m_Seated{};
        std::size_t m_Loose{};
        std::size_t m_Vehicles{};
        std::size_t m_WithoutBones{};
        std::size_t m_Failures{};
        std::string m_FirstFailure{};

    private:
        auto Fail(std::uint32_t tick, std::uint32_t handle, std::string_view what) -> void
        {
            if (m_Failures++ == 0) m_FirstFailure = std::format("tick {}: {:08X} {}", tick, handle, what);
        }

        std::ostringstream m_File{};
        PoseWriterState m_Writer{};
        std::vector<QuantizedPoseFrame> m_Written{};
    };
}

TEST(PoseFilmTests, AFilmHasOnceEverythingThatCanMoveInCgb)
{
    FilmPoseCheck check{};
    const FilmOutcome outcome{ RunFilmPass("cgb_displace_1min", false, [&](const Chain& chain, std::size_t) { check.After(chain); },
        [&](const Chain&, const Snapshot& snapshot, std::size_t) { check.m_Snapshot = &snapshot; return std::function<void()>{}; }, k_EveryRecords) };
    if (!outcome.Skip.empty()) GTEST_SKIP() << outcome.Skip;
    ASSERT_TRUE(outcome.Error.empty()) << outcome.Error;

    EXPECT_EQ(check.m_Failures, 0u) << check.m_FirstFailure;
    EXPECT_GT(check.m_Frames, 500u);
    EXPECT_GT(check.m_Seated, 100u);
    EXPECT_GT(check.m_Vehicles, 10 * check.m_Frames);
    EXPECT_GT(check.m_Loose, 50 * check.m_Frames);
    EXPECT_EQ(check.ReadBack(), check.m_Frames);
    std::cout << std::format("[  GPOSE   ] {} frames, {} seated, {} loose, {} vehicles, {} without bones\n", check.m_Frames, check.m_Seated, check.m_Loose, check.m_Vehicles, check.m_WithoutBones);
}