export module Blam.Runtime.Object.Type:Constant;

import std;

export namespace Blam::Runtime::Object::Type::Constant
{
    // Entries a bone or damage store tolerates above twice the tables written in its last generation before Clear drops the unwritten ones.
    constexpr std::size_t k_StorePruneSlack{ 64 };
    constexpr std::uint8_t k_DamageSectionStride{ 0x18 };

    // Bits of the Forge flags of a placement (Mvar +0x46). Symmetry takes two bits from k_SymmetryShift.
    // note: The physics bits are in Blam.Layout.Object.Type (k_FixedBit, k_PhasedBit).
    constexpr std::uint8_t k_NotPlacedAtStartBit{ 0x02 };
    constexpr std::uint8_t k_SymmetryShift{ 2 };
    constexpr std::uint8_t k_SymmetryMask{ 0x03 };
    constexpr std::uint8_t k_GameSpecificBit{ 0x20 };

    // Bit of the second object flags word (obje 0xDC) set while the object is inside a phantom volume that pushes it (DA0261).
    constexpr std::uint32_t k_InPhantomBit{ 0x00010000 };

    // Color of a placement left on the Forge default.
    constexpr std::uint8_t k_DefaultColor{ 0xFF };

    // Bits of the action byte of a weapon: trigger held, zoomed, and the action of the weapon.
    constexpr std::uint8_t k_TriggerHeldBit{ 0x02 };
    constexpr std::uint8_t k_ZoomedBit{ 0x80 };
    constexpr std::uint8_t k_ActionMask{ 0x60 };

    // Overheat bits of the weapon flags (a 16 bit field, unlike the action byte): venting (bit 1) and cooling (bit 2).
    constexpr std::uint16_t k_OverheatedMask{ 0x0006 };
}