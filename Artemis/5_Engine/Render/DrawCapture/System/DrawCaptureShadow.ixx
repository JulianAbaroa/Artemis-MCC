export module Engine.Render.DrawCapture.System:Shadow;

import Engine.Render.DrawCapture.Type;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // return: How a Map type writes: WRITE_DISCARD is Discard, WRITE_NO_OVERWRITE is NoOverwrite, every other type is Other.
    auto ClassifyShadowMap(std::uint32_t mapType) -> Engine::Render::DrawCapture::Type::ShadowMapKind;

    // return: Whether a buffer with these bind flags is shadowed (RE-G2d.A): constant buffers (hash and copy) and vertex buffers (counts only).
    auto IsShadowedBuffer(std::uint32_t bindFlags) -> bool;

    // Notes a Map for writing of a shadowed buffer: counts the write by kind and remembers the mapped memory until EndShadowMap.
    // note: The buffer is added to the shadows the first time. Call it after the Map succeeded.
    auto BeginShadowMap(Engine::Render::DrawCapture::Type::BufferShadows& shadows, std::uint64_t buffer, std::uint32_t byteWidth, std::uint32_t bindFlags,
        Engine::Render::DrawCapture::Type::ShadowMapKind kind, void* mapped) -> void;

    // Closes the Map of the buffer, at its Unmap and before the original runs, because it reads the mapped memory. A constant buffer mapped with DISCARD gets the
    // hash of its ByteWidth bytes and a copy of up to k_StagedConstantBytes of them (WriteState::Hashed), any other map makes it Partial. Does nothing for a
    // buffer that has no open Map.
    auto EndShadowMap(Engine::Render::DrawCapture::Type::BufferShadows& shadows, std::uint64_t buffer) -> void;

    // Notes an UpdateSubresource of a shadowed buffer. Without a box and with data it is a whole write (a constant buffer gets the hash and the copy of its
    // ByteWidth bytes), with a box or without data it is partial.
    auto RecordShadowUpdate(Engine::Render::DrawCapture::Type::BufferShadows& shadows, std::uint64_t buffer, std::uint32_t byteWidth, std::uint32_t bindFlags,
        bool hasBox, const void* source) -> void;

    // Sets the write counts of every buffer to zero (the state, hash and bytes stay), at the start of each recorded frame.
    auto ResetShadowCounts(Engine::Render::DrawCapture::Type::BufferShadows& shadows) -> void;

    // Gives each constant buffer bound at the draw the state and hash its shadow has now, Static when the buffer was never written.
    auto AnnotateConstants(Engine::Render::DrawCapture::Type::DrawRecord& record, const Engine::Render::DrawCapture::Type::BufferShadows& shadows) -> void;

    // return: What each shadowed buffer did in the frame, without the bytes.
    auto SnapshotWrites(const Engine::Render::DrawCapture::Type::BufferShadows& shadows) -> Engine::Render::DrawCapture::Type::BufferWritesByBuffer;
}