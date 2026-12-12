export module Engine.Base.Puppet.Type;

import Common.Engine.Type;
import Common.Math.Type;
import Blam.Layout.Object.Type;
import std;

namespace
{
    using Common::Engine::Type::k_NoHandle;
}

export namespace Engine::Base::Puppet::Type
{
    // What is left of the puppet probe (RE-G1, A22, removed on 2026-12-12): the object hide the draw capture asks for (RE-G2a) and the read only render probe
    // (mirror matrices and interpolation slots), which the draw capture and the recipe still use. Its panel and frame cache reads went on 2026-12-12 too.

    // Hides the object (true) or shows it again (false), object_hide of the engine (RE-G2a).
    using ObjectHideFunction = auto(__fastcall*)(std::uint32_t handle, bool isHidden) -> void;

    // The hide state of one object that the draw capture asks for and the one the game thread applied (RE-G2a). No handle = nothing asked.
    struct ObjectHide
    {
        std::uint32_t Handle{ k_NoHandle };
        bool IsHidden{ false };

        auto operator==(const ObjectHide&) const -> bool = default;
    };

    // What the game thread does with the hide state that was asked for.
    enum class ObjectHideAction : std::uint8_t
    {
        None,
        Call,
        Drop
    };

    // TEMPORAL RE-G1b (A22 sec. 7): the render does not read the node matrices of the datum but a slot of the interpolation buffer, which object_update
    // fills at the end of the update. The buffer (k_InterpolationBufferRva of the signatures) is a ring of four frames (SimulationTicks advances the index
    // with & 3), the render state of the thread context says which one is the current and which the previous (byte 0 and byte 1) and its byte 2 is 1 while a
    // tick runs (the engine sets it before the ticks and clears it after them), and a frame has one slot per
    // object index (k_MaxObjects, 0x800): the handle at +4, the matrices at +0x48 (at most 255 of 0x34 bytes, the slot spans from +4 to +0x3414) and, between them, the tag and five vectors nothing here reads.
    inline constexpr std::size_t k_InterpolationFrameCount{ 4 };
    inline constexpr std::uintptr_t k_InterpolationFrameStride{ 0x1A2B834 };
    inline constexpr std::uintptr_t k_InterpolationSlotStride{ 0x3410 };
    inline constexpr std::uintptr_t k_InterpolationSlotHandleOffset{ 0x4 };
    inline constexpr std::uintptr_t k_InterpolationSlotMatricesOffset{ 0x48 };
    inline constexpr std::size_t k_InterpolationSlotMaxNodes{ 255 };
    inline constexpr std::size_t k_RenderStateCurrentFrameOffset{ 0 };
    inline constexpr std::size_t k_RenderStatePreviousFrameOffset{ 1 };

    // From an object to the tag of its render model (RE-G2c, D424): the datum starts with the tag of its definition, the definition of
    // every object type has its model (hlmt) reference at 0x64 and the model its render model (mode) reference at 0. A tag reference keeps
    // the tag at 0xC. The u32 at +8 of the interpolation slot was measured 0xFFFFFFFF for a spartan, so it is not the model.
    inline constexpr std::uintptr_t k_ObjectDefinitionTagOffset{ 0x0 };
    inline constexpr std::uintptr_t k_DefinitionModelOffset{ 0x64 };
    inline constexpr std::uintptr_t k_ModelRenderModelOffset{ 0x0 };
    inline constexpr std::uintptr_t k_TagReferenceTagOffset{ 0xC };

    // The first byte of a frame of the interpolation buffer is its validity mark (1 once SimulationTicks closed it). Read only.
    inline constexpr std::uintptr_t k_InterpolationFrameValidOffset{ 0 };

    // The translation of the first node and of the last one (the head) of an object, read in one object table.
    struct NodeTranslations
    {
        bool IsRead{ false };
        std::uint32_t Nodes{ 0 };
        Common::Math::Type::Vec3 First{};
        Common::Math::Type::Vec3 Head{};
    };

    // Where the node matrix block of an object lives in one object table: the address of the first matrix and how many there are.
    struct MirrorBlock
    {
        std::uintptr_t Address{ 0 };
        std::size_t Count{ 0 };

        // The datum of the object in the mirror.
        std::uintptr_t Datum{ 0 };
    };

    // All the node matrices of an object in the mirror the render reads, and the tag of its model in the interpolation slot (TEMPORAL RE-G2c, D424).
    struct MirrorMatrices
    {
        bool IsRead{ false };

        // The tag of the render model (mode) of the object: datum -> definition -> model (hlmt) -> render model, 0 when not found.
        std::uint32_t ModelTag{ 0 };

        // P6 (Diseno/27): the tag of the definition of the object (the u32 at the start of its datum), 0 when not read. The poses of the theater keep the same tag
        // for each object (PoseObject::DefinitionIndex), so a ghost object is matched to the object of the recipe by it.
        std::uint32_t DefinitionTag{ 0 };
        std::vector<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> Matrices{};

        // RE-G2c.2: the first child and the next sibling of the object (the weapons and the armor ability hang from the biped), k_NoHandle when it has none.
        std::uint32_t ChildHandle{ k_NoHandle };
        std::uint32_t NextSiblingHandle{ k_NoHandle };

        // RE-G2c.2: the two frames of the interpolation slot of the object, the pose the render draws is between them (A22 sec. 12). Only there when the slot of
        // both frames is the object's, the frames are valid and each holds as many matrices as the mirror. Current is the frame of byte 0 of the render state,
        // Previous the one of byte 1.
        bool HasSlot{ false };
        std::vector<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> SlotCurrent{};
        std::vector<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> SlotPrevious{};

        // RE-G2c.3: the context the object was read with: the address of its object table (the mirror the render reads, one of two copies) and the render state
        // bytes (0 and 1 name the frames of the slot). Zero when the read did not get that far.
        std::uint64_t ContextTable{ 0 };
        std::array<std::uint8_t, 3> ContextState{};
    };

    // What one thread context holds that matters here.
    struct RenderContextView
    {
        bool IsRead{ false };
        std::uint64_t Address{ 0 };
        std::array<std::uint8_t, 3> State{};
        std::uint64_t Data{ 0 };
        std::uint64_t Table{ 0 };
    };
}