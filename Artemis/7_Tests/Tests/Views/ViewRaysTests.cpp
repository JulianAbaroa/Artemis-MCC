#include <gtest/gtest.h>

import Common.Engine.Type;
import Common.Math.Type;
import Common.Semantic.Type;
import Common.Team.Type;
import Blam.MapModel.Definitions.Type;
import Blam.Runtime.Object.Type;
import Perception.Entities.Type;
import Perception.ObjectGraph.Type;
import Perception.Players.Type;
import Views.Raycast.State;
import Views.Raycast.Type;
import Views.View.Type;
import Views.View.System;
import Tests.Support.Pipeline;
import Tests.Support.ViewScene;
import std;

// The rays of each agent (F4.2): the aim hit and the perception rays of a View, cast through the one scene of the tick with the exclusion of
// each player, over made-up objects (planes the rays cross).

namespace
{
    using Common::Math::Type::Triangle;
    using Common::Math::Type::Vec2;
    using Common::Math::Type::Vec3;
    using Common::Semantic::Type::Function;
    using Common::Team::Type::Team;
    using Blam::MapModel::Definitions::Type::Bipd::Bipd;
    using Blam::MapModel::Definitions::Type::Coll::Coll;
    using Blam::MapModel::Definitions::Type::Coll::CollMesh;
    using Blam::MapModel::Definitions::Type::Object::ObjectKind;
    using Blam::Runtime::Object::Type::Alive::AliveObject;
    using Blam::Runtime::Object::Type::Biped::Biped;
    using Perception::Entities::Type::Entities;
    using Perception::Entities::Type::Entity;
    using Perception::ObjectGraph::Type::ObjectNode;
    using Perception::ObjectGraph::Type::ObjectNodes;
    using Perception::Players::Type::Body;
    using Perception::Players::Type::Player;
    using Perception::Players::Type::Players;
    using Tests::Support::Pipeline::Chain;
    using Tests::Support::ViewScene::MakeEntity;
    using Tests::Support::ViewScene::MakeObject;
    using Tests::Support::ViewScene::MakePlane;
    using Views::Raycast::Type::Constant::k_FirstProbeRay;
    using Views::Raycast::Type::Constant::k_ProbeHighSpeed;
    using Views::Raycast::Type::Constant::k_ProbeLowSpeed;
    using Views::Raycast::Type::Constant::k_ProbeMinInput;
    using Views::Raycast::Type::HitKind;
    using Views::Raycast::Type::Pattern::k_PatternRays;
    using Views::View::System::FindObservedView;
    using Views::View::System::ObservedPlayerOf;
    using Views::View::System::ProbeYawOf;
    using Views::View::System::RaycastsOf;
    using Views::View::Type::AgentSet;
    using Views::View::Type::View;
    using Views::View::Type::ViewRelation;
    using Views::View::Type::ViewTable;

    using Common::Engine::Type::k_NoHandle;

    constexpr std::uint32_t k_PlayerA{ 0xE5A10001 };
    constexpr std::uint32_t k_PlayerB{ 0xE5A20002 };
    constexpr std::uint32_t k_PlayerC{ 0xE5A30003 };
    constexpr std::uint32_t k_WeaponA{ 0xAA010021 };
    constexpr std::uint32_t k_BipedA{ 0xEC010011 };
    constexpr std::uint32_t k_BipedB{ 0xEC020012 };
    constexpr std::uint32_t k_WallD{ 0xEC030013 };
    constexpr std::uint32_t k_WallE{ 0xEC040014 };
    constexpr std::uint32_t k_Vehicle{ 0xEC050015 };
    constexpr float k_Pi{ std::numbers::pi_v<float> };

    // return: The angle in radians, from 0 to pi, between two yaws.
    auto YawGap(float a, float b) -> float
    {
        return std::abs(std::remainder(a - b, 2.0f * k_Pi));
    }

    constexpr std::string_view k_SpartanTag{ "test\\spartan" };
    constexpr std::string_view k_EliteTag{ "test\\elite" };
    constexpr std::string_view k_RifleTag{ "test\\rifle" };
    constexpr std::string_view k_WallTag{ "test\\wall" };

    auto MakePlayer(std::uint32_t handle, std::uint32_t biped, Team team, const Vec3& aim, bool isAlive) -> Player
    {
        Player player{};
        player.Handle = handle;
        player.BipedHandle = biped;
        player.Team = team;
        if (isAlive)
        {
            player.Body = Body{};
            player.Body->Aim = aim;
        }
        return player;
    }

    // return: A wall of 2 x 0.2 m in the plane x = 0 of its object, from z = 0.8 to 1.0.
    auto MakeWall(std::string_view name) -> Coll
    {
        Coll coll{ MakePlane(name, 0, 0.0f) };
        CollMesh& mesh{ coll.Meshes[0] };
        mesh.Triangles = { Triangle{ { 0.0f, -1.0f, 0.8f }, { 0.0f, 1.0f, 0.8f }, { 0.0f, 1.0f, 1.0f } },
            Triangle{ { 0.0f, -1.0f, 0.8f }, { 0.0f, 1.0f, 1.0f }, { 0.0f, -1.0f, 1.0f } } };
        mesh.LocalMin = { 0.0f, -1.0f, 0.8f };
        mesh.LocalMax = { 0.0f, 1.0f, 1.0f };
        return coll;
    }

    // Player A (blue) at the origin with a rifle it carries, player B at x = -5, and a dead player C. A plane crosses the x axis in front of A
    // (its biped, at x = 2), another one crosses the y axis beside A (its rifle, at y = 2) and the one of B is where B stands (x = -5).
    // A low wall D at x = 2 (y within 1 m, z from 0.8 to 1.0 m) is in front of A at the height of its jump probe and above the others.
    class ViewRaysTests : public ::testing::Test, protected Chain
    {
    protected:
        auto SetUp() -> void override
        {
            auto& definitions{ m_Resolved.m_DefinitionsStore };
            definitions.m_Coll.Add("test\\plane_front", MakePlane("test\\plane_front", 0, 2.0f));
            definitions.m_Coll.Add("test\\plane_side", MakePlane("test\\plane_side", 1, 2.0f));
            definitions.m_Coll.Add("test\\plane_here", MakePlane("test\\plane_here", 0, 0.0f));
            definitions.m_Coll.Add(std::string{ k_WallTag }, MakeWall(k_WallTag));
            Bipd bipd{};
            bipd.StandingCameraHeight = 0.62f;
            bipd.CrouchingCameraHeight = 0.42f;
            definitions.m_Bipd.Add(std::string{ k_SpartanTag }, bipd);
            definitions.m_Bipd.Add(std::string{ k_EliteTag }, bipd);
            definitions.Freeze();
            m_Resolved.m_WorldStore.LinkObjectColl(std::string{ k_SpartanTag }, "test\\plane_front");
            m_Resolved.m_WorldStore.LinkObjectColl(std::string{ k_RifleTag }, "test\\plane_side");
            m_Resolved.m_WorldStore.LinkObjectColl(std::string{ k_EliteTag }, "test\\plane_here");
            m_Resolved.m_WorldStore.LinkObjectColl(std::string{ k_WallTag }, std::string{ k_WallTag });
            m_Resolved.m_WorldStore.Freeze();

            AliveObject weapon{ MakeObject(k_WeaponA, 0x3001, k_RifleTag, { 0.0f, 0.0f, 0.0f }) };
            weapon.ParentHandle = k_BipedA;
            m_Tables.m_ObjectStore.AddObject(k_BipedA, MakeObject(k_BipedA, 0x3002, k_SpartanTag, { 0.0f, 0.0f, 0.0f }));
            m_Tables.m_ObjectStore.AddObject(k_WeaponA, weapon);
            m_Tables.m_ObjectStore.AddObject(k_BipedB, MakeObject(k_BipedB, 0x3003, k_EliteTag, { -5.0f, 0.0f, 0.0f }));
            m_Tables.m_ObjectStore.AddObject(k_WallD, MakeObject(k_WallD, 0x3004, k_WallTag, { 2.0f, 0.0f, 0.0f }));
            m_Tables.m_ObjectStore.Publish();

            this->PublishEntities(Team::Red);
            this->PublishPlayers(true);

            ObjectNodes nodes{};
            nodes.Nodes = { ObjectNode{ .Handle = k_WeaponA, .ParentHandle = k_BipedA },
                ObjectNode{ .Handle = k_BipedA, .FirstChild = 0, .ChildCount = 1 }, ObjectNode{ .Handle = k_BipedB },
                ObjectNode{ .Handle = k_WallD } };
            nodes.Children = { k_WeaponA };
            m_Environment.m_ObjectGraphStore.Publish(std::move(nodes));
        }

        // Entities of the three objects: the team of the biped of B is the one the test gives.
        // The biped of A moves with velocityOfA and, with a vehicle handle, is seated in a vehicle entity of that handle.
        auto PublishEntities(Team teamOfB, const Vec3& velocityOfA = {}, std::uint32_t vehicle = k_NoHandle) -> void
        {
            Entities entities{};
            entities.Rows = { MakeEntity(k_WeaponA, Function::Weapon, Team::Neutral), MakeEntity(k_BipedA, Function::Combatant, Team::Blue),
                MakeEntity(k_BipedB, Function::Combatant, teamOfB) };
            entities.Rows[0].ParentHandle = k_BipedA;
            entities.Rows[1].LinearVelocity = velocityOfA;
            if (vehicle != k_NoHandle)
            {
                entities.Rows.push_back(MakeEntity(vehicle, Function::Vehicle, Team::Neutral));
                entities.Rows.back().Kind = ObjectKind::Vehicle;
                entities.Rows[1].ParentHandle = vehicle;
            }
            m_Environment.m_EntitiesStore.Publish(std::move(entities));
        }

        // Players A and B alive, with the aim of A to the given direction, and a dead C.
        auto PublishPlayers(bool isCAlive, const Vec3& aimOfA = { 1.0f, 0.0f, 0.0f }) -> void
        {
            Players players{};
            players.Rows = { MakePlayer(k_PlayerA, k_BipedA, Team::Blue, aimOfA, true), MakePlayer(k_PlayerB, k_BipedB, Team::Red, { 1.0f, 0.0f, 0.0f }, true),
                MakePlayer(k_PlayerC, k_NoHandle, Team::Red, {}, isCAlive) };
            for (std::size_t row{ 0 }; row < players.Rows.size(); ++row) players.Index[players.Rows[row].Handle] = row;
            m_Environment.m_PlayersStore.Publish(std::move(players));
        }

        // The biped of A moves like this and asks for this input (X forward, Y left), and a second low wall E stands behind A at x = -2.
        auto PublishMovement(const Vec3& velocity, const Vec2& input, std::uint32_t vehicle = k_NoHandle) -> void
        {
            Biped biped{};
            biped.MovementInput = input;
            AliveObject object{ MakeObject(k_BipedA, 0x3002, k_SpartanTag, { 0.0f, 0.0f, 0.0f }) };
            object.Specific = biped;
            m_Tables.m_ObjectStore.RemoveObject(k_BipedA);
            m_Tables.m_ObjectStore.AddObject(k_BipedA, object);
            m_Tables.m_ObjectStore.AddObject(k_WallE, MakeObject(k_WallE, 0x3005, k_WallTag, { -2.0f, 0.0f, 0.0f }));
            m_Tables.m_ObjectStore.Publish();
            this->PublishEntities(Team::Red, velocity, vehicle);

            ObjectNodes nodes{};
            nodes.Nodes = { ObjectNode{ .Handle = k_WeaponA, .ParentHandle = k_BipedA },
                ObjectNode{ .Handle = k_BipedA, .FirstChild = 0, .ChildCount = 1 }, ObjectNode{ .Handle = k_BipedB },
                ObjectNode{ .Handle = k_WallD }, ObjectNode{ .Handle = k_WallE } };
            nodes.Children = { k_WeaponA };
            m_Environment.m_ObjectGraphStore.Publish(std::move(nodes));
        }

        auto Compute(const AgentSet& agents) -> ViewTable
        {
            m_Egocentric.m_ViewsService.Update(agents);
            const auto table{ m_Egocentric.m_ViewsStore.Acquire() };
            return table ? *table : ViewTable{};
        }

        auto Prepares() -> std::size_t
        {
            return m_Egocentric.m_RaycastSceneStore.Scene().Prepares;
        }
    };
}

TEST_F(ViewRaysTests, ExclusionNeverHitsOwnBipedOrCarried)
{
    const ViewTable table{ this->Compute(AgentSet::All()) };
    const View& a{ table[0] };
    const View& b{ table[1] };
    ASSERT_TRUE(a.Head.IsComputed);
    ASSERT_TRUE(b.Head.IsComputed);

    // Rays of the pattern: 0 forward (+x), 2 left (+y), 4 back (-x), 6 right (range 10). A does not see its own biped plane in front of it, nor
    // the one of the rifle it carries on its left: both are excluded. Behind it the plane of B is hit.
    EXPECT_EQ(a.Rays[0].Kind, HitKind::None);
    EXPECT_EQ(a.Rays[0].Distance, 10.0f);
    EXPECT_EQ(a.Rays[2].Kind, HitKind::None);
    EXPECT_EQ(a.Rays[6].Kind, HitKind::None);
    EXPECT_EQ(a.Rays[4].Kind, HitKind::Dynamic);
    EXPECT_NEAR(a.Rays[4].Distance, 5.0f, 1.0e-3f);
    EXPECT_EQ(a.Rays[4].Function, Function::Combatant);
    EXPECT_EQ(a.Rays[4].Relation, ViewRelation::Enemy);
    EXPECT_EQ(a.AimHit.Kind, HitKind::None);

    // The same planes do hit the rays of B: the plane of A at 7 m in front, and the rifle of A beside it, a weapon with no team.
    EXPECT_EQ(b.Rays[0].Kind, HitKind::Dynamic);
    EXPECT_NEAR(b.Rays[0].Distance, 7.0f, 1.0e-3f);
    EXPECT_EQ(b.Rays[0].Function, Function::Combatant);
    EXPECT_EQ(b.Rays[0].Relation, ViewRelation::Enemy);
    EXPECT_EQ(b.Rays[2].Kind, HitKind::Dynamic);
    EXPECT_NEAR(b.Rays[2].Distance, 2.0f, 1.0e-3f);
    EXPECT_EQ(b.Rays[2].Function, Function::Weapon);
    EXPECT_EQ(b.Rays[2].Relation, ViewRelation::Neutral);
}

// A row with a height starts at the feet plus the height, not at the center: the wall at 0.8 to 1.0 m is hit by the jump probe (0.9) and not by
// the crouch probe (0.5) nor by the forward ray from the center (0).
TEST(ViewRayPatternTests, TheProbesAreTheRowsFromTheFirstProbeRayOn)
{
    using Views::Raycast::Type::Pattern::k_PatternRays;

    // The 14 rays of the body start at the center of the biped, the two probes at a height (jump 0.9, crouch 0.5), and the viewer splits them there (DA0402).
    ASSERT_EQ(k_PatternRays.size(), k_FirstProbeRay + 2);

    for (std::size_t index{ 0 }; index < k_PatternRays.size(); ++index)
    {
        EXPECT_EQ(k_PatternRays[index].HasHeight, index >= k_FirstProbeRay) << index;
    }
}

TEST_F(ViewRaysTests, RayWithHeightStartsAtTheFeetPlusTheHeight)
{
    const ViewTable table{ this->Compute(AgentSet::All()) };
    const View& a{ table[0] };
    ASSERT_TRUE(a.Head.IsComputed);

    EXPECT_EQ(a.Rays[0].Kind, HitKind::None);
    EXPECT_EQ(a.Rays[14].Kind, HitKind::Dynamic);
    EXPECT_NEAR(a.Rays[14].Distance, 2.0f, 1.0e-3f);
    EXPECT_EQ(a.Rays[15].Kind, HitKind::None);
    EXPECT_EQ(a.Rays[15].Distance, 3.0f);
}

TEST_F(ViewRaysTests, AimHitRelationIsEnemyAllyNeutral)
{
    // A aims back, at the plane of B: 5 m from the eye, which is above the origin.
    this->PublishPlayers(true, { -1.0f, 0.0f, 0.0f });

    const std::array<std::pair<Team, ViewRelation>, 3> cases{ {
        { Team::Red, ViewRelation::Enemy }, { Team::Blue, ViewRelation::Ally }, { Team::Neutral, ViewRelation::Neutral } } };
    for (const auto& [team, relation] : cases)
    {
        this->PublishEntities(team);
        const View& view{ this->Compute(AgentSet::All())[0] };
        EXPECT_NEAR(view.Self.Eye.Z, 0.62f, 1.0e-5f);
        EXPECT_EQ(view.AimHit.Kind, HitKind::Dynamic);
        EXPECT_NEAR(view.AimHit.Distance, 5.0f, 1.0e-3f);
        EXPECT_EQ(view.AimHit.ObjectHandle, k_BipedB);
        EXPECT_EQ(view.AimHit.Function, Function::Combatant);
        EXPECT_EQ(view.AimHit.PlayerRow, 1);
        EXPECT_EQ(view.AimHit.Relation, relation) << static_cast<int>(team);
    }

    // A miss has no object, no player and no relation, and its distance is the range of the aim (50 without a weapon).
    this->PublishPlayers(true, { 0.0f, 0.0f, 1.0f });
    const View& up{ this->Compute(AgentSet::All())[0] };
    EXPECT_EQ(up.AimHit.Kind, HitKind::None);
    EXPECT_EQ(up.AimHit.Distance, 50.0f);
    EXPECT_EQ(up.AimHit.ObjectHandle, k_NoHandle);
    EXPECT_EQ(up.AimHit.PlayerRow, 0xFF);
    EXPECT_EQ(up.AimHit.Relation, ViewRelation::None);
}

TEST_F(ViewRaysTests, SceneIsGatheredOncePerUpdate)
{
    this->PublishPlayers(false);
    const std::size_t before{ this->Prepares() };

    // Two agents with a body in one Update: one gather.
    this->Compute(AgentSet::All());
    EXPECT_EQ(this->Prepares(), before + 1);

    // Another Update gathers again: it is once per Update, not once per table.
    this->Compute(AgentSet::All());
    EXPECT_EQ(this->Prepares(), before + 2);

    // With no agent, or only a dead one, nothing is gathered.
    this->Compute(AgentSet{});
    AgentSet dead{};
    dead.Add(k_PlayerC);
    this->Compute(dead);
    EXPECT_EQ(this->Prepares(), before + 2);
}

TEST_F(ViewRaysTests, DeadAgentHasNoRays)
{
    this->PublishPlayers(false);
    AgentSet dead{};
    dead.Add(k_PlayerC);
    const ViewTable table{ this->Compute(dead) };

    const View& view{ table[2] };
    EXPECT_TRUE(view.Head.IsComputed);
    EXPECT_FALSE(view.Head.HasBody);
    EXPECT_EQ(view.AimHit.Kind, HitKind::None);
    EXPECT_EQ(view.AimHit.Distance, 0.0f);
    for (const auto& ray : view.Rays)
    {
        EXPECT_EQ(ray.Kind, HitKind::None);
        EXPECT_EQ(ray.Distance, 0.0f);
        EXPECT_EQ(ray.Relation, ViewRelation::None);
    }
    EXPECT_FALSE(table[0].Head.IsComputed);
}

// The watched player is the one with the observed handle, else the primary local player, and nobody when neither has a computed View.
TEST(ViewObservedTests, FindsTheObservedPlayerThenTheLocalOne)
{
    ViewTable table{};
    table[0].Head = { .PlayerHandle = k_PlayerA, .PlayerRow = 0, .LocalIndex = 0xFF, .IsComputed = true };
    table[1].Head = { .PlayerHandle = k_PlayerB, .PlayerRow = 1, .LocalIndex = 0, .IsComputed = true };
    table[2].Head = { .PlayerHandle = k_PlayerC, .PlayerRow = 2, .LocalIndex = 0, .IsComputed = false };

    EXPECT_EQ(FindObservedView(table, k_PlayerA), &table[0]);
    EXPECT_EQ(FindObservedView(table, k_NoHandle), &table[1]);
    EXPECT_EQ(FindObservedView(table, 0xDEAD0001), &table[1]);
    EXPECT_EQ(FindObservedView(table, k_PlayerC), &table[1]);

    table[1].Head.IsComputed = false;
    EXPECT_EQ(FindObservedView(table, k_NoHandle), nullptr);
    EXPECT_EQ(FindObservedView(table, k_PlayerA), &table[0]);
}

// The watched player is the one of the selected biped (a bot, or the local player), else the local player (no handle): selecting a bot shows
// its View without moving the camera, and nothing selected, a pickup or a biped without a player gives the local one.
TEST(ViewObservedTests, TheSelectedBipedGivesItsPlayerElseTheLocalOne)
{
    Perception::Players::Type::Players players{};
    players.Rows.resize(3);
    players.Rows[0].Handle = k_PlayerA;
    players.Rows[0].BipedHandle = k_BipedA;
    players.Rows[1].Handle = k_PlayerB;
    players.Rows[1].BipedHandle = 0xB1B1B1B1;
    players.Rows[2].Handle = k_PlayerC;
    players.Rows[2].BipedHandle = k_NoHandle;

    EXPECT_EQ(ObservedPlayerOf(players, k_BipedA), k_PlayerA);
    EXPECT_EQ(ObservedPlayerOf(players, 0xB1B1B1B1), k_PlayerB);

    // A dead player without a biped never matches the no-handle value of a selection that is nothing.
    EXPECT_EQ(ObservedPlayerOf(players, k_NoHandle), k_NoHandle);
    EXPECT_EQ(ObservedPlayerOf(players, 0xDEAD0001), k_NoHandle);
    EXPECT_EQ(ObservedPlayerOf(Perception::Players::Type::Players{}, k_BipedA), k_NoHandle);
}

// The raycasts the dev tools draw come out of the View: the aim ray from the eye, the pattern from the ray origin in the frame of the aim.
TEST_F(ViewRaysTests, RaycastsOfRebuildsTheRaysOfTheView)
{
    AgentSet agents{};
    agents.Add(k_PlayerA);
    agents.Add(k_PlayerC);
    const ViewTable table{ this->Compute(agents) };
    const View& view{ table[0] };
    ASSERT_TRUE(view.Head.IsComputed);
    EXPECT_EQ(view.Head.BipedHandle, k_BipedA);
    EXPECT_EQ(view.Head.LocalIndex, 0xFF);

    const auto rebuilt{ RaycastsOf(view) };
    EXPECT_EQ(rebuilt.AimHit.Origin.Z, view.Self.Eye.Z);
    EXPECT_NEAR(rebuilt.AimHit.Direction.X, 1.0f, 1.0e-5f);
    EXPECT_EQ(rebuilt.AimHit.Hit, view.AimHit.Kind != HitKind::None);
    EXPECT_EQ(rebuilt.AimHit.MaxDistance, view.AimHit.MaxDistance);

    ASSERT_EQ(rebuilt.PerceptionHits.size(), k_PatternRays.size());
    for (std::size_t index{ 0 }; index < rebuilt.PerceptionHits.size(); ++index)
    {
        const auto& hit{ rebuilt.PerceptionHits[index] };
        const auto& ray{ view.Rays[index] };
        const float length{ std::sqrt(hit.Direction.X * hit.Direction.X + hit.Direction.Y * hit.Direction.Y + hit.Direction.Z * hit.Direction.Z) };
        EXPECT_NEAR(length, 1.0f, 1.0e-5f) << index;
        EXPECT_EQ(hit.MaxDistance, k_PatternRays[index].Range) << index;
        EXPECT_EQ(hit.Origin.Z, k_PatternRays[index].HasHeight ? view.Self.Feet.Z + k_PatternRays[index].Height : view.RayOrigin.Z) << index;
        EXPECT_EQ(hit.Hit, ray.Kind != HitKind::None) << index;
        if (hit.Hit) EXPECT_NEAR(hit.Origin.X + hit.Direction.X * ray.Distance, hit.Point.X, 1.0e-4f) << index;
    }
    EXPECT_NEAR(rebuilt.PerceptionHits[0].Direction.X, 1.0f, 1.0e-5f);
    EXPECT_NEAR(rebuilt.PerceptionHits[14].Origin.Z, view.Self.Feet.Z + 0.9f, 1.0e-5f);
    EXPECT_NEAR(rebuilt.PerceptionHits[15].Origin.Z, view.Self.Feet.Z + 0.5f, 1.0e-5f);
    EXPECT_TRUE(rebuilt.PerceptionHits[14].Hit);

    // A dead agent has no rays, and its aim was not cast.
    const auto dead{ RaycastsOf(table[2]) };
    EXPECT_TRUE(dead.PerceptionHits.empty());
    EXPECT_FALSE(dead.AimHit.Hit);
}


// The yaw of the probes (DA0404): a pure function of the frame, the horizontal velocity and the movement input, with no state between ticks.
TEST(ViewProbeYawTests, AtRestWithoutInputItIsTheFrame)
{
    EXPECT_EQ(ProbeYawOf(0.7f, Vec3{}, Vec2{}), 0.7f);
    EXPECT_NEAR(ProbeYawOf(-2.0f, Vec3{ 0.0f, 0.0f, 5.0f }, Vec2{}), -2.0f, 1.0e-6f);

    // An input shorter than k_ProbeMinInput is no input, and a speed that is not a number or an input that is not a number count as none.
    EXPECT_NEAR(ProbeYawOf(0.7f, Vec3{}, Vec2{ k_ProbeMinInput * 0.5f, 0.0f }), 0.7f, 1.0e-6f);
    const float nan{ std::numeric_limits<float>::quiet_NaN() };
    EXPECT_NEAR(ProbeYawOf(0.7f, Vec3{ nan, 0.0f, 0.0f }, Vec2{ nan, nan }), 0.7f, 1.0e-6f);
}

TEST(ViewProbeYawTests, AtRestWithInputItIsTheDirectionAsked)
{
    // Frame 0 looks along +x and its left is +y.
    EXPECT_NEAR(ProbeYawOf(0.0f, Vec3{}, Vec2{ 1.0f, 0.0f }), 0.0f, 1.0e-6f);
    EXPECT_LT(YawGap(ProbeYawOf(0.0f, Vec3{}, Vec2{ -1.0f, 0.0f }), k_Pi), 1.0e-5f);
    EXPECT_NEAR(ProbeYawOf(0.0f, Vec3{}, Vec2{ 0.0f, 1.0f }), k_Pi / 2.0f, 1.0e-6f);
    EXPECT_NEAR(ProbeYawOf(0.0f, Vec3{}, Vec2{ 0.0f, -1.0f }), -k_Pi / 2.0f, 1.0e-6f);

    // The input is in the frame of the aim: looking along +y, left is -x, and a half input counts like a whole one.
    EXPECT_LT(YawGap(ProbeYawOf(k_Pi / 2.0f, Vec3{}, Vec2{ 0.0f, 0.5f }), k_Pi), 1.0e-5f);
    EXPECT_NEAR(ProbeYawOf(1.0f, Vec3{}, Vec2{ 0.5f, 0.0f }), 1.0f, 1.0e-6f);

    // Slow up to k_ProbeLowSpeed: the velocity does not count yet.
    EXPECT_NEAR(ProbeYawOf(0.0f, Vec3{ 0.0f, -k_ProbeLowSpeed, 0.0f }, Vec2{ 0.0f, 1.0f }), k_Pi / 2.0f, 1.0e-6f);
}

TEST(ViewProbeYawTests, FastItIsTheVelocityWhateverTheInputSays)
{
    // In the air: pushing forward but flying to the side and back, and the z of the velocity is ignored.
    EXPECT_NEAR(ProbeYawOf(0.0f, Vec3{ 0.0f, -k_ProbeHighSpeed, 7.0f }, Vec2{ 1.0f, 0.0f }), -k_Pi / 2.0f, 1.0e-6f);
    EXPECT_LT(YawGap(ProbeYawOf(0.0f, Vec3{ -5.0f, 0.0f, 0.0f }, Vec2{ 1.0f, 0.0f }), k_Pi), 1.0e-5f);
    EXPECT_NEAR(ProbeYawOf(1.0f, Vec3{ 4.0f, 4.0f, 0.0f }, Vec2{}), k_Pi / 4.0f, 1.0e-6f);
}

TEST(ViewProbeYawTests, InTheBandItChangesWithoutJumps)
{
    // Sweep the speed over the whole band and past both ends: the yaw never jumps more than a small step, from the input to the velocity.
    // The input forward and the velocity at 90 and at 135 degrees from it.
    for (const float turn : { k_Pi / 2.0f, 3.0f * k_Pi / 4.0f })
    {
        const int steps{ 4000 };
        float previous{ ProbeYawOf(0.0f, Vec3{}, Vec2{ 1.0f, 0.0f }) };
        float largest{ 0.0f };
        for (int step{ 1 }; step <= steps; ++step)
        {
            const float speed{ k_ProbeHighSpeed * 1.25f * static_cast<float>(step) / static_cast<float>(steps) };
            const float yaw{ ProbeYawOf(0.0f, Vec3{ speed * std::cos(turn), speed * std::sin(turn), 0.0f }, Vec2{ 1.0f, 0.0f }) };
            ASSERT_TRUE(std::isfinite(yaw)) << speed;
            largest = (std::max)(largest, YawGap(yaw, previous));
            previous = yaw;
        }
        EXPECT_LT(largest, 0.01f) << turn;
        EXPECT_NEAR(previous, turn, 1.0e-5f);
    }
}

TEST(ViewProbeYawTests, OppositeDirectionsGiveNoNaN)
{
    // Velocity backwards and input forward: in the band the sum cancels at the middle. The answer is one of the two, never NaN.
    for (int step{ 0 }; step <= 200; ++step)
    {
        const float speed{ k_ProbeLowSpeed + (k_ProbeHighSpeed - k_ProbeLowSpeed) * static_cast<float>(step) / 200.0f };
        const float yaw{ ProbeYawOf(0.0f, Vec3{ -speed, 0.0f, 0.0f }, Vec2{ 1.0f, 0.0f }) };
        ASSERT_TRUE(std::isfinite(yaw)) << speed;
        EXPECT_TRUE(std::abs(yaw) < 1.0e-4f || YawGap(yaw, k_Pi) < 1.0e-4f) << speed;
    }

    // The one with more weight wins: close to the low speed the input, close to the high one the velocity.
    EXPECT_NEAR(ProbeYawOf(0.0f, Vec3{ -(k_ProbeLowSpeed + 0.1f * (k_ProbeHighSpeed - k_ProbeLowSpeed)), 0.0f, 0.0f }, Vec2{ 1.0f, 0.0f }), 0.0f, 1.0e-5f);
    EXPECT_LT(YawGap(ProbeYawOf(0.0f, Vec3{ -(k_ProbeLowSpeed + 0.9f * (k_ProbeHighSpeed - k_ProbeLowSpeed)), 0.0f, 0.0f }, Vec2{ 1.0f, 0.0f }), k_Pi), 1.0e-5f);
}

// A View carries the yaw of its probes: the rays of the body keep the heading of the aim.
TEST_F(ViewRaysTests, ProbesFollowTheMovementAndTheBodyRaysDoNot)
{
    const View still{ this->Compute(AgentSet::All())[0] };
    EXPECT_EQ(still.ProbeYaw, still.Self.FrameYaw);
    EXPECT_EQ(still.Rays[k_FirstProbeRay].ObjectHandle, k_WallD);

    // A runs backwards at 3 wu/s while it looks along +x: the jump probe hits the wall behind it (E, at 2) and not the wall in front (D).
    this->PublishMovement(Vec3{ -3.0f, 0.0f, 0.0f }, Vec2{ -1.0f, 0.0f });
    const View moving{ this->Compute(AgentSet::All())[0] };
    ASSERT_TRUE(moving.Head.HasBody);
    EXPECT_EQ(moving.Self.FrameYaw, 0.0f);
    EXPECT_LT(YawGap(moving.ProbeYaw, k_Pi), 1.0e-5f);
    EXPECT_EQ(moving.Rays[k_FirstProbeRay].Kind, HitKind::Dynamic);
    EXPECT_EQ(moving.Rays[k_FirstProbeRay].ObjectHandle, k_WallE);
    EXPECT_NEAR(moving.Rays[k_FirstProbeRay].Distance, 2.0f, 1.0e-3f);
    EXPECT_EQ(moving.Rays[k_FirstProbeRay + 1].Kind, HitKind::None);

    // The 14 rays of the body are the same as standing still, to the bit: they are cast along the heading of the aim.
    for (std::size_t index{ 0 }; index < k_FirstProbeRay; ++index)
    {
        EXPECT_EQ(moving.Rays[index].Kind, still.Rays[index].Kind) << index;
        EXPECT_EQ(moving.Rays[index].ObjectHandle, still.Rays[index].ObjectHandle) << index;
        EXPECT_EQ(std::bit_cast<std::uint32_t>(moving.Rays[index].Distance), std::bit_cast<std::uint32_t>(still.Rays[index].Distance)) << index;
    }

    // Standing still but asking to strafe left (+y of the input): the probes look to the left, the +y wall of the scene is the plane of the rifle.
    this->PublishMovement(Vec3{}, Vec2{ 0.0f, 1.0f });
    const View asking{ this->Compute(AgentSet::All())[0] };
    EXPECT_NEAR(asking.ProbeYaw, k_Pi / 2.0f, 1.0e-6f);
}

TEST_F(ViewRaysTests, ProbesKeepTheFrameInAVehicle)
{
    this->PublishMovement(Vec3{ -3.0f, 0.0f, 0.0f }, Vec2{ -1.0f, 0.0f }, k_Vehicle);
    const View view{ this->Compute(AgentSet::All())[0] };
    ASSERT_TRUE(view.Head.HasBody);
    EXPECT_EQ(view.ProbeYaw, view.Self.FrameYaw);
}

TEST_F(ViewRaysTests, RaycastsOfRebuildsTheProbesWithTheProbeYaw)
{
    this->PublishMovement(Vec3{ 0.0f, 3.0f, 0.0f }, Vec2{ 0.0f, 1.0f });
    const View view{ this->Compute(AgentSet::All())[0] };
    ASSERT_TRUE(view.Head.HasBody);
    EXPECT_NEAR(view.ProbeYaw, k_Pi / 2.0f, 1.0e-6f);

    const auto rebuilt{ RaycastsOf(view) };
    ASSERT_EQ(rebuilt.PerceptionHits.size(), k_PatternRays.size());
    for (std::size_t index{ 0 }; index < rebuilt.PerceptionHits.size(); ++index)
    {
        const auto& direction{ rebuilt.PerceptionHits[index].Direction };
        if (index < k_FirstProbeRay) continue;

        // The probes look along +y, the rows of the body keep the heading of the aim.
        EXPECT_NEAR(direction.X, 0.0f, 1.0e-5f) << index;
        EXPECT_NEAR(direction.Y, 1.0f, 1.0e-5f) << index;
    }
    EXPECT_NEAR(rebuilt.PerceptionHits[0].Direction.X, 1.0f, 1.0e-5f);
    EXPECT_NEAR(rebuilt.PerceptionHits[2].Direction.Y, 1.0f, 1.0e-5f);
}