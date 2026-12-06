module;

#include <d3d11.h>
#include <wrl/client.h>

export module Engine.Render.State:OverlayProbeStore;

import Engine.Render.Type;
import std;

namespace
{
    using Engine::Render::Type::ProbeDescriptions;
    using Engine::Render::Type::ProbeFrameNotes;
    using Engine::Render::Type::ProbePhase;
    using Engine::Render::Type::ProbeTextures;

    using Engine::Render::Type::k_ProbePassCount;
}

export namespace Engine::Render::State
{
    // Q110 probe (temporary): the state of the probe of the passes of the game that draw after the opaque color pass. One shot, asked by a button.
    // note: The phase, the counters and the flags of the points are atomic (the detours of the passes read them on any thread). The descriptions,
    // the textures and the notes are touched on the thread of Present only, no lock.
    class OverlayProbeStore
    {
    public:
        OverlayProbeStore() = default;
        ~OverlayProbeStore() = default;

        OverlayProbeStore(const OverlayProbeStore&) = delete;
        auto operator=(const OverlayProbeStore&) -> OverlayProbeStore& = delete;

        // Asks for one probe. Does nothing if one is pending. Any thread.
        auto Request() -> void;

        // return: Whether a probe was requested and has not been reported yet.
        auto IsPending() const -> bool;

        auto GetPhase() const -> ProbePhase;
        auto SetPhase(ProbePhase phase) -> void;

        // How many of the hooks of the passes are installed.
        auto SetHooksInstalled(std::uint32_t count) -> void;
        auto GetHooksInstalled() const -> std::uint32_t;

        // The text with the flags of the Viewer that the report prints at the end. A short lock.
        auto SetContextText(std::string text) -> void;
        auto GetContextText() const -> std::string;

        // return: Whether the scene point of the filling frame was taken: the passes count and copy only after it.
        auto IsSceneTaken() const -> bool;
        auto MarkSceneTaken() -> void;

        // Counts one call of the pass after the scene point. Any thread, no allocation.
        // return: The calls counted before this one.
        auto CountCall(std::size_t pass) -> std::uint32_t;
        auto GetCalls(std::size_t pass) const -> std::uint32_t;

        // return: True once per pass and frame: the first call on the thread of Present is the one that is copied.
        auto TakePoint(std::size_t pass) -> bool;

        // Clears the counters, the flags, the notes and the scene mark. Keeps the descriptions and the textures.
        auto ResetFrame() -> void;

        // Drops the textures, the descriptions and the notes. Does not change the phase.
        auto Release() -> void;

        // Thread of Present only.
        auto GetDescriptions() -> ProbeDescriptions&;
        auto GetTextures() -> ProbeTextures&;
        auto GetNotes() -> ProbeFrameNotes&;

    private:
        std::atomic<ProbePhase> m_Phase{ ProbePhase::Idle };
        std::atomic<std::uint32_t> m_HooksInstalled{ 0 };
        std::atomic<bool> m_IsSceneTaken{ false };
        std::array<std::atomic<std::uint32_t>, k_ProbePassCount> m_Calls{};
        std::array<std::atomic<bool>, k_ProbePassCount> m_IsTaken{};

        mutable std::mutex m_TextMutex{};
        std::string m_ContextText{};

        ProbeDescriptions m_Descriptions{};
        ProbeTextures m_Textures{};
        ProbeFrameNotes m_Notes{};
    };
}