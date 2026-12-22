module;

#include <d3d11.h>
#include <wrl/client.h>

export module DevTools.Viewer.Map.Type;

import Common.Engine.Type;
import Common.Math.Type;
import Common.State.Type;
import Engine.Render.Type;
import DevTools.Viewer.Collidable.Type;
import DevTools.Viewer.Geometry.Type;
import DevTools.Viewer.Style.Type;
import std;

namespace
{
    using Common::Engine::Type::k_NoHandle;
    using Common::Math::Type::Vec2;
    using Common::Math::Type::Vec3;
    using DevTools::Viewer::Geometry::Type::IconId;
    using DevTools::Viewer::Style::Type::Color;
    using Common::State::Type::PickKind;
    using Engine::Render::Type::MeshInstance;
    using DevTools::Viewer::Collidable::Type::CollidableScene;
    using Microsoft::WRL::ComPtr;
}

export namespace DevTools::Viewer::Map::Type
{
    // Longest the thread that draws waits for the scene of the tick the game drew to be published.
    // The cap is a choice (DA0329), not a measured latency: it is short because the thread that waits is the one that draws the game frame.
    // Past the cap the nearest older scene is drawn.
    inline constexpr std::chrono::microseconds k_FrameSceneWaitLimit{ 2000 };

    // World units. How far above the feet the passes of the View and of the observation lift what they draw for a player (a biped is about 0.7 tall, so
    // this is about its middle).
    inline constexpr float k_MarkerLift{ 0.35f };

    // Height above the feet of the agent where its flag arrows start (about its chest, DA0409). The stand lines start at the floor (k_MarkerLift).
    inline constexpr float k_ChestHeight{ 0.5f };

    // The scene a frame draws and how it was chosen (VW.5d).
    struct FrameScenePick
    {
        std::shared_ptr<const CollidableScene> Scene{};
        // Exact, older or newer than the tick the game drew (T - 1). None when no target applied and the newest was taken.
        PickKind Kind{};
    };

    // Folds a set of object handles into one value for the upload gates of the passes (order independent).
    inline auto HandleSetKeyOf(const std::unordered_set<std::uint32_t>& handles) -> std::uint32_t
    {
        constexpr std::uint32_t k_HandleHash{ 0x9E3779B1u };

        std::uint32_t key{ static_cast<std::uint32_t>(handles.size()) };
        for (const std::uint32_t handle : handles) key += handle * k_HandleHash;
        return key;
    }

    // Folds the rows a pass draws and a revision of the poses (or of the level) into a value for its upload gate (VW.17a). Another list of rows, or other
    // poses, upload again.
    inline auto ShownRowsKeyOf(const std::vector<std::size_t>& rows, std::uint32_t revision) -> std::uint32_t
    {
        constexpr std::uint32_t k_RowHash{ 0x9E3779B1u };

        std::uint32_t key{ revision };
        for (const std::size_t row : rows) key = (key ^ static_cast<std::uint32_t>(row + 1)) * k_RowHash;
        return key ^ static_cast<std::uint32_t>(rows.size());
    }

    // Which blocks of the View layer the passes of the View draw (DA0402): RaycastPass takes Navigation, Probes and AimHit, ViewPass the others.
    struct ViewBlocks
    {
        bool Navigation{ true };
        bool Probes{ true };
        bool Sight{ true };
        bool AimHit{ true };
        bool Seen{ true };
        bool Unknown{ true };
        bool Sounds{ true };
        bool Interaction{ true };
    };

    // The opacity factor of each block of the View layer, from 1 (as usual) down to k_ViewDimFactor (dimmed by the focus). It does not change the vertices,
    // so it is not in the upload gate: the passes keep it for their draw.
    struct ViewDim
    {
        float Navigation{ 1.0f };
        float Probes{ 1.0f };
        float Sight{ 1.0f };
        float AimHit{ 1.0f };
        float Seen{ 1.0f };
        float Unknown{ 1.0f };
        float Sounds{ 1.0f };
        float Interaction{ 1.0f };
    };

    // return: The blocks as one number, one bit each, for the upload gates of the passes: a changed checkbox uploads again.
    constexpr auto ViewBlocksKeyOf(const ViewBlocks& blocks) -> std::uint32_t
    {
        return (blocks.Navigation ? 1u : 0u) | (blocks.Probes ? 2u : 0u) | (blocks.Sight ? 4u : 0u) | (blocks.AimHit ? 8u : 0u)
            | (blocks.Seen ? 16u : 0u) | (blocks.Unknown ? 32u : 0u) | (blocks.Interaction ? 64u : 0u) | (blocks.Sounds ? 128u : 0u);
    }

    // Which fixture arrows the fixture pass draws, and how long the direction arrows are in world units.
    struct FixturePassOptions
    {
        bool TeleportLinks{ true };
        bool LiftArrows{ true };
        bool ShieldArrows{ true };
        float ArrowLength{ 3.0f };
    };

    // Which map limits the limits pass draws and how opaque they are.
    struct LimitsPassOptions
    {
        bool KillVolumes{ true };
        bool SafeVolumes{ true };
        bool SoftCeilings{ true };
        float Opacity{ 0.20f };
    };

    // Vertices of one kind of primitive and the dynamic buffer that holds them.
    struct VertexBatch
    {
        ComPtr<ID3D11Buffer> Buffer{};
        UINT Capacity{ 0 };
        UINT VertexCount{ 0 };
        std::vector<Engine::Render::Type::Vertex> Scratch{};
    };

    // One icon the IconPass draws (ICN.1): a billboard at an anchor of the world with a fixed size on screen.
    struct IconInstance
    {
        IconId Icon{};
        Vec3 Anchor{};
        // Pixels at 1080 of frame height, and the offset of the center from the anchor in pixels (x to the right, y up) to put two icons side by side.
        float SizePx{ 20.0f };
        Vec2 OffsetPx{};
        Color Fill{};
        // The part of the icon filled from the bottom, from 0 to 1. A NaN is 0. What is not filled is drawn muted.
        float FillFraction{ 1.0f };
        // The opacity factor of the block the icon belongs to (the focus dims it). Icons with the same factor are drawn together.
        float Alpha{ 1.0f };
    };

    // What the icons over the agents draw (VW.26b): the shield and health icons (Perception block) and the grenades under them (layer Agent).
    struct AgentIconOptions
    {
        bool IsVitalityOn{};
        bool IsGrenadesOn{};
        // Only over the selected biped.
        bool IsSelectedOnly{};
        std::uint32_t Selected{ k_NoHandle };
        // Pixels at 1080 of frame height of the shield and health icons.
        float SizePx{ 20.0f };
        // The opacity factor of the Shield and health block (the focus dims it).
        float VitalityDim{ 1.0f };
    };

    // What the AgentPass draws (VW.26b): the ring around the selected player and the velocity arrows.
    struct AgentMarkOptions
    {
        bool IsRingOn{};
        bool IsVelocityOn{};
        // The selected biped, k_NoHandle when none.
        std::uint32_t Selected{ k_NoHandle };
        // Seconds ahead the tip of the velocity arrow shows (Velocity arrow (s)).
        float VelocitySeconds{ 0.5f };
        // The opacity factor of the Velocity block (the focus dims it).
        float VelocityDim{ 1.0f };
    };

    // The vertices of the icons of one opacity factor: the dark outline (lines), the muted unfilled part and the filled part (triangles).
    struct IconGroup
    {
        float Alpha{ 1.0f };
        bool IsUsed{ false };
        VertexBatch Outline{};
        VertexBatch Empty{};
        VertexBatch Full{};
    };

    // A mesh stored once in the geometry buffer, with the instances to draw it with.
    // The translucent bucket holds the instances that are drawn translucent.
    struct Geometry
    {
        std::uint32_t FirstVertex{ 0 };
        std::uint32_t VertexCount{ 0 };

        std::vector<MeshInstance> Bucket{};
        std::vector<MeshInstance> TranslucentBucket{};
        std::vector<MeshInstance> DepthBucket{};
    };

    // One instanced draw call.
    struct DrawRange
    {
        std::uint32_t FirstVertex{ 0 };
        std::uint32_t VertexCount{ 0 };
        std::uint32_t FirstInstance{ 0 };
        std::uint32_t InstanceCount{ 0 };
    };

    // Instances a pass buffer holds before its first growth.
    inline constexpr UINT k_InitialCapacity{ 2048 };
}