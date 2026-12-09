export module Engine.Base.Memory.Type:TagMemory;

import Common.Engine.Type;
import std;

namespace
{
    using Common::Engine::Type::k_HandleIndexMask;
}

// The tag memory of the engine: how the data of a tag is found from its tag (TEMPORAL users: the unit facts of the bots, the palette clone of RE-G2c).
export namespace Engine::Base::Memory::Type::TagMemory
{
    // Tag globals read from the first bytes of the tag flag test (0x4c6b34): "mov rax, [rip + map]" and "lea rax, [rip + segments]".
    inline constexpr std::size_t k_TagMapLoadOffset{ 0 };
    inline constexpr std::size_t k_TagSegmentsLoadOffset{ 29 };
    inline constexpr std::size_t k_TagLoadSize{ 7 };
    inline constexpr std::size_t k_TagLoadOpcodeSize{ 3 };
    inline constexpr std::array<std::uint8_t, 3> k_TagMapLoadOpcode{ 0x48, 0x8B, 0x05 };
    inline constexpr std::array<std::uint8_t, 3> k_TagSegmentsLoadOpcode{ 0x48, 0x8D, 0x05 };

    // Tag memory: the node map (per tag: data index at +4, 8 bytes each) and the segment base pointers (index >> 28). The data of a
    // tag is at segment + index * 4.
    inline constexpr std::size_t k_TagMapEntrySize{ 8 };
    inline constexpr std::size_t k_TagMapIndexOffset{ 4 };
    inline constexpr std::uint32_t k_TagSegmentShift{ 28 };
    inline constexpr std::size_t k_TagIndexScale{ 4 };

    // Addresses of the two tag globals of the engine: the pointer to the node map and the array of segment base pointers.
    struct TagGlobals
    {
        std::uintptr_t Map{ 0 };
        std::uintptr_t Segments{ 0 };
    };

    // return: The address of the data a dir points to inside a segment (the segment base plus dir * 4), or 0 when there is no segment base.
    inline auto TagDirAddress(std::uintptr_t segmentBase, std::uint32_t dir) -> std::uintptr_t
    {
        return segmentBase != 0 ? segmentBase + (static_cast<std::size_t>(dir) * k_TagIndexScale) : 0;
    }

    // return: The address of the dir of a tag in the node map (map + index * 8 + 4), the index being the low 16 bits of the tag.
    inline auto TagMapDirAddress(std::uintptr_t map, std::uint32_t tag) -> std::uintptr_t
    {
        return map + ((tag & k_HandleIndexMask) * k_TagMapEntrySize) + k_TagMapIndexOffset;
    }

    // return: The two tag globals a function loads in its first bytes (a load of the node map pointer and a lea of the segment array,
    // both relative to the instruction pointer), or nullopt if the bytes are not those two instructions.
    // param address: Address of the first byte.
    // param bytes: The first k_TagSegmentsLoadOffset + k_TagLoadSize bytes of the function.
    auto DecodeTagGlobals(std::uintptr_t address, std::span<const std::uint8_t> bytes) -> std::optional<TagGlobals>
    {
        if (bytes.size() < k_TagSegmentsLoadOffset + k_TagLoadSize) return std::nullopt;

        const auto matches = [&](std::size_t offset, const std::array<std::uint8_t, 3>& opcode)
        {
            return std::equal(opcode.begin(), opcode.end(), bytes.begin() + static_cast<std::ptrdiff_t>(offset));
        };

        if (!matches(k_TagMapLoadOffset, k_TagMapLoadOpcode) || !matches(k_TagSegmentsLoadOffset, k_TagSegmentsLoadOpcode)) return std::nullopt;

        const auto target = [&](std::size_t offset)
        {
            std::int32_t displacement{ 0 };
            std::memcpy(&displacement, bytes.data() + offset + k_TagLoadOpcodeSize, sizeof(displacement));
            return address + offset + k_TagLoadSize + static_cast<std::uintptr_t>(static_cast<std::intptr_t>(displacement));
        };

        return TagGlobals{ .Map = target(k_TagMapLoadOffset), .Segments = target(k_TagSegmentsLoadOffset) };
    }
}