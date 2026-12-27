export module Blam.Layout.Pose.Type:Frame;

import Common.Engine.Type;
import Blam.Layout.Object.Type;
import std;

namespace
{
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Common::Engine::Type::k_NoHandle;
}

export namespace Blam::Layout::Pose::Type
{
    // Version of the .gpose format (DA0429). Raised when a header, a block or the order of the streams of a block changes.
    // Version 2 added the identity of the map variant to every block (name and hash). A reader still reads version 1, whose blocks have none.
    // Version 3 added the part of a child (PosePart), packed in the bits above the role in the role byte of the meta stream. A reader still reads
    // versions 1 and 2, whose objects have no part.
    // Version 4 added whether each object is hidden in each frame (PoseFlag::k_Hidden), and a film also has its projectiles (BOT7). A reader still reads the
    // versions before, whose objects are never hidden.
    inline constexpr std::uint32_t k_PoseVersion{ 4 };

    // The bits of a UTF-8 byte that tell a continuation byte (10xxxxxx) from the start of a character.
    inline constexpr std::uint8_t k_Utf8ContinuationMask{ 0xC0 };
    inline constexpr std::uint8_t k_Utf8Continuation{ 0x80 };

    // Oldest version of the format a reader reads.
    inline constexpr std::uint32_t k_PoseFirstVersion{ 1 };

    // Bytes of the name of a map variant in a block (UTF-8, cut at a character, no end zero when it fills them).
    inline constexpr std::size_t k_PoseMapVariantNameBytes{ 64 };

    // Nodes of an object a pose keeps. The engine reads fewer than 1024 per object, so a pose never loses a node of a real one.
    inline constexpr std::size_t k_MaxPoseNodes{ 1024 };

    // Game ticks between two samples of a recording: 30 Hz, the game runs at 60 (DA0431).
    inline constexpr std::uint32_t k_SampleEveryTicks{ 2 };

    // What an object of a pose is for the theater.
    enum class PoseRole : std::uint8_t
    {
        // The unit of a player.
        Biped,
        // An object in the chain of children of a biped: weapons and armor abilities, recursively.
        Child,
        // The object a biped is attached to: a vehicle or a turret. Only in a match: in the recording of a film it is World.
        Parent,
        // An object that matters without a player: the flags, and in the recording of a film the loose objects with what hangs from them (Neutral, so one that
        // has a team is a flag). A vehicle is there once, whoever is in it.
        World
    };

    // What a child of a biped is, for the theater to drop the small ones far from the camera (GL1). Only a Child has a part.
    enum class PosePart : std::uint8_t
    {
        // Not known: a child of a version 1 or 2 file, and every object that is not a Child.
        Unknown,
        // The weapon in the hand of the biped.
        EquippedWeapon,
        // A weapon the biped carries and does not hold.
        UnequippedWeapon,
        ArmorAbility,
        // Anything else: the knife, the children of the children.
        OtherChild
    };

    // The look of an object: the two blocks of its datum that decide how it is drawn. Copying them gives the exact appearance.
    struct PoseAppearance
    {
        // Bytes of the block at +0x188 of the datum.
        std::vector<std::uint8_t> Colors{};
        // Bytes of the block at +0x17C of the datum.
        std::vector<std::uint8_t> Regions{};

        friend auto operator==(const PoseAppearance&, const PoseAppearance&) -> bool = default;
    };

    // One object of a tick, as it comes in and as it comes out of the reader (before and after the quantization).
    struct PoseObject
    {
        // Complete handle of the object.
        std::uint32_t Handle{};
        // Complete handle of the player that owns it, k_NoHandle for a World object.
        std::uint32_t OwnerPlayer{ k_NoHandle };
        std::uint32_t ParentHandle{ k_NoHandle };
        PoseRole Role{};
        // Unknown unless the Role is Child.
        PosePart Part{};
        // The engine does not draw it in this frame: the weapons of a biped in a vehicle, which stay without a parent where the biped got in.
        bool IsHidden{};
        std::uint8_t Team{};
        // Index of the tag of the definition of the object: the theater goes from it to the hlmt and the mode.
        std::uint32_t DefinitionIndex{};
        // The node matrices of the datum block at +0x178, node 0 first, in world space.
        std::vector<BoneMatrix> Nodes{};
        // Empty when the caller does not know it. The writer keeps it only when it is new or changes, the reader gives the last one it knows.
        std::optional<PoseAppearance> Appearance{};
    };

    // The poses of one tick.
    struct PoseFrame
    {
        std::uint32_t MatchId{};
        std::uint32_t GameTick{};
        // MapId of the scnr tag of the loaded map.
        std::uint32_t MapId{};
        // The map variant of the match (DA0426): its name, UTF-8 (the writer keeps k_PoseMapVariantNameBytes of it), and a hash of its block.
        // Empty and 0 when the caller does not know it.
        std::string MapVariantName{};
        std::uint64_t MapVariantHash{};
        std::vector<PoseObject> Objects{};
    };
}