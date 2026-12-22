export module Engine.Base.Puppet.Type;

import Common.Engine.Type;
import Common.Math.Type;
import std;

namespace
{
    using Common::Engine::Type::k_NoHandle;
}

export namespace Engine::Base::Puppet::Type
{
    // What is left of the puppet probe (RE-G1, A22, removed on 2026-12-12): the object hide the draw capture asks for (RE-G2a) and the read only render probe
    // (the node translations of the mirror), which the draw capture still uses. Its panel and frame cache reads went on 2026-12-12 too, and its reads of the
    // mirror matrices and of the interpolation slots (A22 sec. 7) on 2026-12-14 with the draw recipe.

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

    // From an object to the tag of its render model (RE-G2c, DA0424): the datum starts with the tag of its definition, the definition of
    // every object type has its model (hlmt) reference at 0x64 and the model its render model (mode) reference at 0. A tag reference keeps
    // the tag at 0xC.
    inline constexpr std::uintptr_t k_DefinitionModelOffset{ 0x64 };
    inline constexpr std::uintptr_t k_ModelRenderModelOffset{ 0x0 };
    inline constexpr std::uintptr_t k_TagReferenceTagOffset{ 0xC };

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