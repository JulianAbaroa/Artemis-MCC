#include <gtest/gtest.h>

import Common.Engine.Type;
import Common.Tag.Type;
import Blam.Layout.Object.Type;
import Blam.Layout.Pose.Type;
import Blam.Layout.Pose.System;
import Blam.Layout.Snapshot.Type;
import Blam.Runtime.Object.Type;
import Blam.Runtime.Pose.System;
import Blam.Runtime.Theater.System;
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
    using Blam::Runtime::Object::Type::Crate::Crate;
    using Blam::Runtime::Object::Type::Projectile::Projectile;
    using Blam::Runtime::Object::Type::Vehicle::Vehicle;
    using Blam::Runtime::Object::Type::Weapon::Weapon;
    using Tests::Support::FilmPass::FilmOutcome;
    using Tests::Support::FilmPass::RunFilmPass;
    using Tests::Support::Pipeline::Chain;

    using Blam::Layout::Object::Type::Constant::k_PutAwayWeapon;
    using Blam::Layout::Object::Type::Constant::k_WeaponStateOffset;
    using Common::Engine::Type::k_NoHandle;

    constexpr std::uint32_t k_MatchId{ 7 };
    constexpr std::uint32_t k_MapId{ 9 };
    // Every fifth record goes through the pipeline, 720 of the minute.
    constexpr std::size_t k_EveryRecords{ 5 };
    // One second of a long recording.
    constexpr std::size_t k_EveryRecordsLong{ 60 };
    constexpr std::size_t k_MaxDepth{ 64 };
    // The frames kept to compare with the file.
    constexpr std::size_t k_MostWritten{ 1000 };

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
            if (!Blam::Runtime::Pose::System::IsFilmSample(*m_Snapshot)) ++m_NotSamples;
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

            std::unordered_map<std::uint32_t, std::size_t> riders{};
            for (const PoseObject& object : film.Objects)
            {
                if (object.Role != PoseRole::Biped || object.ParentHandle == k_NoHandle) continue;

                // Everything loose of the chain it hangs from is there. What is not loose belongs to the map (a turret on a Fixed crate).
                ++m_Seated;
                std::size_t depth{ 0 };
                std::uint32_t root{ k_NoHandle };
                std::uint32_t parent{ object.ParentHandle };
                while (parent != k_NoHandle && depth < k_MaxDepth)
                {
                    const auto above{ objects->find(parent) };
                    if (above == objects->end()) break;

                    if (found.contains(parent)) root = parent;
                    else if (Blam::Runtime::Pose::System::IsLoose(above->second)) this->Fail(film.GameTick, parent, "is ridden and not there");
                    parent = above->second.ParentHandle;
                    ++depth;
                }
                if (root != k_NoHandle) ++riders[root];
                else this->Fail(film.GameTick, object.Handle, "rides something that is not there");
                if (depth > 1) ++m_Gunners;
            }
            for (const auto& [root, count] : riders) m_MostRiders = (std::max)(m_MostRiders, count);
            m_Shared += static_cast<std::size_t>(std::ranges::count_if(riders, [](const auto& ridden) { return ridden.second > 1; }));

            for (const auto& [handle, object] : *objects)
            {
                if (!Blam::Runtime::Pose::System::IsLoose(object))
                {
                    if (object.ParentHandle == k_NoHandle && found.contains(handle)) this->Fail(film.GameTick, handle, "belongs to the map and is there");
                    continue;
                }

                const auto* bones{ chain.m_Tables.m_BoneMatricesStore.Get(handle) };
                if (bones == nullptr || bones->Matrices.empty())
                {
                    ++m_WithoutBones;
                    continue;
                }

                ++m_Loose;
                if (std::holds_alternative<Vehicle>(object.Specific)) ++m_Vehicles;
                if (std::holds_alternative<Projectile>(object.Specific)) ++m_Projectiles;
                const auto pose{ found.find(handle) };
                if (pose == found.end()) this->Fail(film.GameTick, handle, "can move and is not there");
                else if (std::holds_alternative<Weapon>(object.Specific)) this->CheckPutAway(film.GameTick, *pose->second);
            }

            if (m_Written.size() == k_MostWritten) return;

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
                m_RawBytes += reader.Blocks[block].RawBytes;
                m_DecodedBytes += Blam::Runtime::Theater::System::BlockBytes(Codec::ReadPoses(stream, reader, block));
                for (const QuantizedPoseFrame& frame : Codec::ReadBlock(stream, reader, block).Frames)
                {
                    if (next < m_Written.size() && frame == m_Written[next]) ++same;
                    ++next;
                }
            }
            return same;
        }

        const Snapshot* m_Snapshot{};
        // Of the file read back: its raw bytes and what its blocks take in memory, for the estimate of the theater.
        std::uint64_t m_RawBytes{};
        std::uint64_t m_DecodedBytes{};
        std::size_t m_Frames{};
        std::size_t m_NotSamples{};
        std::size_t m_Seated{};
        // Riders that hang from something that hangs from the vehicle.
        std::size_t m_Gunners{};
        // Vehicles with more than one player, by frame, and the most players one had.
        std::size_t m_Shared{};
        std::size_t m_MostRiders{};
        std::size_t m_Loose{};
        std::size_t m_Vehicles{};
        std::size_t m_Projectiles{};
        std::size_t m_WithoutBones{};
        std::size_t m_Failures{};
        std::string m_FirstFailure{};

        // The weapons put away because their biped is in a vehicle, by frame.
        std::size_t m_PutAway{};

    private:
        // A weapon is hidden when, and only when, the engine says that it is put away. Then nothing holds it.
        auto CheckPutAway(std::uint32_t tick, const PoseObject& weapon) -> void
        {
            const auto* raw{ m_Snapshot->RawObjects.Find(weapon.Handle) };
            const bool isPutAway{ raw != nullptr && raw->Read<std::uint8_t>(k_WeaponStateOffset) == k_PutAwayWeapon };
            if (isPutAway != weapon.IsHidden) this->Fail(tick, weapon.Handle, "is hidden and in use, or put away and drawn");
            if (isPutAway && weapon.ParentHandle != k_NoHandle) this->Fail(tick, weapon.Handle, "is put away and somebody holds it");
            if (isPutAway) ++m_PutAway;
        }

        auto Fail(std::uint32_t tick, std::uint32_t handle, std::string_view what) -> void
        {
            if (m_Failures++ == 0) m_FirstFailure = std::format("tick {}: {:08X} {}", tick, handle, what);
        }

        std::ostringstream m_File{};
        PoseWriterState m_Writer{};
        std::vector<QuantizedPoseFrame> m_Written{};
    };

    // return: What the pass says of the film. The check has what it saw.
    auto CheckFilm(std::string_view film, std::size_t everyRecords, FilmPoseCheck& check) -> FilmOutcome
    {
        const FilmOutcome outcome{ RunFilmPass(film, false, [&](const Chain& chain, std::size_t) { check.After(chain); },
            [&](const Chain&, const Snapshot& snapshot, std::size_t) { check.m_Snapshot = &snapshot; return std::function<void()>{}; }, everyRecords) };
        std::cout << std::format("[  GPOSE   ] {}: {} frames, {} loose, {} vehicles, {} projectiles, {} without bones, {} seated, {} gunners, {} vehicles shared, {} players at most in one\n",
            film, check.m_Frames, check.m_Loose, check.m_Vehicles, check.m_Projectiles, check.m_WithoutBones, check.m_Seated, check.m_Gunners, check.m_Shared, check.m_MostRiders);
        return outcome;
    }
}

TEST(PoseFilmTests, AFilmHasOnceEverythingThatCanMoveInCgb)
{
    FilmPoseCheck check{};
    const FilmOutcome outcome{ CheckFilm("cgb_displace_1min", k_EveryRecords, check) };
    if (!outcome.Skip.empty()) GTEST_SKIP() << outcome.Skip;
    ASSERT_TRUE(outcome.Error.empty()) << outcome.Error;

    EXPECT_EQ(check.m_Failures, 0u) << check.m_FirstFailure;
    EXPECT_GT(check.m_Frames, 500u);
    EXPECT_EQ(check.m_NotSamples, 0u);
    EXPECT_GT(check.m_Seated, 100u);
    EXPECT_GT(check.m_PutAway, 100u);
    EXPECT_GT(check.m_Projectiles, 100u);
    EXPECT_GT(check.m_Vehicles, 10 * check.m_Frames);
    EXPECT_GT(check.m_Loose, 50 * check.m_Frames);
    EXPECT_EQ(check.ReadBack(), check.m_Frames);
    std::cout << std::format("[  GPOSE   ] {} raw bytes, {} decoded, {:.2f} each\n", check.m_RawBytes, check.m_DecodedBytes,
        static_cast<double>(check.m_DecodedBytes) / static_cast<double>((std::max)(check.m_RawBytes, std::uint64_t{ 1 })));
}

// What is left of a destroyed vehicle are crates of the engine, without a place in the map variant. The recording has two vehicles
// destroyed at 2980 and 2992: when the second one is, the engine deletes the six crates of the first and makes six again.
TEST(PoseFilmTests, TheRemainsOfADestroyedVehicleAreInAFilm)
{
    constexpr std::uint32_t k_Before{ 2979 };
    constexpr std::uint32_t k_After{ 3000 };

    std::unordered_set<std::uint32_t> before{};
    std::unordered_set<std::uint32_t> remains{};
    std::size_t missing{ 0 };
    const Snapshot* current{ nullptr };
    const FilmOutcome outcome{ RunFilmPass("cgb_displace_1min", false, [&](const Chain& chain, std::size_t) {
        const auto objects{ chain.m_Tables.m_ObjectStore.Acquire() };
        const auto players{ chain.m_Tables.m_PlayerStore.Acquire() };
        const auto game{ chain.m_Tables.m_GameStore.Acquire() };
        if (!objects || !players || !game || current == nullptr || game->EngineTick > k_After + k_EveryRecords) return;

        const bool isBefore{ game->EngineTick <= k_Before };
        if (!isBefore && game->EngineTick < k_After) return;

        const PoseFrame frame{ Blam::Runtime::Pose::System::BuildPoseFrame(*current, *objects, chain.m_Tables.m_BoneMatricesStore, *players, *game, k_MatchId, k_MapId, true) };
        for (const auto& [handle, object] : *objects)
        {
            if (!std::holds_alternative<Crate>(object.Specific)) continue;

            if (isBefore) before.insert(handle);
            else if (!before.contains(handle) && remains.insert(handle).second && std::ranges::none_of(frame.Objects, [&](const PoseObject& pose) {
                return pose.Handle == handle && pose.Role == PoseRole::World; })) ++missing;
        }
    }, [&](const Chain&, const Snapshot& snapshot, std::size_t) { current = &snapshot; return std::function<void()>{}; }, k_EveryRecords) };
    if (!outcome.Skip.empty()) GTEST_SKIP() << outcome.Skip;
    ASSERT_TRUE(outcome.Error.empty()) << outcome.Error;

    EXPECT_EQ(remains.size(), 6u);
    EXPECT_EQ(missing, 0u);
}

// The powerups come in the frames of a film while they are on the map and not once picked up: the map of a film leaves them out. The recording has the pickups
// of the red one at 1321, the blue one at 4015 and the yellow one at 4253.
TEST(PoseFilmTests, APowerupIsInAFilmUntilItIsPickedUp)
{
    struct Pickup
    {
        std::string_view TagName{};
        std::uint32_t Tick{};
        std::size_t Before{};
        std::size_t MissingBefore{};
        std::size_t After{};
    };

    // Enough to see the powerup before and after, and less than it takes to be back.
    constexpr std::uint32_t k_Margin{ 60 };
    std::array<Pickup, 3> pickups{ Pickup{ .TagName = Common::Tag::Type::Powerup::k_RedPowerup, .Tick = 1321 },
        Pickup{ .TagName = Common::Tag::Type::Powerup::k_BluePowerup, .Tick = 4015 }, Pickup{ .TagName = Common::Tag::Type::Powerup::k_YellowPowerup, .Tick = 4253 } };

    const Snapshot* current{ nullptr };
    const FilmOutcome outcome{ RunFilmPass("powerups", false, [&](const Chain& chain, std::size_t) {
        const auto objects{ chain.m_Tables.m_ObjectStore.Acquire() };
        const auto players{ chain.m_Tables.m_PlayerStore.Acquire() };
        const auto game{ chain.m_Tables.m_GameStore.Acquire() };
        if (!objects || !players || !game || current == nullptr) return;

        const std::uint32_t tick{ game->EngineTick };
        if (std::ranges::none_of(pickups, [&](const Pickup& pickup) { return tick + k_Margin >= pickup.Tick && tick <= pickup.Tick + k_Margin; })) return;

        const PoseFrame frame{ Blam::Runtime::Pose::System::BuildPoseFrame(*current, *objects, chain.m_Tables.m_BoneMatricesStore, *players, *game, k_MatchId, k_MapId, true) };
        for (Pickup& pickup : pickups)
        {
            const bool isThere{ std::ranges::any_of(frame.Objects, [&](const PoseObject& object) {
                const auto row{ objects->find(object.Handle) };
                return object.Role == PoseRole::World && row != objects->end() && row->second.TagName == pickup.TagName;
            }) };
            if (tick + k_Margin >= pickup.Tick && tick + 2 < pickup.Tick) ++(isThere ? pickup.Before : pickup.MissingBefore);
            if (tick > pickup.Tick + 2 && tick <= pickup.Tick + k_Margin && isThere) ++pickup.After;
        }
    }, [&](const Chain&, const Snapshot& snapshot, std::size_t) { current = &snapshot; return std::function<void()>{}; }) };
    if (!outcome.Skip.empty()) GTEST_SKIP() << outcome.Skip;
    ASSERT_TRUE(outcome.Error.empty()) << outcome.Error;

    for (const Pickup& pickup : pickups)
    {
        EXPECT_GT(pickup.Before, 50u) << pickup.TagName;
        EXPECT_EQ(pickup.MissingBefore, 0u) << pickup.TagName;
        EXPECT_EQ(pickup.After, 0u) << pickup.TagName;
    }
}

// The same as in cgb, of any recording: the folder "long" of the recordings, which is not one of the golden ones.
TEST(DISABLED_PoseFilmTests, AFilmHasOnceEverythingThatCanMoveInALongRecording)
{
    FilmPoseCheck check{};
    const FilmOutcome outcome{ CheckFilm("long", k_EveryRecordsLong, check) };
    if (!outcome.Skip.empty()) GTEST_SKIP() << outcome.Skip;
    ASSERT_TRUE(outcome.Error.empty()) << outcome.Error;

    EXPECT_EQ(check.m_Failures, 0u) << check.m_FirstFailure;
    EXPECT_GT(check.m_Frames, 0u);
}